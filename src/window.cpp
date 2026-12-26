// SPDX-License-Identifier: GPL-3.0-or-later

#include "window.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPromise>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QtConcurrent>

#include "onlinedialog.h"
#include "renamedialog.h"
#include "sheetnamer.h"
#include "sheetview.h"
#include "theme.h"

namespace {

constexpr int kRewindSeconds = 5;
const QString kSheetDirKey = QStringLiteral("sheet_dir");
const QString kDarkPagesKey = QStringLiteral("dark_pages");

// Als Prüfsumme, weil Adressen gestreamter Lieder Zugangsdaten enthalten können.
QString AssignmentKey(const QUrl &song) {
  return QStringLiteral("assignments/") + QString::fromLatin1(QCryptographicHash::hash(song.toEncoded(), QCryptographicHash::Sha256).toHex());
}

QString OpenHint() { return Window::tr("Einzelne Noten oder Tabs öffnest du mit „Noten“ → „Datei öffnen …“."); }

}  // namespace

Window::Window(Theme *theme, QWidget *parent)
    : QMainWindow(parent),
      settings_(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("quavel-noten"), QStringLiteral("quavel-noten")),
      player_(new PlayerClient(this)),
      view_(new SheetView(this)),
      files_(new QComboBox(this)),
      page_label_(new QLabel(this)) {

  setWindowTitle(tr("Quavel Noten"));
  resize(800, 1000);
  setCentralWidget(view_);

  QToolBar *bar = addToolBar(tr("Werkzeuge"));
  bar->setMovable(false);
  bar->setContextMenuPolicy(Qt::PreventContextMenu);

  QMenu *menu = new QMenu(this);
  menu->setToolTipsVisible(true);
  QAction *open_file = menu->addAction(tr("Datei öffnen …"), this, &Window::ChooseFile);
  open_file->setShortcut(QKeySequence::Open);
  open_file->setToolTip(tr("Zeigt einzelne Noten oder Tabs, auch ohne Lied.\nPDF, Bilder und Text erscheinen hier, andere Formate öffnet das passende Programm."));
  // Tastenkürzel gelten nur für Aktionen eines Fensters, nicht für ein zugeklapptes Menü.
  addAction(open_file);
  menu->addSeparator();
  assign_ = menu->addAction(tr("Dem Lied zuordnen …"), this, &Window::ChooseFiles);
  menu->addAction(tr("Noten online suchen …"), this, &Window::SearchOnline);
  unassign_ = menu->addAction(tr("Zuordnung aufheben"), this, [this]() { Assign(track_.url, {}); });
  open_external_ = menu->addAction(tr("Extern öffnen"), this, [this]() {
    const QStringList files = CurrentFiles();
    if (!files.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(files.constFirst()));
  });
  menu->addSeparator();
  menu->addAction(tr("Notenordner wählen …"), this, &Window::ChooseSheetDir);
  menu->addAction(tr("Noten umbenennen …"), this, &Window::RenameSheets);
  forget_dir_ = menu->addAction(tr("Notenordner nicht mehr verwenden"), this, [this]() { SetSheetDir(QString()); });
  forget_dir_->setEnabled(!sheet_dir().isEmpty());
  menu->addSeparator();
  if (theme) menu->addMenu(theme->CreateMenu(menu));
  QAction *dark_pages = menu->addAction(tr("Dunkle Notenblätter"));
  dark_pages->setCheckable(true);
  dark_pages->setChecked(settings_.value(kDarkPagesKey, false).toBool());
  view_->SetDark(dark_pages->isChecked());
  connect(dark_pages, &QAction::toggled, this, [this](const bool dark) {
    settings_.setValue(kDarkPagesKey, dark);
    view_->SetDark(dark);
  });
  menu->addSeparator();
  menu->addAction(tr("Über Quavel Noten"), this, &Window::ShowAbout);

  QToolButton *menu_button = new QToolButton(this);
  menu_button->setText(tr("Noten"));
  menu_button->setMenu(menu);
  menu_button->setPopupMode(QToolButton::InstantPopup);
  menu_button->setFocusPolicy(Qt::NoFocus);
  bar->addWidget(menu_button);
  bar->addSeparator();

  play_pause_ = bar->addAction(tr("Abspielen"), player_, &PlayerClient::PlayPause);
  play_pause_->setShortcut(Qt::Key_Space);
  rewind_ = bar->addAction(tr("%1 s zurück").arg(kRewindSeconds), this, [this]() { player_->SeekBy(-kRewindSeconds); });
  rewind_->setShortcut(Qt::Key_Backspace);
  bar->addSeparator();
  // Notenpedale melden sich meist als Pfeil- oder Bildtasten.
  QAction *back = bar->addAction(tr("Zurückblättern"), view_, &SheetView::Back);
  back->setShortcuts({Qt::Key_PageUp, Qt::Key_Left, Qt::Key_Up});
  QAction *forward = bar->addAction(tr("Weiterblättern"), view_, &SheetView::Forward);
  forward->setShortcuts({Qt::Key_PageDown, Qt::Key_Right, Qt::Key_Down});
  bar->addWidget(page_label_);
  QAction *full_screen = bar->addAction(tr("Vollbild"), this, [this]() { setWindowState(windowState() ^ Qt::WindowFullScreen); });
  full_screen->setShortcut(Qt::Key_F11);
  files_->setFocusPolicy(Qt::NoFocus);
  files_action_ = bar->addWidget(files_);

  addToolBarBreak();
  suggestion_ = addToolBar(tr("Vorschlag"));
  suggestion_->setMovable(false);
  suggestion_->setContextMenuPolicy(Qt::PreventContextMenu);
  suggestion_label_ = new QLabel(this);
  suggestion_label_->setTextFormat(Qt::PlainText);
  accept_ = suggestion_->addAction(tr("Passt, fest zuordnen"), this, [this]() {
    const int index = files_->currentIndex();
    if (index >= 0 && index < sheets_.count()) Assign(track_.url, sheets_.at(index).files);
  });
  suggestion_->addWidget(suggestion_label_);

  opened_bar_ = addToolBar(tr("Einzelne Datei"));
  opened_bar_->setMovable(false);
  opened_bar_->setContextMenuPolicy(Qt::PreventContextMenu);
  opened_bar_->addAction(tr("Zurück zum laufenden Lied"), this, &Window::CloseFile);
  opened_label_ = new QLabel(this);
  opened_label_->setTextFormat(Qt::PlainText);
  opened_bar_->addWidget(opened_label_);

  connect(files_, &QComboBox::currentIndexChanged, this, &Window::SelectSheet);
  connect(&search_, &QFutureWatcher<QList<Sheet>>::finished, this, &Window::SearchFinished);
  connect(view_, &SheetView::PageChanged, this, [this](const int page, const int count) { page_label_->setText(count > 0 ? tr(" Seite %1 von %2 ").arg(page).arg(count) : QString()); });

  const auto set_connected = [this](const bool connected) {
    play_pause_->setEnabled(connected);
    rewind_->setEnabled(connected);
    if (!connected) {
      SetTrack(Track());
      ShowStatus(tr("Quavel läuft nicht.\n\n%1").arg(OpenHint()));
    }
  };
  connect(player_, &PlayerClient::ConnectedChanged, this, set_connected);
  connect(player_, &PlayerClient::TrackChanged, this, &Window::SetTrack);
  connect(player_, &PlayerClient::PlayingChanged, this, [this](const bool playing) { play_pause_->setText(playing ? tr("Pause") : tr("Abspielen")); });

  set_connected(false);
  player_->Start();

}

