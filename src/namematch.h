// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Vergleicht Notendateinamen ungefähr mit einem Lied. Im Zweifel lieber kein Treffer als falsche Noten:
// Der Titel muss vorkommen (ist er lang, darf ein Wort abweichen), und alles Übrige im Namen muss sich erklären lassen (Interpret, Instrument, Datum ...).
class NameMatcher {
 public:
  NameMatcher(const QString &title, const QString &artist);

  // Ab hier stimmt der ganze Titel, bis auf Tippfehler.
  static constexpr int kWholeTitle = 80;

  // 0 heißt kein Treffer, sonst gilt: je höher, desto besser.
  int Score(const QString &file_name) const;

  struct Word {
    QString text;
    bool separated;  // Davor steht ein Trennzeichen, nicht nur ein Leerzeichen
  };

  // Zerlegt den Namen einmal, um ihn mit vielen Liedern zu vergleichen.
  static QList<QList<Word>> Prepare(const QString &file_name);
  int Score(const QList<QList<Word>> &prepared) const;

 private:
  struct Title {
    QStringList words;
    QString joined;
    bool ambiguous;  // Zu kurz oder zu allgemein, um ohne Interpret eindeutig zu sein
  };

  int ScoreTitle(const Title &title, const QList<Word> &words) const;
  bool HasArtist(const QList<Word> &words) const;

  QList<Title> titles_;
  QList<QStringList> artists_;  // Je Interpret die Wörter ohne Artikel
};
