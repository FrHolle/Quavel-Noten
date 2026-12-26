// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantMap>

struct Track {
  QUrl url;
  QString title;
  QString artist;
  bool operator==(const Track &other) const { return url == other.url && title == other.title && artist == other.artist; }
};

// Verbindung zu Quavel über MPRIS2. Alle Aufrufe sind asynchron, damit ein hängender Player das Fenster nicht blockiert.
class PlayerClient : public QObject {
  Q_OBJECT

 public:
  explicit PlayerClient(QObject *parent = nullptr);

  void Start();
  void PlayPause();
  void SeekBy(int seconds);

 Q_SIGNALS:
  void ConnectedChanged(bool connected);
  void TrackChanged(const Track &track);
  void PlayingChanged(bool playing);

 private Q_SLOTS:
  void PropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

 private:
  void Fetch();
  void SetConnected(bool connected);
  void Apply(const QVariantMap &properties);
  void Send(const QString &method, const QVariantList &arguments = {});

  QDBusConnection bus_;
  bool connected_ = false;
  Track track_;
};
