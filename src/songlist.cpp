// SPDX-License-Identifier: GPL-3.0-or-later

#include "songlist.h"

#include <QFile>
#include <QFileInfo>

#include <sqlite3.h>

QUrl PlayerUrl(const QUrl &url) { return QUrl(url.toString()); }

QList<LibrarySong> ReadLibrary(const QString &database) {

  QList<LibrarySong> songs;
  if (!QFileInfo(database).isFile()) return songs;
  sqlite3 *db = nullptr;
  if (sqlite3_open_v2(QFile::encodeName(database).constData(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
    sqlite3_busy_timeout(db, 2000);
    sqlite3_stmt *query = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT url, title, artist, composer FROM songs WHERE title <> '' AND url LIKE 'file:%' AND unavailable = 0 ORDER BY artist COLLATE NOCASE, album COLLATE NOCASE, disc, track LIMIT 100000", -1, &query, nullptr) == SQLITE_OK) {
      const auto text = [query](const int column) { return QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(query, column))); };
      while (sqlite3_step(query) == SQLITE_ROW) songs << LibrarySong{PlayerUrl(QUrl::fromEncoded(text(0).toUtf8())), text(1), text(2), text(3)};
    }
    sqlite3_finalize(query);
  }
  sqlite3_close(db);
  return songs;

}
