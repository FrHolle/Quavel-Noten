// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>
#include <limits>

#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QPdfWriter>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>

#include "pageimage.h"
#include "sheetview.h"

class PageTest : public QObject {
  Q_OBJECT

  QTemporaryDir dir_;

  QString Path(const QString &name) const { return dir_.filePath(name); }

  QString Write(const QString &name, const QByteArray &data) {
    QFile file(Path(name));
    if (!file.open(QIODevice::WriteOnly)) return QString();
    file.write(data);
    return file.fileName();
  }

  // Kleinste gültige PDF mit einer Seite
  QString Pdf(const QString &name, const QByteArray &page, const QByteArray &content = QByteArray(), const QByteArray &info = QByteArray()) {
    const QList<QByteArray> objects{"<</Type/Catalog/Pages 2 0 R>>", "<</Type/Pages/Kids[3 0 R]/Count 1>>", "<</Type/Page/Parent 2 0 R/Contents 4 0 R" + page + ">>", "<</Length " + QByteArray::number(content.size()) + ">>stream\n" + content + "\nendstream"};
    QByteArray data = "%PDF-1.4\n";
    QByteArray xref = "xref\n0 5\n0000000000 65535 f \n";
    for (int i = 0; i < objects.size(); ++i) {
      xref += QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
      data += QByteArray::number(i + 1) + " 0 obj" + objects.at(i) + "endobj\n";
    }
    return Write(name, data + xref + "trailer<</Size 5/Root 1 0 R/Info<<" + info + ">>>>\nstartxref\n" + QByteArray::number(data.size()) + "\n%%EOF");
  }

  static QPixmap Shown(const SheetView &view) { return qobject_cast<QLabel*>(view.widget())->pixmap(); }

