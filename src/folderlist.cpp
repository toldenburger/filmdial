#include "folderlist.h"

#include <QDirListing>
#include <QFileInfo>

#include <algorithm>

bool FolderList::isRaw(const QString &name) {
    return name.endsWith(".raf", Qt::CaseInsensitive);
}

bool FolderList::isPhoto(const QString &name) {
    static const QStringList suffixes{"raf", "jpg", "jpeg", "hif", "heif"};
    // "._DSCF0001.RAF" is macOS's note about a photo, not one.
    return !name.startsWith("._") && suffixes.contains(name.section('.', -1).toLower()) && name.contains('.');
}

FolderList FolderList::read(const QString &path, bool dated, const std::atomic_bool *stop) {
    FolderList list;
    list.exists = QFileInfo(path).isDir();
    list.dated = dated;
    if (!list.exists)
        return list;
    for (const auto &entry : QDirListing(path)) {
        if (stop && *stop)
            break;
        // The name decides first: it's here already, the rest is asked for.
        const QString name = entry.fileName();
        if (isPhoto(name)) {
            if (!entry.isFile())
                continue;
            list.photos << File{name, dated ? entry.lastModified(QTimeZone::LocalTime) : QDateTime()};
            list.raws += isRaw(name);
        } else if (entry.isDir()) {
            list.folders << path + (path.endsWith('/') ? "" : "/") + name;
            if (!entry.isSymLink())
                list.realFolders << list.folders.last();
        }
    }
    std::sort(list.photos.begin(), list.photos.end(), [](const File &a, const File &b) { return a.name < b.name; });
    const auto byName = [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; };
    std::sort(list.folders.begin(), list.folders.end(), byName);
    std::sort(list.realFolders.begin(), list.realFolders.end(), byName);
    return list;
}
