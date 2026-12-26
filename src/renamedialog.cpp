// SPDX-License-Identifier: GPL-3.0-or-later

#include "renamedialog.h"

#include <algorithm>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QPromise>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include "sheetfinder.h"

namespace {

constexpr int kFileRole = Qt::UserRole;
constexpr int kCopyRole = Qt::UserRole + 1;
constexpr int kMaxFiles = 20000;
const QStringList kNotes{QString(32, QLatin1Char('?')) + QStringLiteral(".md")};
// Je Schritt drei Einträge: neuer Pfad, alter Pfad, "copy" oder "move"
const QString kUndoKey = QStringLiteral("last_rename");

}  // namespace

RenameDialog::RenameDialog(QSettings &settings, const QString &sheet_dir, QWidget *parent)
    : QDialog(parent),
      settings_(settings),
      sheet_dir_(sheet_dir),
      dir_label_(new QLabel(this)),
      all_(new QCheckBox(tr("Auch Dateien prüfen, die schon einen brauchbaren Namen haben"), this)),
      list_(new QTreeWidget(this)),
      progress_(new QProgressBar(this)),
      status_(new QLabel(this)) {

  setWindowTitle(tr("Noten umbenennen"));
  resize(900, 600);

  QVBoxLayout *layout = new QVBoxLayout(this);
  QHBoxLayout *top = new QHBoxLayout;
  dir_label_->setTextFormat(Qt::PlainText);
  dir_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  QPushButton *choose = new QPushButton(tr("Ordner wählen …"), this);
  choose->setAutoDefault(false);
  top->addWidget(dir_label_, 1);
  top->addWidget(choose);
  layout->addLayout(top);
  layout->addWidget(all_);

  list_->setRootIsDecorated(false);
  list_->setUniformRowHeights(true);
  list_->setHeaderLabels({tr("Neuer Name (Doppelklick zum Ändern)"), tr("Bisher"), tr("Herkunft")});
  list_->header()->setStretchLastSection(false);
  list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  list_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
  list_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  layout->addWidget(list_, 1);

  progress_->setTextVisible(false);
  progress_->hide();
  layout->addWidget(progress_);
  status_->setTextFormat(Qt::PlainText);
  status_->setWordWrap(true);
  layout->addWidget(status_);

  QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  buttons->button(QDialogButtonBox::Close)->setText(tr("Schließen"));
  apply_ = buttons->addButton(tr("Umbenennen"), QDialogButtonBox::ActionRole);
  undo_ = buttons->addButton(tr("Letztes rückgängig machen"), QDialogButtonBox::ActionRole);
  for (QPushButton *button : {apply_, undo_}) button->setAutoDefault(false);
  layout->addWidget(buttons);

  connect(choose, &QPushButton::clicked, this, &RenameDialog::ChooseDir);
  connect(all_, &QCheckBox::toggled, this, [this]() { Scan(dir_); });
  connect(apply_, &QPushButton::clicked, this, &RenameDialog::Apply);
  connect(undo_, &QPushButton::clicked, this, &RenameDialog::Undo);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  // Nur der neue Name ist änderbar.
  connect(list_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) { list_->editItem(item, 0); });
  connect(list_, &QTreeWidget::itemChanged, this, &RenameDialog::UpdateButtons);
  connect(&scan_, &QFutureWatcher<Row>::resultReadyAt, this, &RenameDialog::AddRow);
  connect(&scan_, &QFutureWatcher<Row>::progressRangeChanged, progress_, &QProgressBar::setRange);
  connect(&scan_, &QFutureWatcher<Row>::progressValueChanged, progress_, &QProgressBar::setValue);
  connect(&scan_, &QFutureWatcher<Row>::finished, this, &RenameDialog::ScanFinished);

  Scan(sheet_dir);

}

RenameDialog::~RenameDialog() {
  scan_.disconnect(this);
  scan_.cancel();
  scan_.waitForFinished();
}

QString RenameDialog::status() const { return status_->text(); }

bool RenameDialog::can_undo() const { return settings_.value(kUndoKey).toStringList().count() >= 3; }

void RenameDialog::ChooseDir() {
  const QString dir = QFileDialog::getExistingDirectory(this, tr("Ordner mit Noten oder Joplin-Export (RAW) wählen"), dir_.isEmpty() ? QDir::homePath() : dir_);
  if (!dir.isEmpty()) Scan(dir);
}

