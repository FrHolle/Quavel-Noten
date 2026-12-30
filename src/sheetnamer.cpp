// SPDX-License-Identifier: GPL-3.0-or-later

#include "sheetnamer.h"

#include <algorithm>
#include <utility>

#include <sqlite3.h>
#ifdef Q_OS_UNIX
#include <sys/resource.h>
#endif

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include "namematch.h"
#include "pageimage.h"
#include "sheetfinder.h"

namespace {

constexpr int kTimeout = 30000;
constexpr int kMinLetters = 25;  // Weniger Text auf einer PDF-Seite stammt vom Scanner, nicht vom Notenblatt.
constexpr int kMaxOutput = 1 << 20;
constexpr int kMaxImage = 64 << 20;
constexpr int kMaxNote = 8 << 20;
constexpr int kOcrWidth = 2000;
constexpr double kOcrPart = 0.4;  // Der Titel steht oben. Weniger Fläche geht schneller und liefert weniger Falsches.
constexpr int kMaxLines = 12;
constexpr int kMaxLength = 200;  // Zeichen je Zeile oder Titel, präparierte Dateien könnten sonst das Vergleichen lähmen
constexpr unsigned long kMaxMemory = 1'500'000'000;

QString Program(const QString &name) {
  // Im AppImage liegen die Poppler-Programme neben dem eigenen.
  const QString bundled = QStandardPaths::findExecutable(name, {QCoreApplication::applicationDirPath()});
  return bundled.isEmpty() ? QStandardPaths::findExecutable(name) : bundled;
}

QByteArray Run(const QString &program, const QStringList &arguments, const QByteArray &input, const int max_output, const std::function<bool()> &canceled) {

  const QString path = Program(program);
  if (path.isEmpty()) return QByteArray();
  QProcess process;
  process.setStandardErrorFile(QProcess::nullDevice());
  // Tesseract verteilt sich sonst auf alle Kerne und zählt damit schneller gegen die CPU-Grenze.
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("OMP_THREAD_LIMIT"), QStringLiteral("1"));
  process.setProcessEnvironment(environment);
#ifdef Q_OS_UNIX
  // Dieselben Grenzen wie beim Anzeigen: Eine präparierte Datei darf den Rechner nicht auslasten.
  process.setChildProcessModifier([]() {
    const rlimit memory{kMaxMemory, kMaxMemory};
    setrlimit(RLIMIT_AS, &memory);
    const rlimit cpu{kTimeout / 1000, kTimeout / 1000};
    setrlimit(RLIMIT_CPU, &cpu);
  });
#endif
  process.start(path, arguments);
  if (!process.waitForStarted(5000)) return QByteArray();
  process.write(input);
  process.closeWriteChannel();
  QByteArray output;
  for (int waited = 0; process.state() != QProcess::NotRunning; waited += 100) {
    process.waitForFinished(100);
    output += process.readAllStandardOutput();
    if (waited > kTimeout || output.size() > max_output || (canceled && canceled())) {
      process.kill();
      process.waitForFinished(1000);
      return QByteArray();
    }
  }
  output += process.readAllStandardOutput();
  return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 ? output : QByteArray();

}

qsizetype Letters(const QString &text) {
  return std::count_if(text.begin(), text.end(), [](const QChar c) { return c.isLetter(); });
}

QString OcrLanguages() {
  static const QString kLanguages = []() {
    const QStringList installed = QString::fromUtf8(Run(QStringLiteral("tesseract"), {QStringLiteral("--list-langs")}, {}, kMaxOutput, {})).split(QLatin1Char('\n'));
    QStringList languages;
    for (const QString &language : {QStringLiteral("deu"), QStringLiteral("eng")}) {
      if (installed.contains(language)) languages << language;
    }
    return languages.join(QLatin1Char('+'));
  }();
  return kLanguages;
}

// Zeilen, die auf Notenblättern oben stehen, aber nicht der Titel sind
bool IsCredit(const QString &line) {
  static const QRegularExpression kCredit(QStringLiteral(
      "https?:|www\\.|\\.(com|de|net|org)\\b|@|^\\W*©|copyright|all rights|scanned|downloaded|^\\W*(words|music|musik|text|lyrics|tabbed|written|arr|arranged)\\b.*(by|:|von)|"
      "^\\W*(intro|verse|chorus|refrain|strophe|bridge|outro|page|seite|version|tempo|moderate|moderato|allegro|andante|swung|capo|standard|tuning|dropped|open [a-g]\\b|key|instructions|tracks|search|guitar search|technical focus|misc|traditional|leadsheet|let ring)\\b"),
      QRegularExpression::CaseInsensitiveOption);
  return kCredit.match(line).hasMatch();
}

