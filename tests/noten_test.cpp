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
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include "sheetview.h"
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

  void Png(const QString &name) {
    QImage image(400, 600, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    QVERIFY(image.save(Path(name)));
  }

  QList<Sheet> Find(const QString &song, const QString &title = QString(), const QStringList &assigned = {}) const {
    return FindSheets({song.isEmpty() ? QString() : Path(song), title, QStringLiteral("Test"), Path(QStringLiteral("Sammlung")), assigned});
  }

  static QString Message(Window &window) { return qobject_cast<QLabel*>(window.view()->widget())->text(); }

 private Q_SLOTS:
  void initTestCase() {
    // Einstellungen des Nutzers nicht anfassen
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, Path(QStringLiteral("config")));
    // Nie gegen den echten Player testen.
    QVERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(kService));
    QVERIFY(QDir(dir_.path()).mkdir(QStringLiteral("Noten")));
    Pdf(QStringLiteral("Lied #1 äöü.pdf"), 3);
    Pdf(QStringLiteral("Noten/Zwei.PDF"), 1);
    Touch(QStringLiteral("Zwei.musicxml"));
    Touch(QStringLiteral("Zweite Stimme.pdf"));
    Touch(QStringLiteral("Kaputt.pdf"));
    // Notenordner mit Unterordner, Bilder als Seiten
    QVERIFY(QDir(dir_.path()).mkpath(QStringLiteral("Sammlung/Pop")));
    for (const int i : {1, 2, 10}) Png(QStringLiteral("Sammlung/Pop/Drei-%1.png").arg(i));
    Png(QStringLiteral("Sammlung/Etüde 1.png"));
    Png(QStringLiteral("Sammlung/Etüde 2.png"));
    Pdf(QStringLiteral("Sammlung/Test - Vier.pdf"), 1);
    Pdf(QStringLiteral("Sammlung/Ganz anders.pdf"), 2);
    // Cover neben dem Lied
    Png(QStringLiteral("Fehlt.png"));
  }

  void Finder() {
    const auto sheet = [this](const QStringList &names) {
      Sheet result;
      for (const QString &name : names) result.files << Path(name);
      return result;
    };
    using S = QStringList;
    using L = QList<Sheet>;
    QCOMPARE(Find(QStringLiteral("Lied #1 äöü.flac")), L{sheet(S{QStringLiteral("Lied #1 äöü.pdf")})});
    QCOMPARE(Find(QStringLiteral("zwei.mp3")), (L{sheet(S{QStringLiteral("Noten/Zwei.PDF")}), sheet(S{QStringLiteral("Zwei.musicxml")})}));
    // Seiten in der richtigen Reihenfolge, Titelnummer im Dateinamen stört nicht
    const Sheet pages = sheet(S{QStringLiteral("Sammlung/Pop/Drei-1.png"), QStringLiteral("Sammlung/Pop/Drei-2.png"), QStringLiteral("Sammlung/Pop/Drei-10.png")});
    QCOMPARE(Find(QStringLiteral("03 - Drei.mp3")), L{pages});
    // Nummerierte Stücke sind keine Seiten
    QCOMPARE(Find(QStringLiteral("Etüde 2.mp3")), L{sheet(S{QStringLiteral("Sammlung/Etüde 2.png")})});
    // Gestreamt: Suche nach Interpret und Titel
    QCOMPARE(Find(QString(), QStringLiteral("Vier")), L{sheet(S{QStringLiteral("Sammlung/Test - Vier.pdf")})});
    // Bild neben dem Lied ist ein Cover
    QVERIFY(Find(QStringLiteral("Fehlt.mp3")).isEmpty());
    // Zuordnung steht vorn, gelöschte Dateien fallen weg
    const L assigned = Find(QStringLiteral("zwei.mp3"), QString(), {Path(QStringLiteral("Sammlung/Ganz anders.pdf")), Path(QStringLiteral("weg.pdf"))});
    QCOMPARE(assigned.count(), 3);
    QCOMPARE(assigned.first(), sheet(S{QStringLiteral("Sammlung/Ganz anders.pdf")}));
    QCOMPARE(Find(QStringLiteral("Fehlt.mp3"), QString(), {pages.files.at(2), pages.files.at(0), pages.files.at(1)}), L{pages});
    QVERIFY(FindSheets({}).isEmpty());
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
    SheetView *view = window.view();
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
    QTRY_COMPARE(view->files(), QStringList{Path(QStringLiteral("Noten/Zwei.PDF"))});
    QTRY_VERIFY(view->has_image());
    QCOMPARE(view->page_count(), 1);
    QCOMPARE(window.files()->count(), 2);
    window.files()->setCurrentIndex(1);
    QVERIFY(Message(window).contains(QStringLiteral("nicht angezeigt")));

    player.SetTrack(Url(QStringLiteral("Kaputt.mp3")), QStringLiteral("Kaputt"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("nicht lesen")));
    player.SetTrack(Url(QStringLiteral("Fehlt.mp3")), QStringLiteral("Fehlt"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Keine Noten gefunden")));

    // Zuordnen, Wechsel hin und zurück, Zuordnung aufheben
    const QUrl song(Url(QStringLiteral("Fehlt.mp3")));
    const QStringList other{Path(QStringLiteral("Sammlung/Ganz anders.pdf"))};
    window.Assign(song, other);
    QTRY_COMPARE(view->files(), other);
    QTRY_VERIFY(view->has_image());
    player.SetTrack(QStringLiteral("https://example.org/a.mp3"), QStringLiteral("Radio"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Keine Noten gefunden")));
    player.SetTrack(Url(QStringLiteral("Fehlt.mp3")), QStringLiteral("Fehlt"));
    QTRY_COMPARE(view->files(), other);
    {
      Window second;
      QTRY_COMPARE(second.view()->files(), other);
    }
    window.Assign(song, {});
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Keine Noten gefunden")));
    window.Assign(song, {Path(QStringLiteral("weg.pdf"))});
    QTRY_VERIFY(Message(window).contains(QStringLiteral("weg.pdf")));

    // Notenordner und Bilder als Seiten, durchsichtiger Hintergrund wird weiß
    player.SetTrack(Url(QStringLiteral("Drei.mp3")), QStringLiteral("Drei"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Keine Noten gefunden")));
    window.SetSheetDir(Path(QStringLiteral("Sammlung")));
    QTRY_COMPARE(view->page_count(), 3);
    QVERIFY(view->has_image());
    const QPixmap pixmap = qobject_cast<QLabel*>(view->widget())->pixmap();
    QCOMPARE(pixmap.toImage().pixelColor(5, 5), QColor(Qt::white));
    view->SetPage(3);
    QVERIFY(view->files().at(view->page() - 1).endsWith(QStringLiteral("Drei-10.png")));
    if (qEnvironmentVariableIsSet("NOTEN_SCREENSHOT")) window.grab().save(qEnvironmentVariable("NOTEN_SCREENSHOT") + QStringLiteral(".bild.png"));
    window.SetSheetDir(QString());
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Keine Noten gefunden")));

    QVERIFY(bus.unregisterService(kService));
    QTRY_COMPARE(Message(window), QStringLiteral("Quavel läuft nicht."));
  }
};

QTEST_MAIN(NotenTest)
#include "noten_test.moc"
