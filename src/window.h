// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QFutureWatcher>
#include <QMainWindow>
#include <QSettings>

#include "playerclient.h"
#include "sheetfinder.h"

class QAction;
class QComboBox;
class QLabel;
class QToolBar;
class SheetView;
class Theme;

class Window : public QMainWindow {
  Q_OBJECT

 public:
  explicit Window(Theme *theme = nullptr, QWidget *parent = nullptr);
  ~Window() override;

  // Ordnet dem Lied Dateien zu, eine leere Liste hebt die Zuordnung auf.
  void Assign(const QUrl &song, const QStringList &files);
  void SetSheetDir(const QString &dir);

  SheetView *view() const { return view_; }
  QComboBox *files() const { return files_; }
  // Leiste mit Hinweis und Knopf, sichtbar solange die gezeigten Noten nur ein Vorschlag sind
  QToolBar *suggestion() const { return suggestion_; }

 private:
  void SetTrack(const Track &track);
  void Search();
  void SearchFinished();
  void SelectSheet(int index);
  void ChooseFiles();
  void ChooseSheetDir();
  void RenameSheets();
  void ShowAbout();
  QStringList Assigned(const QUrl &song) const;
  QString sheet_dir() const;

  QSettings settings_;
  Track track_;
  QList<Sheet> sheets_;
  QFutureWatcher<QList<Sheet>> search_;
  PlayerClient *player_;
  SheetView *view_;
  QComboBox *files_;
  QAction *files_action_;
  QAction *assign_;
  QAction *unassign_;
  QAction *forget_dir_;
  QAction *open_external_;
  QAction *play_pause_;
  QAction *rewind_;
  QLabel *page_label_;
  QToolBar *suggestion_;
  QLabel *suggestion_label_;
  QAction *accept_;
};
