#pragma once

#include <QStringList>

// The programs the app calls: exiftool, tesseract and cjxl. They're looked for
// on the PATH, then where they may be without being on it.
namespace Programs {

// On Linux that's Arch's folder for Perl programs. A Mac app opened from
// Finder gets a PATH without Homebrew's and MacPorts' folders, and brings
// exiftool along inside itself.
QStringList folders();

// Where the program is, or just its name when it isn't found, so starting it
// fails and says so.
QString path(const QString &name, const QStringList &elsewhere = folders());
bool has(const QString &name);

} // namespace Programs
