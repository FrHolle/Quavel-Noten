// SPDX-License-Identifier: GPL-3.0-or-later

#include "onlinedialog.h"

#include <algorithm>

#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QStringListModel>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include "sheetfinder.h"
#include "sheetnamer.h"
#include "sheetview.h"

namespace {

// Die Quellen sind kostenlose Angebote, eine ganze Bibliothek auf einmal wäre unhöflich.
constexpr int kMaxSongs = 50;
const QString kSourceKey = QStringLiteral("online_sources/");

QString SongText(const LibrarySong &song) { return song.artist.isEmpty() ? song.title : song.artist + QStringLiteral(" – ") + song.title; }

QLabel *CreateLabel(QWidget *parent) {
  QLabel *label = new QLabel(parent);
  // Auch Texte aus dem Netz landen hier.
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  return label;
}

QString Tooltip(const QString &text) { return QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped()); }

}  // namespace

OnlineDialog::OnlineDialog(QSettings &settings, const QString &sheet_dir, const QString &library, QNetworkAccessManager *network, QWidget *parent)
    : QDialog(parent),
      settings_(settings),
      sheet_dir_(sheet_dir),
      search_(new OnlineSearch(network ? network : new QNetworkAccessManager(this), this)),
      songs_(new QListWidget(this)),
      title_(new QLineEdit(this)),
      artist_(new QLineEdit(this)),
      composer_(new QLineEdit(this)),
      hits_(new QTreeWidget(this)),
      view_(new SheetView(this)),
      hint_(CreateLabel(this)),
      status_(CreateLabel(this)) {

  setWindowTitle(tr("Noten online suchen"));
  resize(1200, 800);
  setAcceptDrops(true);

  QVBoxLayout *layout = new QVBoxLayout(this);
  QSplitter *splitter = new QSplitter(this);
  splitter->setChildrenCollapsible(false);
  layout->addWidget(splitter, 1);

  // Lieder
  QWidget *left = new QWidget(this);
  QVBoxLayout *left_layout = new QVBoxLayout(left);
  left_layout->setContentsMargins({});
  left_layout->addWidget(new QLabel(tr("Lieder (auch aus Quavel hierher ziehen)"), left));
  left_layout->addWidget(songs_, 1);
  const auto add_button = [this](const QString &text, QLayout *target, const auto slot) {
    QPushButton *button = new QPushButton(text, this);
    button->setAutoDefault(false);
    connect(button, &QPushButton::clicked, this, slot);
    target->addWidget(button);
    return button;
  };
  add_button(tr("Aus der Bibliothek …"), left_layout, &OnlineDialog::ChooseSongs);
  add_button(tr("Musikdateien wählen …"), left_layout, &OnlineDialog::ChooseSongFiles);
  remove_ = add_button(tr("Entfernen"), left_layout, [this]() {
    const int row = songs_->currentRow();
    if (row < 0) return;
    // Laufende Antworten beziehen sich auf die Zeile.
    search_->CancelSearches();
    entries_.removeAt(row);
    for (Entry &entry : entries_) {
      if (entry.pending > 0) entry.searched = false;
      entry.pending = 0;
    }
    download_row_ = -1;
    delete songs_->takeItem(row);
    for (int i = 0; i < entries_.count(); ++i) UpdateSong(i);
    SelectSong();
  });
  splitter->addWidget(left);

  // Suche und Treffer
  QWidget *middle = new QWidget(this);
  QVBoxLayout *middle_layout = new QVBoxLayout(middle);
  middle_layout->setContentsMargins({});
  QFormLayout *form = new QFormLayout;
  form->addRow(tr("Titel"), title_);
  form->addRow(tr("Interpret"), artist_);
  form->addRow(tr("Komponist"), composer_);
  composer_->setPlaceholderText(tr("Hilft bei klassischer Musik"));
  for (QLineEdit *edit : {title_, artist_, composer_}) {
    edit->setMaxLength(150);
    connect(edit, &QLineEdit::textEdited, this, &OnlineDialog::EditQuery);
    connect(edit, &QLineEdit::returnPressed, this, &OnlineDialog::Search);
  }
  middle_layout->addLayout(form);
  QHBoxLayout *source_layout = new QHBoxLayout;
  const QMap<OnlineSource, QString> descriptions{
      {OnlineSource::Mutopia, tr("Freie Noten als PDF, vor allem Klassik. Vorschau und Übernehmen direkt hier.")},
      {OnlineSource::Imslp, tr("Große Sammlung freier Noten, vor allem Klassik. Geladen wird im Browser.")},
      {OnlineSource::Songsterr, tr("Tabs für Gitarre, Bass und Schlagzeug, auch zu aktuellen Liedern. Nur im Browser.")}};
  for (const OnlineSource source : kOnlineSources) {
    QCheckBox *box = new QCheckBox(SourceName(source), this);
    box->setToolTip(descriptions.value(source));
    // Songsterr beschreibt seine Suche als öffentlich, sperrt sie in robots.txt aber für automatische Zugriffe. Deshalb nur auf Wunsch.
    box->setChecked(settings_.value(kSourceKey + SourceName(source), source != OnlineSource::Songsterr).toBool());
    connect(box, &QCheckBox::toggled, this, [this, source](const bool checked) {
      settings_.setValue(kSourceKey + SourceName(source), checked);
      UpdateButtons();
    });
    sources_.insert(source, box);
    source_layout->addWidget(box);
  }
  source_layout->addStretch();
  search_button_ = add_button(tr("Suchen"), source_layout, &OnlineDialog::Search);
  search_all_ = add_button(tr("Alle suchen"), source_layout, &OnlineDialog::SearchAll);
  middle_layout->addLayout(source_layout);
  QLabel *privacy = CreateLabel(this);
  privacy->setText(tr("„Suchen“ und die Eingabetaste senden nur das ausgewählte Lied, „Alle suchen“ alle noch nicht gesuchten Lieder der Liste.\n"
                      "Die angekreuzten Quellen erhalten Titel und Interpret oder Komponist und sehen deine IP-Adresse.\n"
                      "Bei Liedern außerhalb der Bibliothek stammen diese Angaben aus dem Dateinamen. Du kannst sie vorher ändern."));
  middle_layout->addWidget(privacy);

  hits_->setRootIsDecorated(false);
  hits_->setUniformRowHeights(true);
  hits_->setHeaderLabels({tr("Titel"), tr("Von"), tr("Besetzung"), tr("Quelle"), tr("Lizenz")});
  hits_->setColumnWidth(0, 230);
  hits_->setColumnWidth(1, 150);
  hits_->setColumnWidth(2, 110);
  connect(hits_, &QTreeWidget::currentItemChanged, this, &OnlineDialog::UpdateButtons);
  connect(hits_, &QTreeWidget::itemDoubleClicked, this, [this]() {
    const OnlineHit *hit = CurrentHit();
    if (!hit) return;
    if (hit->pdf.isEmpty()) QDesktopServices::openUrl(hit->page);
    else Preview();
  });
  middle_layout->addWidget(hits_, 1);
  middle_layout->addWidget(hint_);
  QHBoxLayout *actions = new QHBoxLayout;
  preview_ = add_button(tr("Vorschau"), actions, &OnlineDialog::Preview);
  accept_ = add_button(tr("Übernehmen"), actions, &OnlineDialog::Accept);
  browser_ = add_button(tr("Im Browser öffnen"), actions, [this]() {
    if (const OnlineHit *hit = CurrentHit()) QDesktopServices::openUrl(hit->page);
  });
  local_ = add_button(tr("Geladene Datei zuordnen …"), actions, &OnlineDialog::ChooseLocalFiles);
  middle_layout->addLayout(actions);
  splitter->addWidget(middle);

  splitter->addWidget(view_);
  splitter->setStretchFactor(1, 1);
  splitter->setStretchFactor(2, 1);
  splitter->setSizes({230, 560, 400});
  view_->ShowMessage(tr("Vorschau"));

  QHBoxLayout *bottom = new QHBoxLayout;
  bottom->addWidget(status_, 1);
  QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  buttons->button(QDialogButtonBox::Close)->setText(tr("Schließen"));
  buttons->button(QDialogButtonBox::Close)->setAutoDefault(false);
  bottom->addWidget(buttons);
  layout->addLayout(bottom);

  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(songs_, &QListWidget::currentRowChanged, this, &OnlineDialog::SelectSong);
  connect(search_, &OnlineSearch::Found, this, &OnlineDialog::Found);
  connect(search_, &OnlineSearch::Downloaded, this, &OnlineDialog::Downloaded);

  library_.setFuture(QtConcurrent::run([library]() { return ReadLibrary(library); }));
  SelectSong();

}

