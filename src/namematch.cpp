// SPDX-License-Identifier: GPL-3.0-or-later

#include "namematch.h"

#include <algorithm>
#include <utility>

#include <QHash>
#include <QRegularExpression>
#include <QSet>

namespace {

using Word = NameMatcher::Word;

QSet<QString> Set(const char *words) {
  const QStringList list = QString::fromUtf8(words).split(QLatin1Char(' '), Qt::SkipEmptyParts);
  return QSet<QString>(list.begin(), list.end());
}

// Alle Wörter stehen hier so, wie Words() sie liefert: klein und mit ae, oe, ue, ss.

// Sagen eindeutig, dass es um Noten geht.
const QSet<QString> &SheetWords() {
  static const QSet<QString> kWords = Set(
      "noten notenblatt notenblaetter gitarrennoten klaviernoten sheet sheets sheetmusic leadsheet songsheet partitur score "
      "akkord akkorde accord accorde chord chords tab tabs tabulatur tabulature guitartab guitartabs lyrics songtext liedtext musescore musicxml pdf");
  return kWords;
}

const QSet<QString> &InstrumentWords() {
  static const QSet<QString> kWords = Set(
      "gitarre gitarren guitar akustikgitarre bass bassgitarre ukulele banjo mandoline mandolin klavier piano keyboard orgel organ akkordeon accordion "
      "schlagzeug drum drums percussion trompete trumpet posaune trombone horn tuba saxophon saxofon saxophone sax altsaxophon tenorsaxophon "
      "klarinette clarinet floete querfloete blockfloete flute recorder oboe fagott bassoon geige violine violin bratsche viola cello kontrabass "
      "harfe harp dudelsack stimme stimmen voice voices gesang vocal vocals sopran alt tenor bariton chor choir satb");
  return kWords;
}

// Zusätze zur Fassung, zum Umfang oder zur Herkunft der Noten
const QSet<QString> &VersionWords() {
  static const QSet<QString> kWords = Set(
      "version ver fassung arrangement arr arrangiert transkription transcription bearbeitung solo duett duo trio quartett band orchester "
      "live akustik acoustic unplugged remaster remastered remastert original einfach leicht easy schwer komplett complete full scan kopie copy "
      "seite seiten page pages text strumming pattern patterns zupfmuster fingerpicking fingerstyle begleitung melodie saiten weihnacht weihnachten weihnachtslied none");
  return kWords;
}

// Musikalische Formen und Albumteile: Davon gibt es zu viele, als dass der Name allein genügt.
const QSet<QString> &GenericWords() {
  static const QSet<QString> kWords = Set(
      "intro outro introduction einleitung interlude intermezzo zwischenspiel skit prolog prologue epilog epilogue prelude praeludium ouvertuere overture "
      "finale opening ending theme thema titel title track lied song stueck etuede etude study uebung exercise menuett minuet walzer waltz marsch march "
      "sonate sonata sonatine sonatina konzert concerto sinfonie symphonie symphony nocturne ballade rondo fuge fugue toccata suite scherzo "
      "allegro andante adagio largo presto moderato allegretto satz movement kapitel chapter teil akt act nr no op opus bonus reprise instrumental medley");
  return kWords;
}

const QSet<QString> &Articles() {
  static const QSet<QString> kWords = Set("der die das ein eine the a an le la les el los las");
  return kWords;
}

const QSet<QString> &Connectors() {
  static const QSet<QString> kWords = Set("und and mit with fuer for von by feat ft");
  return kWords;
}

bool IsNumber(const QString &word) {
  return !word.isEmpty() && std::all_of(word.begin(), word.end(), [](const QChar c) { return c.isDigit(); });
}

bool HasDigit(const QString &word) {
  return std::any_of(word.begin(), word.end(), [](const QChar c) { return c.isDigit(); });
}

bool IsYear(const QString &word) {
  return word.length() == 4 && IsNumber(word) && (word.startsWith(QLatin1String("19")) || word.startsWith(QLatin1String("20")));
}

bool IsNoise(const QString &word) { return SheetWords().contains(word) || InstrumentWords().contains(word) || VersionWords().contains(word); }

// Zerlegt einen Namen in vergleichbare Wörter.
QList<Word> Words(QString name) {

  static const QHash<QString, QString> kSame{
      {QStringLiteral("pt"), QStringLiteral("teil")}, {QStringLiteral("part"), QStringLiteral("teil")},
      {QStringLiteral("ii"), QStringLiteral("2")}, {QStringLiteral("iii"), QStringLiteral("3")}, {QStringLiteral("iv"), QStringLiteral("4")},
      {QStringLiteral("vi"), QStringLiteral("6")}, {QStringLiteral("vii"), QStringLiteral("7")}, {QStringLiteral("viii"), QStringLiteral("8")}, {QStringLiteral("ix"), QStringLiteral("9")}};
  static const QString kApostrophes = QString::fromUtf8("'’‘´`′ʼ");

  name = name.normalized(QString::NormalizationForm_KC).toCaseFolded();
  name.replace(QString::fromUtf8("ä"), QLatin1String("ae")).replace(QString::fromUtf8("ö"), QLatin1String("oe")).replace(QString::fromUtf8("ü"), QLatin1String("ue"));
  name.replace(QString::fromUtf8("ß"), QLatin1String("ss")).replace(QString::fromUtf8("ø"), QLatin1String("o")).replace(QString::fromUtf8("ł"), QLatin1String("l"));
  name = name.normalized(QString::NormalizationForm_D);

  // Ohne Leerzeichen im Namen stehen Binde- und Unterstriche für Leerzeichen und trennen nichts.
  const bool spaces = name.contains(QLatin1Char(' '));
  QList<Word> words;
  QString word;
  bool separated = true;
  const auto finish = [&]() {
    if (word.isEmpty()) return;
    words << Word{kSame.value(word, word), separated};
    word.clear();
    separated = false;
  };
  for (const QChar c : std::as_const(name)) {
    if (c.isLetterOrNumber()) {
      word += c;
    }
    else if (!c.isMark() && !kApostrophes.contains(c)) {
      finish();
      if (!c.isSpace() && (spaces || (c != QLatin1Char('-') && c != QLatin1Char('_') && c != QLatin1Char('.')))) separated = true;
    }
  }
  finish();
  return words;

}

QStringList Texts(const QList<Word> &words) {
  QStringList texts;
  for (const Word &word : words) texts << word.text;
  return texts;
}

// Datum und Uhrzeit, wie Scanner und Notizprogramme sie anhängen. Auch mit verlorener erster Ziffer.
QString WithoutDates(QString name) {
  static const QRegularExpression kDates(QStringLiteral(
      "(?<!\\d)(?:\\d{3,4}-\\d{2}(?:-\\d{2})?|\\d{1,2}\\.\\d{1,2}\\.\\d{4}|\\d{2}[.:]\\d{2}(?:[.:]\\d{2})?|(?:19|20)\\d{6}(?:[_-]\\d{6})?|0[12]\\d{5})(?!\\d)"));
  return name.replace(kDates, QStringLiteral(" | "));
}

// Gleich bis auf einen Tippfehler: ein Buchstabe falsch, zu viel, zu wenig oder zwei vertauscht.
bool IsTypo(const QString &a, const QString &b, const int min_length) {

  const qsizetype shorter = std::min(a.length(), b.length());
  const qsizetype longer = std::max(a.length(), b.length());
  if (longer < min_length || longer - shorter > 1 || a.at(0) != b.at(0)) return false;
  if (HasDigit(a) || HasDigit(b)) return false;
  qsizetype start = 0;
  while (start < shorter && a.at(start) == b.at(start)) ++start;
  qsizetype end = 0;
  while (end < shorter - start && a.at(a.length() - 1 - end) == b.at(b.length() - 1 - end)) ++end;
  const qsizetype rest_a = a.length() - start - end;
  const qsizetype rest_b = b.length() - start - end;
  if (rest_a <= 1 && rest_b <= 1) return true;
  return rest_a == 2 && rest_b == 2 && a.at(start) == b.at(start + 1) && a.at(start + 1) == b.at(start);

}

// "in C", "C-Dur", "a moll": Tonart, die nicht zum Titel gehört
bool IsKey(const QList<Word> &words, const qsizetype i) {

  static const QSet<QString> kModes = Set("dur moll major minor");
  static const QRegularExpression kKey(QStringLiteral("^[a-h](is|es|s|b)?$"));
  const QString &word = words.at(i).text;
  if (kModes.contains(word)) return i > 0 && kKey.match(words.at(i - 1).text).hasMatch();
  if (word == QLatin1String("in")) return i + 1 < words.count() && kKey.match(words.at(i + 1).text).hasMatch();
  if (!kKey.match(word).hasMatch()) return false;
  return (i > 0 && words.at(i - 1).text == QLatin1String("in")) || (i + 1 < words.count() && (kModes.contains(words.at(i + 1).text) || InstrumentWords().contains(words.at(i + 1).text)));

}

// Titel ohne Zusätze wie "(Live)" oder "- 2011 Remaster". Zusätze mit Nummern bleiben, sie unterscheiden Stücke.
QString WithoutSuffix(QString title) {

  static const QRegularExpression kBrackets(QStringLiteral("^(.*\\S)\\s*[(\\[]([^()\\[\\]]*)[)\\]]\\s*$"));
  static const QRegularExpression kDash(QStringLiteral("^(.*\\S)\\s+[-–—]\\s+(.*)$"));
  while (true) {
    const QRegularExpressionMatch brackets = kBrackets.match(title);
    const QRegularExpressionMatch match = brackets.hasMatch() ? brackets : kDash.match(title);
    if (!match.hasMatch()) return title;
    const QStringList suffix = Texts(Words(match.captured(2)));
    const bool removable = std::all_of(suffix.begin(), suffix.end(), [&brackets](const QString &word) {
      if (HasDigit(word)) return IsYear(word);
      return word != QLatin1String("teil") && (brackets.hasMatch() || VersionWords().contains(word));
    });
    if (!removable) return title;
    title = match.captured(1);
  }

}

}  // namespace

