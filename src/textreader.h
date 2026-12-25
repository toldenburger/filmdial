#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

// Reads the text in a picture with tesseract, on this machine; nothing is
// sent anywhere.
namespace TextReader {

// Three readings, made differently: none gets every picture right, but they
// rarely make the same mistake, so where they differ is worth a look.
// Blocking, so call it from a worker thread. Empty with `error` on failure.
struct Reading {
    QStringList texts;
    // Each line set much larger than the rest, read a few times.
    QList<QStringList> titles;
};
Reading read(const QImage &picture, QString *error);

} // namespace TextReader
