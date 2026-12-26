#include "sheetfinder.h"

#include <QDir>
#include <QFileInfo>

QStringList FindSheets(const QString &song_path) {

  if (song_path.isEmpty()) return {};

  static const QStringList kSuffixes{QStringLiteral("pdf"), QStringLiteral("musicxml"), QStringLiteral("mxl"), QStringLiteral("gp"), QStringLiteral("txt")};

  const QFileInfo song(song_path);
  const QString name = song.completeBaseName();
  const QDir song_dir = song.absoluteDir();

  QFileInfoList files;
  const QStringList dirs{song_dir.absolutePath(), song_dir.absoluteFilePath(QStringLiteral("Noten"))};
  for (const QString &dir : dirs) {
    files << QDir(dir).entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
  }

  QStringList result;
  for (const QString &suffix : kSuffixes) {
    for (const QFileInfo &file : std::as_const(files)) {
      if (file.suffix().compare(suffix, Qt::CaseInsensitive) == 0 && file.completeBaseName().compare(name, Qt::CaseInsensitive) == 0) {
        result << file.absoluteFilePath();
      }
    }
  }

  return result;

}

bool IsPdf(const QString &path) { return path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive); }