NameMatcher::NameMatcher(const QString &full_title, const QString &full_artist) {

  // Dateinamen sind kürzer, mehr Text kann nichts beitragen.
  constexpr int kMaxLength = 300;
  const QString title = full_title.left(kMaxLength);
  const QString artist = full_artist.left(kMaxLength);

  const auto add = [this](const QStringList &words) {
    if (words.isEmpty()) return;
    Title result{words, words.join(QString()), false};
    if (std::any_of(titles_.cbegin(), titles_.cend(), [&result](const Title &other) { return other.joined == result.joined; })) return;
    const bool only_generic = std::all_of(words.begin(), words.end(), [](const QString &word) {
      return word.length() < 3 || IsNumber(word) || IsNoise(word) || GenericWords().contains(word) || Articles().contains(word) || Connectors().contains(word);
    });
    result.ambiguous = only_generic || result.joined.length() < 6;
    titles_ << result;
  };
  for (const QString &variant : {title, WithoutSuffix(title)}) {
    const QStringList words = Texts(Words(variant));
    add(words);
    // Der Artikel am Anfang fehlt oft. Bei kurzen Titeln kann er zwei Lieder unterscheiden.
    if (words.count() >= 3 && Articles().contains(words.constFirst())) add(words.mid(1));
  }

  static const QRegularExpression kArtists(QStringLiteral("[,;&/+]|\\b(?:feat|ft|vs|and|und)\\b\\.?"), QRegularExpression::CaseInsensitiveOption);
  for (const QString &name : QStringList{artist} + artist.split(kArtists)) {
    QStringList words = Texts(Words(name));
    words.removeIf([](const QString &word) { return Articles().contains(word) || Connectors().contains(word); });
    if (words.isEmpty() || artists_.contains(words)) continue;
    artists_ << words;
    // "J.B.O." steht im Dateinamen oft als ein Wort.
    const QString joined = words.join(QString());
    if (words.count() > 1 && joined.length() >= 3) artists_ << QStringList{joined};
  }

}

