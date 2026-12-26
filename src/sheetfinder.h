#pragma once

#include <QString>
#include <QStringList>

// Sucht Notendateien mit dem Namen des Liedes, im selben Ordner und im Unterordner "Noten".
// PDF-Dateien stehen vorn, weil nur sie im Programm angezeigt werden.
QStringList FindSheets(const QString &song_path);

bool IsPdf(const QString &path);
