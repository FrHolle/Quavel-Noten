// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import java.text.Normalizer
import kotlin.math.max
import kotlin.math.min

/**
 * Vergleicht Notendateinamen ungefähr mit einem Lied. Im Zweifel lieber kein Treffer als falsche Noten:
 * Der Titel muss vorkommen (ist er lang, darf ein Wort abweichen), und alles Übrige im Namen muss sich erklären lassen (Interpret, Instrument, Datum ...).
 * Entspricht src/namematch.cpp im Desktop-Programm, Änderungen gehören in beide.
 */
class NameMatcher(title: String, artist: String) {

    /** [separated]: Davor steht ein Trennzeichen, nicht nur ein Leerzeichen. */
    data class Word(val text: String, val separated: Boolean)

    /** [ambiguous]: Zu kurz oder zu allgemein, um ohne Interpret eindeutig zu sein. */
    private class Title(val words: List<String>, val joined: String, val ambiguous: Boolean)

    private val titles = mutableListOf<Title>()

    /** Je Interpret die Wörter ohne Artikel. */
    private val artists = mutableListOf<List<String>>()

    init {
        for (variant in listOf(title, withoutSuffix(title))) {
            val words = words(variant).map { it.text }
            addTitle(words)
            // Der Artikel am Anfang fehlt oft. Bei kurzen Titeln kann er zwei Lieder unterscheiden.
            if (words.size >= 3 && words.first() in ARTICLES) addTitle(words.drop(1))
        }
        for (name in listOf(artist) + artist.split(ARTIST_SEPARATOR)) {
            val words = words(name).map { it.text }.filter { it !in ARTICLES && it !in CONNECTORS }
            if (words.isEmpty() || words in artists) continue
            artists += words
            // "J.B.O." steht im Dateinamen oft als ein Wort.
            val joined = words.joinToString("")
            if (words.size > 1 && joined.length >= 3) artists += listOf(joined)
        }
    }

    private fun addTitle(words: List<String>) {
        val joined = words.joinToString("")
        if (words.isEmpty() || titles.any { it.joined == joined }) return
        val onlyGeneric = words.all { it.length < 3 || isNumber(it) || isNoise(it) || it in GENERIC || it in ARTICLES || it in CONNECTORS }
        titles += Title(words, joined, onlyGeneric || joined.length < 6)
    }

    /** 0 heißt kein Treffer, sonst gilt: je höher, desto besser. */
    fun score(fileName: String): Int = if (titles.isEmpty()) 0 else score(prepare(fileName))

    fun score(prepared: List<List<Word>>): Int = prepared.maxOfOrNull { words -> titles.maxOfOrNull { scoreTitle(it, words) } ?: 0 } ?: 0

    private fun isArtistWord(word: String) = artists.any { names -> names.any { word == it || isTypo(word, it, 6) } }

    private fun hasArtist(words: List<Word>) =
        artists.any { artist -> artist.all { name -> words.any { it.text == name || isTypo(it.text, name, 6) } } }

    /** Lässt sich jedes Wort neben dem Titel erklären? */
    private fun explained(rest: List<Word>, noise: Boolean, artist: Boolean): Boolean = rest.indices.all { i ->
        val word = rest[i].text
        val previous = rest.getOrNull(i - 1)?.text.orEmpty()
        val next = rest.getOrNull(i + 1)?.text.orEmpty()
        val known = { w: String -> artist && isArtistWord(w) }
        when {
            known(word) || word in SHEET || (word == "music" && previous == "sheet") -> true
            noise && (isNoise(word) || isKey(rest, i)) -> true
            (word in CONNECTORS || word in ARTICLES) && (known(next) || (noise && isNoise(next))) -> true
            // "Trompete 2", "ver 3" und "1. Stimme" zählen die Noten, nicht das Lied.
            else -> isNumber(word) && (isYear(word) || isNoise(previous) || (rest[i].separated && next in INSTRUMENTS))
        }
    }