Window::~Window() { search_.cancel(); }

QString Window::sheet_dir() const { return settings_.value(kSheetDirKey).toString(); }

QStringList Window::Assigned(const QUrl &song) const { return settings_.value(AssignmentKey(song)).toStringList(); }

void Window::SetTrack(const Track &track) {

  const bool same_song = track.url == track_.url;
  track_ = track;

  const QString name = track.artist.isEmpty() ? track.title : track.artist + QStringLiteral(" – ") + track.title;
  setWindowTitle(name.isEmpty() ? tr("Quavel Noten") : name + QStringLiteral(" – ") + tr("Quavel Noten"));

  // Beim selben Lied, etwa nach einer Änderung am Titel, bleibt die Seite stehen, bis das Ergebnis da ist.
  if (!same_song || track.url.isEmpty()) {
    sheets_.clear();
    const QSignalBlocker blocker(files_);
    files_->clear();
    UpdateBars();
    ShowStatus(track.url.isEmpty() ? tr("Kein Lied ausgewählt.\n\n%1").arg(OpenHint()) : tr("Noten werden gesucht …"));
  }
  assign_->setEnabled(!track.url.isEmpty());
  Search();

}

void Window::Search() {

  const QStringList assigned = track_.url.isEmpty() ? QStringList() : Assigned(track_.url);
  unassign_->setEnabled(!assigned.isEmpty());
  // Eine überholte Suche endet gleich, statt neben der neuen weiterzulaufen.
  search_.cancel();
  if (track_.url.isEmpty()) {
    search_.setFuture(QFuture<QList<Sheet>>());
    return;
  }
  const SheetQuery query{track_.url.isLocalFile() ? track_.url.toLocalFile() : QString(), track_.title, track_.artist, sheet_dir(), assigned};
  search_.setFuture(QtConcurrent::run([query](QPromise<QList<Sheet>> &promise) {
    const QList<Sheet> sheets = FindSheets(query, [&promise]() { return promise.isCanceled(); });
    promise.addResult(sheets);
  }));

}

