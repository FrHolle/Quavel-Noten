// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPdfWriter>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <QUrlQuery>

#include <sqlite3.h>

#include "onlinedialog.h"
#include "onlinesearch.h"
#include "sheetview.h"
#include "songlist.h"

namespace {

const QByteArray kMutopia =
    "<table class=\"outer-table\"><tr><td><table class=\"table-bordered result-table\">\n"
    "<tr><td>F&uuml;r <b>Elise</b></td><td>by L. V. Beethoven (1770–1827)</td><td>WoO 59</td><td>&nbsp;</td></tr><tr>\n"
    "<td>for Piano</td><td>1810</td><td>Classical</td><td></td></tr><tr>\n"
    "<td>Breitkopf</td><td><a href=\"../legal.html#publicdomain\">Public Domain</a></td><td><a href=\"piece-info.cgi?id=931\">More Information</a></td><td>2015/08/18</td></tr><tr>\n"
    "<td><a href=\"https://www.mutopiaproject.org/ftp/a/a-let.pdf\">Letter</a></td><td><a href=\"https://www.mutopiaproject.org/ftp/a/a-a4.pdf\">A4</a></td>\n"
    "<td><a href=\"https://example.org/ftp/b-a4.pdf\">fremd</a></td><td><a href=\"http://www.mutopiaproject.org/ftp/c-a4.pdf\">unverschlüsselt</a></td></tr></table></td></tr></table>";
const QByteArray kImslp = R"J({"query":{"search":[{"ns":0,"title":"Für Elise, WoO 59 (Beethoven, Ludwig van)"},{"ns":0,"title":"Ohne Klammer?/../x"}]}})J";
const QByteArray kSongsterr = R"J({"records":[{"songId":1664,"artist":"The Änonymous","title":"Green / Sleeves!","hasChords":true,"tracks":[{"instrument":"Guitar"},{"instrument":"Guitar"},{"instrument":"Bass"}]},{"songId":0,"title":"x"}]})J";

struct Answer {
  QByteArray data;
  QNetworkReply::NetworkError error = QNetworkReply::NoError;
};

class FakeReply : public QNetworkReply {
 public:
  FakeReply(const QNetworkRequest &request, const Answer &answer, QObject *parent) : QNetworkReply(parent), data_(answer.data) {
    setRequest(request);
    setUrl(request.url());
    open(QIODevice::ReadOnly);
    QTimer::singleShot(0, this, [this, answer]() {
      if (isFinished()) return;
      if (answer.error != NoError) setError(answer.error, QStringLiteral("Fehler"));
      else Q_EMIT readyRead();
      if (isFinished()) return;
      setFinished(true);
      Q_EMIT finished();
    });
  }
  void abort() override {
    if (isFinished()) return;
    setError(OperationCanceledError, QStringLiteral("Abbruch"));
    setFinished(true);
    Q_EMIT finished();
  }
  qint64 bytesAvailable() const override { return data_.size() - position_ + QNetworkReply::bytesAvailable(); }

 protected:
  qint64 readData(char *data, const qint64 max) override {
    const qint64 size = qMin(max, data_.size() - position_);
    memcpy(data, data_.constData() + position_, static_cast<size_t>(size));
    position_ += size;
    return size;
  }

 private:
  QByteArray data_;
  qint64 position_ = 0;
};

// Antwortet statt des Internets. Im Test geht keine Anfrage nach draußen.
class FakeNetwork : public QNetworkAccessManager {
 public:
  QList<QNetworkRequest> requests;
  QList<qint64> times;
  QHash<QString, Answer> answers;  // Nach Endung des Pfads

 protected:
  QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
    requests << request;
    times << QDateTime::currentMSecsSinceEpoch();
    for (auto it = answers.begin(); it != answers.end(); ++it) {
      if (request.url().path().endsWith(it.key())) return new FakeReply(request, it.value(), this);
    }
    return new FakeReply(request, {{}, QNetworkReply::ContentNotFoundError}, this);
  }
};

}  // namespace