    private fun hasNumber(rest: List<Word>, title: Title) = rest.indices.any { i ->
        val word = rest[i].text
        word == "teil" || (hasDigit(word) && !isYear(word) && word !in title.words && (i == 0 || !isNoise(rest[i - 1].text)))
    }

    /** In einem langen Titel darf ein Wort anders lauten. Nummern und kurze Wörter unterscheiden Lieder und müssen stimmen. */
    private fun isLoose(title: Title, found: String, wanted: String) =
        title.words.size >= 5 && title.joined.length - wanted.length >= 12 && !title.ambiguous &&
            listOf(found, wanted).all { it.length >= 3 && !hasDigit(it) && it != "teil" }

    private fun scoreTitle(title: Title, words: List<Word>): Int {
        var best = 0
        for (begin in words.indices) {
            // Zusammen- und Getrenntschreibung ist egal, deshalb zählt die Zeichenfolge.
            val joined = StringBuilder()
            var end = begin
            while (end < words.size && joined.length < title.joined.length) joined.append(words[end++].text)
            var typo = false
            var loose = false
            if (joined.toString() != title.joined) {
                end = begin + title.words.size
                if (end > words.size) continue
                val wrong = title.words.indices.filter { words[begin + it].text != title.words[it] }
                // Ein einzelnes Wort muss lang sein, sonst wird aus einem anderen Lied ein Tippfehler.
                val length = if (title.words.size > 1) 6 else 10
                if (wrong.size != 1) continue
                val found = words[begin + wrong[0]].text
                val wanted = title.words[wrong[0]]
                typo = isTypo(found, wanted, length)
                loose = !typo && isLoose(title, found, wanted)
                if (!typo && !loose) continue
            }

            val before = words.subList(0, begin)
            val after = words.subList(end, words.size)
            val artist = hasArtist(before) || hasArtist(after)
            if (title.ambiguous && !artist) continue

            // Vor dem Titel gehört ein Wort wie "Easy" oder "Piano" eher zu einem anderen Titel, außer es ist abgetrennt.
            val separated = words[begin].separated || before.any { it.text in SHEET }
            // Eine Zahl ganz vorn ist eine laufende Nummer, wenn der Titel selbst keine hat.
            val numbered = title.words.any(::isNumber)
            var front = before
            if (front.isNotEmpty() && !numbered && !title.ambiguous && isNumber(front[0].text) && front[0].text.length <= 3 &&
                (if (front.size > 1) front[1].separated else words[begin].separated)
            ) front = front.drop(1)

            val score = when {
                explained(front, separated, artist) && explained(after, true, artist) -> if (loose) 30 else 100
                // Ein langer Titel samt Interpret ist auch dann eindeutig, wenn Unbekanntes dabeisteht. Nur Nummern dürfen es nicht sein.
                artist && !typo && !loose && title.words.size >= 3 && title.joined.length >= 12 && !hasNumber(before, title) && !hasNumber(after, title) -> 50
                else -> continue
            }
            best = max(best, score + (if (artist) 20 else 0) + (if (typo || loose) 0 else 10))
        }
        return best
    }