QString CleanLine(QString line) {

  static const QRegularExpression kCredits(QStringLiteral("\\s+(words (and|&) music|words by|music by|lyrics\\b|chords\\b|akkorde\\b|noten\\b|tabs?\\b).*$"), QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression kStart(QStringLiteral("^[^\\p{L}\\p{N}(]+"));
  // Laufende Nummer oder Seitenzahl des Notenhefts. "99" am Anfang gehört eher zum Titel.
  static const QRegularExpression kPageNumber(QStringLiteral("^(0\\d|\\d{3})\\s+(?=\\p{L})"));
  static const QRegularExpression kEnd(QStringLiteral("[^\\p{L}\\p{N}!?).']+$"));
  static const QRegularExpression kOpenBracket(QStringLiteral("\\s*\\([^)]*$"));
  line = line.simplified().remove(kCredits).remove(kStart).remove(kPageNumber).remove(kOpenBracket).remove(kEnd);
  // Versalien sind Gestaltung, kein Teil des Titels.
  if (line == line.toUpper()) {
    line = line.toLower();
    bool start = true;
    for (QChar &c : line) {
      if (start && c.isLetter()) c = c.toUpper();
      start = c.isSpace() || c == QLatin1Char('-') || c == QLatin1Char('(');
    }
  }
  return line;

}

bool LooksLikeTitle(const QString &line) {

  if (line.length() > 60 || IsCredit(line)) return false;
  // "Trompete und Klarinette 1" nennt nur die Stimme.
  static const QRegularExpression kPart(QStringLiteral("^([\\d\\W]|und|and|in b|in c|in es|stimme|sopranstimme|akustische|gitarre|guitar|bass|trompete|trumpet|klarinette|clarinet|saxophon|saxofon|floete|flöte|flute|klavier|piano|akkordeon|violine|violin|posaune|drums|schlagzeug|gesang|vocals)+$"), QRegularExpression::CaseInsensitiveOption);
  if (kPart.match(line).hasMatch()) return false;
  const QString dense = QString(line).remove(QLatin1Char(' '));
  if (Letters(line) < 4 || Letters(line) * 10 < dense.length() * 7) return false;
  // Akkordzeilen und Lesefehler bestehen aus kurzen Bruchstücken.
  const QStringList words = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  const auto longer = std::count_if(words.begin(), words.end(), [](const QString &word) { return Letters(word) >= 3; });
  return longer * 2 >= words.count() && std::any_of(words.begin(), words.end(), [](const QString &word) { return Letters(word) >= 4; });

}

}  // namespace

struct SheetNamer::Entry {
  Song song;
  NameMatcher matcher;
};

SheetNamer::SheetNamer(const QList<Song> &songs) {
  for (const Song &song : songs) {
    // Ein Lied, das wie sein Interpret heißt, würde jedes Blatt dieses Interpreten "bestätigen".
    if (NameMatcher(song.title, QString()).Score(song.artist) >= NameMatcher::kWholeTitle) continue;
    entries_ << Entry{song, NameMatcher(song.title, song.artist)};
  }
}

SheetNamer::~SheetNamer() = default;

NameProposal SheetNamer::FromText(const QString &text, const std::function<bool()> &canceled) const {

  QList<Line> lines;
  for (const QString &line : text.left(20000).split(QRegularExpression(QStringLiteral("[\\n\\f]")))) {
    const QString simple = line.simplified().left(kMaxLength);
    if (Letters(simple) >= 3) lines << Line{simple};
    if (lines.count() == kMaxLines) break;
  }
  return FromLines(lines, canceled);

}

