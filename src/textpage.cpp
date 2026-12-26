// SPDX-License-Identifier: GPL-3.0-or-later

#include "textpage.h"

#include <algorithm>

#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QStringDecoder>

#include "pageimage.h"

namespace {

constexpr qint64 kMaxBytes = 1'000'000;
constexpr int kMaxPages = 500;
constexpr int kLines = 64;  // Zeilen je Seite
constexpr int kMinColumns = 72;
constexpr int kMaxColumns = 140;  // Längere Zeilen werden umbrochen
constexpr int kMargin = 4;  // Rand in Zeichenbreiten

QString Decode(const QByteArray &data) {
  if (const auto encoding = QStringConverter::encodingForData(data)) return QStringDecoder(*encoding).decode(data);
  // Ohne diese Angabe enthält Text keine Nullbytes, andere Dateien fast immer.
  if (data.contains('\0')) return QString();
  QStringDecoder utf8(QStringDecoder::Utf8);
  const QString text = utf8.decode(data);
  return utf8.hasError() ? QString::fromLatin1(data) : text;
}

QStringList Lines(QString text) {
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
  QStringList lines;
  QString line;
  for (const QChar c : std::as_const(text)) {
    if (c == QLatin1Char('\n') || line.size() >= kMaxColumns) {
      lines << line;
      line.clear();
      if (c == QLatin1Char('\n')) continue;
    }
    if (c == QLatin1Char('\t')) line += QString(8 - line.size() % 8, QLatin1Char(' '));
    // Auch Steuerzeichen für die Schreibrichtung fallen weg, sie würden die Spalten verschieben.
    else if (c.category() != QChar::Other_Control && c.category() != QChar::Other_Format) line += c;
  }
  if (!line.isEmpty()) lines << line;
  while (!lines.isEmpty() && lines.constLast().trimmed().isEmpty()) lines.removeLast();
  return lines;
}

}  // namespace

QStringList ReadTextPages(const QString &path) {

  // Keine Geräte oder Pipes, das Lesen könnte ewig dauern.
  if (!QFileInfo(path).isFile()) return QStringList();
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return QStringList();
  const QByteArray data = file.read(kMaxBytes + 1);
  if (data.size() > kMaxBytes) return QStringList();

  const QStringList lines = Lines(Decode(data));
  QStringList pages;
  for (qsizetype start = 0; start < lines.count() && pages.count() < kMaxPages;) {
    qsizetype end = std::min<qsizetype>(start + kLines, lines.count());
    if (end < lines.count()) {
      for (qsizetype i = end; i > start + kLines * 2 / 3; --i) {
        if (!lines.at(i).trimmed().isEmpty()) continue;
        end = i;
        break;
      }
    }
    pages << lines.mid(start, end - start).join(QLatin1Char('\n'));
    start = end;
    while (start < lines.count() && lines.at(start).trimmed().isEmpty()) ++start;
  }
  return pages;

}

QImage DrawTextPage(const QStringList &pages, const int page, const int width) {

  if (page < 0 || page >= pages.count()) return QImage();
  // Alle Seiten in derselben Schriftgröße
  qsizetype columns = kMinColumns;
  for (const QString &text : pages) {
    for (const QString &line : text.split(QLatin1Char('\n'))) columns = std::max(columns, line.size());
  }
  columns += 2 * kMargin;

  QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  font.setPixelSize(100);
  const double advance = QFontMetricsF(font).horizontalAdvance(QLatin1Char('M')) / 100;
  const int pixels = std::max(1, static_cast<int>(width / (advance * static_cast<double>(columns))));
  font.setPixelSize(pixels);
  const double line_height = pixels * 1.3;

  const QStringList lines = pages.at(page).split(QLatin1Char('\n'));
  const QSize size = PageSize(QSizeF(width, line_height * (static_cast<double>(lines.count()) + 4)), width);
  if (size.isEmpty()) return QImage();
  QImage image(size, QImage::Format_RGB32);
  if (image.isNull()) return QImage();
  image.fill(Qt::white);
  QPainter painter(&image);
  painter.scale(static_cast<double>(size.width()) / width, static_cast<double>(size.width()) / width);
  painter.setFont(font);
  painter.setPen(Qt::black);
  const double left = kMargin * advance * pixels;
  for (qsizetype i = 0; i < lines.count(); ++i) painter.drawText(QPointF(left, line_height * (static_cast<double>(i) + 3)), lines.at(i));
  return image;

}
