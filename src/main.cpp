// SPDX-License-Identifier: GPL-3.0-or-later

#include <QApplication>

#include "theme.h"
#include "window.h"

int main(int argc, char *argv[]) {

  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("quavel-noten"));
  QApplication::setApplicationDisplayName(QStringLiteral("Quavel Noten"));
  QApplication::setApplicationVersion(QStringLiteral(VERSION));

  Theme theme;
  Window window(&theme);
  window.show();
  return QApplication::exec();

}
