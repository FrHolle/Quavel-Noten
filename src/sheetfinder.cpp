// SPDX-License-Identifier: GPL-3.0-or-later

#include "sheetfinder.h"

#include <algorithm>
#include <utility>

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include "namematch.h"

namespace {

const QStringList kImageSuffixes{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp"), QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("bmp"), QStringLiteral("gif")};
const QStringList kTextSuffixes{QStringLiteral("txt"), QStringLiteral("tab")};
const QStringList kExternalSuffixes{QStringLiteral("musicxml"), QStringLiteral("mxl"), QStringLiteral("mscz"), QStringLiteral("gp"), QStringLiteral("gp3"), QStringLiteral("gp4"), QStringLiteral("gp5"), QStringLiteral("gpx")};

QString Suffix(const QString &path) { return QFileInfo(path).suffix().toLower(); }

// Notenformate ohne Seiten: Text zeigt das Programm selbst, den Rest nur andere Programme.
bool IsOther(const QString &path) { return IsText(path) || kExternalSuffixes.contains(Suffix(path)); }

// Namen vergleichbar machen: Groß- und Kleinschreibung, Unterstriche, doppelte Leerzeichen und zerlegte Umlaute.
QString Normalized(QString name) {
  return name.normalized(QString::NormalizationForm_C).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified().toCaseFolded();
}

const QRegularExpression &TrackNumber() {
  static const QRegularExpression kTrackNumber(QStringLiteral("^\\d{1,3}[\\s._-]+"));
  return kTrackNumber;
}

QSet<QString> SongNames(const SheetQuery &query) {

  QSet<QString> names;
  if (!query.song_path.isEmpty()) {
    const QString base = QFileInfo(query.song_path).completeBaseName();
    names << Normalized(base);
    names << Normalized(QString(base).remove(TrackNumber()));
  }
  if (!query.title.isEmpty()) {
    names << Normalized(query.title);
    if (!query.artist.isEmpty()) names << Normalized(query.artist + QStringLiteral(" - ") + query.title);
  }
  names.remove(QString());
  return names;

}

// Ungefährer Vergleich mit dem Titel, bei Liedern ohne Titel mit dem Dateinamen.
NameMatcher Matcher(const SheetQuery &query) {
  if (!query.title.isEmpty()) return NameMatcher(query.title, query.artist);
  return NameMatcher(QFileInfo(query.song_path).completeBaseName().remove(TrackNumber()), query.artist);
}

void SortNaturally(QStringList &files) {
  QCollator collator;
  collator.setNumericMode(true);
  std::sort(files.begin(), files.end(), [&collator](const QString &a, const QString &b) { return collator.compare(a, b) < 0; });
}

// Sammelt passende Dateien. Bilder "Lied-1.png", "Lied-2.png" gelten als Seiten eines Blattes, so exportieren Notenprogramme.
QList<Sheet> Match(QStringList files, const QSet<QString> &names, const bool images) {

  static const QRegularExpression kPage(QStringLiteral("^(.+)[-_]\\d+$"));
  SortNaturally(files);

  QList<Sheet> result;
  QHash<QString, qsizetype> page_groups;
  for (const QString &file : std::as_const(files)) {
    const QString base = QFileInfo(file).completeBaseName();
    if (IsImage(file)) {
      if (!images) continue;
      if (names.contains(Normalized(base))) {
        result << Sheet{{file}};
        continue;
      }
      const QRegularExpressionMatch match = kPage.match(base);
      if (!match.hasMatch() || !names.contains(Normalized(match.captured(1)))) continue;
      const QString group = QFileInfo(file).absolutePath() + QLatin1Char('/') + match.captured(1) + QLatin1Char('.') + Suffix(file);
      if (page_groups.contains(group)) {
        result[page_groups.value(group)].files << file;
      }
      else {
        page_groups.insert(group, result.count());
        result << Sheet{{file}};
      }
    }
    else if (names.contains(Normalized(base)) && (IsPdf(file) || IsOther(file))) {
      result << Sheet{{file}};
    }
  }
  return result;

}

// Schutz vor versehentlich gewählten Riesenordnern
constexpr int kMaxFiles = 200000;

QStringList Files(const QString &dir, const QDirIterator::IteratorFlags flags, const std::function<bool()> &canceled) {

  QStringList files;
  int count = 0;
  QDirIterator it(dir, QDir::Files | QDir::Readable, flags);
  while (it.hasNext() && ++count <= kMaxFiles && !(canceled && canceled())) {
    const QString file = it.next();
    if (IsPdf(file) || IsImage(file) || IsOther(file)) files << file;
  }
  return files;

}

// Wie Match(), aber mit ungefähren Namen. Die besten Vorschläge stehen vorn.
QList<Sheet> Suggest(QStringList files, const NameMatcher &matcher, const bool images) {

  static const QRegularExpression kPage(QStringLiteral("^(.+)[-_]\\d{1,3}$"));
  SortNaturally(files);

  QList<std::pair<int, Sheet>> scored;
  QHash<QString, qsizetype> page_groups;
  for (const QString &file : std::as_const(files)) {
    const bool image = IsImage(file);
    if (image ? !images : !IsPdf(file) && !IsOther(file)) continue;
    const QString base = QFileInfo(file).completeBaseName();
    const QRegularExpressionMatch match = image ? kPage.match(base) : QRegularExpressionMatch();
    const int page_score = match.hasMatch() ? matcher.Score(match.captured(1)) : 0;
    if (page_score > 0) {
      const QString group = QFileInfo(file).absolutePath() + QLatin1Char('/') + match.captured(1) + QLatin1Char('.') + Suffix(file);
      if (page_groups.contains(group)) {
        scored[page_groups.value(group)].second.files << file;
        continue;
      }
      page_groups.insert(group, scored.count());
    }
    const int score = page_score > 0 ? page_score : matcher.Score(base);
    if (score > 0) scored << std::pair<int, Sheet>{score, Sheet{{file}, true}};
  }
  std::stable_sort(scored.begin(), scored.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

  QList<Sheet> result;
  for (const auto &entry : std::as_const(scored)) result << entry.second;
  return result;

}

int Rank(const Sheet &sheet) {
  const QString &file = sheet.files.constFirst();
  return IsPdf(file) ? 0 : IsImage(file) ? 1 : IsText(file) ? 2 : 3;
}

}  // namespace

bool IsPdf(const QString &path) { return Suffix(path) == QLatin1String("pdf"); }

bool IsImage(const QString &path) { return kImageSuffixes.contains(Suffix(path)); }

bool IsText(const QString &path) { return kTextSuffixes.contains(Suffix(path)); }

bool IsShown(const QString &path) { return IsPdf(path) || IsImage(path) || IsText(path); }

QStringList SheetPatterns() {

  QStringList patterns{QStringLiteral("*.pdf")};
  for (const QString &suffix : kImageSuffixes + kTextSuffixes + kExternalSuffixes) patterns << QStringLiteral("*.") + suffix;
  return patterns;

}

QList<Sheet> FindSheets(const SheetQuery &query, const std::function<bool()> &canceled) {

  QList<Sheet> result;

  // Zusammen zugeordnete Bilder sind die Seiten eines Blattes, alles andere steht für sich.
  Sheet images;
  QStringList assigned = query.assigned;
  SortNaturally(assigned);
  for (const QString &file : std::as_const(assigned)) {
    if (!QFileInfo(file).isFile()) continue;
    if (IsImage(file)) images.files << file;
    else result << Sheet{{file}};
  }
  if (!images.files.isEmpty()) result.prepend(images);

  const QSet<QString> names = SongNames(query);
  const NameMatcher matcher = Matcher(query);
  QList<Sheet> found;
  QList<Sheet> suggested;
  const auto search = [&](const QStringList &files, const bool images) {
    if (canceled && canceled()) return;
    found << Match(files, names, images);
    suggested << Suggest(files, matcher, images);
  };
  if (!query.song_path.isEmpty()) {
    const QDir dir = QFileInfo(query.song_path).absoluteDir();
    // Bilder direkt neben dem Lied sind meist Cover.
    search(Files(dir.absolutePath(), QDirIterator::NoIteratorFlags, canceled), false);
    search(Files(dir.absoluteFilePath(QStringLiteral("Noten")), QDirIterator::NoIteratorFlags, canceled), true);
  }
  if (!query.sheet_dir.isEmpty()) {
    search(Files(query.sheet_dir, QDirIterator::Subdirectories, canceled), true);
  }

  if (canceled && canceled()) return {};

  std::stable_sort(found.begin(), found.end(), [](const Sheet &a, const Sheet &b) { return Rank(a) < Rank(b); });
  QSet<QString> known;
  for (const Sheet &sheet : std::as_const(result)) known.unite(QSet<QString>(sheet.files.begin(), sheet.files.end()));
  constexpr int kMaxSuggestions = 5;
  int suggestions = 0;
  for (const Sheet &sheet : found + suggested) {
    if (std::all_of(sheet.files.begin(), sheet.files.end(), [&known](const QString &file) { return known.contains(file); })) continue;
    if (sheet.suggested && ++suggestions > kMaxSuggestions) break;
    known.unite(QSet<QString>(sheet.files.begin(), sheet.files.end()));
    result << sheet;
  }
  return result;

}