// Wörter mit Lage und Sicherheit, so wie Tesseract sie als Tabelle ausgibt
QList<SheetNamer::Line> SheetNamer::OcrLines(const QByteArray &tsv) {

  constexpr double kMinConfidence = 50;
  QList<Line> lines;
  QString last;
  for (const QString &row : QString::fromUtf8(tsv).split(QLatin1Char('\n'))) {
    const QStringList cells = row.split(QLatin1Char('\t'));
    if (cells.count() < 12 || cells.at(0) != QLatin1String("5") || cells.at(10).toDouble() < kMinConfidence) continue;
    const QString id = QStringList(cells.mid(1, 4)).join(QLatin1Char('/'));
    const QString word = cells.at(11).trimmed();
    if (id != last) lines << Line{};
    last = id;
    Line &line = lines.last();
    line.text += (line.text.isEmpty() ? QString() : QStringLiteral(" ")) + word;
    // Einzelne Zeichen sind oft Notenlinien oder Klammern über mehrere Zeilen.
    // Bei schrägen Zeilen und Handschrift ist die Höhe zu groß, dann zählt die Breite je Zeichen.
    if (Letters(word) >= 3) line.height = std::max(line.height, std::min(cells.at(9).toInt(), 2 * cells.at(8).toInt() / static_cast<int>(word.length())));
  }
  lines.removeIf([](const Line &line) { return Letters(line.text) < 3; });
  return lines.mid(0, kMaxLines);

}

NameProposal SheetNamer::FromLines(const QList<Line> &lines, const std::function<bool()> &canceled) const {

  QStringList texts;
  for (const Line &line : lines) texts << CleanLine(line.text.left(kMaxLength));

  // Einmal zerlegt, die Bibliothek kann sehr groß sein.
  QList<QList<QList<NameMatcher::Word>>> single;
  QList<QList<QList<NameMatcher::Word>>> pairs;
  for (qsizetype i = 0; i < texts.count(); ++i) {
    single << NameMatcher::Prepare(texts.at(i));
    if (i + 1 < texts.count()) pairs << NameMatcher::Prepare(texts.at(i) + QStringLiteral(" - ") + texts.at(i + 1));
  }

  // Ein Lied der Bibliothek bestätigt den Titel und gleicht Lesefehler aus.
  const Entry *best = nullptr;
  int best_score = 0;
  for (const Entry &entry : entries_) {
    if (canceled && canceled()) return {};
    for (qsizetype i = 0; i < lines.count(); ++i) {
      int score = entry.matcher.Score(single.at(i));
      if (i < pairs.count()) score = std::max(score, entry.matcher.Score(pairs.at(i)));
      // Ein nur ähnlicher Titel genügt nicht, um eine Datei umzubenennen.
      if (score < NameMatcher::kWholeTitle) continue;
      // Weiter oben ist wahrscheinlicher, bei Gleichstand der längere Titel.
      score = score * 100 - static_cast<int>(i) * 500 + static_cast<int>(std::min<qsizetype>(entry.song.title.length(), 99));
      if (score > best_score) {
        best_score = score;
        best = &entry;
      }
    }
  }
  if (best) {
    static const QRegularExpression kSuffix(QStringLiteral("(?<=\\S)\\s*[(\\[].*$"));
    QString name = QString(best->song.title).remove(kSuffix);
    // Den Interpreten nur nennen, wenn er auf dem Blatt steht. Viele Stücke gibt es von mehreren.
    if (!best->song.artist.isEmpty() && texts.join(QLatin1Char(' ')).contains(best->song.artist, Qt::CaseInsensitive)) name += QStringLiteral(" - ") + best->song.artist;
    return {name, NameProposal::Source::Text, true};
  }

  // Sonst die oberste Zeile, die ein Titel sein kann. Deutlich größere Schrift weiter unten geht vor.
  QString title;
  int height = 0;
  qsizetype first = 0;
  for (qsizetype i = 0; i < lines.count(); ++i) {
    if (IsCredit(lines.at(i).text) || !LooksLikeTitle(texts.at(i))) continue;
    // Weit darunter steht große Schrift eher in Werbung.
    if (!title.isEmpty() && (i > first + 3 || lines.at(i).height * 4 <= height * 5)) continue;
    if (title.isEmpty()) first = i;
    title = texts.at(i);
    height = lines.at(i).height;
  }
  if (title.isEmpty()) return {};
  return {title, NameProposal::Source::Text, false};

}

