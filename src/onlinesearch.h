// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

enum class OnlineSource { Mutopia, Imslp, Songsterr };
constexpr OnlineSource kOnlineSources[] = {OnlineSource::Mutopia, OnlineSource::Imslp, OnlineSource::Songsterr};

struct OnlineHit {
  OnlineSource source;
  QString title;
  QString person;  // Komponist oder Interpret
  QString instruments;
  QString license;
  QUrl page;  // Für den Browser
  QUrl pdf;  // Nur wenn die Quelle das Laden durch Programme erlaubt
};

struct OnlineQuery {
  QString title;
  QString artist;
  QString composer;
};

QString SourceName(OnlineSource source);

// Entfernt Zusätze wie "(Remastered 2009)" oder den Satz eines Werks, damit die Suche mehr findet.
QString SearchTitle(const QString &title);

// Der Text, der an die Quelle geht. Mehr wird nicht übertragen.
QString SearchText(OnlineSource source, const OnlineQuery &query);

// Lesen fremde Daten. Adressen außerhalb der jeweiligen Quelle werden verworfen.
// ok wird false, wenn die Antwort nicht das erwartete Format hat.
QList<OnlineHit> ParseHits(OnlineSource source, const QByteArray &data, bool &ok);

// Fragt die Quellen nacheinander ab, mit einer Pause zwischen zwei Anfragen an dieselbe Quelle.
class OnlineSearch : public QObject {
  Q_OBJECT

 public:
  explicit OnlineSearch(QNetworkAccessManager *network, QObject *parent = nullptr);
  ~OnlineSearch() override;

  void Search(int id, OnlineSource source, const OnlineQuery &query);
  // Lädt eine freie PDF-Datei. Ein neuer Aufruf bricht den vorigen ab.
  void Download(const QUrl &url);
  void CancelSearches();

  void set_delay(const int ms) { delay_ = ms; }

 Q_SIGNALS:
  void Found(int id, OnlineSource source, const QList<OnlineHit> &hits, const QString &error);
  void Downloaded(const QUrl &url, const QByteArray &pdf, const QString &error);

 private:
  struct Job {
    int id;
    QString text;
  };
  struct Queue {
    QList<Job> jobs;
    QNetworkReply *reply = nullptr;
    QTimer timer;
  };

  void Next(OnlineSource source);
  QNetworkReply *Get(const QUrl &url, qint64 max_size, const std::function<void(const QByteArray &, const QString &)> &done);

  QNetworkAccessManager *network_;
  Queue queues_[3];
  QNetworkReply *download_ = nullptr;
  int delay_ = 2000;
};
