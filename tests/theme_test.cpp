// SPDX-License-Identifier: GPL-3.0-or-later

#include <QAction>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QMenu>
#include <QPalette>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include "theme.h"

// Spielt das Desktop-Portal auf dem Test-Bus.
class FakePortal : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")

 public:
  uint scheme = 1;

 public Q_SLOTS:
  QDBusVariant Read(const QString &, const QString &) { return QDBusVariant(QVariant::fromValue(QDBusVariant(scheme))); }

 Q_SIGNALS:
  void SettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
};

class ThemeTest : public QObject {
  Q_OBJECT

  QTemporaryDir dir_;
  static bool Dark() { return QApplication::palette().color(QPalette::Window).lightness() < 128; }

 private Q_SLOTS:
  void initTestCase() { QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir_.path()); }

  void FollowsSystem() {
    const QString group = QStringLiteral("org.freedesktop.appearance");
    const QString key = QStringLiteral("color-scheme");
    FakePortal portal;
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake"));
    QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), &portal, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));

    Theme theme;
    QTRY_VERIFY(Dark());
    Q_EMIT portal.SettingChanged(group, key, QDBusVariant(2U));
    QTRY_VERIFY(!Dark());
    Q_EMIT portal.SettingChanged(group, QStringLiteral("contrast"), QDBusVariant(1U));
    Q_EMIT portal.SettingChanged(group, key, QDBusVariant(1U));
    QTRY_VERIFY(Dark());

    // Feste Wahl ignoriert das System, Automatisch übernimmt dessen letzten Stand.
    QScopedPointer<QMenu> menu(theme.CreateMenu(nullptr));
    QCOMPARE(menu->actions().count(), 3);
    QVERIFY(menu->actions().at(0)->isChecked());
    menu->actions().at(1)->trigger();
    QVERIFY(!Dark());
    Q_EMIT portal.SettingChanged(group, key, QDBusVariant(2U));
    menu->actions().at(2)->trigger();
    QTest::qWait(100);
    QVERIFY(Dark());
    QCOMPARE(Theme().mode(), Theme::Mode::Dark);
    menu->actions().at(0)->trigger();
    QVERIFY(!Dark());
  }

  // Text bleibt in beiden Designs lesbar.
  void Contrast() {
    Theme theme;
    for (const Theme::Mode mode : {Theme::Mode::Light, Theme::Mode::Dark}) {
      theme.SetMode(mode);
      const QPalette palette = QApplication::palette();
      QVERIFY(qAbs(palette.color(QPalette::WindowText).lightness() - palette.color(QPalette::Window).lightness()) > 150);
      QVERIFY(qAbs(palette.color(QPalette::ButtonText).lightness() - palette.color(QPalette::Button).lightness()) > 120);
    }
  }
};

QTEST_MAIN(ThemeTest)
#include "theme_test.moc"
