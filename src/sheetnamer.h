// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

class QSettings;

struct Song {
  QString title;
  QString artist;
};

struct NameProposal {
  enum class Source { None, Joplin, Text, Ocr };
  QString name;  // Ohne Endung, leer wenn nichts Brauchbares gefunden wurde
  Source source = Source::None;
  bool certain = false;  // Aus Joplin oder durch ein Lied der Bibliothek bestätigt
};

// Schlägt Dateinamen für Noten vor. Ändert selbst keine Dateien.
class SheetNamer {
 public:
  explicit SheetNamer(const QList<Song> &songs);
  ~SheetNamer();

  // Liest bei PDF und Bildern den Titel aus der ersten Seite. Dauert und gehört deshalb nicht in den GUI-Thread.
  NameProposal FromContent(const QString &file, const std::function<bool()> &canceled = {}) const;
  NameProposal FromText(const QString &text, const std::function<bool()> &canceled = {}) const;

 private:
  struct Entry;
  struct Line {
    QString text;
    int height = 0;  // Schrifthöhe, nur aus der Texterkennung bekannt
  };
  static QList<Line> OcrLines(const QByteArray &tsv);
  NameProposal FromLines(const QList<Line> &lines, const std::function<bool()> &canceled) const;
  QList<Entry> entries_;
};

// Lieder der Quavel-Bibliothek, ausschließlich lesend. Leer, wenn es sie nicht gibt.
QList<Song> LibrarySongs(const QString &database);
QString LibraryPath();

// Titel eines Anhangs aus einem Joplin-Export (Format RAW), dort heißen die Dateien nur nach ihrer Kennung. Sonst leer.
QString JoplinTitle(const QString &file);
bool IsJoplinFile(const QString &file);
// Nennt der Name Noten, Akkorde oder Ähnliches?
bool MentionsSheet(const QString &name);

// Kennungen, Zahlen und Standardnamen von Scannern und Kameras sagen nichts über das Stück.
bool IsMeaningless(const QString &base_name);

// Macht aus einem Titel einen Dateinamen, der auf allen üblichen Dateisystemen gültig ist.
QString SafeName(const QString &name);

bool HasOcr();

// Verschiebt oder kopiert, ohne je eine vorhandene Datei zu überschreiben. Bei Gleichstand kommt "(2)" usw. dazu.
// Gibt den neuen Pfad zurück, leer bei einem Fehler.
QString PlaceFile(const QString &file, const QString &dir, const QString &name, bool copy);

// Zieht Zuordnungen auf umbenannte Dateien um.
void MoveAssignments(QSettings &settings, const QHash<QString, QString> &moved);
