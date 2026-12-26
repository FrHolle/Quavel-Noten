// SPDX-License-Identifier: GPL-3.0-or-later

#include "onlinesearch.h"

#include <algorithm>
#include <memory>

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrlQuery>

namespace {

constexpr int kTimeoutMs = 20000;
constexpr int kDownloadTimeoutMs = 120000;
constexpr qint64 kMaxAnswer = 4 << 20;
constexpr qint64 kMaxPdf = 80 << 20;
constexpr int kMaxHits = 30;
constexpr int kMaxText = 200;
// Eine präparierte Seite könnte sonst das Zerlegen lähmen.
constexpr int kMaxTables = 60;
constexpr int kMaxTable = 8000;

const QString kMutopiaHost = QStringLiteral("www.mutopiaproject.org");
const QString kImslpHost = QStringLiteral("imslp.org");
const QString kSongsterrHost = QStringLiteral("www.songsterr.com");

bool IsAllowed(const QUrl &url, const QString &host) {
  return url.isValid() && url.scheme() == QLatin1String("https") && url.host() == host && url.port() == -1 && url.userInfo().isEmpty();
}

// Text aus dem Netz: eine Zeile, begrenzt, ohne Steuerzeichen
QString Clean(const QString &text) {
  static const QRegularExpression kControl(QStringLiteral("\\p{C}"));
  return QString(text).replace(kControl, QStringLiteral(" ")).simplified().left(kMaxText);
}

QString PlainText(const QString &html) { return Clean(QTextDocumentFragment::fromHtml(html).toPlainText()); }

QList<OnlineHit> ParseMutopia(const QByteArray &data, bool &ok) {

  static const QRegularExpression kCell(QStringLiteral("<td[^>]*>(.*?)</td>"), QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression kLink(QStringLiteral("href=\"([^\"]+)\""), QRegularExpression::CaseInsensitiveOption);

  const QUrl base(QStringLiteral("https://%1/cgibin/make-table.cgi").arg(kMutopiaHost));
  const QString html = QString::fromUtf8(data);
  ok = html.contains(QLatin1String("outer-table"));

  QList<OnlineHit> hits;
  const QStringList tables = html.split(QStringLiteral("result-table"));
  for (qsizetype i = 1; i < std::min<qsizetype>(tables.count(), kMaxTables) && hits.count() < kMaxHits; ++i) {
    const QString table = tables.at(i).left(kMaxTable).section(QStringLiteral("</table>"), 0, 0);
    QStringList cells;
    for (auto it = kCell.globalMatch(table); it.hasNext();) cells << it.next().captured(1);
    if (cells.count() < 12) continue;

    OnlineHit hit{OnlineSource::Mutopia, PlainText(cells.at(0)), PlainText(cells.at(1)), PlainText(cells.at(4)), PlainText(cells.at(9)), {}, {}};
    const QString opus = PlainText(cells.at(2));
    if (!opus.isEmpty()) hit.title += QStringLiteral(", ") + opus;
    if (hit.person.startsWith(QLatin1String("by "))) hit.person.remove(0, 3);
    if (hit.instruments.startsWith(QLatin1String("for "))) hit.instruments.remove(0, 4);
    for (auto it = kLink.globalMatch(table); it.hasNext();) {
      const QUrl url = base.resolved(QUrl(QTextDocumentFragment::fromHtml(it.next().captured(1)).toPlainText()));
      if (!IsAllowed(url, kMutopiaHost)) continue;
      if (url.path().endsWith(QLatin1String("/piece-info.cgi"))) hit.page = url;
      // A4 vor dem amerikanischen Format
      else if (url.path().endsWith(QLatin1String(".pdf")) && (hit.pdf.isEmpty() || url.path().endsWith(QLatin1String("-a4.pdf")))) hit.pdf = url;
    }
    if (!hit.title.isEmpty() && !hit.page.isEmpty()) hits << hit;
  }
  return hits;

}

QList<OnlineHit> ParseImslp(const QByteArray &data, bool &ok) {

  static const QRegularExpression kPerson(QStringLiteral("^(.+) \\(([^()]+)\\)$"));

  const QJsonValue results = QJsonDocument::fromJson(data).object().value(QLatin1String("query")).toObject().value(QLatin1String("search"));
  ok = results.isArray();
  QList<OnlineHit> hits;
  const QJsonArray array = results.toArray();
  for (const QJsonValue &value : array) {
    if (hits.count() >= kMaxHits) break;
    const QString page = value.toObject().value(QLatin1String("title")).toString();
    if (page.isEmpty() || page.length() > kMaxText) continue;
    OnlineHit hit{OnlineSource::Imslp, Clean(page), {}, {}, {}, {}, {}};
    const QRegularExpressionMatch match = kPerson.match(hit.title);
    if (match.hasMatch()) {
      hit.title = match.captured(1);
      hit.person = match.captured(2);
    }
    hit.page = QUrl::fromEncoded("https://" + kImslpHost.toLatin1() + "/wiki/" + QUrl::toPercentEncoding(QString(page).replace(QLatin1Char(' '), QLatin1Char('_')), "(),"));
    if (IsAllowed(hit.page, kImslpHost)) hits << hit;
  }
  return hits;

}

// Schreibweise der Adressen nach der Beschreibung der Schnittstelle. Maßgeblich ist dort nur die Nummer.
QString Slug(const QString &text) {
  static const QRegularExpression kMarks(QStringLiteral("\\p{M}"));
  static const QRegularExpression kDashes(QStringLiteral("[\\s/-]+"));
  static const QRegularExpression kOther(QStringLiteral("[^a-z0-9_-]"));
  static const QRegularExpression kEdges(QStringLiteral("^-+|-+$"));
  QString slug = text.normalized(QString::NormalizationForm_D).toLower();
  slug.remove(kMarks).replace(kDashes, QStringLiteral("-")).remove(kOther).replace(kDashes, QStringLiteral("-")).remove(kEdges);
  if (slug.startsWith(QLatin1String("the-"))) slug.remove(0, 4);
  return slug;
}

QList<OnlineHit> ParseSongsterr(const QByteArray &data, bool &ok) {

  const QJsonValue records = QJsonDocument::fromJson(data).object().value(QLatin1String("records"));
  ok = records.isArray();
  QList<OnlineHit> hits;
  const QJsonArray array = records.toArray();
  for (const QJsonValue &value : array) {
    if (hits.count() >= kMaxHits) break;
    const QJsonObject record = value.toObject();
    const qint64 id = record.value(QLatin1String("songId")).toInteger();
    OnlineHit hit{OnlineSource::Songsterr, Clean(record.value(QLatin1String("title")).toString()), Clean(record.value(QLatin1String("artist")).toString()), {}, {}, {}, {}};
    if (id <= 0 || hit.title.isEmpty()) continue;
    QStringList instruments;
    const QJsonArray tracks = record.value(QLatin1String("tracks")).toArray();
    for (const QJsonValue &track : tracks) {
      const QString instrument = Clean(track.toObject().value(QLatin1String("instrument")).toString());
      if (!instrument.isEmpty() && !instruments.contains(instrument)) instruments << instrument;
    }
    if (record.value(QLatin1String("hasChords")).toBool()) instruments << QCoreApplication::translate("OnlineSearch", "Akkorde");
    hit.instruments = instruments.join(QStringLiteral(", ")).left(kMaxText);
    hit.page = QUrl(QStringLiteral("https://%1/a/wsa/%2-tab-s%3").arg(kSongsterrHost, Slug(hit.person + QLatin1Char('-') + hit.title), QString::number(id)));
    if (IsAllowed(hit.page, kSongsterrHost)) hits << hit;
  }
  return hits;

}

// Nur der Nachname, die Quellen schreiben Vornamen sehr verschieden.
QString LastName(const QString &person) {

  static const QRegularExpression kSeveral(QStringLiteral("\\s*[/;&]\\s*"));
  static const QRegularExpression kSuffix(QStringLiteral("\\s+(jr\\.?|sr\\.?|[IVX]+)$"), QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression kYears(QStringLiteral("\\s*\\(.*$"));
  QString name = person.left(kMaxText).section(kSeveral, 0, 0).remove(kYears).simplified();
  if (name.contains(QLatin1Char(','))) return name.section(QLatin1Char(','), 0, 0).trimmed();
  return name.remove(kSuffix).section(QLatin1Char(' '), -1);

}

QUrl SearchUrl(const OnlineSource source, const QString &text) {

  QUrl url;
  QUrlQuery query;
  // Kodiert auch "+", das sonst als Leerzeichen ankäme.
  const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(text));
  switch (source) {
    case OnlineSource::Mutopia:
      url = QUrl(QStringLiteral("https://%1/cgibin/make-table.cgi").arg(kMutopiaHost));
      query.addQueryItem(QStringLiteral("searchingfor"), encoded);
      break;
    case OnlineSource::Imslp:
      url = QUrl(QStringLiteral("https://%1/api.php").arg(kImslpHost));
      query.addQueryItem(QStringLiteral("action"), QStringLiteral("query"));
      query.addQueryItem(QStringLiteral("list"), QStringLiteral("search"));
      query.addQueryItem(QStringLiteral("srnamespace"), QStringLiteral("0"));
      query.addQueryItem(QStringLiteral("srlimit"), QStringLiteral("20"));
      query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
      query.addQueryItem(QStringLiteral("srsearch"), encoded);
      break;
    case OnlineSource::Songsterr:
      url = QUrl(QStringLiteral("https://%1/api/search").arg(kSongsterrHost));
      query.addQueryItem(QStringLiteral("size"), QStringLiteral("20"));
      query.addQueryItem(QStringLiteral("pattern"), encoded);
      break;
  }
  url.setQuery(query);
  return url;

}

}  // namespace

QString SourceName(const OnlineSource source) {
  switch (source) {
    case OnlineSource::Mutopia: return QStringLiteral("Mutopia");
    case OnlineSource::Imslp: return QStringLiteral("IMSLP");
    case OnlineSource::Songsterr: return QStringLiteral("Songsterr");
  }
  return QString();
}

QString SearchTitle(const QString &title) {

  static const QRegularExpression kVersion(QStringLiteral("\\s*[(\\[][^)\\]]*\\b(remaster(ed)?|live|version|edit|mix|remix|mono|stereo|feat\\.?|ft\\.?|bonus|demo|explicit)\\b[^)\\]]*[)\\]]"), QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression kDashVersion(QStringLiteral("\\s+[-–]\\s+[^-–]*\\b(remaster(ed)?|live|version|edit|mix|remix|mono|stereo)\\b[^-–]*$"), QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression kMovement(QStringLiteral("\\s*[:,–-]\\s*[IVX]+\\.\\s.*$"));
  const QString result = title.left(kMaxText).remove(kVersion).remove(kDashVersion).remove(kMovement).simplified();
  return result.isEmpty() ? title.left(kMaxText).simplified() : result;

}

QString SearchText(const OnlineSource source, const OnlineQuery &query) {

  // Die Sammlungen freier Noten kennen Komponisten, die Tabs dagegen Interpreten.
  const QString person = source == OnlineSource::Songsterr ? query.artist : LastName(query.composer.isEmpty() ? query.artist : query.composer);
  QString text = (query.title + QLatin1Char(' ') + person).simplified().left(kMaxText);
  if (source == OnlineSource::Mutopia) {
    // Findet dort nur Schreibweisen ohne Akzente, "fur elise" statt "für elise".
    static const QRegularExpression kMarks(QStringLiteral("\\p{M}"));
    text = text.normalized(QString::NormalizationForm_D).remove(kMarks).replace(QStringLiteral("ß"), QStringLiteral("ss"));
  }
  return text;

}

QList<OnlineHit> ParseHits(const OnlineSource source, const QByteArray &data, bool &ok) {
  switch (source) {
    case OnlineSource::Mutopia: return ParseMutopia(data, ok);
    case OnlineSource::Imslp: return ParseImslp(data, ok);
    case OnlineSource::Songsterr: return ParseSongsterr(data, ok);
  }
  ok = false;
  return {};
}

OnlineSearch::OnlineSearch(QNetworkAccessManager *network, QObject *parent) : QObject(parent), network_(network) {
  for (const OnlineSource source : kOnlineSources) {
    QTimer &timer = queues_[static_cast<int>(source)].timer;
    timer.setSingleShot(true);
    // Der ungenaue Zeitgeber darf früher auslösen, die Pause wäre dann zu kurz.
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this, source]() { Next(source); });
  }
}

OnlineSearch::~OnlineSearch() {
  CancelSearches();
  if (download_) {
    download_->disconnect(this);
    download_->abort();
    download_->deleteLater();
  }
}

void OnlineSearch::CancelSearches() {
  for (Queue &queue : queues_) {
    queue.jobs.clear();
    if (!queue.reply) continue;
    queue.reply->disconnect(this);
    queue.reply->abort();
    queue.reply->deleteLater();
    queue.reply = nullptr;
    // Auch nach einem Abbruch bleibt die Pause bis zur nächsten Anfrage.
    queue.timer.start(delay_);
  }
}

void OnlineSearch::Search(const int id, const OnlineSource source, const OnlineQuery &query) {
  Queue &queue = queues_[static_cast<int>(source)];
  queue.jobs << Job{id, SearchText(source, query)};
  if (!queue.reply && !queue.timer.isActive()) queue.timer.start(0);
}

void OnlineSearch::Next(const OnlineSource source) {

  Queue &queue = queues_[static_cast<int>(source)];
  if (queue.reply || queue.jobs.isEmpty()) return;
  const Job job = queue.jobs.takeFirst();
  queue.reply = Get(SearchUrl(source, job.text), kMaxAnswer, [this, source, job](const QByteArray &data, const QString &error) {
    Queue &finished = queues_[static_cast<int>(source)];
    finished.reply = nullptr;
    finished.timer.start(delay_);
    bool ok = error.isEmpty();
    const QList<OnlineHit> hits = ok ? ParseHits(source, data, ok) : QList<OnlineHit>();
    Q_EMIT Found(job.id, source, hits, !error.isEmpty() ? error : ok ? QString() : tr("Die Antwort war nicht lesbar."));
  });

}

void OnlineSearch::Download(const QUrl &url) {

  if (download_) {
    download_->disconnect(this);
    download_->abort();
    download_->deleteLater();
    download_ = nullptr;
  }
  if (!IsAllowed(url, kMutopiaHost)) {
    Q_EMIT Downloaded(url, {}, tr("Diese Adresse wird nicht geladen."));
    return;
  }
  download_ = Get(url, kMaxPdf, [this, url](const QByteArray &data, const QString &error) {
    download_ = nullptr;
    if (!error.isEmpty()) Q_EMIT Downloaded(url, {}, error);
    else if (!data.startsWith("%PDF-")) Q_EMIT Downloaded(url, {}, tr("Die Datei ist kein PDF."));
    else Q_EMIT Downloaded(url, data, {});
  });

}

QNetworkReply *OnlineSearch::Get(const QUrl &url, const qint64 max_size, const std::function<void(const QByteArray &, const QString &)> &done) {

  QNetworkRequest request(url);
  // Nur Programm und Version, keine Angaben zu System, Sprache oder Nutzer
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QuavelNoten/%1").arg(QCoreApplication::applicationVersion()));
  request.setRawHeader("Accept-Language", "*");
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
  request.setMaximumRedirectsAllowed(3);

  QNetworkReply *reply = network_->get(request);
  // Begrenzt die Gesamtdauer. Die Grenze von Qt selbst beginnt mit jedem empfangenen Byte neu.
  auto *timer = new QTimer(reply);
  timer->setSingleShot(true);
  connect(timer, &QTimer::timeout, reply, &QNetworkReply::abort);
  timer->start(max_size == kMaxPdf ? kDownloadTimeoutMs : kTimeoutMs);

  const auto data = std::make_shared<QByteArray>();
  connect(reply, &QNetworkReply::readyRead, this, [reply, data, max_size]() {
    *data += reply->read(max_size + 1 - data->size());
    if (data->size() > max_size) reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [reply, data, max_size, done]() {
    reply->deleteLater();
    if (reply->error() == QNetworkReply::NoError) *data += reply->read(max_size + 1 - data->size());
    QString error;
    if (data->size() > max_size) error = tr("Die Antwort ist zu groß.");
    else if (reply->error() == QNetworkReply::OperationCanceledError) error = tr("Zeit überschritten.");
    else if (reply->error() != QNetworkReply::NoError) error = tr("Nicht erreichbar.");
    done(*data, error);
  });
  return reply;

}
