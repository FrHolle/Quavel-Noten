// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QList>
#include <QString>
#include <QStringList>

// Ein Notenblatt: eine Datei oder mehrere Bilder, die zusammen die Seiten ergeben.
struct Sheet {
  QStringList files;
  bool suggested = false;  // Name passt nur ungefähr
  bool operator==(const Sheet &other) const { return files == other.files && suggested == other.suggested; }
};

struct SheetQuery {
  QString song_path;  // Leer bei gestreamten Liedern
  QString title;
  QString artist;
  QString sheet_dir;  // Vom Nutzer gewählter Notenordner, wird mit Unterordnern durchsucht
  QStringList assigned;  // Von Hand zugeordnete Dateien, stehen immer vorn
};

// Reihenfolge: Zuordnungen, genaue Treffer, Vorschläge.
// Kann bei großen oder entfernten Ordnern dauern und gehört deshalb nicht in den GUI-Thread.
// Gibt canceled true zurück, endet die Suche vorzeitig ohne Ergebnis.
QList<Sheet> FindSheets(const SheetQuery &query, const std::function<bool()> &canceled = {});

bool IsPdf(const QString &path);
bool IsImage(const QString &path);
// Tabs und Akkorde als reiner Text
bool IsText(const QString &path);
// Kann das Programm die Datei selbst anzeigen?
bool IsShown(const QString &path);
// Dateimuster für den Auswahldialog, etwa "*.pdf"
QStringList SheetPatterns();
