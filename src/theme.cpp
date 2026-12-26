// SPDX-License-Identifier: GPL-3.0-or-later

#include "theme.h"

#include <QActionGroup>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QMenu>
#include <QPalette>
#include <QSettings>

namespace {

const QString kService = QStringLiteral("org.freedesktop.portal.Desktop");
const QString kPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString kInterface = QStringLiteral("org.freedesktop.portal.Settings");
const QString kGroup = QStringLiteral("org.freedesktop.appearance");
const QString kKey = QStringLiteral("color-scheme");
constexpr uint kPreferDark = 1;  // 0: keine Angabe, 2: hell

const QString kSetting = QStringLiteral("theme");

QPalette Palette(const bool dark) {

  const QColor window = dark ? QColor(0x2b, 0x2d, 0x30) : QColor(0xf2, 0xf2, 0xf2);
  const QColor base = dark ? QColor(0x1e, 0x1f, 0x22) : QColor(Qt::white);
  const QColor text = dark ? QColor(0xe6, 0xe6, 0xe6) : QColor(0x1a, 0x1a, 0x1a);
  const QColor disabled = dark ? QColor(0x80, 0x80, 0x80) : QColor(0x90, 0x90, 0x90);

  // Leitet Rahmen und Schatten aus Knopf- und Fensterfarbe ab.
  QPalette palette(dark ? QColor(0x3a, 0x3d, 0x41) : QColor(0xe6, 0xe6, 0xe6), window);
  palette.setColor(QPalette::Base, base);
  palette.setColor(QPalette::AlternateBase, window);
  palette.setColor(QPalette::ToolTipBase, base);
  palette.setColor(QPalette::Highlight, QColor(0x2f, 0x6f, 0xb0));
  palette.setColor(QPalette::HighlightedText, Qt::white);
  palette.setColor(QPalette::Link, dark ? QColor(0x7a, 0xb4, 0xf0) : QColor(0x1f, 0x5f, 0xa8));
  palette.setColor(QPalette::PlaceholderText, disabled);
  for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) {
    palette.setColor(role, text);
    palette.setColor(QPalette::Disabled, role, disabled);
  }
  return palette;

}

}  // namespace

Theme::Theme(QObject *parent) : QObject(parent) {

  const QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("quavel-noten"), QStringLiteral("quavel-noten"));
  const QString saved = settings.value(kSetting).toString();
  if (saved == QLatin1String("light")) mode_ = Mode::Light;
  else if (saved == QLatin1String("dark")) mode_ = Mode::Dark;

  // Folgt der Palette vollständig, andere Stile bringen eigene Farben mit.
  QApplication::setStyle(QStringLiteral("Fusion"));
  Apply();

  QDBusConnection bus = QDBusConnection::sessionBus();
  bus.connect(kService, kPath, kInterface, QStringLiteral("SettingChanged"), this, SLOT(SettingChanged(QDBusMessage)));
  QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Read"));
  message << kGroup << kKey;
  auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
    call->deleteLater();
    // Ohne Portal bleibt es bei hell.
    const QDBusPendingReply<QDBusVariant> reply = *call;
    if (!reply.isError()) SetSystemScheme(reply.value().variant());
  });

}

bool Theme::dark() const { return mode_ == Mode::Dark || (mode_ == Mode::Auto && system_dark_); }

void Theme::SetMode(const Mode mode) {

  mode_ = mode;
  QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("quavel-noten"), QStringLiteral("quavel-noten"));
  settings.setValue(kSetting, mode == Mode::Auto ? QStringLiteral("auto") : mode == Mode::Light ? QStringLiteral("light") : QStringLiteral("dark"));
  Apply();

}

// Nimmt die ganze Nachricht: Einen Slot mit QDBusVariant als Parameter lehnt QDBusConnection::connect() hier ab.
void Theme::SettingChanged(const QDBusMessage &message) {

  const QVariantList arguments = message.arguments();
  if (arguments.count() == 3 && arguments.at(0).toString() == kGroup && arguments.at(1).toString() == kKey) SetSystemScheme(arguments.at(2));

}

void Theme::SetSystemScheme(QVariant value) {

  // "Read" verpackt den Wert doppelt.
  while (value.canConvert<QDBusVariant>()) value = value.value<QDBusVariant>().variant();
  system_dark_ = value.toUInt() == kPreferDark;
  Apply();

}

void Theme::Apply() { QApplication::setPalette(Palette(dark())); }

QMenu *Theme::CreateMenu(QWidget *parent) {

  QMenu *menu = new QMenu(tr("Design"), parent);
  QActionGroup *group = new QActionGroup(menu);
  const QList<QPair<Mode, QString>> modes{{Mode::Auto, tr("Automatisch")}, {Mode::Light, tr("Hell")}, {Mode::Dark, tr("Dunkel")}};
  for (const auto &[mode, name] : modes) {
    QAction *action = menu->addAction(name);
    action->setCheckable(true);
    action->setChecked(mode == mode_);
    group->addAction(action);
    connect(action, &QAction::triggered, this, [this, mode = mode]() { SetMode(mode); });
  }
  return menu;

}