class OnlineTest : public QObject {
  Q_OBJECT

  QByteArray Pdf() {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.pdf"));
    {
      QPdfWriter writer(path);
      QPainter painter(&writer);
      painter.drawText(500, 500, QStringLiteral("Noten"));
    }
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  }

  void Fill(FakeNetwork &network) {
    network.answers = {{QStringLiteral("make-table.cgi"), {kMutopia}}, {QStringLiteral("api.php"), {kImslp}}, {QStringLiteral("/api/search"), {kSongsterr}}, {QStringLiteral(".pdf"), {Pdf()}}};
  }

 private Q_SLOTS:
  void Parses() {
    bool ok = false;
    QList<OnlineHit> hits = ParseHits(OnlineSource::Mutopia, kMutopia, ok);
    QVERIFY(ok);
    QCOMPARE(hits.count(), 1);
    QCOMPARE(hits.first().title, QStringLiteral("Für Elise, WoO 59"));
    QCOMPARE(hits.first().person, QStringLiteral("L. V. Beethoven (1770–1827)"));
    QCOMPARE(hits.first().instruments, QStringLiteral("Piano"));
    QCOMPARE(hits.first().license, QStringLiteral("Public Domain"));
    QCOMPARE(hits.first().page, QUrl(QStringLiteral("https://www.mutopiaproject.org/cgibin/piece-info.cgi?id=931")));
    QCOMPARE(hits.first().pdf, QUrl(QStringLiteral("https://www.mutopiaproject.org/ftp/a/a-a4.pdf")));

    hits = ParseHits(OnlineSource::Imslp, kImslp, ok);
    QVERIFY(ok);
    QCOMPARE(hits.count(), 2);
    QCOMPARE(hits.first().title, QStringLiteral("Für Elise, WoO 59"));
    QCOMPARE(hits.first().person, QStringLiteral("Beethoven, Ludwig van"));
    QCOMPARE(hits.first().page.toEncoded(), QByteArray("https://imslp.org/wiki/F%C3%BCr_Elise,_WoO_59_(Beethoven,_Ludwig_van)"));
    QVERIFY(hits.first().pdf.isEmpty());
    QVERIFY(hits.at(1).page.toEncoded().startsWith("https://imslp.org/wiki/Ohne_Klammer%3F%2F"));

    hits = ParseHits(OnlineSource::Songsterr, kSongsterr, ok);
    QVERIFY(ok);
    QCOMPARE(hits.count(), 1);
    QCOMPARE(hits.first().instruments, QStringLiteral("Guitar, Bass, Akkorde"));
    QCOMPARE(hits.first().page, QUrl(QStringLiteral("https://www.songsterr.com/a/wsa/anonymous-green-sleeves-tab-s1664")));
    QVERIFY(hits.first().pdf.isEmpty());
  }

  void RejectsUnknownAnswers() {
    for (const OnlineSource source : kOnlineSources) {
      for (const QByteArray &data : {QByteArray(), QByteArray("<html>Bitte warten</html>"), QByteArray("{\"error\":{}}"), QByteArray(5000, '<')}) {
        bool ok = true;
        QVERIFY(ParseHits(source, data, ok).isEmpty());
        QVERIFY(!ok);
      }
    }
  }

  void Oversized() {
    QElapsedTimer timer;
    timer.start();
    bool ok = false;
    ParseHits(OnlineSource::Mutopia, "outer-table" + QByteArray("result-table" + QByteArray("<td>").repeated(5000)).repeated(200), ok);
    ParseHits(OnlineSource::Mutopia, "outer-table result-table" + QByteArray("<td href=\"").repeated(400000), ok);
    ParseHits(OnlineSource::Imslp, QByteArray("[").repeated(4000000), ok);
    SearchTitle(QStringLiteral("( - live [").repeated(400000));
    SearchText(OnlineSource::Mutopia, {QStringLiteral("a ").repeated(400000), QStringLiteral("I ,").repeated(400000), {}});
    QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
  }

