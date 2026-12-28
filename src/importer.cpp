#include "importer.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

#include "ptpcamera.h"

namespace Importer {

namespace {

const QStringList kPatterns{"*.JPG", "*.jpg", "*.RAF", "*.raf", "*.HIF", "*.hif", "*.MOV", "*.mov"};

QByteArray hashOf(const QString &path, bool *ok) {
    QFile file(path);
    *ok = file.open(QIODevice::ReadOnly);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (*ok)
        *ok = hash.addData(&file);
    return hash.result();
}

} // namespace

QStringList findCards(const QStringList &mountRoots) {
    QStringList cards;
    for (const QString &root : mountRoots) {
        for (const QFileInfo &volume : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir dcim(volume.filePath() + "/DCIM");
            if (dcim.exists() && !dcim.entryList({"*_FUJI"}, QDir::Dirs).isEmpty())
                cards << dcim.absolutePath();
        }
    }
    return cards;
}

QList<CardFile> listCard(const QString &dcim) {
    QList<CardFile> files;
    for (const QFileInfo &folder : QDir(dcim).entryInfoList({"*_FUJI"}, QDir::Dirs)) {
        for (const QFileInfo &info : QDir(folder.filePath()).entryInfoList(kPatterns, QDir::Files)) {
            files.append({info.absoluteFilePath(), info.fileName(), info.size(), info.lastModified()});
        }
    }
    std::stable_sort(files.begin(), files.end(), [](const CardFile &a, const CardFile &b) {
        return a.modified < b.modified;
    });
    return files;
}

// Always in the library, whatever the camera calls the file.
QString destinationFor(const CardFile &file, const QString &library) {
    return library + "/" + file.modified.date().toString("yyyy-MM-dd") + "/" + QFileInfo(file.name).fileName();
}

bool isImported(const CardFile &file, const QString &library) {
    const QFileInfo existing(destinationFor(file, library));
    return existing.exists() && existing.size() == file.size;
}

Outcome importFile(const CardFile &file, const QString &library, QString *destination, QString *error) {
    bool ok = false;
    const QByteArray sourceHash = hashOf(file.path, &ok);
    if (!ok) {
        *error = QObject::tr("Can't read %1 on the card").arg(file.name);
        return Outcome::Failed;
    }

    // The same name may already be there: the same photo imported before, or
    // a different one after the camera's numbering wrapped round.
    QString target = destinationFor(file, library);
    const QFileInfo info(target);
    for (int n = 2; QFileInfo::exists(target); ++n) {
        bool same = false;
        if (QFileInfo(target).size() == file.size)
            same = hashOf(target, &ok) == sourceHash && ok;
        if (same) {
            *destination = target;
            return Outcome::AlreadyThere;
        }
        target = info.path() + "/" + info.completeBaseName() + "_" + QString::number(n) + "." + info.suffix();
    }

    if (!QDir().mkpath(info.path())) {
        *error = QObject::tr("Can't create the folder %1").arg(info.path());
        return Outcome::Failed;
    }
    QFile source(file.path);
    QSaveFile copy(target);
    copy.setDirectWriteFallback(false);
    if (!source.open(QIODevice::ReadOnly) || !copy.open(QIODevice::WriteOnly)) {
        *error = QObject::tr("Can't copy %1").arg(file.name);
        return Outcome::Failed;
    }
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(1 << 20);
        if (chunk.isEmpty() || copy.write(chunk) != chunk.size()) {
            copy.cancelWriting();
            *error = QObject::tr("Copying %1 stopped part way").arg(file.name);
            return Outcome::Failed;
        }
    }
    if (!copy.commit()) {
        *error = QObject::tr("Can't save %1: %2").arg(file.name, copy.errorString());
        return Outcome::Failed;
    }

    // Read the copy back from disk: only a match proves it arrived whole.
    if (hashOf(target, &ok) != sourceHash || !ok) {
        QFile::remove(target);
        *error = QObject::tr("The copy of %1 didn't match the card").arg(file.name);
        return Outcome::Failed;
    }
    QFile stamped(target);
    if (stamped.open(QIODevice::ReadWrite))
        stamped.setFileTime(file.modified, QFileDevice::FileModificationTime);
    *destination = target;
    return Outcome::Copied;
}