void Window::SearchFinished() {

  if (track_.url.isEmpty() || search_.isCanceled() || search_.future().resultCount() == 0) return;

  const QList<Sheet> sheets = search_.result();
  if (!sheets.isEmpty() && sheets == sheets_) return;
  sheets_ = sheets;

  {
    const QSignalBlocker blocker(files_);
    files_->clear();
    for (const Sheet &sheet : sheets) {
      const QString name = QFileInfo(sheet.files.constFirst()).fileName();
      const QString text = sheet.files.count() > 1 ? tr("%1 (%2 Bilder)").arg(name, QString::number(sheet.files.count())) : name;
      files_->addItem(sheet.suggested ? tr("Vorschlag: %1").arg(text) : text);
    }
  }
  UpdateBars();

  if (!sheets.isEmpty()) {
    SelectSheet(0);
  }
  else if (!Assigned(track_.url).isEmpty()) {
    ShowStatus(tr("Die zugeordnete Datei „%1“ wurde nicht gefunden.").arg(Assigned(track_.url).constFirst()));
  }
  else {
    ShowStatus(tr("Keine Noten gefunden.\n\nÜber „Noten“ oben links kannst du dem Lied Dateien zuordnen oder deinen Notenordner wählen.\n\n%1").arg(OpenHint()));
  }

}

void Window::SelectSheet(const int index) {

  if (index < 0 || index >= sheets_.count()) return;
  const QStringList &files = sheets_.at(index).files;
  const QString name = QFileInfo(files.constFirst()).fileName();
  // Ein zu langer Text verschwände ganz aus der Leiste.
  suggestion_label_->setText(tr(" Vorschlag, der Name passt nur ungefähr: %1").arg(suggestion_label_->fontMetrics().elidedText(name, Qt::ElideMiddle, 300)));
  suggestion_label_->setToolTip(QStringLiteral("<qt>%1</qt>").arg(name.toHtmlEscaped()));
  UpdateBars();
  if (opened_file_.isEmpty()) ShowSheet(files);

}

void Window::ShowSheet(const QStringList &files) {

  // Beim Zuordnen des gezeigten Vorschlags bleibt die Seite stehen.
  if (view_->files() == files) return;
  if (IsShown(files.constFirst())) view_->Open(files);
  else view_->ShowMessage(tr("„%1“ kann hier nicht angezeigt werden.\nMit „Noten“ → „Extern öffnen“ startet das passende Programm.").arg(QFileInfo(files.constFirst()).fileName()));

}

void Window::ShowStatus(const QString &text) {

  status_ = text;
  if (opened_file_.isEmpty()) view_->ShowMessage(text);

}

QStringList Window::CurrentFiles() const {

  if (!opened_file_.isEmpty()) return {opened_file_};
  const int index = files_->currentIndex();
  return index >= 0 && index < sheets_.count() ? sheets_.at(index).files : QStringList();

}

void Window::UpdateBars() {

  const bool opened = !opened_file_.isEmpty();
  const int index = files_->currentIndex();
  opened_bar_->setVisible(opened);
  suggestion_->setVisible(!opened && index >= 0 && index < sheets_.count() && sheets_.at(index).suggested);
  files_action_->setVisible(!opened && sheets_.count() > 1);
  open_external_->setEnabled(!CurrentFiles().isEmpty());

}

