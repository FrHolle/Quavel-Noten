#pragma once

#include <QMainWindow>

#include "playerclient.h"

class QAction;
class QComboBox;
class QLabel;
class PdfView;

class Window : public QMainWindow {
  Q_OBJECT

 public:
  explicit Window(QWidget *parent = nullptr);

  PdfView *view() const { return view_; }
  QComboBox *files() const { return files_; }

 private:
  void SetTrack(const Track &track);
  void SelectFile(int index);
  void ToggleFullScreen();

  PlayerClient *player_;
  PdfView *view_;
  QComboBox *files_;
  QAction *files_action_;
  QAction *open_external_;
  QAction *play_pause_;
  QAction *rewind_;
  QLabel *page_label_;
};