  void SearchTexts() {
    QCOMPARE(SearchTitle(QStringLiteral("Greensleeves (Remastered 2009)")), QStringLiteral("Greensleeves"));
    QCOMPARE(SearchTitle(QStringLiteral("Greensleeves - Live at Home")), QStringLiteral("Greensleeves"));
    QCOMPARE(SearchTitle(QStringLiteral("Sonata No. 14, Op. 27 No. 2: I. Adagio sostenuto")), QStringLiteral("Sonata No. 14, Op. 27 No. 2"));
    QCOMPARE(SearchTitle(QStringLiteral("Lied (An die Freude)")), QStringLiteral("Lied (An die Freude)"));
    QCOMPARE(SearchTitle(QStringLiteral("(Live)")), QStringLiteral("(Live)"));

    const OnlineQuery query{QStringLiteral("Für Elise"), QStringLiteral("Eine Pianistin"), QStringLiteral("Ludwig van Beethoven (1770-1827)")};
    QCOMPARE(SearchText(OnlineSource::Mutopia, query), QStringLiteral("Fur Elise Beethoven"));
    QCOMPARE(SearchText(OnlineSource::Imslp, query), QStringLiteral("Für Elise Beethoven"));
    QCOMPARE(SearchText(OnlineSource::Songsterr, query), QStringLiteral("Für Elise Eine Pianistin"));
    QCOMPARE(SearchText(OnlineSource::Imslp, {QStringLiteral("a"), QStringLiteral("Bach, Johann Sebastian"), {}}), QStringLiteral("a Bach"));
    QCOMPARE(SearchText(OnlineSource::Imslp, {QStringLiteral("a"), {}, QStringLiteral("Johann Strauss II")}), QStringLiteral("a Strauss"));
  }

  void RequestsAreSparse() {
    FakeNetwork network;
    Fill(network);
    OnlineSearch search(&network);
    search.set_delay(300);
    QSignalSpy spy(&search, &OnlineSearch::Found);
    search.Search(0, OnlineSource::Imslp, {QStringLiteral("A+B & C"), QStringLiteral("D"), {}});
    search.Search(1, OnlineSource::Imslp, {QStringLiteral("E"), {}, {}});
    QTRY_COMPARE(spy.count(), 2);
    QCOMPARE(network.requests.count(), 2);
    QVERIFY(network.times.at(1) - network.times.at(0) >= 290);
    const QNetworkRequest &request = network.requests.first();
    QCOMPARE(QUrlQuery(request.url()).queryItemValue(QStringLiteral("srsearch"), QUrl::FullyDecoded), QStringLiteral("A+B & C D"));
    QVERIFY(request.url().toEncoded().contains("A%2BB%20%26%20C"));
    QCOMPARE(request.header(QNetworkRequest::UserAgentHeader).toString(), QStringLiteral("QuavelNoten/"));
    QCOMPARE(request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(), static_cast<int>(QNetworkRequest::Manual));
    search.Search(2, OnlineSource::Imslp, {QStringLiteral("F"), {}, {}});
    search.CancelSearches();
    QTest::qWait(400);
    QCOMPARE(spy.count(), 2);
  }

