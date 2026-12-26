#include <QAction>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QTest>

#include "pdfview.h"
#include "sheetfinder.h"
#include "window.h"

namespace {
const QString kService = QStringLiteral("org.mpris.MediaPlayer2.strawberry");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
}

// Spielt Quavel auf dem Test-Bus.
class FakePlayer : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
  Q_PROPERTY(QString PlaybackStatus READ status)
  Q_PROPERTY(QVariantMap Metadata READ metadata)

 public:
  QString status() const { return QStringLiteral("Playing"); }
  QVariantMap metadata() const { return metadata_; }

  void SetTrack(const QString &url, const QString &title, const QString &art = QString()) {
    metadata_ = {{QStringLiteral("xesam:url"), url}, {QStringLiteral("xesam:title"), title}, {QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Test")}}, {QStringLiteral("mpris:artUrl"), art}};
    QDBusMessage message = QDBusMessage::createSignal(kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    message << QStringLiteral("org.mpris.MediaPlayer2.Player") << QVariantMap{{QStringLiteral("Metadata"), metadata_}} << QStringList();
    QDBusConnection(QStringLiteral("fake")).send(message);
  }

  int play_pause = 0;
  qlonglong seek = 0;

 public Q_SLOTS:
  void PlayPause() { ++play_pause; }
  void Seek(qlonglong offset) { seek = offset; }

 private:
  QVariantMap metadata_;
};

class NotenTest : public QObject {
  Q_OBJECT

  QTemporaryDir dir_;

  QString Path(const QString &name) const { return dir_.filePath(name); }
  QString Url(const QString &name) const { return QString::fromLatin1(QUrl::fromLocalFile(Path(name)).toEncoded()); }

  void Touch(const QString &name) {
    QFile file(Path(name));
    QVERIFY(file.open(QIODevice::WriteOnly));
  }

  void Pdf(const QString &name, const int pages) {
    QPdfWriter writer(Path(name));
    QPainter painter(&writer);
    for (int i = 1; i <= pages; ++i) {
      if (i > 1) writer.newPage();
      painter.setFont(QFont(QStringLiteral("Sans"), 40));
      painter.drawText(500, 1500, QStringLiteral("%1, Seite %2").arg(name).arg(i));
      for (int line = 0; line < 5; ++line) painter.drawLine(500, 2500 + line * 150, 8500, 2500 + line * 150);
    }
  }

  static QString Message(Window &window) { return qobject_cast<QLabel*>(window.view()->widget())->text(); }

 private Q_SLOTS:
  void initTestCase() {
    // Nie gegen den echten Player testen.
    QVERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(kService));
    QVERIFY(QDir(dir_.path()).mkdir(QStringLiteral("Noten")));
    Pdf(QStringLiteral("Lied #1 äöü.pdf"), 3);
    Pdf(QStringLiteral("Noten/Zwei.PDF"), 1);
    Touch(QStringLiteral("Zwei.musicxml"));
    Touch(QStringLiteral("Zweite Stimme.pdf"));
    Touch(QStringLiteral("Kaputt.pdf"));
  }

  void Finder() {
    QCOMPARE(FindSheets(Path(QStringLiteral("Lied #1 äöü.flac"))), QStringList{Path(QStringLiteral("Lied #1 äöü.pdf"))});
    QCOMPARE(FindSheets(Path(QStringLiteral("zwei.mp3"))), (QStringList{Path(QStringLiteral("Noten/Zwei.PDF")), Path(QStringLiteral("Zwei.musicxml"))}));
    QVERIFY(FindSheets(Path(QStringLiteral("Fehlt.mp3"))).isEmpty());
    QVERIFY(FindSheets(QString()).isEmpty());
  }

  void FollowsPlayer() {
    Window window;
    window.show();
    QTRY_COMPARE(Message(window), QStringLiteral("Quavel läuft nicht."));

    FakePlayer player;
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake"));
    QVERIFY(bus.registerObject(kPath, &player, QDBusConnection::ExportAllProperties | QDBusConnection::ExportAllSlots));
    player.SetTrack(Url(QStringLiteral("Lied #1 äöü.flac")), QStringLiteral("Eins"));
    QVERIFY(bus.registerService(kService));

    // Start des Players nach dem Notenprogramm
    PdfView *view = window.view();
    QTRY_VERIFY(view->has_image());
    QCOMPARE(view->page_count(), 3);
    QCOMPARE(view->page(), 1);
    QVERIFY(window.windowTitle().startsWith(QStringLiteral("Test – Eins")));

    view->SetPage(2);
    QCOMPARE(view->page(), 2);
    view->SetPage(4);
    QCOMPARE(view->page(), 2);

    // Dasselbe Lied mit nachgeladenem Cover behält die Seite
    player.SetTrack(Url(QStringLiteral("Lied #1 äöü.flac")), QStringLiteral("Eins"), QStringLiteral("file:///cover.png"));
    QTest::qWait(300);
    QCOMPARE(view->page(), 2);
    if (qEnvironmentVariableIsSet("NOTEN_SCREENSHOT")) window.grab().save(qEnvironmentVariable("NOTEN_SCREENSHOT"));

    // Tasten
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QTest::keyClick(&window, Qt::Key_Space);
    QTRY_COMPARE(player.play_pause, 1);
    QTest::keyClick(&window, Qt::Key_Backspace);
    QTRY_COMPARE(player.seek, -5000000);
    for (int i = 0; i < 5 && view->page() < 3; ++i) QTest::keyClick(&window, Qt::Key_PageDown);
    QCOMPARE(view->page(), 3);

    // Liedwechsel, PDF und MusicXML
    player.SetTrack(Url(QStringLiteral("Zwei.mp3")), QStringLiteral("Zwei"));
    QTRY_COMPARE(view->path(), Path(QStringLiteral("Noten/Zwei.PDF")));
    QTRY_VERIFY(view->has_image());
    QCOMPARE(view->page_count(), 1);
    QCOMPARE(window.files()->count(), 2);
    window.files()->setCurrentIndex(1);
    QVERIFY(Message(window).contains(QStringLiteral("noch nicht angezeigt")));

    player.SetTrack(Url(QStringLiteral("Kaputt.mp3")), QStringLiteral("Kaputt"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("nicht lesen")));
    player.SetTrack(Url(QStringLiteral("Fehlt.mp3")), QStringLiteral("Fehlt"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Fehlt.pdf")));
    player.SetTrack(QStringLiteral("https://example.org/a.mp3"), QStringLiteral("Radio"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("gestreamte")));

    QVERIFY(bus.unregisterService(kService));
    QTRY_COMPARE(Message(window), QStringLiteral("Quavel läuft nicht."));
  }
};

QTEST_MAIN(NotenTest)
#include "noten_test.moc"
