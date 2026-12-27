// SPDX-License-Identifier: GPL-3.0-or-later

#include "appicon.h"

#include <QColor>
#include <QFile>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace {

constexpr qreal kViewBox = 256.0;
constexpr int kSmallMax = 32;
constexpr QRgb kCopper = 0xffc8803f;

// Liest nur, was die eigenen Dateien enthalten: absolute Befehle M, L, C und Z.
QPainterPath ReadPath(const QString &filename) {

  QPainterPath path;
  path.setFillRule(Qt::OddEvenFill);
  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) return path;

  static const QRegularExpression token(QStringLiteral("[MLCZ]|-?[0-9.]+"));
  QXmlStreamReader xml(&file);
  while (!xml.atEnd()) {
    if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("path")) continue;
    const QString data = xml.attributes().value(QLatin1String("d")).toString();
    QChar command;
    QList<qreal> v;
    auto it = token.globalMatch(data);
    while (it.hasNext()) {
      const QString t = it.next().captured();
      if (t.at(0).isLetter()) {
        command = t.at(0);
        v.clear();
        if (command == QLatin1Char('Z')) path.closeSubpath();
        continue;
      }
      v << t.toDouble();
      if (command == QLatin1Char('M') && v.size() == 2) {
        path.moveTo(v[0], v[1]);
        v.clear();
      }
      else if (command == QLatin1Char('L') && v.size() == 2) {
        path.lineTo(v[0], v[1]);
        v.clear();
      }
      else if (command == QLatin1Char('C') && v.size() == 6) {
        path.cubicTo(v[0], v[1], v[2], v[3], v[4], v[5]);
        v.clear();
      }
    }
  }
  return path;

}

class AppIconEngine : public QIconEngine {
 public:
  AppIconEngine()
      : large_(ReadPath(QStringLiteral(":/icons/quavel-noten.svg"))),
        small_(ReadPath(QStringLiteral(":/icons/quavel-noten-klein.svg"))) {}

  void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override {
    const qreal side = qMin(rect.width(), rect.height());
    const qreal pixels = side * painter->device()->devicePixelRatioF();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (mode == QIcon::Disabled) painter->setOpacity(0.4);
    painter->translate(rect.x() + (rect.width() - side) / 2, rect.y() + (rect.height() - side) / 2);
    painter->scale(side / kViewBox, side / kViewBox);
    painter->fillPath(pixels <= kSmallMax ? small_ : large_, QColor::fromRgba(kCopper));
    painter->restore();
  }

  QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
    QPixmap pixmap(size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paint(&painter, QRect(QPoint(0, 0), size), mode, state);
    return pixmap;
  }

  QList<QSize> availableSizes(QIcon::Mode, QIcon::State) override {
    QList<QSize> sizes;
    for (const int s : {16, 22, 24, 32, 48, 64, 128, 256}) sizes << QSize(s, s);
    return sizes;
  }

  QIconEngine *clone() const override { return new AppIconEngine(*this); }

 private:
  QPainterPath large_;
  QPainterPath small_;
};

}  // namespace

QIcon AppIcon() {

  return QIcon(new AppIconEngine);

}
