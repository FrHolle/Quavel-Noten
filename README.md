# Quavel Noten (Prototyp)

Zeigt die Noten zum Lied, das gerade in Quavel läuft, und wechselt beim nächsten Lied mit.
Eigenständiges Programm, verbunden über MPRIS2 (Linux). An Quavel selbst ist nichts zu ändern.

## Noten ablegen

Gleicher Name wie das Lied, im selben Ordner oder im Unterordner `Noten`:
`Lied.flac` → `Lied.pdf` oder `Noten/Lied.pdf`

PDF wird angezeigt. `.musicxml`, `.mxl`, `.gp` und `.txt` werden gefunden und extern geöffnet.

## Tasten

| Taste | Wirkung |
|---|---|
| Bild auf/ab, Pfeiltasten | Blättern |
| Leertaste | Abspielen, Pause |
| Rücktaste | 5 Sekunden zurück |
| F11 | Vollbild |

## Bauen

Benötigt Qt 6.4 (Widgets, DBus), zur Laufzeit `poppler-utils`.

    cmake -S . -B build && cmake --build build && ctest --test-dir build

## Lizenz

GPL-3.0-or-later, siehe `COPYING`.