namespace {

bool isMedia(const QString &name) {
    for (const QString &pattern : kPatterns)
        if (name.endsWith(pattern.mid(1)))
            return true;
    return false;
}

// A free name for the file in its day folder: a different photo already
// there under the same name keeps it.
QString freeTarget(const CardFile &file, const QString &library) {
    QString target = destinationFor(file, library);
    const QFileInfo info(target);
    for (int n = 2; QFileInfo::exists(target); ++n)
        target = info.path() + "/" + info.completeBaseName() + "_" + QString::number(n) + "." + info.suffix();
    return target;
}

} // namespace

bool listCamera(PtpCamera &camera, QList<CardFile> *files, QString *error) {
    QList<quint32> handles;
    if (!camera.objectHandles(&handles, error))
        return false;
    files->clear();
    for (quint32 handle : handles) {
        PtpCamera::ObjectInfo info;
        if (!camera.objectInfo(handle, &info, error))
            return false;
        if (info.isFolder() || !isMedia(info.name))
            continue;
        files->append({{}, info.name, qint64(info.size), info.captured, handle});
    }
    std::stable_sort(files->begin(), files->end(), [](const CardFile &a, const CardFile &b) {
        return a.modified < b.modified;
    });
    return true;
}

Outcome importFromCamera(PtpCamera &camera, const CardFile &file, const QString &library, QString *destination,
                         QString *error) {
    if (isImported(file, library)) {
        *destination = destinationFor(file, library);
        return Outcome::AlreadyThere;
    }
    const QString target = freeTarget(file, library);
    if (!QDir().mkpath(QFileInfo(target).path())) {
        *error = QObject::tr("Can't create the folder %1").arg(QFileInfo(target).path());
        return Outcome::Failed;
    }
    QSaveFile copy(target);
    copy.setDirectWriteFallback(false);
    if (!copy.open(QIODevice::WriteOnly)) {
        *error = QObject::tr("Can't save %1: %2").arg(file.name, copy.errorString());
        return Outcome::Failed;
    }
    QCryptographicHash sent(QCryptographicHash::Sha256);
    QString why;
    if (!camera.download(file.handle, &copy, &sent, &why)) {
        copy.cancelWriting();
        *error = QObject::tr("Copying %1 stopped part way").arg(file.name) + ": " + why;
        return Outcome::Failed;
    }
    if (copy.size() != file.size) {
        copy.cancelWriting();
        *error = QObject::tr("The copy of %1 didn't match the card").arg(file.name);
        return Outcome::Failed;
    }
    if (!copy.commit()) {
        *error = QObject::tr("Can't save %1: %2").arg(file.name, copy.errorString());
        return Outcome::Failed;
    }
    // Read the copy back from disk: it must hold exactly what the camera sent.
    bool ok = false;
    if (hashOf(target, &ok) != sent.result() || !ok) {
        QFile::remove(target);
        *error = QObject::tr("The copy of %1 didn't match the card").arg(file.name);
        return Outcome::Failed;
    }
    QFile stamped(target);
    if (file.modified.isValid() && stamped.open(QIODevice::ReadWrite))
        stamped.setFileTime(file.modified, QFileDevice::FileModificationTime);
    *destination = target;
    return Outcome::Copied;
}

QString defaultLibrary() {
    // FILMDIAL_LIBRARY points the app at another library, for trying it out
    // or looking at it with sample photos.
    if (const QString library = qEnvironmentVariable("FILMDIAL_LIBRARY"); !library.isEmpty())
        return library;
    return QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/filmdial";
}

QStringList defaultMountRoots() {
#ifdef Q_OS_MACOS
    return {"/Volumes"};
#else
    return {"/run/media/" + qEnvironmentVariable("USER"), "/media/" + qEnvironmentVariable("USER")};
#endif
}

} // namespace Importer