  void Downloads() {
    FakeNetwork network;
    Fill(network);
    OnlineSearch search(&network);
    QSignalSpy spy(&search, &OnlineSearch::Downloaded);
    for (const char *url : {"http://www.mutopiaproject.org/a.pdf", "https://example.org/a.pdf", "https://www.mutopiaproject.org.example.org/a.pdf", "https://x@www.mutopiaproject.org/a.pdf", "file:///etc/hostname"}) {
      search.Download(QUrl(QString::fromLatin1(url)));
      QCOMPARE(spy.count(), 1);
      QVERIFY(!spy.takeFirst().at(2).toString().isEmpty());
    }
    QVERIFY(network.requests.isEmpty());

    const QUrl good(QStringLiteral("https://www.mutopiaproject.org/a.pdf"));
    search.Download(good);
    QTRY_COMPARE(spy.count(), 1);
    QVERIFY(spy.takeFirst().at(1).toByteArray().startsWith("%PDF-"));
    network.answers[QStringLiteral(".pdf")] = {"<html>"};
    search.Download(good);
    QTRY_COMPARE(spy.count(), 1);
    QVERIFY(spy.first().at(1).toByteArray().isEmpty());
    QVERIFY(!spy.takeFirst().at(2).toString().isEmpty());
    network.answers[QStringLiteral(".pdf")] = {QByteArray("%PDF-") + QByteArray(81 << 20, 'x')};
    search.Download(good);
    QTRY_COMPARE(spy.count(), 1);
    QCOMPARE(spy.first().at(2).toString(), QStringLiteral("Die Antwort ist zu groß."));
  }

  void ReadsLibrary() {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("test.db"));
    sqlite3 *db = nullptr;
    QCOMPARE(sqlite3_open(path.toUtf8().constData(), &db), SQLITE_OK);
    const QUrl song = QUrl::fromLocalFile(QStringLiteral("/m/100% #1 [ä].mp3"));
    const QByteArray sql = "CREATE TABLE songs (title TEXT, artist TEXT, composer TEXT, album TEXT, disc INT, track INT, url TEXT, unavailable INT);"
                           "INSERT INTO songs VALUES ('Eins','B','K','',1,1,'" + song.toEncoded() + "',0),('Zwei','A',NULL,'',1,1,'file:///m/2.mp3',0),('Weg','A','','',1,1,'file:///m/3.mp3',1),('Strom','A','','',1,1,'https://a/b',0);";
    QCOMPARE(sqlite3_exec(db, sql.constData(), nullptr, nullptr, nullptr), SQLITE_OK);
    sqlite3_close(db);