OnlineDialog::~OnlineDialog() {
  search_->disconnect(this);
  songs_->disconnect(this);
  hits_->disconnect(this);
  library_.waitForFinished();
}

QString OnlineDialog::status() const { return status_->text(); }

QList<LibrarySong> OnlineDialog::Library() {
  library_.waitForFinished();
  return library_.result();
}

OnlineDialog::Entry *OnlineDialog::CurrentEntry() {
  const int row = songs_->currentRow();
  return row >= 0 && row < entries_.count() ? &entries_[row] : nullptr;
}

const OnlineHit *OnlineDialog::CurrentHit() const {
  const int row = hits_->currentItem() ? hits_->indexOfTopLevelItem(hits_->currentItem()) : -1;
  return row >= 0 && row < shown_.count() ? &shown_.at(row) : nullptr;
}

void OnlineDialog::AddSongs(const QList<LibrarySong> &songs) {

  int skipped = 0;
  for (const LibrarySong &song : songs) {
    if (std::any_of(entries_.begin(), entries_.end(), [&song](const Entry &entry) { return entry.song.url == song.url && entry.song.title == song.title; })) continue;
    if (entries_.count() >= kMaxSongs) {
      ++skipped;
      continue;
    }
    Entry entry;
    entry.song = song;
    entry.query = {SearchTitle(song.title), song.artist, song.composer};
    entries_ << entry;
    songs_->addItem(QString());
    UpdateSong(static_cast<int>(entries_.count()) - 1);
  }
  if (skipped > 0) status_->setText(tr("Höchstens %1 Lieder auf einmal, %2 wurden nicht hinzugefügt.").arg(QString::number(kMaxSongs), QString::number(skipped)));
  if (songs_->currentRow() < 0 && songs_->count() > 0) songs_->setCurrentRow(0);
  UpdateButtons();

}

