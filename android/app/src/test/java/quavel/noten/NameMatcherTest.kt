// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import org.junit.Assert.assertEquals
import org.junit.Test

/** Dieselben Fälle wie NameMatch_data() in tests/noten_test.cpp. */
class NameMatcherTest {
    private fun row(title: String, artist: String, file: String, match: Boolean) =
        assertEquals("$title / $artist <- $file", match, NameMatcher(title, artist).score(file) > 0)

    @Test
    fun names() {
        row("Grüne Straße", "Die Seebären", "Grüne Straße - Die Seebären", true)
        row("Grüne Straße", "Die Seebären", "Seebären - Gruene Strasse", true)
        row("Grüne Straße", "Die Seebären", "gruene-strasse-klavier-noten", true)
        row("Grüne Straße", "Die Seebären", "Noten_Grüne Straße_20210304_112233", true)
        row("Grüne Straße", "Die Seebären", "2021-03-04_Gruene_Strasse_Noten", true)
        row("Grüne Straße", "Die Seebären", "Grüne Straße Gitarre Noten 2021-03-04 _ 11.22.33", true)
        row("Grüne Straße", "Die Seebären", "Grüne Straße (Sheet Music) (1)", true)
        row("Grüne Straße", "Die Seebären", "Grüne Straße in C-Dur, 2. Stimme", true)
        row("Grüne Straße", "Die Seebären", "07 - Grüne Straße - Trompete 2", true)
        row("Grüne Straße (Live)", "Die Seebären", "Grüne Straße Akkorde", true)
        row("Grüne Straße - 2011 Remaster", "Die Seebären", "Grüne Straße Akkorde", true)
        row("Don't Row Away", "", "Don´t row away chords", true)
        row("I'll Row Away", "", "I ll row away tabs", true)
        row("The Silver Harbour", "", "Silver Harbour Lyrics", true)
        row("Wellen", "J.O.T.", "JOT Wellen Noten", true)
        row("Grüne Straße", "Die Seebären", "Grüne Strasze Noten", true)
        row("Leuchtturmwärter", "", "Leuchturmwärter Noten", true)
        row("Hafen", "", "Haken Noten", false)
        row("Der Wellenreiter", "", "Der Wellenreiher Noten", true)
        row("Wellenreiter", "", "Wellenbrecher Noten", false)
        row("Laterne", "", "Laterna Noten", false)
        row("Seemann", "Die Seebären", "Mein Onkel ist ein Seemann Noten", false)
        row("Grüne Straße", "Die Seebären", "Grüne Straße Andere Kapelle", false)
        row("Grüne Straße", "Die Seebären", "Grüne Straße am Meer", false)
        row("Boote auf dem Wasser", "Die Seebären", "Seebären Medley Boote auf dem Wasser und Ahoi", true)
        row("Boote auf dem Wasser", "Die Seebären", "Medley Boote auf dem Wasser und Ahoi", false)
        row("Boote auf dem Wasser", "Die Seebären", "Seebären - Boote auf dem Wasser und zurück 2", false)
        row("Living", "", "Easy Living", false)
        row("Der Seemann", "", "Seemann Noten", false)
        row("Boote auf dem weiten Wasser", "Die Seebären", "Boote auf dem weiten Note Noten", true)
        row("Boote auf dem weiten Wasser", "", "Boote auf dem weiten Meer Klavier", true)
        row("Boote auf dem Wasser", "", "Boote auf dem Meer Noten", false)
        row("Boote auf dem weiten Wasser", "", "Boote auf dem Weg Heim", false)
        row("Boote auf dem weiten Wasser", "", "Boote auf dem weiten Meer Ahoi", false)
        row("Boote auf dem weiten Wasser 2", "", "Boote auf dem weiten Wasser 3", false)
        row("Intro", "Die Seebären", "Intro Noten", false)
        row("Intro", "Die Seebären", "Seebären - Intro Noten", true)
        row("Ahoi", "Die Seebären", "Ahoi Klavier", false)
        row("Ahoi", "Die Seebären", "Ahoi Klavier - Seebären", true)
        row("Klavier", "", "Noten Klavier", false)
        row("Etüde 1", "Kunz", "Kunz - Etüde 2", false)
        row("Etüde 1", "Kunz", "Kunz - Etüde 1", true)
        row("Etüde 1", "Kunz", "Kunz - Etüde 11", false)
        row("Etüde", "Kunz", "Kunz - Etüde 2", false)
        row("Etüde 2", "Kunz", "02 Kunz - Etüde", false)
        row("Seefahrt, Pt. 2", "Kunz", "Seefahrt Part II Noten", true)
        row("Seefahrt, Pt. 1", "Kunz", "Seefahrt Part II Noten", false)
        row("Seefahrt", "Kunz", "Seefahrt Teil 2 Noten", false)
        row("Seefahrt (Teil 1)", "Kunz", "Seefahrt Noten", false)
        row("Seefahrt nach Norden (CD1)", "Kunz", "Kunz - Seefahrt nach Norden (CD2)", false)
        row("", "", "Noten", false)
        row("Grüne Straße", "", "", false)
        row("???", "Kunz", "Kunz", false)
    }
}
