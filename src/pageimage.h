// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QSizeF>
#include <QString>

// Notendateien können von überall stammen. Kein Seitenverhältnis und keine Dateiart darf das Programm deshalb überlasten.
constexpr int kMaxPageHeight = 16000;
constexpr qint64 kMaxPagePixels = 40'000'000;

// Größe der Seite in Bildpunkten bei der gewünschten Breite. Sprengt sie die Grenzen, wird sie im selben Verhältnis kleiner.
// Leer, wenn die Vorlage keine gültige Größe hat.
QSize PageSize(const QSizeF &source, int width);

// Format nach den ersten Bytes, leer bei allem außer PNG, JPEG, BMP, GIF, WebP und TIFF.
// Qt würde sonst jedes vorhandene Bild-Plugin fragen, auch SVG in einer Datei namens "x.png".
QByteArray ImageFormat(const QByteArray &start);

// Liest ein Bild als Seite. Dauert bei Fotos und gehört deshalb nicht in den GUI-Thread, wie auch die folgenden Funktionen.
QImage ReadPage(const QString &path, int width);

// Skaliert und legt die Seite auf Weiß, exportierte Noten haben oft einen durchsichtigen Hintergrund.
QImage FitPage(const QImage &image, int width);

// Dunkle Fassung: Papier dunkelgrau, Noten hell, Farbtöne bleiben erhalten.
// Graues oder ungleich beleuchtetes Papier von Scans und Fotos wird vorher ausgeglichen.
QImage DarkPage(const QImage &page);
