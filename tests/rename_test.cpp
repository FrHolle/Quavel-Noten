// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include <sqlite3.h>

#include "renamedialog.h"
#include "sheetnamer.h"

class RenameTest : public QObject {
  Q_OBJECT

  QTemporaryDir dir_;

  QString Path(const QString &name) const { return dir_.filePath(name); }

  void Write(const QString &name, const QByteArray &data) {
    QVERIFY(QDir().mkpath(QFileInfo(Path(name)).absolutePath()));
    QFile file(Path(name));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
  }

  QByteArray Read(const QString &name) const {
    QFile file(Path(name));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  }

  void Pdf(const QString &name, const QStringList &lines) {
    QVERIFY(QDir().mkpath(QFileInfo(Path(name)).absolutePath()));
    QPdfWriter writer(Path(name));
    QPainter painter(&writer);
    painter.setFont(QFont(QStringLiteral("Sans"), 14));
    for (qsizetype i = 0; i < lines.count(); ++i) painter.drawText(500, 800 + static_cast<int>(i) * 500, lines.at(i));
  }

  static QTreeWidgetItem *Item(const RenameDialog &dialog, const QString &old_name) {
    const QList<QTreeWidgetItem*> items = dialog.list()->findItems(old_name, Qt::MatchExactly, 1);
    return items.isEmpty() ? nullptr : items.constFirst();
  }

