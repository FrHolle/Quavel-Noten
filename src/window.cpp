#include "window.h"

#include <QAction>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileInfo>
#include <QLabel>
#include <QToolBar>
#include <QUrl>

#include "pdfview.h"
#include "sheetfinder.h"

namespace {
constexpr int kRewindSeconds = 5;
}

Window::Window(QWidget *parent) : QMainWindow(parent), player_(new PlayerClient(this)), view_(new PdfView(this)), files_(new QComboBox(this)), page_label_(new QLabel(this)) {

  setWindowTitle(tr("Quavel Noten"));
  resize(800, 1000);
  setCentralWidget(view_);

  QToolBar *bar = addToolBar(tr("Werkzeuge"));
  bar->setMovable(false);
  bar->setContextMenuPolicy(Qt::PreventContextMenu);

  play_pause_ = bar->addAction(tr("Abspielen"), player_, &PlayerClient::PlayPause);
  play_pause_->setShortcut(Qt::Key_Space);
  rewind_ = bar->addAction(tr("%1 s zurück").arg(kRewindSeconds), this, [this]() { player_->SeekBy(-kRewindSeconds); });
  rewind_->setShortcut(Qt::Key_Backspace);
  bar->addSeparator();
  // Notenpedale melden sich meist als Pfeil- oder Bildtasten.
  QAction *back = bar->addAction(tr("Zurückblättern"), view_, &PdfView::Back);
  back->setShortcuts({Qt::Key_PageUp, Qt::Key_Left, Qt::Key_Up});
  QAction *forward = bar->addAction(tr("Weiterblättern"), view_, &PdfView::Forward);
  forward->setShortcuts({Qt::Key_PageDown, Qt::Key_Right, Qt::Key_Down});
  bar->addWidget(page_label_);
  bar->addSeparator();
  files_->setFocusPolicy(Qt::NoFocus);
  files_action_ = bar->addWidget(files_);
  open_external_ = bar->addAction(tr("Extern öffnen"), this, [this]() { QDesktopServices::openUrl(QUrl::fromLocalFile(files_->currentData().toString())); });

  QAction *full_screen = new QAction(tr("Vollbild"), this);
  full_screen->setShortcut(Qt::Key_F11);
  connect(full_screen, &QAction::triggered, this, &Window::ToggleFullScreen);
  bar->addAction(full_screen);

  connect(files_, &QComboBox::currentIndexChanged, this, &Window::SelectFile);
  connect(view_, &PdfView::PageChanged, this, [this](const int page, const int count) { page_label_->setText(count > 0 ? tr(" Seite %1 von %2 ").arg(page).arg(count) : QString()); });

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

void Window::SetTrack(const Track &track) {

  const QString name = track.artist.isEmpty() ? track.title : track.artist + QStringLiteral(" – ") + track.title;
  setWindowTitle(name.isEmpty() ? tr("Quavel Noten") : name + QStringLiteral(" – ") + tr("Quavel Noten"));

  const QStringList sheets = track.url.isLocalFile() ? FindSheets(track.url.toLocalFile()) : QStringList();

  // Dieselben Dateien, zum Beispiel nach einer Änderung am Titel: Seite behalten.
  QStringList shown;
  for (int i = 0; i < files_->count(); ++i) shown << files_->itemData(i).toString();
  if (!sheets.isEmpty() && sheets == shown) return;

  {
    const QSignalBlocker blocker(files_);
    files_->clear();
    for (const QString &sheet : sheets) files_->addItem(QFileInfo(sheet).fileName(), sheet);
  }
  files_action_->setVisible(sheets.count() > 1);
  open_external_->setEnabled(!sheets.isEmpty());

  if (!sheets.isEmpty()) {
    SelectFile(0);
  }
  else if (track.url.isEmpty()) {
    view_->ShowMessage(tr("Kein Lied ausgewählt."));
  }
  else if (!track.url.isLocalFile()) {
    view_->ShowMessage(tr("Für gestreamte Lieder werden keine Noten gesucht."));
  }
  else {
    const QString base = QFileInfo(track.url.toLocalFile()).completeBaseName();
    view_->ShowMessage(tr("Keine Noten gefunden.\n\nLege eine Datei „%1.pdf“ neben das Lied oder in den Unterordner „Noten“.").arg(base));
  }

}

void Window::SelectFile(const int index) {

  if (index < 0) return;
  const QString path = files_->itemData(index).toString();
  if (IsPdf(path)) view_->Open(path);
  else view_->ShowMessage(tr("„%1“ kann hier noch nicht angezeigt werden.\nMit „Extern öffnen“ startet das passende Programm.").arg(QFileInfo(path).fileName()));

}

void Window::ToggleFullScreen() { setWindowState(windowState() ^ Qt::WindowFullScreen); }