NameProposal SheetNamer::FromContent(const QString &file, const std::function<bool()> &canceled) const {

  const bool pdf = IsPdf(file);
  if (!pdf && !IsImage(file)) return {};
  // Ein absoluter Pfad kann nicht als Option gelesen werden.
  const QString path = QFileInfo(file).absoluteFilePath();
  if (pdf) {
    const QString text = QString::fromUtf8(Run(QStringLiteral("pdftotext"), {QStringLiteral("-l"), QStringLiteral("1"), QStringLiteral("-layout"), path, QStringLiteral("-")}, {}, kMaxOutput, canceled));
    if (Letters(text) >= kMinLetters) {
      const NameProposal proposal = FromText(text, canceled);
      if (!proposal.name.isEmpty()) return proposal;
    }
  }
  if (!HasOcr() || (canceled && canceled())) return {};

  QImage page;
  if (pdf) {
    // Feste Kantenlänge, damit eine riesige Seite nicht den Speicher füllt.
    page = QImage::fromData(Run(QStringLiteral("pdftoppm"), {QStringLiteral("-l"), QStringLiteral("1"), QStringLiteral("-scale-to"), QStringLiteral("2500"), QStringLiteral("-gray"), QStringLiteral("-png"), path}, {}, kMaxImage, canceled), "PNG");
  }
  else {
    // Prüft das Format nach dem Inhalt und begrenzt die Größe. Tesseract sieht nie die fremde Datei selbst.
    page = ReadPage(path, kOcrWidth);
  }
  if (page.isNull()) return {};
  QByteArray image;
  QBuffer buffer(&image);
  buffer.open(QIODevice::WriteOnly);
  page.copy(0, 0, page.width(), std::max(1, static_cast<int>(page.height() * kOcrPart))).save(&buffer, "PNG");
  const QByteArray tsv = Run(QStringLiteral("tesseract"), {QStringLiteral("stdin"), QStringLiteral("stdout"), QStringLiteral("-l"), OcrLanguages(), QStringLiteral("--dpi"), QStringLiteral("300"), QStringLiteral("tsv")}, image, kMaxOutput, canceled);
  NameProposal proposal = FromLines(OcrLines(tsv), canceled);
  if (!proposal.name.isEmpty()) proposal.source = NameProposal::Source::Ocr;
  return proposal;

}

bool HasOcr() { return !OcrLanguages().isEmpty(); }

QString LibraryPath() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/strawberry/strawberry/strawberry.db");
}

QList<Song> LibrarySongs(const QString &database) {

  QList<Song> songs;
  if (!QFileInfo(database).isFile()) return songs;
  sqlite3 *db = nullptr;
  if (sqlite3_open_v2(QFile::encodeName(database).constData(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
    sqlite3_busy_timeout(db, 2000);
    sqlite3_stmt *query = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT DISTINCT title, artist FROM songs WHERE title <> '' LIMIT 100000", -1, &query, nullptr) == SQLITE_OK) {
      const auto text = [query](const int column) { return QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(query, column))); };
      while (sqlite3_step(query) == SQLITE_ROW) songs << Song{text(0), text(1)};
    }
    sqlite3_finalize(query);
  }
  sqlite3_close(db);
  return songs;

}

bool IsJoplinFile(const QString &file) {

  static const QRegularExpression kId(QStringLiteral("^[0-9a-f]{32}$"));
  const QFileInfo info(file);
  return info.dir().dirName() == QLatin1String("resources") && kId.match(info.completeBaseName()).hasMatch();

}

QString JoplinTitle(const QString &file) {

  if (!IsJoplinFile(file)) return QString();
  const QFileInfo info(file);
  const QString id = info.completeBaseName();
  QFile note(info.dir().absoluteFilePath(QStringLiteral("../%1.md").arg(id)));
  // Eine Verknüpfung in einem fremden Export kann auf ein Gerät zeigen, das nie endet.
  if (!QFileInfo(note).isFile() || !note.open(QIODevice::ReadOnly)) return QString();
  const QString text = QString::fromUtf8(note.read(kMaxNote));
  // Nur Angaben zu Anhängen, keine Notizen
  static const QRegularExpression kResource(QStringLiteral("^type_: 4$"), QRegularExpression::MultilineOption);
  if (!text.contains(QStringLiteral("\nid: ") + id) || !kResource.match(text).hasMatch()) return QString();
  QString title = text.left(text.indexOf(QLatin1Char('\n'))).left(kMaxLength).trimmed();
  // Der Titel ist meist ein Dateiname, manchmal mit doppelter Endung.
  static const QRegularExpression kSuffix(QStringLiteral("(\\.(pdf|png|jpe?g|webp|tiff?|bmp|gif|musicxml|mxl|mscz|gp|gp5|gpx|txt))+$"), QRegularExpression::CaseInsensitiveOption);
  return title.remove(kSuffix);

}

