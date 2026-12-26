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

namespace {

const QStringList kImageSuffixes{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp"), QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("bmp"), QStringLiteral("gif")};
const QStringList kExternalSuffixes{QStringLiteral("musicxml"), QStringLiteral("mxl"), QStringLiteral("mscz"), QStringLiteral("gp"), QStringLiteral("gp5"), QStringLiteral("gpx"), QStringLiteral("txt")};

QString Suffix(const QString &path) { return QFileInfo(path).suffix().toLower(); }

// Namen vergleichbar machen: Groß- und Kleinschreibung, Unterstriche, doppelte Leerzeichen und zerlegte Umlaute.
QString Normalized(QString name) {
  return name.normalized(QString::NormalizationForm_C).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified().toCaseFolded();
}

QSet<QString> SongNames(const SheetQuery &query) {

  QSet<QString> names;
  if (!query.song_path.isEmpty()) {
    const QString base = QFileInfo(query.song_path).completeBaseName();
    names << Normalized(base);
    static const QRegularExpression kTrackNumber(QStringLiteral("^\\d{1,3}[\\s._-]+"));
    names << Normalized(QString(base).remove(kTrackNumber));
  }
  if (!query.title.isEmpty()) {
    names << Normalized(query.title);
    if (!query.artist.isEmpty()) names << Normalized(query.artist + QStringLiteral(" - ") + query.title);
  }
  names.remove(QString());
  return names;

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
    else if (names.contains(Normalized(base)) && (IsPdf(file) || kExternalSuffixes.contains(Suffix(file)))) {
      result << Sheet{{file}};
    }
  }
  return result;

}

QStringList Files(const QString &dir, const QDirIterator::IteratorFlags flags) {

  QStringList files;
  QDirIterator it(dir, QDir::Files | QDir::Readable, flags);
  while (it.hasNext()) files << it.next();
  return files;

}

int Rank(const Sheet &sheet) {
  const QString &file = sheet.files.constFirst();
  return IsPdf(file) ? 0 : IsImage(file) ? 1 : 2;
}

}  // namespace

bool IsPdf(const QString &path) { return Suffix(path) == QLatin1String("pdf"); }

bool IsImage(const QString &path) { return kImageSuffixes.contains(Suffix(path)); }

QStringList SheetPatterns() {

  QStringList patterns{QStringLiteral("*.pdf")};
  for (const QString &suffix : kImageSuffixes + kExternalSuffixes) patterns << QStringLiteral("*.") + suffix;
  return patterns;

}

QList<Sheet> FindSheets(const SheetQuery &query) {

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
  QList<Sheet> found;
  if (!query.song_path.isEmpty()) {
    const QDir dir = QFileInfo(query.song_path).absoluteDir();
    // Bilder direkt neben dem Lied sind meist Cover.
    found << Match(Files(dir.absolutePath(), QDirIterator::NoIteratorFlags), names, false);
    found << Match(Files(dir.absoluteFilePath(QStringLiteral("Noten")), QDirIterator::NoIteratorFlags), names, true);
  }
  if (!query.sheet_dir.isEmpty()) {
    found << Match(Files(query.sheet_dir, QDirIterator::Subdirectories), names, true);
  }

  std::stable_sort(found.begin(), found.end(), [](const Sheet &a, const Sheet &b) { return Rank(a) < Rank(b); });
  for (const Sheet &sheet : std::as_const(found)) {
    if (!result.contains(sheet)) result << sheet;
  }
  return result;

}
