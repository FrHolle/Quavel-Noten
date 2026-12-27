// SPDX-License-Identifier: GPL-3.0-or-later

#include <QPixmap>
#include <QTest>

#include "appicon.h"

class IconTest : public QObject {
  Q_OBJECT

 private slots:
  void DrawsEverySize() {
    const QIcon icon = AppIcon();
    for (const int size : {16, 24, 32, 48, 256}) {
      const QImage image = icon.pixmap(QSize(size, size), 1.0).toImage();
      QCOMPARE(image.size(), QSize(size, size));
      QCOMPARE(qAlpha(image.pixel(0, 0)), 0);
      int solid = 0;
      for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
          if (qAlpha(image.pixel(x, y)) > 200) ++solid;
      QVERIFY2(solid > size * size / 20, qPrintable(QString::number(size)));
      QVERIFY2(solid < size * size / 2, qPrintable(QString::number(size)));
      const QString out = qEnvironmentVariable("ICON_TEST_OUT");
      if (!out.isEmpty()) image.save(QStringLiteral("%1/icon-%2.png").arg(out).arg(size));
    }
  }
};

QTEST_MAIN(IconTest)
#include "icon_test.moc"
