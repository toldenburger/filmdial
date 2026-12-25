#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

// What's in a folder, read in one go. A folder can be on another computer,
// where asking about each file takes a moment, so this runs off the GUI
// thread, and only asks for what is needed.
struct FolderList {
    struct File {
        QString name;
        QDateTime modified;  // only when asked for
    };
    bool exists = false;
    bool dated = false;  // the files have their times
    QList<File> photos;  // RAFs and JPEGs, by name
    int raws = 0;
    QStringList folders;      // full paths, by name
    QStringList realFolders;  // the same without links to folders

    static bool isRaw(const QString &name);
    static bool isPhoto(const QString &name);
    // Reads one folder. `stop` ends it early, with what it had.
    static FolderList read(const QString &path, bool dated, const std::atomic_bool *stop = nullptr);
};

using FolderLists = QHash<QString, FolderList>;