void OnlineDialog::AddTrack(LibrarySong song) {

  const QList<LibrarySong> library = Library();
  const auto it = std::find_if(library.begin(), library.end(), [&song](const LibrarySong &other) { return other.url == song.url && other.title == song.title; });
  if (it != library.end()) song.composer = it->composer;
  AddSongs({song});

}

void OnlineDialog::AddFiles(const QList<QUrl> &urls) {

  const QList<LibrarySong> library = Library();
  QHash<QUrl, qsizetype> rows;
  for (qsizetype i = 0; i < library.count(); ++i) {
    if (!rows.contains(library.at(i).url)) rows.insert(library.at(i).url, i);
  }
  QList<LibrarySong> songs;
  for (const QUrl &original : urls) {
    const QUrl url = PlayerUrl(original);
    const auto it = rows.constFind(url);
    if (it != rows.constEnd()) {
      songs << library.at(it.value());
    }
    else if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) {
      static const QRegularExpression kTrackNumber(QStringLiteral("^\\d{1,3}[\\s._-]+"));
      const QString name = QFileInfo(url.toLocalFile()).completeBaseName().remove(kTrackNumber);
      const qsizetype dash = name.indexOf(QLatin1String(" - "));
      songs << LibrarySong{url, dash > 0 ? name.mid(dash + 3) : name, dash > 0 ? name.left(dash) : QString(), {}};
    }
  }
  AddSongs(songs);

}