void RenameDialog::Scan(const QString &dir) {

  scan_.cancel();
  scan_.waitForFinished();
  dir_ = dir;
  scanning_ = false;
  list_->clear();
  dir_label_->setText(dir.isEmpty() ? tr("Kein Ordner gewählt") : QDir::toNativeSeparators(dir));
  dir_label_->setToolTip(dir_label_->text().toHtmlEscaped());

  // Im Joplin-Export liegen die Anhänge in "resources" und ihre Namen im Ordner darüber.
  QString files_dir = dir;
  if (QDir(dir).exists(QStringLiteral("resources")) && !QDir(dir).entryList(kNotes, QDir::Files).isEmpty()) files_dir = QDir(dir).absoluteFilePath(QStringLiteral("resources"));
  const QDir notes(QDir(files_dir).absoluteFilePath(QStringLiteral("..")));
  joplin_ = !dir.isEmpty() && QDir(files_dir).dirName() == QLatin1String("resources") && !notes.entryList(kNotes, QDir::Files).isEmpty();
  apply_->setText(joplin_ ? tr("In den Notenordner kopieren") : tr("Umbenennen"));
  all_->setEnabled(!joplin_);
  UpdateButtons();
  if (dir.isEmpty()) {
    progress_->hide();
    status_->setText(tr("Wähle den Ordner, dessen Noten neue Namen bekommen sollen."));
    return;
  }
  if (joplin_ && sheet_dir_.isEmpty()) {
    progress_->hide();
    status_->setText(tr("Lege zuerst über „Noten“ → „Notenordner wählen …“ fest, wohin die Noten aus Joplin kopiert werden."));
    return;
  }

  status_->setText(tr("Noten werden gelesen …"));
  progress_->setRange(0, 0);
  progress_->show();
  scanning_ = true;
  UpdateButtons();
  const bool all = all_->isChecked();
  const bool joplin = joplin_;
  const QString target = sheet_dir_;
  scan_.setFuture(QtConcurrent::run([files_dir, joplin, all, target](QPromise<Row> &promise) {
    const auto canceled = [&promise]() { return promise.isCanceled(); };
    QStringList files;
    // Verknüpfungen in einem fremden Export könnten auf beliebige eigene Dateien zeigen.
    QDirIterator it(files_dir, joplin ? QDir::Files | QDir::Readable | QDir::NoSymLinks : QDir::Files | QDir::Readable, joplin ? QDirIterator::NoIteratorFlags : QDirIterator::Subdirectories);
    while (it.hasNext() && files.count() < kMaxFiles && !canceled()) {
      const QString file = it.next();
      if (!IsPdf(file) && !IsImage(file)) continue;
      // Einzelne Joplin-Anhänge in einem anderen Ordner bleiben unberührt.
      if (joplin || (!IsJoplinFile(file) && (all || IsMeaningless(QFileInfo(file).completeBaseName())))) files << file;
    }
    files.sort();
    promise.setProgressRange(0, static_cast<int>(files.count()));

    const SheetNamer namer(joplin ? QList<Song>() : LibrarySongs(LibraryPath()));
    QSet<QString> seen;
    for (qsizetype i = 0; i < files.count() && !canceled(); ++i) {
      promise.setProgressValue(static_cast<int>(i));
      const QString &file = files.at(i);
      const QFileInfo info(file);
      if (joplin) {
        const QString title = SafeName(JoplinTitle(file));
        if (title.isEmpty() || !MentionsSheet(title)) continue;
        // Schon kopierte und doppelt abgelegte Anhänge nicht noch einmal anbieten
        const QString same = title + QLatin1Char('.') + info.suffix() + QLatin1Char('/') + QString::number(info.size());
        const QFileInfo existing(QDir(target), title + QLatin1Char('.') + info.suffix());
        if (seen.contains(same) || (existing.isFile() && existing.size() == info.size())) continue;
        seen << same;
        promise.addResult(Row{file, {title, NameProposal::Source::Joplin, true}, true});
        continue;
      }
      NameProposal proposal = namer.FromContent(file, canceled);
      proposal.name = SafeName(proposal.name);
      if (proposal.name != info.completeBaseName()) promise.addResult(Row{file, proposal, false});
    }
  }));

}