bool NameMatcher::HasArtist(const QList<Word> &words) const {

  return std::any_of(artists_.begin(), artists_.end(), [&words](const QStringList &artist) {
    return std::all_of(artist.begin(), artist.end(), [&words](const QString &name) {
      return std::any_of(words.begin(), words.end(), [&name](const Word &word) { return word.text == name || IsTypo(word.text, name, 6); });
    });
  });

}

int NameMatcher::ScoreTitle(const Title &title, const QList<Word> &words) const {

  int best = 0;
  for (qsizetype begin = 0; begin < words.count(); ++begin) {
    // Zusammen- und Getrenntschreibung ist egal, deshalb zählt die Zeichenfolge.
    QString joined;
    qsizetype end = begin;
    while (end < words.count() && joined.length() < title.joined.length()) joined += words.at(end++).text;
    bool typo = false;
    bool loose = false;
    if (joined != title.joined) {
      end = begin + title.words.count();
      if (end > words.count()) continue;
      QList<qsizetype> wrong;
      for (qsizetype i = 0; i < title.words.count(); ++i) {
        if (words.at(begin + i).text != title.words.at(i)) wrong << i;
      }
      if (wrong.count() != 1) continue;
      const QString &found = words.at(begin + wrong.constFirst()).text;
      const QString &wanted = title.words.at(wrong.constFirst());
      // Ein einzelnes Wort muss lang sein, sonst wird aus einem anderen Lied ein Tippfehler.
      typo = IsTypo(found, wanted, title.words.count() > 1 ? 6 : 10);
      // In einem langen Titel darf ein Wort anders lauten. Nummern und kurze Wörter unterscheiden Lieder und müssen stimmen.
      const auto may_differ = [](const QString &word) { return word.length() >= 3 && !HasDigit(word) && word != QLatin1String("teil"); };
      loose = !typo && !title.ambiguous && title.words.count() >= 5 && title.joined.length() - wanted.length() >= 12 && may_differ(found) && may_differ(wanted);
      if (!typo && !loose) continue;
    }

    const QList<Word> before = words.mid(0, begin);
    const QList<Word> after = words.mid(end);
    const bool artist = HasArtist(before) || HasArtist(after);
    if (title.ambiguous && !artist) continue;

    const auto is_artist = [this, artist](const QString &word) {
      return artist && std::any_of(artists_.begin(), artists_.end(), [&word](const QStringList &names) {
        return std::any_of(names.begin(), names.end(), [&word](const QString &name) { return word == name || IsTypo(word, name, 6); });
      });
    };
    // Vor dem Titel gehört ein Wort wie "Easy" oder "Piano" eher zu einem anderen Titel, außer es ist abgetrennt.
    const bool separated = words.at(begin).separated || std::any_of(before.begin(), before.end(), [](const Word &word) { return SheetWords().contains(word.text); });
    const auto explained = [&is_artist](const QList<Word> &rest, const bool noise) {
      for (qsizetype i = 0; i < rest.count(); ++i) {
        const QString &word = rest.at(i).text;
        const QString previous = i > 0 ? rest.at(i - 1).text : QString();
        const QString next = i + 1 < rest.count() ? rest.at(i + 1).text : QString();
        if (is_artist(word) || SheetWords().contains(word) || (word == QLatin1String("music") && previous == QLatin1String("sheet"))) continue;
        if (noise && (IsNoise(word) || IsKey(rest, i))) continue;
        if ((Connectors().contains(word) || Articles().contains(word)) && (is_artist(next) || (noise && IsNoise(next)))) continue;
        if (IsNumber(word)) {
          // "Trompete 2", "ver 3" und "1. Stimme" zählen die Noten, nicht das Lied.
          if (IsYear(word) || IsNoise(previous) || (rest.at(i).separated && InstrumentWords().contains(next))) continue;
        }
        return false;
      }
      return true;
    };
    // Eine Zahl ganz vorn ist eine laufende Nummer, wenn der Titel selbst keine hat.
    QList<Word> front = before;
    const bool numbered = std::any_of(title.words.begin(), title.words.end(), IsNumber);
    if (!front.isEmpty() && !numbered && !title.ambiguous && IsNumber(front.constFirst().text) && front.constFirst().text.length() <= 3 && (front.count() > 1 ? front.at(1).separated : words.at(begin).separated)) {
      front.removeFirst();
    }

    const auto has_number = [&title](const QList<Word> &rest) {
      for (qsizetype i = 0; i < rest.count(); ++i) {
        const QString &word = rest.at(i).text;
        if (word == QLatin1String("teil")) return true;
        if (HasDigit(word) && !IsYear(word) && !title.words.contains(word) && (i == 0 || !IsNoise(rest.at(i - 1).text))) return true;
      }
      return false;
    };
    int score = 0;
    if (explained(front, separated) && explained(after, true)) score = loose ? 30 : 100;
    // Ein langer Titel samt Interpret ist auch dann eindeutig, wenn Unbekanntes dabeisteht. Nur Nummern dürfen es nicht sein.
    else if (artist && !typo && !loose && title.words.count() >= 3 && title.joined.length() >= 12 && !has_number(before) && !has_number(after)) score = 50;
    if (score == 0) continue;
    best = std::max(best, score + (artist ? 20 : 0) + (typo || loose ? 0 : 10));
  }
  return best;

}

int NameMatcher::Score(const QString &file_name) const { return titles_.isEmpty() ? 0 : Score(Prepare(file_name)); }

QList<QList<NameMatcher::Word>> NameMatcher::Prepare(const QString &file_name) {

  // "Lied (1)" ist eine Kopie.
  static const QRegularExpression kCopy(QStringLiteral("\\s*\\(\\d\\)$"));
  QString name = file_name;
  name.remove(kCopy);
  // Eine Zahlenfolge kann auch zum Titel gehören, deshalb zählt zusätzlich der volle Name.
  QStringList variants{name};
  if (HasDigit(name)) variants << WithoutDates(name);
  QList<QList<Word>> prepared;
  for (const QString &variant : std::as_const(variants)) prepared << Words(variant);
  return prepared;

}

int NameMatcher::Score(const QList<QList<Word>> &prepared) const {

  int best = 0;
  for (const QList<Word> &words : prepared) {
    for (const Title &title : titles_) best = std::max(best, ScoreTitle(title, words));
  }
  return best;

}