 private Q_SLOTS:
  void initTestCase() {
    // Weder Bibliothek noch Papierkorb des Nutzers anfassen
    qputenv("XDG_DATA_HOME", Path(QStringLiteral("data")).toUtf8());
    QCOMPARE(LibraryPath(), Path(QStringLiteral("data/strawberry/strawberry/strawberry.db")));
    // Texterkennung nachstellen, das Ergebnis hängt sonst vom Rechner ab
    Write(QStringLiteral("bin/tesseract"), "#!/bin/sh\nif [ \"$1\" = --list-langs ]; then printf 'List:\\ndeu\\neng\\n'; exit 0; fi\nhead -c 8 | grep -q PNG || exit 1\ncat > /dev/null\nprintf '5\\t1\\t1\\t1\\t1\\t1\\t0\\t0\\t500\\t20\\t90\\tkleiner\\n5\\t1\\t1\\t1\\t1\\t2\\t0\\t0\\t500\\t20\\t90\\tHinweis\\n5\\t1\\t2\\t1\\t1\\t1\\t0\\t0\\t500\\t60\\t95\\tMöwenflug\\n5\\t1\\t2\\t1\\t1\\t2\\t0\\t0\\t500\\t60\\t10\\tQuatsch\\n'\n");
    QVERIFY(QFile::setPermissions(Path(QStringLiteral("bin/tesseract")), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    qputenv("PATH", Path(QStringLiteral("bin")).toUtf8() + ':' + qgetenv("PATH"));
    QVERIFY(HasOcr());

    QVERIFY(LibrarySongs(LibraryPath()).isEmpty());
    QVERIFY(QDir().mkpath(QFileInfo(LibraryPath()).absolutePath()));
    sqlite3 *db = nullptr;
    QCOMPARE(sqlite3_open(LibraryPath().toUtf8().constData(), &db), SQLITE_OK);
    QCOMPARE(sqlite3_exec(db, "CREATE TABLE songs(title TEXT, artist TEXT); INSERT INTO songs VALUES('Grüne Straße (Live)', 'Die Seebären'), ('Intro', 'Die Seebären'), ('Seebären', 'Die Seebären'), ('', 'x'), (NULL, NULL);", nullptr, nullptr, nullptr), SQLITE_OK);
    sqlite3_close(db);
    QCOMPARE(LibrarySongs(LibraryPath()).count(), 3);
  }

  void FromText_data() {
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("certain");
    const auto row = [](const char *text, const char *name, const bool certain) { QTest::newRow(text) << QString::fromUtf8(text) << QString::fromUtf8(name) << certain; };
    row("Trompete\nGRÜNE STRASSE\n1 2 3", "Grüne Straße", true);
    row("Grüne Strase\nDie Seebären", "Grüne Straße - Die Seebären", true);
    row("Die Seebären - Hafenlied", "Die Seebären - Hafenlied", false);
    row("Intro\nHafenlied", "Hafenlied", false);
    row("WORDS AND MUSIC:\nAM HAFEN WORDS AND MUSIC: KUNZ", "Am Hafen", false);
    row("Am D G\nC G\n| Hafenlied (a", "Hafenlied", false);
    row("Hafenlied Chords ver 1 ©\nKunz", "Hafenlied", false);
    row("Trompete und Klarinette 1\nHafenlied", "Hafenlied", false);
    row("07 Hafenlied", "Hafenlied", false);
    row("99 Hafenlieder", "99 Hafenlieder", false);
    row("Scanned with Irgendwas\nwww.example.org", "", false);
    row("", "", false);
  }

  void FromText() {
    QFETCH(QString, text);
    const NameProposal proposal = SheetNamer(LibrarySongs(LibraryPath())).FromText(text);
    QTEST(proposal.name, "name");
    QTEST(proposal.certain, "certain");
  }

  void Oversized() {
    QElapsedTimer timer;
    timer.start();
    const SheetNamer namer(QList<Song>(2000, Song{QStringLiteral("Grüne Straße am Hafen"), QStringLiteral("Die Seebären")}));
    namer.FromText(QStringLiteral("a b ( ").repeated(500000));
    QVERIFY(SafeName(QStringLiteral("ä(").repeated(4000000)).length() <= 200);
    QVERIFY2(timer.elapsed() < 10000, qPrintable(QString::number(timer.elapsed())));
  }

  void Names() {
    QCOMPARE(SafeName(QStringLiteral(" ../a/b: c?\n")), QStringLiteral("- a - b c"));
    QCOMPARE(SafeName(QStringLiteral("..")), QString());
    QCOMPARE(SafeName(QStringLiteral("CON")), QStringLiteral("CON_"));
    QVERIFY(SafeName(QString(500, QChar(0xE4))).toUtf8().size() <= 200);
    for (const char *name : {"IMG_20210304_112233", "Scan 0001", "0123456789abcdef0123456789abcdef", "20210304", "Noten 3", "score_0"}) QVERIFY2(IsMeaningless(QString::fromLatin1(name)), name);
    for (const char *name : {"Hafenlied", "Noten Hafenlied", "Etude 2"}) QVERIFY2(!IsMeaningless(QString::fromLatin1(name)), name);
    QVERIFY(MentionsSheet(QStringLiteral("Noten_Hafenlied")));
    QVERIFY(MentionsSheet(QStringLiteral("Hafenlied Gitarrennoten")));
    QVERIFY(!MentionsSheet(QStringLiteral("Schulnoten 2020")));
    QVERIFY(!MentionsSheet(QStringLiteral("Rechnung Gitarre")));
  }

  void Place() {
    Write(QStringLiteral("place/a.pdf"), "a");
    Write(QStringLiteral("place/Lied.pdf"), "alt");
    const QString place = Path(QStringLiteral("place"));
    QCOMPARE(PlaceFile(place + QStringLiteral("/a.pdf"), place, QStringLiteral("Lied"), false), place + QStringLiteral("/Lied (2).pdf"));
    QCOMPARE(Read(QStringLiteral("place/Lied.pdf")), QByteArray("alt"));
    QCOMPARE(PlaceFile(place + QStringLiteral("/Lied.pdf"), place, QStringLiteral("Lied"), false), place + QStringLiteral("/Lied.pdf"));
    QCOMPARE(PlaceFile(place + QStringLiteral("/Lied.pdf"), place, QStringLiteral("???"), false), QString());
    QCOMPARE(PlaceFile(place + QStringLiteral("/fehlt.pdf"), place, QStringLiteral("b"), true), QString());
    // Verknüpfungen ins Leere gelten als belegt, sonst entstünde die Datei außerhalb des Ordners.
    const QString outside = Path(QStringLiteral("aussen.pdf"));
    for (const bool copy : {true, false}) {
      const QString name = copy ? QStringLiteral("kopiert") : QStringLiteral("verschoben");
      QVERIFY(QFile::link(outside, place + QLatin1Char('/') + name + QStringLiteral(".pdf")));
      QCOMPARE(PlaceFile(place + QStringLiteral("/Lied.pdf"), place, name, copy), place + QLatin1Char('/') + name + QStringLiteral(" (2).pdf"));
      QVERIFY(!QFile::exists(outside));
    }
  }

  // Eine Notiz, die auf ein endloses Gerät zeigt, wird nicht gelesen.
  void EndlessNote() {
    const QString id(32, QLatin1Char('9'));
    Write(QStringLiteral("endlos/resources/%1.pdf").arg(id), "Inhalt");
    QVERIFY(QFile::link(QStringLiteral("/dev/zero"), Path(QStringLiteral("endlos/%1.md").arg(id))));
    QCOMPARE(JoplinTitle(Path(QStringLiteral("endlos/resources/%1.pdf").arg(id))), QString());
  }

  void Cancel() {
    const SheetNamer namer({{QStringLiteral("Grüne Straße"), QStringLiteral("Die Seebären")}});
    QVERIFY(namer.FromText(QStringLiteral("Grüne Straße")).certain);
    QVERIFY(!namer.FromText(QStringLiteral("Grüne Straße"), []() { return true; }).certain);
  }

  void Rename() {
    Pdf(QStringLiteral("noten/Scan 1.pdf"), {QStringLiteral("Grüne Straße"), QStringLiteral("Trompete in B, erste Stimme")});
    Pdf(QStringLiteral("noten/unter/Scan 2.pdf"), {QStringLiteral("Hafenlied"), QStringLiteral("für drei Stimmen und Klavier")});
    Pdf(QStringLiteral("noten/Schon gut.pdf"), {QStringLiteral("Etwas ganz anderes steht hier drin")});
    QImage image(40, 60, QImage::Format_RGB32);
    image.fill(Qt::white);
    QVERIFY(image.save(Path(QStringLiteral("noten/IMG_0001.png"))));
    Write(QStringLiteral("noten/Scan 3.pdf"), "kaputt");
    // Kein Bild trotz Endung, darf Tesseract nicht erreichen
    Write(QStringLiteral("noten/IMG_0002.png"), "<svg xmlns='http://www.w3.org/2000/svg'/>");

    QSettings settings(Path(QStringLiteral("test.ini")), QSettings::IniFormat);
    const QString old_path = Path(QStringLiteral("noten/Scan 1.pdf"));
    const QString new_path = Path(QStringLiteral("noten/Grüne Straße.pdf"));
    settings.setValue(QStringLiteral("assignments/x"), QStringList{old_path});
    settings.setValue(QStringLiteral("assignments/y"), QStringList{QStringLiteral("/anders.pdf")});

    RenameDialog dialog(settings, Path(QStringLiteral("noten")));
    dialog.show();
    QTRY_VERIFY_WITH_TIMEOUT(!dialog.scanning() && !dialog.list()->findItems(QStringLiteral("Scan 3.pdf"), Qt::MatchExactly, 1).isEmpty(), 20000);
    if (qEnvironmentVariableIsSet("NOTEN_SCREENSHOT")) dialog.grab().save(qEnvironmentVariable("NOTEN_SCREENSHOT") + QStringLiteral(".umbenennen.png"));
    QCOMPARE(dialog.list()->topLevelItemCount(), 5);
    QCOMPARE(Item(dialog, QStringLiteral("IMG_0002.png"))->text(0), QString());
    QVERIFY(!Item(dialog, QStringLiteral("Schon gut.pdf")));
    // Nur das bekannte Lied ist angekreuzt.
    QCOMPARE(Item(dialog, QStringLiteral("Scan 1.pdf"))->checkState(0), Qt::Checked);
    QCOMPARE(Item(dialog, QStringLiteral("Scan 2.pdf"))->text(0), QStringLiteral("Hafenlied"));
    QCOMPARE(Item(dialog, QStringLiteral("Scan 2.pdf"))->checkState(0), Qt::Unchecked);
    QCOMPARE(Item(dialog, QStringLiteral("IMG_0001.png"))->text(0), QStringLiteral("Möwenflug"));
    QCOMPARE(Item(dialog, QStringLiteral("Scan 3.pdf"))->text(0), QString());

    // Angekreuzt ohne Namen: nichts passiert
    Item(dialog, QStringLiteral("Scan 3.pdf"))->setCheckState(0, Qt::Checked);
    dialog.Apply();
    QVERIFY(QFile::exists(new_path));
    QVERIFY(!QFile::exists(old_path));
    QVERIFY(QFile::exists(Path(QStringLiteral("noten/unter/Scan 2.pdf"))));
    QVERIFY(QFile::exists(Path(QStringLiteral("noten/Scan 3.pdf"))));
    QCOMPARE(settings.value(QStringLiteral("assignments/x")).toStringList(), QStringList{new_path});
    QCOMPARE(settings.value(QStringLiteral("assignments/y")).toStringList(), QStringList{QStringLiteral("/anders.pdf")});
    QVERIFY(dialog.status().contains(QStringLiteral("1 fehlgeschlagen")));

    QVERIFY(dialog.can_undo());
    dialog.Undo();
    QVERIFY(QFile::exists(old_path));
    QVERIFY(!QFile::exists(new_path));
    QCOMPARE(settings.value(QStringLiteral("assignments/x")).toStringList(), QStringList{old_path});
    QVERIFY(!dialog.can_undo());
  }

  void Joplin() {
    const auto attachment = [this](const char digit, const QByteArray &title, const QByteArray &type) {
      const QByteArray id(32, digit);
      Write(QStringLiteral("export/%1.md").arg(QString::fromLatin1(id)), title + "\n\nid: " + id + "\nmime: application/pdf\ntype_: " + type);
      Write(QStringLiteral("export/resources/%1.pdf").arg(QString::fromLatin1(id)), "Inhalt");
    };
    attachment('a', "Noten Hafenlied.pdf.pdf", "4");
    attachment('b', "Rechnung Gitarre.pdf", "4");
    attachment('c', "Noten einer Notiz", "1");
    attachment('d', "Noten Hafenlied.pdf", "4");
    attachment('e', "Noten schon da.pdf", "4");
    Write(QStringLiteral("export/resources/%1.pdf").arg(QString(32, QLatin1Char('f'))), "ohne Angaben");
    Write(QStringLiteral("ziel/Noten schon da.pdf"), "Inhalt");
    // Verknüpfung nach außen
    Write(QStringLiteral("export/%1.md").arg(QString(32, QLatin1Char('0'))), "Noten geheim.pdf\n\nid: " + QByteArray(32, '0') + "\ntype_: 4");
    Write(QStringLiteral("geheim.txt"), "geheim");
    QVERIFY(QFile::link(Path(QStringLiteral("geheim.txt")), Path(QStringLiteral("export/resources/%1.pdf").arg(QString(32, QLatin1Char('0'))))));
    const QStringList before = QDir(Path(QStringLiteral("export/resources"))).entryList(QDir::Files);

    QSettings settings(Path(QStringLiteral("joplin.ini")), QSettings::IniFormat);
    RenameDialog dialog(settings, Path(QStringLiteral("ziel")));
    dialog.Scan(Path(QStringLiteral("export")));
    QTRY_VERIFY(!dialog.scanning() && dialog.list()->topLevelItemCount() > 0);
    QCOMPARE(dialog.list()->topLevelItemCount(), 1);
    dialog.Apply();
    QCOMPARE(Read(QStringLiteral("ziel/Noten Hafenlied.pdf")), QByteArray("Inhalt"));
    // Joplin selbst bleibt unverändert.
    QCOMPARE(QDir(Path(QStringLiteral("export/resources"))).entryList(QDir::Files), before);
    // Rückgängig nimmt nur die Kopie weg.
    dialog.Undo();
    QVERIFY(!QFile::exists(Path(QStringLiteral("ziel/Noten Hafenlied.pdf"))));
    QVERIFY(QFile::exists(Path(QStringLiteral("ziel/Noten schon da.pdf"))));
    QCOMPARE(QDir(Path(QStringLiteral("export/resources"))).entryList(QDir::Files), before);
    QTRY_VERIFY(!dialog.scanning() && dialog.list()->topLevelItemCount() == 1);
    dialog.Apply();
    // Auch direkt im Ordner der Anhänge wird nichts umbenannt.
    dialog.Scan(Path(QStringLiteral("export/resources")));
    QTRY_VERIFY(!dialog.scanning());
    QCOMPARE(dialog.list()->topLevelItemCount(), 0);
    // Ohne Notenordner gibt es kein Ziel.
    RenameDialog without(settings, QString());
    without.Scan(Path(QStringLiteral("export")));
    QVERIFY(!without.scanning());
    QVERIFY(without.status().contains(QStringLiteral("Notenordner")));
  }
};

QTEST_MAIN(RenameTest)
#include "rename_test.moc"
