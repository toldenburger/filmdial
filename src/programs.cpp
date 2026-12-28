#include "programs.h"

#include <QCoreApplication>
#include <QStandardPaths>

namespace Programs {

QStringList folders() {
#ifdef Q_OS_MACOS
    return {QCoreApplication::applicationDirPath() + "/../Resources/exiftool", "/opt/homebrew/bin", "/usr/local/bin",
            "/opt/local/bin"};
#else
    return {"/usr/bin/vendor_perl"};
#endif
}

QString path(const QString &name, const QStringList &elsewhere) {
    QString found = QStandardPaths::findExecutable(name);
    if (found.isEmpty())
        found = QStandardPaths::findExecutable(name, elsewhere);
    return found.isEmpty() ? name : found;
}

bool has(const QString &name) { return path(name) != name; }

} // namespace Programs