void Window::OpenFile(const QString &file) {

  if (file.isEmpty()) return;
  opened_file_ = file;
  const QString name = QFileInfo(file).fileName();
  opened_label_->setText(tr(" Einzeln geöffnet, bleibt beim Liedwechsel stehen: %1").arg(opened_label_->fontMetrics().elidedText(name, Qt::ElideMiddle, 250)));
  opened_label_->setToolTip(QStringLiteral("<qt>%1</qt>").arg(name.toHtmlEscaped()));
  UpdateBars();
  ShowSheet({file});

}

void Window::CloseFile() {

  if (opened_file_.isEmpty()) return;
  opened_file_.clear();
  UpdateBars();
  if (CurrentFiles().isEmpty()) ShowStatus(status_);
  else ShowSheet(CurrentFiles());

}

void Window::ChooseFile() {

  const QString dir = !opened_file_.isEmpty() ? QFileInfo(opened_file_).absolutePath() : sheet_dir().isEmpty() ? QDir::homePath() : sheet_dir();
  OpenFile(QFileDialog::getOpenFileName(this, tr("Noten oder Tabs öffnen"), dir, tr("Noten und Tabs (%1)").arg(SheetPatterns().join(QLatin1Char(' ')))));

}

void Window::Assign(const QUrl &song, const QStringList &files) {

  if (song.isEmpty()) return;
  if (files.isEmpty()) settings_.remove(AssignmentKey(song));
  else settings_.setValue(AssignmentKey(song), files);
  settings_.sync();
  if (song == track_.url) Search();

}

void Window::SetSheetDir(const QString &dir) {

  if (dir.isEmpty()) settings_.remove(kSheetDirKey);
  else settings_.setValue(kSheetDirKey, dir);
  settings_.sync();
  forget_dir_->setEnabled(!dir.isEmpty());
  Search();

}

void Window::ChooseFiles() {

  // Das Lied kann wechseln, während der Dialog offen ist.
  const Track track = track_;
  QString dir = sheet_dir();
  if (dir.isEmpty()) dir = track.url.isLocalFile() ? QFileInfo(track.url.toLocalFile()).absolutePath() : QDir::homePath();
  const QStringList files = QFileDialog::getOpenFileNames(this, tr("Noten zuordnen: %1").arg(track.title), dir, tr("Noten (%1)").arg(SheetPatterns().join(QLatin1Char(' '))));
  if (files.isEmpty()) return;
  CloseFile();
  Assign(track.url, files);

}

void Window::ChooseSheetDir() {

  const QString dir = QFileDialog::getExistingDirectory(this, tr("Notenordner wählen"), sheet_dir().isEmpty() ? QDir::homePath() : sheet_dir());
  if (!dir.isEmpty()) SetSheetDir(dir);

}

void Window::RenameSheets() {

  RenameDialog dialog(settings_, sheet_dir(), this);
  dialog.exec();
  // Namen und Zuordnungen können sich geändert haben.
  Search();

}

void Window::SearchOnline() {

  OnlineDialog dialog(settings_, sheet_dir(), LibraryPath(), nullptr, this);
  dialog.view()->SetDark(settings_.value(kDarkPagesKey, false).toBool());
  connect(&dialog, &OnlineDialog::SheetDirChosen, this, &Window::SetSheetDir);
  // Vorhandene Zuordnungen bleiben, neue Noten kommen dazu.
  connect(&dialog, &OnlineDialog::SheetsAdded, this, [this](const QUrl &song, const QStringList &files) {
    QStringList all = Assigned(song);
    for (const QString &file : files) {
      if (!all.contains(file)) all << file;
    }
    if (song == track_.url) CloseFile();
    Assign(song, all);
  });
  if (!track_.url.isEmpty()) dialog.AddTrack({track_.url, track_.title, track_.artist, {}});
  dialog.exec();

}

void Window::ShowAbout() {

  QString text = tr("<h3>Quavel Noten %1</h3><p>Zeigt die Noten zum Lied, das gerade in Quavel läuft.</p>"
                    "<p>Freie Software unter der <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">GNU General Public License</a>, Version 3 oder neuer, ohne jede Gewährleistung.</p>"
                    "<p>Verwendet Qt und Poppler.</p>").arg(QApplication::applicationVersion());
  const QString source = QStringLiteral(SOURCE_URL);
  if (!source.isEmpty()) text += tr("<p>Quelltext: <a href=\"%1\">%1</a></p>").arg(source);
  QMessageBox::about(this, tr("Über Quavel Noten"), text);

}
