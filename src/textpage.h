// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

// Textdateien mit Tabs oder Akkorden. Beide Funktionen gehören nicht in den GUI-Thread.

// Liest die Datei und teilt sie in Seiten, möglichst an Leerzeilen, damit kein System zerschnitten wird.
// Leer, wenn die Datei keinen Text enthält oder zu groß ist.
QStringList ReadTextPages(const QString &path);

// Zeichnet eine Seite in fester Zeichenbreite, damit die Spalten eines Tabs untereinander stehen.
QImage DrawTextPage(const QStringList &pages, int page, int width);
