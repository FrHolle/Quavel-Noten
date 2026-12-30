# Quavel Noten

Zeigt die Noten zum Lied, das gerade in Quavel läuft, und wechselt beim nächsten Lied mit.
Eigenständiges Programm für Linux, verbunden über MPRIS2, und als App für Android-Telefone und -Tablets. An Quavel selbst ist nichts zu ändern.
Die folgenden Abschnitte beschreiben das Linux-Programm, Unterschiede der App stehen unter [Android](#android).

[Quavel](https://github.com/FrHolle/Quavel) startet es ab Version 5.5.0 auch über „Werkzeuge“ → „Noten öffnen“.
Dazu muss das Programm installiert sein oder das AppImage ausführbar im Ordner `Applications` im persönlichen Ordner liegen,
mit einem Dateinamen, der mit `quavel-noten` beginnt.

## Noten finden

- **Zuordnen:** „Noten“ → „Dem Lied zuordnen …“ verknüpft beliebige Dateien mit dem laufenden Lied.
  Mehrere zusammen ausgewählte Bilder werden zu den Seiten eines Blattes.
- **Notenordner:** „Noten“ → „Notenordner wählen …“. Der Ordner wird mit Unterordnern durchsucht.
- **Neben dem Lied:** im selben Ordner oder im Unterordner `Noten`.

## Einzelne Dateien öffnen

„Noten“ → „Datei öffnen …“ (Strg+O) zeigt Noten oder Tabs unabhängig vom Lied, auch wenn Quavel nicht läuft.
Eine Leiste weist darauf hin: Die Datei bleibt beim Liedwechsel stehen, bis „Zurück zum laufenden Lied“ gewählt wird.
Eine Zuordnung entsteht dabei nicht.

## Automatische Suche

Automatisch gefunden werden Dateien, die wie die Musikdatei, wie der Titel oder „Interpret - Titel“ heißen.
Diese genauen Treffer stehen immer vor den Vorschlägen.

Passt ein Name nur ungefähr, zeigt das Programm die Datei als **Vorschlag** mit einer Leiste über den Noten.
„Passt, fest zuordnen“ verknüpft sie dauerhaft mit dem Lied. An den Dateien selbst ändert sich nichts.
Erlaubt sind Zusätze wie Interpret, Instrument, „Noten“, „Sheet Music“, Tonart, Datum oder `(1)`,
Umlaute als ae/oe/ue und ein einzelner Tippfehler in längeren Wörtern.
Bei Titeln ab fünf Wörtern darf außerdem ein Wort ganz anders lauten, solange alles Übrige passt.
Steht etwas Unbekanntes im Namen oder weicht eine Nummer ab, gibt es in der Regel keinen Vorschlag.
Kurze und allgemeine Titel wie „Intro“ werden nur zusammen mit dem Interpreten vorgeschlagen.

Bilder mit angehängter Seitenzahl gehören zusammen: `Lied-1.png`, `Lied-2.png`.
Bilder direkt neben dem Lied werden nicht automatisch gezeigt, weil das meist Cover sind.

Eine Zuordnung gilt für den Speicherort des Liedes. Wird es verschoben oder umbenannt, muss sie neu gesetzt werden.

| Format | Anzeige |
|---|---|
| PDF | ja |
| PNG, JPG, BMP, GIF | ja |
| WebP, TIFF | ja, mit den Qt-Bildformaten (`qt6-image-formats-plugins`) |
| Text (`.txt`, `.tab`), etwa Tabs und Akkorde | ja, bis 1 MB |
| MusicXML, MuseScore, Guitar Pro | nur extern öffnen |

## Noten online suchen

„Noten“ → „Noten online suchen …“ sucht Noten und Tabs zu einem oder mehreren Liedern.
Das laufende Lied steht schon in der Liste, weitere kommen aus der Bibliothek, als Musikdateien oder per Ziehen aus Quavel dazu.
Ohne Lied in der Liste lassen sich Titel, Interpret und Komponist auch von Hand eintippen. Übernommene Noten kommen dann ohne Zuordnung in den Notenordner.

- **Freie Noten** zeigt das Programm als Vorschau. „Übernehmen“ legt sie im Notenordner ab und ordnet sie dem Lied zu.
- **Andere Treffer** öffnen sich im Browser. Eine dort geladene Datei übernimmt „Geladene Datei zuordnen …“.

Die Suche nach Tabs bei Songsterr ist anfangs abgeschaltet und lässt sich ankreuzen.

Gesucht wird nur auf Klick oder mit der Eingabetaste im Suchfeld. An die angekreuzten Quellen gehen dabei Titel und Interpret oder Komponist des ausgewählten Liedes, bei „Alle suchen“ die aller noch nicht gesuchten Lieder der Liste, dazu Name und Version des Programms.
Die Quellen sehen auch die IP-Adresse. Musikdateien und Ordner werden nicht übertragen.
Bei Liedern außerhalb der Bibliothek stammen Titel und Interpret aus dem Dateinamen, beides lässt sich vor der Suche ändern.

## Noten umbenennen

„Noten“ → „Noten umbenennen …“ schlägt Namen für Dateien vor, die etwa `Scan 0001.pdf` heißen.
Der Titel kommt aus dem Text der ersten Seite, bei Scans und Bildern aus der Texterkennung (wenn Tesseract installiert ist).
Angekreuzt sind nur Titel, die zu einem Lied der Quavel-Bibliothek passen. Die Bibliothek wird dabei nur gelesen.
Jeder Name lässt sich vorher ändern, vorhandene Dateien werden nie überschrieben, der letzte Durchgang lässt sich zurücknehmen.
Feste Zuordnungen ziehen mit um.

Aus einem Notizen-Export mit Markdown-Dateien und dem Ordner `resources` (Format RAW) übernimmt das Programm Noten mit ihrem ursprünglichen Namen in den Notenordner.
Dort wird kopiert, der Export bleibt unverändert.

## Darstellung

- **Design:** „Noten“ → „Design“ stellt auf Hell, Dunkel oder Automatisch. Automatisch folgt dem System.
- **Dunkle Notenblätter:** „Noten“ → „Dunkle Notenblätter“ zeigt helle Noten auf dunklem Grund.
  Farben bleiben erkennbar, Schatten und graues Papier von Scans und Fotos werden ausgeglichen.
  Das betrifft nur die Anzeige, die Dateien bleiben unverändert.

Sehr große oder extrem schmale Seiten werden verkleinert dargestellt.

## Tasten

| Taste | Wirkung |
|---|---|
| Bild auf/ab, Pfeiltasten | Blättern |
| Leertaste | Abspielen, Pause |
| Rücktaste | 5 Sekunden zurück |
| F11 | Vollbild |

## Android

Die App liegt im Ordner `android/` und läuft ab Android 11. Sie verbindet sich mit der Quavel-App auf demselben Gerät
und braucht keine Berechtigung für Dateien oder Musik: Gelesen wird nur, was du im Auswahlfenster von Android freigibst.
Google-Dienste sind nicht nötig, und außer AndroidX und Kotlin enthält sie keine weiteren Bibliotheken.
Eine fertige APK gibt es noch nicht zum Herunterladen, die App wird vorerst [selbst gebaut](#android-app-bauen).

So geht es los:

1. In der Quavel-App (ab 0.7.0) ein Lied abspielen und Quavel Noten öffnen. Oben stehen Titel und Interpret.
2. „Notenordner wählen“ und den Ordner mit den Noten freigeben. Android lässt den Hauptordner des Speichers und `Download`
   nicht zu, ein eigener Ordner wie `Documents/Noten` geht.
3. Steht „Vorschlag“ über den Noten, ordnet „Passt“ sie dem Lied fest zu. Gibt es mehrere, zeigt „1 von 2“ die Auswahl.

- **Noten finden:** Notenordner mit Unterordnern, feste Zuordnungen, genaue Treffer und Vorschläge wie am Rechner.
  Der Notenordner kann auch in einer Cloud-App liegen. Holt sie Dateien erst nach, liest Quavel Noten den Ordner einige Male neu ein.
  Den Ordner des Liedes kennt die App nicht, dort sucht sie deshalb nicht.
- **Zuordnungen** gelten für Interpret und Titel, nicht für den Speicherort.
- **Steuern:** Abspielen, Pause und 5 Sekunden zurück wirken in Quavel. „Abspielen“ startet auch ein beendetes Quavel.
- **Blättern:** am Rand tippen, wischen oder ein Notenpedal mit Pfeil- oder Bildtasten. Doppeltippen und Spreizen vergrößern,
  Tippen in der Mitte schaltet das Vollbild um. Der Bildschirm bleibt an, solange Noten zu sehen sind.
  Beendet Android die App im Hintergrund, zeigt sie danach wieder dieselben Noten und dieselbe Seite.
- **Tablets:** im Querformat zwei Seiten nebeneinander, bei der Online-Suche Treffer und Vorschau nebeneinander.
- **Online-Suche:** für das laufende Lied oder mit eigener Eingabe, ein Lied nach dem anderen.
- **Einzelne Dateien:** über das Menü oder aus anderen Apps mit „Öffnen mit“ (PDF). „Zum Lied“ führt zurück.
- **Darstellung:** Design und dunkle Notenblätter stehen im Menü.
- **Nicht enthalten:** Noten umbenennen und die Anzeige von TIFF-Bildern.

### Android-App bauen

Bauen mit JDK 17 und dem Android SDK, die Tests brauchen kein Gerät:

    cd android && ./gradlew testDebugUnitTest assembleRelease

Der Release-Build ist vorerst mit dem Android-Testschlüssel des eigenen Rechners signiert.

## Herunterladen

Das AppImage für Linux liegt unter [Releases](https://github.com/FrHolle/Quavel-Noten/releases).
Nach dem Herunterladen ausführbar machen und starten.

## Anforderungen

Linux auf x86_64 mit glibc 2.38 oder neuer für das AppImage.

## Bauen

Benötigt Qt 6.4 (Widgets, DBus, Concurrent, Network) und SQLite 3, zur Laufzeit `poppler-utils`.
Für die Texterkennung beim Umbenennen außerdem `tesseract-ocr` und `tesseract-ocr-deu`, auch neben dem AppImage.

    cmake -S . -B build && cmake --build build && ctest --test-dir build

## Lizenz

GPL-3.0-or-later, siehe `COPYING`.

Das AppImage enthält unveränderte Bibliotheken und Programme Dritter, darunter Qt und Poppler.
Ihre Lizenztexte liegen darin unter `usr/share/doc`. Auf Anfrage über die Issues dieses Repos gibt es den zugehörigen Quelltext.
