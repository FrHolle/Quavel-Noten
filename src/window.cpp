#include "window.h"

#include <QAction>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QtConcurrent>

#include "sheetview.h"

namespace {

constexpr int kRewindSeconds = 5;
const QString kSheetDirKey = QStringLiteral("sheet_dir");

// Als Prüfsumme, weil Adressen gestreamter Lieder Zugangsdaten enthalten können.
QString AssignmentKey(const QUrl &song) {
  return QStringLiteral("assignments/") + QString::fromLatin1(QCryptographicHash::hash(song.toEncoded(), QCryptographicHash::Sha256).toHex());
}

}  // namespace

Window::Window(QWidget *parent)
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
  assign_ = menu->addAction(tr("Dem Lied zuordnen …"), this, &Window::ChooseFiles);
  unassign_ = menu->addAction(tr("Zuordnung aufheben"), this, [this]() { Assign(track_.url, {}); });
  open_external_ = menu->addAction(tr("Extern öffnen"), this, [this]() {
    const int index = files_->currentIndex();
    if (index >= 0 && index < sheets_.count()) QDesktopServices::openUrl(QUrl::fromLocalFile(sheets_.at(index).files.constFirst()));
  });
  menu->addSeparator();
  menu->addAction(tr("Notenordner wählen …"), this, &Window::ChooseSheetDir);
  forget_dir_ = menu->addAction(tr("Notenordner nicht mehr verwenden"), this, [this]() { SetSheetDir(QString()); });
  forget_dir_->setEnabled(!sheet_dir().isEmpty());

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

  connect(files_, &QComboBox::currentIndexChanged, this, &Window::SelectSheet);
  connect(&search_, &QFutureWatcher<QList<Sheet>>::finished, this, &Window::SearchFinished);
  connect(view_, &SheetView::PageChanged, this, [this](const int page, const int count) { page_label_->setText(count > 0 ? tr(" Seite %1 von %2 ").arg(page).arg(count) : QString()); });

  const auto set_connected = [this](const bool connected) {
    play_pause_->setEnabled(connected);
    rewind_->setEnabled(connected);
    if (!connected) {
      SetTrack(Track());
      view_->ShowMessage(tr("Quavel läuft nicht."));
    }
  };
  connect(player_, &PlayerClient::ConnectedChanged, this, set_connected);
  connect(player_, &PlayerClient::TrackChanged, this, &Window::SetTrack);
  connect(player_, &PlayerClient::PlayingChanged, this, [this](const bool playing) { play_pause_->setText(playing ? tr("Pause") : tr("Abspielen")); });

  set_connected(false);
  player_->Start();

}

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
    files_action_->setVisible(false);
    open_external_->setEnabled(false);
    view_->ShowMessage(track.url.isEmpty() ? tr("Kein Lied ausgewählt.") : tr("Noten werden gesucht …"));
  }
  assign_->setEnabled(!track.url.isEmpty());
  Search();

}

void Window::Search() {

  const QStringList assigned = track_.url.isEmpty() ? QStringList() : Assigned(track_.url);
  unassign_->setEnabled(!assigned.isEmpty());
  if (track_.url.isEmpty()) {
    // Verwirft eine noch laufende Suche.
    search_.setFuture(QFuture<QList<Sheet>>());
    return;
  }
  const SheetQuery query{track_.url.isLocalFile() ? track_.url.toLocalFile() : QString(), track_.title, track_.artist, sheet_dir(), assigned};
  search_.setFuture(QtConcurrent::run(FindSheets, query));

}

void Window::SearchFinished() {

  if (track_.url.isEmpty() || search_.future().resultCount() == 0) return;

  const QList<Sheet> sheets = search_.result();
  if (!sheets.isEmpty() && sheets == sheets_) return;
  sheets_ = sheets;

  {
    const QSignalBlocker blocker(files_);
    files_->clear();
    for (const Sheet &sheet : sheets) {
      const QString name = QFileInfo(sheet.files.constFirst()).fileName();
      files_->addItem(sheet.files.count() > 1 ? tr("%1 (%2 Bilder)").arg(name).arg(sheet.files.count()) : name);
    }
  }
  files_action_->setVisible(sheets.count() > 1);
  open_external_->setEnabled(!sheets.isEmpty());

  if (!sheets.isEmpty()) {
    SelectSheet(0);
  }
  else if (!Assigned(track_.url).isEmpty()) {
    view_->ShowMessage(tr("Die zugeordnete Datei „%1“ wurde nicht gefunden.").arg(Assigned(track_.url).constFirst()));
  }
  else {
    view_->ShowMessage(tr("Keine Noten gefunden.\n\nÜber „Noten“ oben links kannst du dem Lied Dateien zuordnen oder deinen Notenordner wählen."));
  }

}

void Window::SelectSheet(const int index) {

  if (index < 0 || index >= sheets_.count()) return;
  const QStringList &files = sheets_.at(index).files;
  if (IsPdf(files.constFirst()) || IsImage(files.constFirst())) view_->Open(files);
  else view_->ShowMessage(tr("„%1“ kann hier nicht angezeigt werden.\nMit „Noten“ → „Extern öffnen“ startet das passende Programm.").arg(QFileInfo(files.constFirst()).fileName()));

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
  if (!files.isEmpty()) Assign(track.url, files);

}

void Window::ChooseSheetDir() {

  const QString dir = QFileDialog::getExistingDirectory(this, tr("Notenordner wählen"), sheet_dir().isEmpty() ? QDir::homePath() : sheet_dir());
  if (!dir.isEmpty()) SetSheetDir(dir);

}