    companion object {
        private fun set(words: String) = words.split(' ').toSet()

        // Alle Wörter stehen hier so, wie words() sie liefert: klein und mit ae, oe, ue, ss.

        /** Sagen eindeutig, dass es um Noten geht. */
        private val SHEET = set(
            "noten notenblatt notenblaetter gitarrennoten klaviernoten sheet sheets sheetmusic leadsheet songsheet partitur score " +
                "akkord akkorde accord accorde chord chords tab tabs tabulatur tabulature guitartab guitartabs lyrics songtext liedtext musescore musicxml pdf",
        )
        private val INSTRUMENTS = set(
            "gitarre gitarren guitar akustikgitarre bass bassgitarre ukulele banjo mandoline mandolin klavier piano keyboard orgel organ akkordeon accordion " +
                "schlagzeug drum drums percussion trompete trumpet posaune trombone horn tuba saxophon saxofon saxophone sax altsaxophon tenorsaxophon " +
                "klarinette clarinet floete querfloete blockfloete flute recorder oboe fagott bassoon geige violine violin bratsche viola cello kontrabass " +
                "harfe harp dudelsack stimme stimmen voice voices gesang vocal vocals sopran alt tenor bariton chor choir satb",
        )

        /** Zusätze zur Fassung, zum Umfang oder zur Herkunft der Noten. */
        private val VERSIONS = set(
            "version ver fassung arrangement arr arrangiert transkription transcription bearbeitung solo duett duo trio quartett band orchester " +
                "live akustik acoustic unplugged remaster remastered remastert original einfach leicht easy schwer komplett complete full scan kopie copy " +
                "seite seiten page pages text strumming pattern patterns zupfmuster fingerpicking fingerstyle begleitung melodie saiten weihnacht weihnachten weihnachtslied none",
        )

        /** Musikalische Formen und Albumteile: Davon gibt es zu viele, als dass der Name allein genügt. */
        private val GENERIC = set(
            "intro outro introduction einleitung interlude intermezzo zwischenspiel skit prolog prologue epilog epilogue prelude praeludium ouvertuere overture " +
                "finale opening ending theme thema titel title track lied song stueck etuede etude study uebung exercise menuett minuet walzer waltz marsch march " +
                "sonate sonata sonatine sonatina konzert concerto sinfonie symphonie symphony nocturne ballade rondo fuge fugue toccata suite scherzo " +
                "allegro andante adagio largo presto moderato allegretto satz movement kapitel chapter teil akt act nr no op opus bonus reprise instrumental medley",
        )
        private val ARTICLES = set("der die das ein eine the a an le la les el los las")
        private val CONNECTORS = set("und and mit with fuer for von by feat ft")
        private val MODES = set("dur moll major minor")
        private val SAME = mapOf(
            "pt" to "teil", "part" to "teil", "ii" to "2", "iii" to "3", "iv" to "4", "vi" to "6", "vii" to "7", "viii" to "8", "ix" to "9",
        )
        private const val APOSTROPHES = "'’‘´`′ʼ"

        private val ARTIST_SEPARATOR = Regex("[,;&/+]|\\b(?:feat|ft|vs|and|und)\\b\\.?", RegexOption.IGNORE_CASE)
        private val KEY = Regex("[a-h](is|es|s|b)?")
        private val COPY = Regex("\\s*\\(\\d\\)$")
        private val BRACKETS = Regex("(.*\\S)\\s*[(\\[]([^()\\[\\]]*)[)\\]]\\s*")
        private val DASH = Regex("(.*\\S)\\s+[-–—]\\s+(.*)")

        /** Datum und Uhrzeit, wie Scanner und Notizprogramme sie anhängen. Auch mit verlorener erster Ziffer. */
        private val DATES = Regex(
            "(?<!\\d)(?:\\d{3,4}-\\d{2}(?:-\\d{2})?|\\d{1,2}\\.\\d{1,2}\\.\\d{4}|\\d{2}[.:]\\d{2}(?:[.:]\\d{2})?|(?:19|20)\\d{6}(?:[_-]\\d{6})?|0[12]\\d{5})(?!\\d)",
        )

        private fun isNumber(word: String) = word.isNotEmpty() && word.all { it.isDigit() }
        private fun hasDigit(word: String) = word.any { it.isDigit() }
        private fun isYear(word: String) = word.length == 4 && isNumber(word) && (word.startsWith("19") || word.startsWith("20"))
        private fun isNoise(word: String) = word in SHEET || word in INSTRUMENTS || word in VERSIONS

        /** Zerlegt den Namen einmal, um ihn mit vielen Liedern zu vergleichen. */
        fun prepare(fileName: String): List<List<Word>> {
            // "Lied (1)" ist eine Kopie.
            val name = fileName.replace(COPY, "")
            // Eine Zahlenfolge kann auch zum Titel gehören, deshalb zählt zusätzlich der volle Name.
            return if (hasDigit(name)) listOf(words(name), words(name.replace(DATES, " | "))) else listOf(words(name))
        }

        /** Zerlegt einen Namen in vergleichbare Wörter. */
        private fun words(text: String): List<Word> {
            var name = Normalizer.normalize(text, Normalizer.Form.NFKC).lowercase(java.util.Locale.ROOT)
            name = name.replace("ä", "ae").replace("ö", "oe").replace("ü", "ue").replace("ß", "ss").replace("ø", "o").replace("ł", "l")
            name = Normalizer.normalize(name, Normalizer.Form.NFD)

            // Ohne Leerzeichen im Namen stehen Binde- und Unterstriche für Leerzeichen und trennen nichts.
            val spaces = ' ' in name
            val words = mutableListOf<Word>()
            val word = StringBuilder()
            var separated = true
            fun finish() {
                if (word.isEmpty()) return
                val w = word.toString()
                words += Word(SAME[w] ?: w, separated)
                word.clear()
                separated = false
            }
            for (c in name) {
                if (c.isLetterOrDigit()) {
                    word.append(c)
                } else if (!isMark(c) && c !in APOSTROPHES) {
                    finish()
                    if (!c.isWhitespace() && (spaces || (c != '-' && c != '_' && c != '.'))) separated = true
                }
            }
            finish()
            return words
        }

        private fun isMark(c: Char) =
            c.category == CharCategory.NON_SPACING_MARK || c.category == CharCategory.COMBINING_SPACING_MARK || c.category == CharCategory.ENCLOSING_MARK

        /** Gleich bis auf einen Tippfehler: ein Buchstabe falsch, zu viel, zu wenig oder zwei vertauscht. */
        private fun isTypo(a: String, b: String, minLength: Int): Boolean {
            val shorter = min(a.length, b.length)
            val longer = max(a.length, b.length)
            if (longer < minLength || longer - shorter > 1 || a[0] != b[0] || hasDigit(a) || hasDigit(b)) return false
            var start = 0
            while (start < shorter && a[start] == b[start]) ++start
            var end = 0
            while (end < shorter - start && a[a.length - 1 - end] == b[b.length - 1 - end]) ++end
            val restA = a.length - start - end
            val restB = b.length - start - end
            if (restA <= 1 && restB <= 1) return true
            return restA == 2 && restB == 2 && a[start] == b[start + 1] && a[start + 1] == b[start]
        }

        /** "in C", "C-Dur", "a moll": Tonart, die nicht zum Titel gehört. */
        private fun isKey(words: List<Word>, i: Int): Boolean {
            val word = words[i].text
            val previous = words.getOrNull(i - 1)?.text.orEmpty()
            val next = words.getOrNull(i + 1)?.text.orEmpty()
            if (word in MODES) return KEY.matches(previous)
            if (word == "in") return KEY.matches(next)
            return KEY.matches(word) && (previous == "in" || next in MODES || next in INSTRUMENTS)
        }

        /** Titel ohne Zusätze wie "(Live)" oder "- 2011 Remaster". Zusätze mit Nummern bleiben, sie unterscheiden Stücke. */
        private fun withoutSuffix(text: String): String {
            var title = text.take(MAX_NAME)
            while (true) {
                val brackets = BRACKETS.matchEntire(title)
                val match = brackets ?: DASH.matchEntire(title) ?: return title
                val removable = words(match.groupValues[2]).all { (word) ->
                    if (hasDigit(word)) isYear(word) else word != "teil" && (brackets != null || word in VERSIONS)
                }
                if (!removable) return title
                title = match.groupValues[1]
            }
        }
    }
}