bool MentionsSheet(const QString &name) {
  static const QRegularExpression kSheet(QStringLiteral("(^|[^\\p{L}])(noten(blatt)?|sheet ?music|lead ?sheet|partitur|a[ck]+orde?|chords?|tabs?|tabulatur|songtext|liedtext|lyrics)([^\\p{L}]|$)|(gitarren|klavier)(noten|akkorde)"), QRegularExpression::CaseInsensitiveOption);
  return kSheet.match(QString(name).replace(QLatin1Char('_'), QLatin1Char(' '))).hasMatch();
}

bool IsMeaningless(const QString &base_name) {

  static const QRegularExpression kDefault(QStringLiteral("^(scan(ned)?|scanner|img|image|bild|foto|photo|pxl|dsc[nf]?|doc|document|dokument|datei|file|unbenannt|untitled|download|page|seite|score|noten|sheet|screenshot|bildschirmfoto|whatsapp|wa|new|neu|vom|um|at|am|pm|pdf|copy|kopie)$"), QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression kHex(QStringLiteral("^[0-9a-f-]{16,}$"), QRegularExpression::CaseInsensitiveOption);
  if (kHex.match(base_name).hasMatch()) return true;
  static const QRegularExpression kSplit(QStringLiteral("[^\\p{L}]+"));
  const QStringList words = base_name.split(kSplit, Qt::SkipEmptyParts);
  return std::all_of(words.begin(), words.end(), [](const QString &word) { return word.length() < 2 || kDefault.match(word).hasMatch(); });

}

QString SafeName(const QString &name) {

  static const QRegularExpression kSlash(QStringLiteral("\\s*[/\\\\|]\\s*"));
  static const QRegularExpression kForbidden(QStringLiteral("[<>:\"?*\\p{C}]"));
  static const QRegularExpression kEdges(QStringLiteral("^[\\s.]+|[\\s.]+$"));
  static const QRegularExpression kReserved(QStringLiteral("^(con|prn|aux|nul|com\\d|lpt\\d)$"), QRegularExpression::CaseInsensitiveOption);
  QString safe = name.left(kMaxLength).normalized(QString::NormalizationForm_C);
  safe.replace(kSlash, QStringLiteral(" - ")).remove(kForbidden);
  safe = safe.simplified().remove(kEdges);
  // Dateisysteme zählen Bytes, dazu kommen noch Endung und Nummer.
  while (safe.toUtf8().size() > 200) safe.chop(1);
  if (!safe.isEmpty() && safe.back().isHighSurrogate()) safe.chop(1);
  safe = safe.trimmed();
  return kReserved.match(safe).hasMatch() ? safe + QLatin1Char('_') : safe;

}

QString PlaceFile(const QString &file, const QString &dir, const QString &name, const bool copy) {

  const QString safe = SafeName(name);
  const QFileInfo info(file);
  if (safe.isEmpty() || !info.isFile() || !QFileInfo(dir).isDir()) return QString();
  const QString suffix = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
  for (int i = 1; i < 100; ++i) {
    const QString target = QDir(dir).absoluteFilePath(safe + (i > 1 ? QStringLiteral(" (%1)").arg(i) : QString()) + suffix);
    if (target == info.absoluteFilePath()) return target;
    // Durch eine Verknüpfung ins Leere würde außerhalb des Ordners geschrieben.
    if (QFileInfo(target).isSymLink()) continue;
    // Beides schlägt fehl, wenn es das Ziel schon gibt.
    if (copy ? QFile::copy(file, target) : QFile::rename(file, target)) return target;
    if (!QFileInfo::exists(target)) return QString();
  }
  return QString();

}

void MoveAssignments(QSettings &settings, const QHash<QString, QString> &moved) {

  settings.beginGroup(QStringLiteral("assignments"));
  for (const QString &key : settings.childKeys()) {
    QStringList files = settings.value(key).toStringList();
    bool changed = false;
    for (QString &file : files) {
      const auto it = moved.constFind(file);
      if (it == moved.constEnd()) continue;
      file = it.value();
      changed = true;
    }
    if (changed) settings.setValue(key, files);
  }
  settings.endGroup();
  settings.sync();

}
