// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include <QList>
#include <QString>

#include "sheetnamer.h"

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSettings;
class QTreeWidget;

// Schlägt für Noten mit nichtssagenden Namen neue vor. Geändert wird nur, was angekreuzt ist.
// Dateien aus einem Joplin-Export werden kopiert statt umbenannt, Joplin fände sie sonst nicht mehr.
class RenameDialog : public QDialog {
  Q_OBJECT

 public:
  RenameDialog(QSettings &settings, const QString &sheet_dir, QWidget *parent = nullptr);
  ~RenameDialog() override;

  void Scan(const QString &dir);
  void Apply();
  void Undo();

  QTreeWidget *list() const { return list_; }
  bool scanning() const { return scanning_; }
  bool can_undo() const;
  QString status() const;

 private:
  struct Row {
    QString file;
    NameProposal proposal;
    bool copy = false;
  };

  void ChooseDir();
  void AddRow(int index);
  void ScanFinished();
  void UpdateButtons();

  QSettings &settings_;
  const QString sheet_dir_;
  QString dir_;
  bool joplin_ = false;
  bool scanning_ = false;  // Bis auch die letzte Zeile eingetragen ist
  QFutureWatcher<Row> scan_;
  QLabel *dir_label_;
  QCheckBox *all_;
  QTreeWidget *list_;
  QProgressBar *progress_;
  QLabel *status_;
  QPushButton *apply_;
  QPushButton *undo_;
};
