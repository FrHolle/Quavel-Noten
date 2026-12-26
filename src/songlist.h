// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QString>
#include <QUrl>

struct LibrarySong {
  QUrl url;
  QString title;
  QString artist;
  QString composer;
};

// Lokale Lieder der Quavel-Bibliothek, ausschließlich lesend. Leer, wenn es sie nicht gibt.
QList<LibrarySong> ReadLibrary(const QString &database);

// Adresse in der Form, in der Quavel sie über MPRIS meldet. Nur so passt die Zuordnung später zum laufenden Lied.
QUrl PlayerUrl(const QUrl &url);