void OnlineDialog::dragEnterEvent(QDragEnterEvent *e) {
  if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void OnlineDialog::dropEvent(QDropEvent *e) {
  // Quavel soll die Lieder beim Ziehen nie aus der Wiedergabeliste entfernen.
  e->setDropAction(Qt::CopyAction);
  e->accept();
  AddFiles(e->mimeData()->urls());
}

void OnlineDialog::ChooseSongs() {

  const QList<LibrarySong> library = Library();
  if (library.isEmpty()) {
    status_->setText(tr("Keine Quavel-Bibliothek gefunden. Lieder lassen sich hierher ziehen oder als Dateien wählen."));
    return;
  }

  QDialog dialog(this);
  dialog.setWindowTitle(tr("Lieder aus der Bibliothek"));
  dialog.resize(600, 600);
  QVBoxLayout *layout = new QVBoxLayout(&dialog);
  QLineEdit *filter = new QLineEdit(&dialog);
  filter->setPlaceholderText(tr("Filtern"));
  filter->setClearButtonEnabled(true);
  layout->addWidget(filter);
  QStringList texts;
  for (const LibrarySong &song : library) texts << SongText(song);
  QStringListModel model(texts);
  QSortFilterProxyModel proxy;
  proxy.setSourceModel(&model);
  proxy.setFilterCaseSensitivity(Qt::CaseInsensitive);
  QListView *view = new QListView(&dialog);
  view->setModel(&proxy);
  view->setUniformItemSizes(true);
  view->setEditTriggers(QAbstractItemView::NoEditTriggers);
  view->setSelectionMode(QAbstractItemView::ExtendedSelection);
  layout->addWidget(view, 1);
  layout->addWidget(new QLabel(tr("Mehrere Lieder mit Strg oder Umschalt auswählen."), &dialog));
  QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  buttons->button(QDialogButtonBox::Ok)->setText(tr("Hinzufügen"));
  buttons->button(QDialogButtonBox::Cancel)->setText(tr("Abbrechen"));
  layout->addWidget(buttons);
  connect(filter, &QLineEdit::textChanged, &proxy, &QSortFilterProxyModel::setFilterFixedString);
  connect(view, &QListView::doubleClicked, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  if (dialog.exec() != QDialog::Accepted) return;

  QModelIndexList selected = view->selectionModel()->selectedIndexes();
  std::sort(selected.begin(), selected.end());
  QList<LibrarySong> songs;
  for (const QModelIndex &index : std::as_const(selected)) songs << library.at(proxy.mapToSource(index).row());
  AddSongs(songs);

}

void OnlineDialog::ChooseSongFiles() {

  const QStringList files = QFileDialog::getOpenFileNames(this, tr("Musikdateien wählen"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
                                                          tr("Musik (%1)").arg(QStringLiteral("*.flac *.mp3 *.m4a *.ogg *.oga *.opus *.wav *.aiff *.aif *.wma *.ape *.wv *.mpc *.dsf")));
  QList<QUrl> urls;
  for (const QString &file : files) urls << QUrl::fromLocalFile(file);
  AddFiles(urls);

}

void OnlineDialog::SelectSong() {

  const Entry *entry = CurrentEntry();
  title_->setText(entry ? entry->query.title : QString());
  artist_->setText(entry ? entry->query.artist : QString());
  composer_->setText(entry ? entry->query.composer : QString());
  for (QLineEdit *edit : {title_, artist_, composer_}) edit->setCursorPosition(0);
  ShowHits();

}

void OnlineDialog::EditQuery() {

  Entry *entry = CurrentEntry();
  if (!entry) {
    // Ohne ausgewähltes Lied wird aus der Eingabe ein eigener Eintrag. SelectSong() würde dabei die Schreibmarke versetzen.
    entries_ << Entry();
    const QSignalBlocker blocker(songs_);
    songs_->addItem(QString());
    songs_->setCurrentRow(static_cast<int>(entries_.count()) - 1);
    entry = &entries_.last();
  }
  entry->query = {title_->text(), artist_->text(), composer_->text()};
  if (entry->song.url.isEmpty()) {
    entry->song.title = title_->text().trimmed();
    entry->song.artist = artist_->text().trimmed();
    UpdateSong(songs_->currentRow());
  }
  // Mit anderem Text darf noch einmal gesucht werden.
  if (entry->pending == 0) entry->searched = false;
  UpdateButtons();

}

void OnlineDialog::Search() { SearchRows(songs_->currentRow(), songs_->currentRow()); }

void OnlineDialog::SearchAll() { SearchRows(0, static_cast<int>(entries_.count()) - 1); }

void OnlineDialog::SearchRows(const int first, const int last) {

  int count = 0;
  for (int i = std::max(0, first); i <= last && i < entries_.count(); ++i) {
    Entry &entry = entries_[i];
    if (entry.searched || entry.pending > 0 || entry.query.title.trimmed().isEmpty()) continue;
    entry.hits.clear();
    entry.errors.clear();
    for (const OnlineSource source : kOnlineSources) {
      if (!sources_.value(source)->isChecked()) continue;
      ++entry.pending;
      search_->Search(i, source, entry.query);
    }
    if (entry.pending == 0) continue;
    entry.searched = true;
    ++count;
    UpdateSong(i);
  }
  if (count > 0) status_->clear();
  ShowHits();

}

void OnlineDialog::Found(const int id, const OnlineSource source, const QList<OnlineHit> &hits, const QString &error) {

  if (id < 0 || id >= entries_.count()) return;
  Entry &entry = entries_[id];
  --entry.pending;
  entry.hits.insert(source, hits);
  if (!error.isEmpty()) entry.errors << QStringLiteral("%1: %2").arg(SourceName(source), error);
  UpdateSong(id);
  if (id == songs_->currentRow()) ShowHits();

}

void OnlineDialog::UpdateSong(const int row) {

  const Entry &entry = entries_.at(row);
  qsizetype count = 0;
  for (const QList<OnlineHit> &hits : entry.hits) count += hits.count();
  QString state;
  if (entry.added > 0) state = entry.song.url.isEmpty() ? tr("Noten übernommen") : tr("Noten zugeordnet");
  else if (entry.pending > 0) state = tr("sucht …");
  else if (entry.searched) state = count == 1 ? tr("1 Treffer") : tr("%1 Treffer").arg(count);
  const QString name = entry.song.title.isEmpty() && entry.song.artist.isEmpty() ? tr("Eigene Suche") : SongText(entry.song);
  songs_->item(row)->setText(state.isEmpty() ? name : name + QStringLiteral("\n    ") + state);

}

void OnlineDialog::ShowHits() {

  const OnlineHit *current = CurrentHit();
  const QUrl selected = current ? current->page : QUrl();
  shown_.clear();
  hits_->clear();
  if (const Entry *entry = CurrentEntry()) {
    for (const QList<OnlineHit> &hits : entry->hits) shown_ << hits;
    for (const OnlineHit &hit : std::as_const(shown_)) {
      QTreeWidgetItem *item = new QTreeWidgetItem(hits_, {hit.title, hit.person, hit.instruments, SourceName(hit.source), hit.license});
      for (int column = 0; column < hits_->columnCount(); ++column) item->setToolTip(column, Tooltip(item->text(column)));
      if (hit.page == selected) hits_->setCurrentItem(item);
    }
  }
  UpdateButtons();

}

void OnlineDialog::UpdateButtons() {

  const Entry *entry = CurrentEntry();
  const OnlineHit *hit = CurrentHit();
  const bool any_source = std::any_of(sources_.begin(), sources_.end(), [](const QCheckBox *box) { return box->isChecked(); });
  const auto is_open = [](const Entry &e) { return !e.searched && e.pending == 0 && !e.query.title.trimmed().isEmpty(); };
  const qsizetype open = std::count_if(entries_.begin(), entries_.end(), is_open);

  remove_->setEnabled(entry);
  search_button_->setEnabled(any_source && entry && is_open(*entry));
  // Immer sichtbar: Erschiene der Knopf erst mit dem zweiten Lied, stünde er plötzlich dort, wo eben noch „Suchen“ war.
  search_all_->setEnabled(any_source && open > 0 && entries_.count() > 1);
  search_all_->setText(open > 0 && entries_.count() > 1 ? tr("Alle suchen (%1)").arg(open) : tr("Alle suchen"));
  const bool loading = !downloading_.isEmpty();
  preview_->setEnabled(hit && !hit->pdf.isEmpty() && !loading);
  // Zweimal übernommen gäbe es dieselbe Datei doppelt.
  accept_->setEnabled(hit && !hit->pdf.isEmpty() && !loading && !(entry && entry->accepted.contains(hit->pdf)));
  browser_->setEnabled(hit);
  local_->setEnabled(entry);

  QString hint;
  if (!entry) {
    hint = tr("Gib oben einen Titel ein oder füge links ein oder mehrere Lieder hinzu.");
  }
  else if (hit && !hit->pdf.isEmpty()) {
    hint = tr("Freie Noten, Lizenz: %1. „Vorschau“ und „Übernehmen“ laden die Datei von der Quelle. Übernommen wird sie in deinen Notenordner. "
              "Ob ein Werk frei ist, kann je nach Land verschieden sein.").arg(hit->license.isEmpty() ? tr("siehe Seite der Quelle") : hit->license);
  }
  else if (hit && hit->source == OnlineSource::Songsterr) {
    hint = tr("Diese Tabs zeigt nur die Seite selbst, deshalb öffnet sich der Browser. Quavel Noten lädt sie nicht.");
  }
  else if (hit) {
    hint = tr("Diese Quelle erlaubt das Laden nur im Browser. Öffne die Seite, lade dort eine passende Ausgabe und wähle sie danach mit „Geladene Datei zuordnen …“. "
              "Achte auf den Hinweis zum Urheberrecht auf der Seite.");
  }
  else if (entry->pending > 0) {
    hint = tr("Die Quellen werden gefragt. Zwischen zwei Anfragen liegen je Quelle zwei Sekunden.");
  }
  else if (entry->searched && shown_.isEmpty()) {
    hint = tr("Nichts gefunden. Oft hilft ein kürzerer Titel, bei Klassik der Komponist und die Werknummer statt des Interpreten, etwa „Op. 27“.");
    if (!sources_.value(OnlineSource::Songsterr)->isChecked()) hint += QLatin1Char('\n') + tr("Tabs zu aktuellen Liedern findet Songsterr, die Quelle lässt sich oben ankreuzen.");
  }
  else if (!shown_.isEmpty()) {
    hint = tr("Wähle einen Treffer. Prüfe vor dem Übernehmen, ob Stück und Besetzung passen.");
  }
  if (entry && !entry->errors.isEmpty()) hint += (hint.isEmpty() ? QString() : QStringLiteral("\n")) + entry->errors.join(QLatin1Char('\n'));
  hint_->setText(hint);

}

void OnlineDialog::Preview() { StartDownload(false); }

void OnlineDialog::Accept() {
  if (EnsureSheetDir()) StartDownload(true);
}

void OnlineDialog::StartDownload(const bool accept) {

  const OnlineHit *hit = CurrentHit();
  if (!hit || hit->pdf.isEmpty() || !downloading_.isEmpty()) return;
  if (accept && CurrentEntry()->accepted.contains(hit->pdf)) return;
  accept_download_ = accept;
  download_row_ = songs_->currentRow();
  const QString file = temp_.filePath(QStringLiteral("vorschau.pdf"));
  if (previewed_ == hit->pdf && QFileInfo(file).isFile()) {
    if (accept) Place(file);
    UpdateButtons();
    return;
  }
  downloading_ = hit->pdf;
  status_->setText(tr("Lädt …"));
  UpdateButtons();
  search_->Download(hit->pdf);

}

void OnlineDialog::Downloaded(const QUrl &url, const QByteArray &pdf, const QString &error) {

  if (url != downloading_) return;
  downloading_.clear();
  QString message = error;
  if (error.isEmpty()) {
    QFile file(temp_.filePath(QStringLiteral("vorschau.pdf")));
    view_->ShowMessage(QString());
    previewed_.clear();
    if (temp_.isValid() && file.open(QIODevice::WriteOnly) && file.write(pdf) == pdf.size() && file.flush()) {
      file.close();
      previewed_ = url;
      view_->Open({file.fileName()});
      if (accept_download_) Place(file.fileName());
    }
    else {
      message = tr("Die Datei konnte nicht gespeichert werden.");
    }
  }
  if (!message.isEmpty()) status_->setText(tr("Laden fehlgeschlagen: %1").arg(message));
  else if (!accept_download_) status_->clear();
  UpdateButtons();

}

void OnlineDialog::Place(const QString &file) {

  if (download_row_ < 0 || download_row_ >= entries_.count()) return;
  Entry &entry = entries_[download_row_];
  // Bei einer eigenen Suche kann der Titel inzwischen wieder gelöscht sein.
  const QString title = entry.song.title.isEmpty() ? tr("Noten") : entry.song.title;
  const QString name = entry.song.artist.isEmpty() ? title : entry.song.artist + QStringLiteral(" - ") + title;
  const QString target = PlaceFile(file, sheet_dir_, name, true);
  if (target.isEmpty()) {
    status_->setText(tr("Die Datei konnte nicht im Notenordner gespeichert werden."));
    return;
  }
  ++entry.added;
  entry.accepted << previewed_;
  UpdateSong(download_row_);
  const QString text = entry.song.url.isEmpty() ? tr("In den Notenordner übernommen: %1") : tr("Übernommen und zugeordnet: %1");
  status_->setText(text.arg(QFileInfo(target).fileName()));
  if (!entry.song.url.isEmpty()) Q_EMIT SheetsAdded(entry.song.url, {target});

}

bool OnlineDialog::EnsureSheetDir() {

  if (!sheet_dir_.isEmpty() && QFileInfo(sheet_dir_).isDir()) return true;
  const QString dir = QFileDialog::getExistingDirectory(this, tr("Notenordner wählen"), QDir::homePath());
  if (dir.isEmpty()) return false;
  sheet_dir_ = dir;
  Q_EMIT SheetDirChosen(dir);
  return true;

}

void OnlineDialog::ChooseLocalFiles() {

  if (!CurrentEntry() || !EnsureSheetDir()) return;
  const QStringList files = QFileDialog::getOpenFileNames(this, tr("Geladene Datei zuordnen"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), tr("Noten (%1)").arg(SheetPatterns().join(QLatin1Char(' '))));
  AddLocalFiles(files);

}

void OnlineDialog::AddLocalFiles(const QStringList &files) {

  Entry *entry = CurrentEntry();
  if (!entry || files.isEmpty() || sheet_dir_.isEmpty()) return;
  const QString root = QFileInfo(sheet_dir_).canonicalFilePath() + QLatin1Char('/');
  QStringList placed;
  for (const QString &file : files) {
    const QFileInfo info(file);
    // Was schon im Notenordner liegt, bleibt, wo es ist.
    const QString target = info.canonicalFilePath().startsWith(root) ? info.absoluteFilePath() : PlaceFile(file, sheet_dir_, info.completeBaseName(), true);
    if (!target.isEmpty()) placed << target;
  }
  if (placed.count() < files.count()) status_->setText(tr("%1 von %2 Dateien konnten nicht kopiert werden.").arg(QString::number(files.count() - placed.count()), QString::number(files.count())));
  else status_->setText((entry->song.url.isEmpty() ? tr("In den Notenordner übernommen: %1") : tr("Zugeordnet: %1")).arg(QFileInfo(placed.constFirst()).fileName()));
  if (placed.isEmpty()) return;
  entry->added += static_cast<int>(placed.count());
  UpdateSong(songs_->currentRow());
  if (!entry->song.url.isEmpty()) Q_EMIT SheetsAdded(entry->song.url, placed);

}