  static double Contrast(const QColor &a, const QColor &b) {
    const auto luminance = [](const QColor &color) {
      const auto linear = [](const double value) { return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
      return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
    };
    const double x = luminance(a);
    const double y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
  }

  static QImage Paper(const QColor &color) {
    QImage page(400, 600, QImage::Format_RGB32);
    page.fill(color);
    return page;
  }

 private Q_SLOTS:
  void Size() {
    QCOMPARE(PageSize(QSizeF(600, 800), 1200), QSize(1200, 1600));
    for (const QSizeF &source : {QSizeF(1, 200), QSizeF(1, 3000), QSizeF(0.001, 1e9), QSizeF(1e9, 0.001), QSizeF(14400, 14400)}) {
      for (const int width : {100, 1600, 8000}) {
        const QSize size = PageSize(source, width);
        QVERIFY(!size.isEmpty());
        QVERIFY(size.width() <= width && size.height() <= kMaxPageHeight);
        QVERIFY(static_cast<qint64>(size.width()) * size.height() <= kMaxPagePixels);
      }
    }
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    for (const QSizeF &source : {QSizeF(0, 100), QSizeF(100, 0), QSizeF(-1, 5), QSizeF(nan, 5), QSizeF(5, infinity)}) QVERIFY(PageSize(source, 800).isEmpty());
  }

  void Format() {
    QCOMPARE(ImageFormat("\x89PNG\r\n\x1a\n...."), QByteArray("png"));
    QCOMPARE(ImageFormat("RIFF1234WEBP"), QByteArray("webp"));
    QCOMPARE(ImageFormat("RIFF1234WAVE"), QByteArray());
    QCOMPARE(ImageFormat("<svg xmlns="), QByteArray());
    QCOMPARE(ImageFormat(""), QByteArray());
    // Eine SVG-Datei bleibt auch als PNG verkleidet ungelesen.
    const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"50\" height=\"50\"><rect width=\"50\" height=\"50\"/></svg>";
    QVERIFY(ReadPage(Write(QStringLiteral("x.png"), svg), 100).isNull());
    QVERIFY(ReadPage(Path(QStringLiteral("fehlt.png")), 100).isNull());
    for (const char *format : {"png", "jpg", "bmp"}) {
      const QString path = Path(QStringLiteral("bild.") + QLatin1String(format));
      QVERIFY(Paper(Qt::white).save(path));
      QCOMPARE(ReadPage(path, 200).size(), QSize(200, 300));
    }
  }

  // Beides hat das Programm früher minutenlang blockiert.
  void ExtremePages() {
    SheetView view;
    view.resize(1600, 900);
    view.show();
    QElapsedTimer timer;
    timer.start();
    view.Open({Pdf(QStringLiteral("schmal.pdf"), "/MediaBox[0 0 1 200]")});
    QTRY_VERIFY_WITH_TIMEOUT(view.has_image(), 10000);
    QVERIFY(Shown(view).height() <= kMaxPageHeight);

    QImage narrow(1, 3000, QImage::Format_Grayscale8);
    narrow.fill(Qt::gray);
    QVERIFY(narrow.save(Path(QStringLiteral("schmal.png"))));
    view.Open({Path(QStringLiteral("schmal.png"))});
    QVERIFY(timer.elapsed() < 10000);
    QTRY_VERIFY_WITH_TIMEOUT(view.has_image(), 10000);
    QVERIFY(Shown(view).height() <= kMaxPageHeight);
    QVERIFY(timer.elapsed() < 15000);

    // Gedreht und beschnitten: das Verhältnis stimmt.
    view.Open({Pdf(QStringLiteral("gedreht.pdf"), "/MediaBox[0 0 400 800]/CropBox[0 0 200 800]/Rotate 90")});
    QTRY_VERIFY(view.has_image());
    QVERIFY(qAbs(Shown(view).width() / Shown(view).height() - 4) < 1);
    view.Open({Pdf(QStringLiteral("leer.pdf"), "/MediaBox[0 0 0 0]")});
    QTRY_VERIFY(!qobject_cast<QLabel*>(view.widget())->text().contains(QStringLiteral("geladen")));
  }

  // Titel und andere Angaben dürfen weder Seitenzahl noch Größe oder Drehung vortäuschen.
  void ForgedInfo() {
    SheetView view;
    view.resize(800, 600);
    view.show();
    int number = 0;
    for (const QByteArray &key : {"Title", "Subject", "Keywords", "Author", "Creator", "Producer"}) {
      const QString path = Pdf(QStringLiteral("info%1.pdf").arg(++number), "/MediaBox[0 0 400 200]", QByteArray(), "/" + key + "(x\\nPages: 7\\nPage 1 size: 1 x 100 pts\\nPage 1 rot: 90\\nPage    1 size: 1 x 100 pts\\nPage    1 rot:  90\\n)");
      view.Open({path});
      QTRY_VERIFY2(view.has_image(), key.constData());
      QCOMPARE(view.page_count(), 1);
      QVERIFY2(qAbs(Shown(view).width() - 2 * Shown(view).height()) <= 2, key.constData());
    }
  }

  void DarkContrast() {
    // Sauberes Weiß, graues und gelbliches Papier
    for (const QColor &paper : {QColor(Qt::white), QColor(205, 205, 205), QColor(235, 222, 190)}) {
      QImage page = Paper(paper);
      QPainter painter(&page);
      painter.fillRect(50, 100, 300, 4, QColor(20, 20, 20));
      painter.fillRect(50, 200, 300, 1, QColor(paper.red() / 2, paper.green() / 2, paper.blue() / 2));
      painter.end();
      const QImage dark = DarkPage(page);
      QCOMPARE(dark.size(), page.size());
      const QColor background = dark.pixelColor(10, 10);
      QVERIFY(background.lightness() < 45 && background.lightness() > 20);
      QVERIFY2(Contrast(dark.pixelColor(200, 102), background) >= 7, qPrintable(paper.name()));
      // Halb deckende Linie, wie sie durch Kantenglättung entsteht
      QVERIFY2(Contrast(dark.pixelColor(200, 200), background) >= 4.5, qPrintable(paper.name()));
    }
  }

  void DarkKeepsHue() {
    QImage page = Paper(Qt::white);
    QPainter painter(&page);
    const QList<QColor> colors{QColor(200, 0, 0), QColor(0, 0, 160), QColor(0, 110, 0), QColor(255, 240, 120)};
    for (int i = 0; i < colors.count(); ++i) painter.fillRect(50, 50 + i * 60, 100, 30, colors.at(i));
    painter.end();
    const QImage dark = DarkPage(page);
    for (int i = 0; i < colors.count(); ++i) {
      const int difference = qAbs(dark.pixelColor(100, 65 + i * 60).hue() - colors.at(i).hue());
      QVERIFY(std::min(difference, 360 - difference) <= 4);
    }
    // Text in Farbe bleibt lesbar.
    for (int i = 0; i < 3; ++i) QVERIFY(Contrast(dark.pixelColor(100, 65 + i * 60), dark.pixelColor(5, 5)) >= 3);
  }

  // Noten auf Textmarker, sauber und im Schatten eines Fotos
  void DarkMarker() {
    for (const int level : {255, 150}) {
      QImage page = Paper(QColor(level, level, level));
      QPainter painter(&page);
      painter.fillRect(100, 100, 200, 100, QColor(level, level * 240 / 255, level * 90 / 255));
      painter.fillRect(150, 140, 60, 6, Qt::black);
      painter.end();
      const QImage dark = DarkPage(page);
      QVERIFY(Contrast(dark.pixelColor(180, 143), dark.pixelColor(110, 110)) >= 7);
      QVERIFY(dark.pixelColor(110, 110).saturation() > 100);
    }
  }

  // Foto: Schatten von links nach rechts und Rauschen dürfen keine Flecken hinterlassen.
  void DarkPhoto() {
    QRandomGenerator random(1);
    QImage page(800, 1100, QImage::Format_RGB32);
    for (int y = 0; y < page.height(); ++y) {
      for (int x = 0; x < page.width(); ++x) {
        const int level = 235 - x * 110 / page.width() - y * 40 / page.height() + random.bounded(-6, 7);
        page.setPixelColor(x, y, QColor(level, level * 97 / 100, level * 88 / 100));
      }
    }
    QPainter painter(&page);
    for (int i = 0; i < 5; ++i) painter.fillRect(60, 300 + i * 14, 680, 2, QColor(50, 48, 45));
    painter.end();
    const QImage dark = DarkPage(page);
    int spots = 0;
    for (int y = 500; y < 1000; ++y) {
      for (int x = 20; x < 780; ++x) spots += dark.pixelColor(x, y).lightness() > 75 ? 1 : 0;
    }
    QVERIFY2(spots < 500 * 760 / 200, qPrintable(QString::number(spots)));
    for (const int x : {80, 400, 720}) QVERIFY(Contrast(dark.pixelColor(x, 300), dark.pixelColor(x, 800)) >= 7);
  }

  void DarkOriginalStays() {
    const QImage page = Paper(QColor(20, 20, 20));
    QCOMPARE(DarkPage(page).pixelColor(9, 9), page.pixelColor(9, 9));
    QVERIFY(DarkPage(QImage()).isNull());
  }

  // Umschalten behält Seite und Stelle, auch mitten im Laden.
  void Toggle() {
    const QString path = Path(QStringLiteral("zwei.pdf"));
    {
      QPdfWriter writer(path);
      QPainter painter(&writer);
      painter.fillRect(500, 500, 3000, 500, Qt::black);
      writer.newPage();
      painter.fillRect(500, 500, 3000, 500, Qt::black);
    }
    SheetView view;
    view.resize(700, 400);
    view.show();
    view.Open({path});
    QTRY_VERIFY(view.has_image());
    view.SetPage(2);
    view.SetDark(true);
    const auto corner = [&view]() { return Shown(view).toImage().pixelColor(3, 3).lightness(); };
    QTRY_VERIFY(!Shown(view).isNull() && corner() < 60);
    QCOMPARE(view.page(), 2);
    QTest::qWait(100);
    view.verticalScrollBar()->setValue(200);
    view.SetDark(false);
    QCOMPARE(corner(), 255);
    view.SetDark(true);
    QVERIFY(corner() < 60);
    QTest::qWait(50);
    QCOMPARE(view.verticalScrollBar()->value(), 200);
    // Schnelles Hin und Her: die letzte Wahl gilt, auch wenn die dunkle Fassung noch berechnet wird.
    view.SetDark(false);
    view.SetPage(1);
    QTRY_VERIFY(view.verticalScrollBar()->value() == 0);
    view.SetDark(true);
    view.SetDark(false);
    QTest::qWait(300);
    QCOMPARE(corner(), 255);
    QCOMPARE(view.page(), 1);
  }
};

QTEST_MAIN(PageTest)
#include "page_test.moc"