void RenameDialog::AddRow(const int index) {

  const Row row = scan_.resultAt(index);
  QString source;
  switch (row.proposal.source) {
    case NameProposal::Source::None: source = tr("Nichts gefunden"); break;
    case NameProposal::Source::Joplin: source = tr("Joplin"); break;
    case NameProposal::Source::Text: source = row.proposal.certain ? tr("Text, Lied bekannt") : tr("Text, bitte prüfen"); break;
    case NameProposal::Source::Ocr: source = row.proposal.certain ? tr("Texterkennung, Lied bekannt") : tr("Texterkennung, bitte prüfen"); break;
  }
  const QSignalBlocker blocker(list_);
  QTreeWidgetItem *item = new QTreeWidgetItem({row.proposal.name, QFileInfo(row.file).fileName(), source});
  item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
  item->setCheckState(0, row.proposal.certain && !row.proposal.name.isEmpty() ? Qt::Checked : Qt::Unchecked);
  item->setData(0, kFileRole, row.file);
  item->setData(0, kCopyRole, row.copy);
  item->setToolTip(1, QStringLiteral("<qt>%1</qt>").arg(row.file.toHtmlEscaped()));
  list_->addTopLevelItem(item);
  UpdateButtons();

}

void RenameDialog::ScanFinished() {

  if (scan_.isRunning()) return;
  scanning_ = false;
  progress_->hide();
  UpdateButtons();
  if (scan_.isCanceled()) return;
  QString text = list_->topLevelItemCount() == 0 ? tr("Keine Noten gefunden, die einen neuen Namen brauchen.")
                                                 : tr("Geändert wird nur, was angekreuzt ist. Unsichere Vorschläge sind nicht angekreuzt.");
  if (!joplin_ && !HasOcr()) text += QLatin1Char('\n') + tr("Eingescannte Noten lassen sich nur mit Tesseract lesen (Pakete tesseract-ocr und tesseract-ocr-deu).");
  status_->setText(text);

}

void RenameDialog::UpdateButtons() {

  bool checked = false;
  for (int i = 0; i < list_->topLevelItemCount() && !checked; ++i) checked = list_->topLevelItem(i)->checkState(0) == Qt::Checked;
  apply_->setEnabled(checked && !scanning_);
  undo_->setEnabled(can_undo() && !scanning_);

}

void RenameDialog::Apply() {

  if (scanning_) return;
  QStringList undo;
  QHash<QString, QString> moved;
  int failed = 0;
  for (int i = list_->topLevelItemCount() - 1; i >= 0; --i) {
    QTreeWidgetItem *item = list_->topLevelItem(i);
    if (item->checkState(0) != Qt::Checked) continue;
    const QString file = item->data(0, kFileRole).toString();
    const bool copy = item->data(0, kCopyRole).toBool();
    const QString target = PlaceFile(file, copy ? sheet_dir_ : QFileInfo(file).absolutePath(), item->text(0), copy);
    if (target.isEmpty()) {
      ++failed;
      continue;
    }
    if (target != file) {
      undo << target << file << (copy ? QStringLiteral("copy") : QStringLiteral("move"));
      if (!copy) moved.insert(file, target);
    }
    delete item;
  }
  if (!undo.isEmpty()) settings_.setValue(kUndoKey, undo);
  MoveAssignments(settings_, moved);
  const qsizetype done = undo.count() / 3;
  QString text = joplin_ ? tr("%1 kopiert.").arg(done) : tr("%1 umbenannt.").arg(done);
  if (failed > 0) text += QLatin1Char(' ') + tr("%1 fehlgeschlagen, sie bleiben in der Liste. Ist der Name leer oder der Ordner schreibgeschützt?").arg(failed);
  status_->setText(text);
  UpdateButtons();

}

void RenameDialog::Undo() {

  if (scanning_) return;
  const QStringList undo = settings_.value(kUndoKey).toStringList();
  QStringList rest;
  QHash<QString, QString> moved;
  int done = 0;
  for (qsizetype i = 0; i + 2 < undo.count(); i += 3) {
    const QString &target = undo.at(i);
    const QString &file = undo.at(i + 1);
    const bool copy = undo.at(i + 2) == QLatin1String("copy");
    // Kopien kommen in den Papierkorb, falls inzwischen etwas hineingeschrieben wurde.
    if (copy ? QFile::moveToTrash(target) : QFile::rename(target, file)) {
      ++done;
      if (!copy) moved.insert(target, file);
    }
    else if (QFileInfo::exists(target)) {
      rest << undo.mid(i, 3);
    }
  }
  if (rest.isEmpty()) settings_.remove(kUndoKey);
  else settings_.setValue(kUndoKey, rest);
  MoveAssignments(settings_, moved);
  Scan(dir_);
  status_->setText(rest.isEmpty() ? tr("%1 rückgängig gemacht.").arg(done) : tr("%1 rückgängig gemacht, %2 nicht möglich.").arg(done).arg(rest.count() / 3));

}
