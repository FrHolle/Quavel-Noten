// SPDX-License-Identifier: GPL-3.0-or-later

#include "playerclient.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace {
// Quavel meldet sich unter diesem Namen an, wie Strawberry.
const QString kService = QStringLiteral("org.mpris.MediaPlayer2.strawberry");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
// Mehr passt weder in die Anzeige noch in einen Dateinamen.
constexpr int kMaxText = 300;
const QString kProperties = QStringLiteral("org.freedesktop.DBus.Properties");
}  // namespace

PlayerClient::PlayerClient(QObject *parent) : QObject(parent), bus_(QDBusConnection::sessionBus()) {}

void PlayerClient::Start() {

  auto *watcher = new QDBusServiceWatcher(kService, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &new_owner) {
    if (new_owner.isEmpty()) SetConnected(false);
    else Fetch();
  });
  bus_.connect(kService, kPath, kProperties, QStringLiteral("PropertiesChanged"), this, SLOT(PropertiesChanged(QString,QVariantMap,QStringList)));
  Fetch();

}

void PlayerClient::Fetch() {

  QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kProperties, QStringLiteral("GetAll"));
  message << kPlayer;
  message.setAutoStartService(false);
  auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(message), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
    call->deleteLater();
    const QDBusPendingReply<QVariantMap> reply = *call;
    if (reply.isError()) {
      SetConnected(false);
      return;
    }
    SetConnected(true);
    Apply(reply.value());
  });

}

void PlayerClient::SetConnected(const bool connected) {

  if (connected_ == connected) return;
  connected_ = connected;
  if (!connected) track_ = Track();
  Q_EMIT ConnectedChanged(connected);

}

void PlayerClient::PropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated) {

  Q_UNUSED(invalidated)
  if (interface == kPlayer) Apply(changed);

}

void PlayerClient::Apply(const QVariantMap &properties) {

  if (properties.contains(QStringLiteral("PlaybackStatus"))) {
    Q_EMIT PlayingChanged(properties.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing"));
  }

  if (!properties.contains(QStringLiteral("Metadata"))) return;

  // Eine verschachtelte a{sv} kommt als QDBusArgument an.
  const QVariantMap metadata = qdbus_cast<QVariantMap>(properties.value(QStringLiteral("Metadata")));
  Track track;
  track.url = QUrl(metadata.value(QStringLiteral("xesam:url")).toString());
  track.title = metadata.value(QStringLiteral("xesam:title")).toString().left(kMaxText);
  track.artist = metadata.value(QStringLiteral("xesam:artist")).toStringList().join(QStringLiteral(", ")).left(kMaxText);

  // Der Player meldet dieselben Daten mehrfach, zum Beispiel sobald das Cover geladen ist.
  if (track == track_) return;
  track_ = track;
  Q_EMIT TrackChanged(track_);

}

void PlayerClient::Send(const QString &method, const QVariantList &arguments) {

  QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kPlayer, method);
  message.setArguments(arguments);
  message.setAutoStartService(false);
  bus_.asyncCall(message);

}

void PlayerClient::PlayPause() { Send(QStringLiteral("PlayPause")); }

void PlayerClient::SeekBy(const int seconds) { Send(QStringLiteral("Seek"), {QVariant::fromValue(static_cast<qlonglong>(seconds) * 1000000)}); }
