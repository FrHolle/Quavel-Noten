# Quavel Noten (Prototyp)

Zeigt die Noten zum Lied, das gerade in Quavel läuft, und wechselt beim nächsten Lied mit.
Eigenständiges Programm, verbunden über MPRIS2 (Linux). An Quavel selbst ist nichts zu ändern.

## Noten finden

- **Zuordnen:** „Noten“ → „Dem Lied zuordnen …“ verknüpft beliebige Dateien mit dem laufenden Lied.
  Mehrere zusammen ausgewählte Bilder werden zu den Seiten eines Blattes.
- **Notenordner:** „Noten“ → „Notenordner wählen …“. Der Ordner wird mit Unterordnern durchsucht.
- **Neben dem Lied:** im selben Ordner oder im Unterordner `Noten`.

Automatisch gefunden werden Dateien, die wie die Musikdatei, wie der Titel oder „Interpret - Titel“ heißen.
Bilder mit angehängter Seitenzahl gehören zusammen: `Lied-1.png`, `Lied-2.png`.
Bilder direkt neben dem Lied werden nicht automatisch gezeigt, weil das meist Cover sind.

Eine Zuordnung gilt für den Speicherort des Liedes. Wird es verschoben oder umbenannt, muss sie neu gesetzt werden.

| Format | Anzeige |
|---|---|
| PDF | ja |
| PNG, JPG, BMP, GIF | ja |
| WebP, TIFF | ja, mit den Qt-Bildformaten (`qt6-image-formats-plugins`) |
| MusicXML, MuseScore, Guitar Pro, Text | nur extern öffnen |

## Tasten

| Taste | Wirkung |
|---|---|
| Bild auf/ab, Pfeiltasten | Blättern |
| Leertaste | Abspielen, Pause |
| Rücktaste | 5 Sekunden zurück |
| F11 | Vollbild |

## Bauen

Benötigt Qt 6.4 (Widgets, DBus, Concurrent), zur Laufzeit `poppler-utils`.

    cmake -S . -B build && cmake --build build && ctest --test-dir build

## Lizenz

GPL-3.0-or-later, siehe `COPYING`.
