// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>

#include "onlinesearch.h"
#include "songlist.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QNetworkAccessManager;
class QPushButton;
class QSettings;
class QTreeWidget;
class SheetView;

// Sucht Noten und Tabs zu einem oder mehreren Liedern im Internet.
// Gesendet wird erst beim Klick auf "Suchen" oder mit der Eingabetaste im Suchfeld, übernommen nur, was der Nutzer auswählt.
class OnlineDialog : public QDialog {
  Q_OBJECT

 public:
  // Ohne network legt der Dialog einen eigenen Zugang an.
  OnlineDialog(QSettings &settings, const QString &sheet_dir, const QString &library, QNetworkAccessManager *network = nullptr, QWidget *parent = nullptr);
  ~OnlineDialog() override;

  void AddSongs(const QList<LibrarySong> &songs);
  // Das laufende Lied. Der Player nennt den Komponisten nicht, die Bibliothek schon.
  void AddTrack(LibrarySong song);
  // Titel und Interpret kommen aus der Bibliothek, sonst aus dem Dateinamen.
  void AddFiles(const QList<QUrl> &urls);
  // Fragt nur nach dem ausgewählten Lied. Die ganze Liste geht erst mit SearchAll() hinaus.
  void Search();
  void SearchAll();
  void Preview();
  void Accept();
  // Kopiert im Browser geladene Dateien in den Notenordner und ordnet sie dem Lied zu.
  void AddLocalFiles(const QStringList &files);

  OnlineSearch *search() const { return search_; }
  QListWidget *songs() const { return songs_; }
  QLineEdit *title() const { return title_; }
  QLineEdit *artist() const { return artist_; }
  QLineEdit *composer() const { return composer_; }
  QTreeWidget *hits() const { return hits_; }
  SheetView *view() const { return view_; }
  QString status() const;

 Q_SIGNALS:
  void SheetsAdded(const QUrl &song, const QStringList &files);
  void SheetDirChosen(const QString &dir);

 protected:
  void dragEnterEvent(QDragEnterEvent *e) override;
  void dropEvent(QDropEvent *e) override;

 private:
  void SearchRows(int first, int last);
  struct Entry {
    LibrarySong song;  // Ohne Adresse bei einer von Hand eingegebenen Suche, dann gibt es nichts zuzuordnen.
    OnlineQuery query;
    QMap<OnlineSource, QList<OnlineHit>> hits;
    QStringList errors;
    int pending = 0;
    bool searched = false;
    int added = 0;
    QList<QUrl> accepted;
  };

  void Found(int id, OnlineSource source, const QList<OnlineHit> &hits, const QString &error);
  void Downloaded(const QUrl &url, const QByteArray &pdf, const QString &error);
  void StartDownload(bool accept);
  void Place(const QString &file);
  void ChooseSongs();
  void ChooseSongFiles();
  void ChooseLocalFiles();
  void SelectSong();
  void EditQuery();
  void ShowHits();
  void UpdateSong(int row);
  void UpdateButtons();
  bool EnsureSheetDir();
  const OnlineHit *CurrentHit() const;
  Entry *CurrentEntry();
  QList<LibrarySong> Library();

  QSettings &settings_;
  QString sheet_dir_;
  QFutureWatcher<QList<LibrarySong>> library_;
  QTemporaryDir temp_;
  OnlineSearch *search_;
  QList<Entry> entries_;
  QList<OnlineHit> shown_;
  QUrl downloading_;
  int download_row_ = -1;
  bool accept_download_ = false;
  QUrl previewed_;  // Liegt schon als Datei in temp_

  QListWidget *songs_;
  QLineEdit *title_;
  QLineEdit *artist_;
  QLineEdit *composer_;
  QMap<OnlineSource, QCheckBox *> sources_;
  QTreeWidget *hits_;
  SheetView *view_;
  QLabel *hint_;
  QLabel *status_;
  QPushButton *remove_;
  QPushButton *search_button_;
  QPushButton *search_all_;
  QPushButton *preview_;
  QPushButton *accept_;
  QPushButton *browser_;
  QPushButton *local_;
};
