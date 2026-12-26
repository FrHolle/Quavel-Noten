// SPDX-License-Identifier: GPL-3.0-or-later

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
#include <QToolBar>

#include "namematch.h"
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
    // Nur ungefähr passende Namen
    Pdf(QStringLiteral("Sammlung/Sturmvogel Noten Trompete.pdf"), 2);
    Pdf(QStringLiteral("Sammlung/Möwenflug.pdf"), 1);
    Pdf(QStringLiteral("Sammlung/Test - Möwenflug (Gitarre).pdf"), 1);
    for (const int i : {1, 2}) Png(QStringLiteral("Sammlung/Pop/Noten Nebelhorn-%1.png").arg(i));
    Pdf(QStringLiteral("Noten Leuchtturm.pdf"), 1);
    Png(QStringLiteral("Noten Leuchtturm.png"));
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

  void NameMatch_data() {
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("artist");
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("match");
    const auto row = [](const char *title, const char *artist, const char *file, const bool match) {
      QTest::newRow(qPrintable(QStringLiteral("%1 / %2 <- %3").arg(QString::fromUtf8(title), QString::fromUtf8(artist), QString::fromUtf8(file)))) << QString::fromUtf8(title) << QString::fromUtf8(artist) << QString::fromUtf8(file) << match;
    };
    // Reihenfolge, Schreibweise, Zusätze
    row("Grüne Straße", "Die Seebären", "Grüne Straße - Die Seebären", true);
    row("Grüne Straße", "Die Seebären", "Seebären - Gruene Strasse", true);
    row("Grüne Straße", "Die Seebären", "gruene-strasse-klavier-noten", true);
    row("Grüne Straße", "Die Seebären", "Noten_Grüne Straße_20210304_112233", true);
    row("Grüne Straße", "Die Seebären", "2021-03-04_Gruene_Strasse_Noten", true);
    row("Grüne Straße", "Die Seebären", "Grüne Straße Gitarre Noten 2021-03-04 _ 11.22.33", true);
    row("Grüne Straße", "Die Seebären", "Grüne Straße (Sheet Music) (1)", true);
    row("Grüne Straße", "Die Seebären", "Grüne Straße in C-Dur, 2. Stimme", true);
    row("Grüne Straße", "Die Seebären", "07 - Grüne Straße - Trompete 2", true);
    row("Grüne Straße (Live)", "Die Seebären", "Grüne Straße Akkorde", true);
    row("Grüne Straße - 2011 Remaster", "Die Seebären", "Grüne Straße Akkorde", true);
    row("Don't Row Away", "", "Don´t row away chords", true);
    row("I'll Row Away", "", "I ll row away tabs", true);
    row("The Silver Harbour", "", "Silver Harbour Lyrics", true);
    row("Wellen", "J.O.T.", "JOT Wellen Noten", true);
    // Tippfehler
    row("Grüne Straße", "Die Seebären", "Grüne Strasze Noten", true);
    row("Leuchtturmwärter", "", "Leuchturmwärter Noten", true);
    row("Hafen", "", "Haken Noten", false);
    row("Der Wellenreiter", "", "Der Wellenreiher Noten", true);
    row("Wellenreiter", "", "Wellenbrecher Noten", false);
    row("Laterne", "", "Laterna Noten", false);
    // Unbekanntes im Namen spricht dagegen, außer bei langem Titel mit Interpret
    row("Seemann", "Die Seebären", "Mein Onkel ist ein Seemann Noten", false);
    row("Grüne Straße", "Die Seebären", "Grüne Straße Andere Kapelle", false);
    row("Grüne Straße", "Die Seebären", "Grüne Straße am Meer", false);
    row("Boote auf dem Wasser", "Die Seebären", "Seebären Medley Boote auf dem Wasser und Ahoi", true);
    row("Boote auf dem Wasser", "Die Seebären", "Medley Boote auf dem Wasser und Ahoi", false);
    row("Boote auf dem Wasser", "Die Seebären", "Seebären - Boote auf dem Wasser und zurück 2", false);
    row("Living", "", "Easy Living", false);
    row("Der Seemann", "", "Seemann Noten", false);
    // Kurze und allgemeine Titel nur mit Interpret
    row("Intro", "Die Seebären", "Intro Noten", false);
    row("Intro", "Die Seebären", "Seebären - Intro Noten", true);
    row("Ahoi", "Die Seebären", "Ahoi Klavier", false);
    row("Ahoi", "Die Seebären", "Ahoi Klavier - Seebären", true);
    row("Klavier", "", "Noten Klavier", false);
    // Nummerierte Stücke
    row("Etüde 1", "Kunz", "Kunz - Etüde 2", false);
    row("Etüde 1", "Kunz", "Kunz - Etüde 1", true);
    row("Etüde 1", "Kunz", "Kunz - Etüde 11", false);
    row("Etüde", "Kunz", "Kunz - Etüde 2", false);
    row("Etüde 2", "Kunz", "02 Kunz - Etüde", false);
    row("Seefahrt, Pt. 2", "Kunz", "Seefahrt Part II Noten", true);
    row("Seefahrt, Pt. 1", "Kunz", "Seefahrt Part II Noten", false);
    row("Seefahrt", "Kunz", "Seefahrt Teil 2 Noten", false);
    row("Seefahrt (Teil 1)", "Kunz", "Seefahrt Noten", false);
    row("Seefahrt nach Norden (CD1)", "Kunz", "Kunz - Seefahrt nach Norden (CD2)", false);
    row("", "", "Noten", false);
    row("Grüne Straße", "", "", false);
    row("???", "Kunz", "Kunz", false);
  }

  void NameMatch() {
    QFETCH(QString, title);
    QFETCH(QString, artist);
    QFETCH(QString, file);
    QFETCH(bool, match);
    QCOMPARE(NameMatcher(title, artist).Score(file) > 0, match);
  }

  void Suggestions() {
    // Genauer Treffer vor Vorschlag, jede Datei nur einmal
    const QList<Sheet> both = Find(QStringLiteral("a.mp3"), QStringLiteral("Möwenflug"));
    QCOMPARE(both.count(), 2);
    QCOMPARE(both.at(0), (Sheet{{Path(QStringLiteral("Sammlung/Möwenflug.pdf"))}}));
    QCOMPARE(both.at(1), (Sheet{{Path(QStringLiteral("Sammlung/Test - Möwenflug (Gitarre).pdf"))}, true}));
    // Eine Zuordnung taucht nicht noch einmal als Vorschlag auf
    const QString assigned = both.at(1).files.constFirst();
    const QList<Sheet> chosen = Find(QStringLiteral("a.mp3"), QStringLiteral("Möwenflug"), {assigned});
    QCOMPARE(chosen.count(), 2);
    QCOMPARE(chosen.at(0), (Sheet{{assigned}}));
    // Bilder als Seiten
    QCOMPARE(Find(QString(), QStringLiteral("Nebelhorn")), (QList<Sheet>{Sheet{{Path(QStringLiteral("Sammlung/Pop/Noten Nebelhorn-1.png")), Path(QStringLiteral("Sammlung/Pop/Noten Nebelhorn-2.png"))}, true}}));
    // Neben dem Lied: PDF ja, Bild nein. Ohne Titel zählt der Dateiname.
    QCOMPARE(Find(QStringLiteral("04 - Leuchtturm.mp3")), (QList<Sheet>{Sheet{{Path(QStringLiteral("Noten Leuchtturm.pdf"))}, true}}));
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
    QTRY_VERIFY(view->has_image());
    const QPixmap pixmap = qobject_cast<QLabel*>(view->widget())->pixmap();
    QCOMPARE(pixmap.toImage().pixelColor(5, 5), QColor(Qt::white));
    view->SetPage(3);
    QVERIFY(view->files().at(view->page() - 1).endsWith(QStringLiteral("Drei-10.png")));
    if (qEnvironmentVariableIsSet("NOTEN_SCREENSHOT")) window.grab().save(qEnvironmentVariable("NOTEN_SCREENSHOT") + QStringLiteral(".bild.png"));

    // Vorschlag anzeigen und mit einem Klick zuordnen, die Seite bleibt stehen
    QVERIFY(window.suggestion()->isHidden());
    const QStringList suggested{Path(QStringLiteral("Sammlung/Sturmvogel Noten Trompete.pdf"))};
    player.SetTrack(Url(QStringLiteral("Sturmvogel.mp3")), QStringLiteral("Sturmvogel"));
    QTRY_COMPARE(view->files(), suggested);
    QTRY_VERIFY(view->has_image());
    QVERIFY(window.suggestion()->isVisible());
    const QList<QLabel*> hint = window.suggestion()->findChildren<QLabel*>();
    QCOMPARE(hint.count(), 1);
    QVERIFY(hint.constFirst()->text().contains(QStringLiteral("Sturmvogel")));
    QTRY_VERIFY(hint.constFirst()->isVisible() && hint.constFirst()->width() >= hint.constFirst()->sizeHint().width());
    if (qEnvironmentVariableIsSet("NOTEN_SCREENSHOT")) window.grab().save(qEnvironmentVariable("NOTEN_SCREENSHOT") + QStringLiteral(".vorschlag.png"));
    view->SetPage(2);
    window.suggestion()->actions().constFirst()->trigger();
    QTRY_VERIFY(window.suggestion()->isHidden());
    QCOMPARE(view->files(), suggested);
    QCOMPARE(view->page(), 2);
    player.SetTrack(Url(QStringLiteral("Fehlt.mp3")), QStringLiteral("Fehlt"));
    QTRY_VERIFY(!view->has_image());
    QVERIFY(window.suggestion()->isHidden());
    window.SetSheetDir(QString());
    player.SetTrack(Url(QStringLiteral("Sturmvogel.mp3")), QStringLiteral("Sturmvogel"));
    QTRY_COMPARE(view->files(), suggested);
    QVERIFY(window.suggestion()->isHidden());
    player.SetTrack(Url(QStringLiteral("Drei.mp3")), QStringLiteral("Drei"));
    QTRY_VERIFY(Message(window).contains(QStringLiteral("Keine Noten gefunden")));

    QVERIFY(bus.unregisterService(kService));
    QTRY_COMPARE(Message(window), QStringLiteral("Quavel läuft nicht."));
  }
};

QTEST_MAIN(NotenTest)
#include "noten_test.moc"
