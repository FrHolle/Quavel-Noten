#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Ein Notenblatt: eine Datei oder mehrere Bilder, die zusammen die Seiten ergeben.
struct Sheet {
  QStringList files;
  bool operator==(const Sheet &other) const { return files == other.files; }
};

struct SheetQuery {
  QString song_path;  // Leer bei gestreamten Liedern
  QString title;
  QString artist;
  QString sheet_dir;  // Vom Nutzer gewählter Notenordner, wird mit Unterordnern durchsucht
  QStringList assigned;  // Von Hand zugeordnete Dateien, stehen immer vorn
};

// Kann bei großen oder entfernten Ordnern dauern und gehört deshalb nicht in den GUI-Thread.
QList<Sheet> FindSheets(const SheetQuery &query);

bool IsPdf(const QString &path);
bool IsImage(const QString &path);
// Dateimuster für den Auswahldialog, etwa "*.pdf"
QStringList SheetPatterns();
