#include <QApplication>

#include "window.h"

int main(int argc, char *argv[]) {

  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("quavel-noten"));
  QApplication::setApplicationDisplayName(QStringLiteral("Quavel Noten"));
  QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

  Window window;
  window.show();
  return QApplication::exec();

}