    const QList<LibrarySong> songs = ReadLibrary(path);
    QCOMPARE(songs.count(), 2);
    QCOMPARE(songs.at(0).title, QStringLiteral("Zwei"));
    QCOMPARE(songs.at(1).composer, QStringLiteral("K"));
    // Dieselbe Adresse wie über MPRIS, dort steht QUrl::toString().
    QCOMPARE(songs.at(1).url.toEncoded(), QUrl(song.toString()).toEncoded());
    QCOMPARE(songs.at(1).url.toLocalFile(), song.toLocalFile());
    QVERIFY(ReadLibrary(dir.filePath(QStringLiteral("fehlt.db"))).isEmpty());
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("fehlt.db"))));
  }

  // Songsterr wird erst gefragt, wenn die Quelle angekreuzt ist.
  void SongsterrIsOptional() {
    QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("a.ini")), QSettings::IniFormat);
    FakeNetwork network;
    Fill(network);
    const auto search = [&]() {
      network.requests.clear();
      OnlineDialog dialog(settings, dir.path(), QString(), &network);
      dialog.search()->set_delay(10);
      dialog.AddSongs({LibrarySong{QUrl(QStringLiteral("file:///b.mp3")), QStringLiteral("Lied"), {}, {}}});
      dialog.Search();
      QTest::qWait(300);
      return std::count_if(network.requests.cbegin(), network.requests.cend(), [](const QNetworkRequest &request) { return request.url().host() == QLatin1String("www.songsterr.com"); });
    };
    QCOMPARE(search(), 0);
    QCOMPARE(network.requests.count(), 2);
    settings.setValue(QStringLiteral("online_sources/Songsterr"), true);
    QCOMPARE(search(), 1);
  }

  void SearchesAndAccepts() {
    QTemporaryDir dir;
    QDir(dir.path()).mkdir(QStringLiteral("noten"));
    const QString sheet_dir = dir.filePath(QStringLiteral("noten"));
    QSettings settings(dir.filePath(QStringLiteral("a.ini")), QSettings::IniFormat);
    FakeNetwork network;
    settings.setValue(QStringLiteral("online_sources/Songsterr"), true);
    Fill(network);
    OnlineDialog dialog(settings, sheet_dir, QString(), &network);
    dialog.search()->set_delay(10);
    dialog.show();
    QFile song(dir.filePath(QStringLiteral("01 - Beethoven - Für Elise.mp3")));
    QVERIFY(song.open(QIODevice::WriteOnly));
    const QUrl url = PlayerUrl(QUrl::fromLocalFile(song.fileName()));
    dialog.AddFiles({url, url, QUrl(QStringLiteral("file:///gibt/es/nicht.mp3"))});
    QCOMPARE(dialog.songs()->count(), 1);
    dialog.AddSongs({LibrarySong{QUrl(QStringLiteral("file:///b.mp3")), QStringLiteral("Zweites"), {}, {}}});
    QCOMPARE(dialog.songs()->count(), 2);

    // Ohne Klick auf Suchen geht nichts hinaus.
    QTest::qWait(100);
    QVERIFY(network.requests.isEmpty());

    // Erst nur das ausgewählte Lied, die übrige Liste bleibt hier.
    dialog.Search();
    dialog.Search();
    QTRY_COMPARE(dialog.hits()->topLevelItemCount(), 4);
    QTest::qWait(100);
    QCOMPARE(network.requests.count(), 3);
    for (const QNetworkRequest &request : std::as_const(network.requests)) QVERIFY(!request.url().toString().contains(QStringLiteral("Zweites")));

    dialog.SearchAll();
    dialog.SearchAll();
    QTRY_COMPARE(dialog.hits()->topLevelItemCount(), 4);
    QTRY_VERIFY(dialog.songs()->item(1)->text().contains(QStringLiteral("4 Treffer")));
    QCOMPARE(network.requests.count(), 6);
    for (const QNetworkRequest &request : std::as_const(network.requests)) QVERIFY(!request.url().toString().contains(QStringLiteral("mp3")));

    QSignalSpy added(&dialog, &OnlineDialog::SheetsAdded);
    dialog.hits()->setCurrentItem(dialog.hits()->topLevelItem(0));
    dialog.Preview();
    QTRY_VERIFY(dialog.view()->has_image());
    QCOMPARE(added.count(), 0);
    QVERIFY(QDir(sheet_dir).isEmpty());
    dialog.Accept();
    dialog.Accept();
    QCOMPARE(added.count(), 1);
    QCOMPARE(added.first().at(0).toUrl(), url);
    const QStringList files = added.first().at(1).toStringList();
    QCOMPARE(files, QStringList{sheet_dir + QStringLiteral("/Beethoven - Für Elise.pdf")});
    QCOMPARE(network.requests.count(), 7);

    // Treffer ohne freie Datei werden nie geladen.
    dialog.hits()->setCurrentItem(dialog.hits()->topLevelItem(1));
    dialog.Accept();
    QCOMPARE(network.requests.count(), 7);

    // Aus dem Browser: kopieren, vorhandene Dateien nicht überschreiben
    QFile loaded(dir.filePath(QStringLiteral("Beethoven - Für Elise.pdf")));
    QVERIFY(loaded.open(QIODevice::WriteOnly));
    loaded.write("anders");
    loaded.close();
    dialog.AddLocalFiles({loaded.fileName()});
    QCOMPARE(added.count(), 2);
    QCOMPARE(added.at(1).at(1).toStringList(), QStringList{sheet_dir + QStringLiteral("/Beethoven - Für Elise (2).pdf")});
    dialog.AddLocalFiles(files);
    QCOMPARE(added.at(2).at(1).toStringList(), files);
    QCOMPARE(QDir(sheet_dir).entryList(QDir::Files).count(), 2);
  }

  // Titel, Interpret und Komponist lassen sich auch ohne Lied in der Liste eintippen.
  void SearchesTypedText() {
    QTemporaryDir dir;
    QDir(dir.path()).mkdir(QStringLiteral("noten"));
    const QString sheet_dir = dir.filePath(QStringLiteral("noten"));
    QSettings settings(dir.filePath(QStringLiteral("a.ini")), QSettings::IniFormat);
    FakeNetwork network;
    Fill(network);
    OnlineDialog dialog(settings, sheet_dir, QString(), &network);
    dialog.search()->set_delay(10);
    dialog.show();
    QTest::keyClicks(dialog.composer(), QStringLiteral("Bach"));
    QTest::keyClicks(dialog.title(), QStringLiteral("Elise"));
    QTest::keyClicks(dialog.artist(), QStringLiteral("Beispiel"));
    QCOMPARE(dialog.composer()->text(), QStringLiteral("Bach"));
    QCOMPARE(dialog.title()->text(), QStringLiteral("Elise"));
    QCOMPARE(dialog.artist()->text(), QStringLiteral("Beispiel"));
    QCOMPARE(dialog.songs()->count(), 1);
    QCOMPARE(dialog.songs()->currentRow(), 0);
    QCOMPARE(dialog.songs()->item(0)->text(), QStringLiteral("Beispiel – Elise"));
    QVERIFY(network.requests.isEmpty());

    QTest::keyClick(dialog.title(), Qt::Key_Return);
    QTRY_VERIFY(dialog.hits()->topLevelItemCount() > 0);
    QSignalSpy added(&dialog, &OnlineDialog::SheetsAdded);
    dialog.hits()->setCurrentItem(dialog.hits()->topLevelItem(0));
    dialog.Accept();
    QTRY_VERIFY(QFile::exists(sheet_dir + QStringLiteral("/Beispiel - Elise.pdf")));
    // Ohne Lied gibt es nichts zuzuordnen.
    QCOMPARE(added.count(), 0);
  }

  void ShowsErrors() {
    QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("a.ini")), QSettings::IniFormat);
    FakeNetwork network;
    OnlineDialog dialog(settings, dir.path(), QString(), &network);
    dialog.AddSongs({LibrarySong{QUrl(QStringLiteral("file:///b.mp3")), QStringLiteral("<b>Eins</b>"), {}, {}}});
    dialog.Search();
    QTRY_VERIFY(dialog.songs()->item(0)->text().contains(QStringLiteral("0 Treffer")));
    // Beim Schließen während der Suche darf nichts nachlaufen.
    dialog.AddSongs({LibrarySong{QUrl(QStringLiteral("file:///c.mp3")), QStringLiteral("Zwei"), {}, {}}});
    dialog.Search();
  }

  // Nur auf Wunsch: Bild des Fensters
  void Screenshot() {
    const QString target = qEnvironmentVariable("NOTEN_BILD");
    if (target.isEmpty()) QSKIP("Ohne NOTEN_BILD kein Bild");
    QTemporaryDir dir;
    QSettings settings(dir.filePath(QStringLiteral("a.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("online_sources/Songsterr"), true);
    FakeNetwork network;
    Fill(network);
    OnlineDialog dialog(settings, dir.path(), QString(), &network);
    dialog.show();
    dialog.AddSongs({LibrarySong{QUrl(QStringLiteral("file:///b.mp3")), QStringLiteral("Für Elise"), QStringLiteral("Beispiel"), QStringLiteral("Ludwig van Beethoven")}, LibrarySong{QUrl(QStringLiteral("file:///c.mp3")), QStringLiteral("Greensleeves"), {}, {}}});
    dialog.search()->set_delay(10);
    dialog.Search();
    QTRY_COMPARE(dialog.hits()->topLevelItemCount(), 4);
    dialog.hits()->setCurrentItem(dialog.hits()->topLevelItem(0));
    dialog.Preview();
    QTRY_VERIFY(dialog.view()->has_image());
    QVERIFY(dialog.grab().save(target));
  }
};

QTEST_MAIN(OnlineTest)
#include "online_test.moc"
