#include "exporter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSet>

#include "programs.h"

namespace Exporter {

namespace {

// Gives these free functions tr(), under the "Exporter" context.
struct Text {
    Q_DECLARE_TR_FUNCTIONS(Exporter)
};

bool isRaw(const QFileInfo &info) {
    return info.suffix().compare("raf", Qt::CaseInsensitive) == 0;
}

bool isJpeg(const QFileInfo &info) {
    const QString suffix = info.suffix().toLower();
    return suffix == "jpg" || suffix == "jpeg";
}

// The RAF named `base` in `dir`, whatever the case of its extension.
QString rawNamed(const QDir &dir, const QString &base) {
    for (const char *suffix : {".RAF", ".raf"})
        if (QFileInfo::exists(dir.filePath(base + suffix))) {
#ifdef Q_OS_MACOS
            // DSCF0101.RAF exists there when the file is DSCF0101.raf. Its own
            // name is the one the folders know the photo by.
            const QStringList names = dir.entryList({base + suffix}, QDir::Files);
            if (names.size() == 1)
                return dir.filePath(names.first());
#endif
            return dir.filePath(base + suffix);
        }
    return {};
}

// A name in `folder` that nothing has yet: `name`, else name_2, name_3...
QString freeName(const QDir &folder, const QString &name) {
    const QFileInfo info(name);
    QString candidate = name;
    for (int n = 2; QFileInfo::exists(folder.filePath(candidate)); ++n)
        candidate = QString("%1_%2.%3").arg(info.completeBaseName()).arg(n).arg(info.suffix());
    return candidate;
}

} // namespace

QString rawFor(const QString &path) {
    const QFileInfo info(path);
    if (isRaw(info))
        return info.exists() ? info.absoluteFilePath() : QString();
    const QDir dir = info.absoluteDir();
    const QString base = info.completeBaseName();
    QString raw = rawNamed(dir, base);
    // A conversion is <shot>_<recipe>.jpg; the shot's own name has no "_"
    // on Fujifilm cameras (DSCF6637), so the first one splits them.
    if (raw.isEmpty() && base.contains('_'))
        raw = rawNamed(dir, base.section('_', 0, 0));
    return raw;
}

QStringList jpegsOf(const QString &raf) {
    const QFileInfo info(raf);
    const QString base = info.completeBaseName();
    const QFileInfoList files = info.absoluteDir().entryInfoList(QDir::Files, QDir::Name);
    QSet<QString> raws;
    for (const QFileInfo &file : files)
        if (isRaw(file))
            raws << file.completeBaseName();
    QStringList own, conversions;
    for (const QFileInfo &file : files) {
        QString name = file.completeBaseName();
        if (!isJpeg(file))
            continue;
        if (name == base) {
            own << file.absoluteFilePath();
        } else if (name.startsWith(base + "_")) {
            // DSCF0001_2_DAYDREAM.jpg was made from DSCF0001_2.RAF if that
            // is there, not from DSCF0001.RAF.
            while (name.size() > base.size() && !raws.contains(name))
                name.truncate(name.lastIndexOf('_'));
            if (name == base)
                conversions << file.absoluteFilePath();
        }
    }
    return own + conversions;
}

Plan plan(const QStringList &paths, bool raw, bool jxl, const std::function<QStringList(const QString &raf)> &known) {
    Plan result;
    QSet<QString> rawsTaken, jpegsTaken;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (raw) {
            const QString source = known && isRaw(info) ? path : rawFor(path);
            if (source.isEmpty())
                result.skipped << Text::tr("%1: no RAF beside it").arg(info.fileName());
            else if (!rawsTaken.contains(source)) {
                rawsTaken.insert(source);
                result.jobs << Job{Job::CopyRaw, source, QFileInfo(source).fileName()};
            }
        }
        if (jxl) {
            const QStringList jpegs = isRaw(info) ? (known ? known(path) : jpegsOf(path))
                                    : isJpeg(info) ? QStringList{info.absoluteFilePath()} : QStringList{};
            for (const QString &jpeg : jpegs) {
                if (jpegsTaken.contains(jpeg))
                    continue;
                jpegsTaken.insert(jpeg);
                result.jobs << Job{Job::EncodeJxl, jpeg, QFileInfo(jpeg).completeBaseName() + ".jxl"};
            }
            if (!jpegs.isEmpty())
                continue;
            if (isRaw(info))
                result.skipped << Text::tr("%1: a RAF has no JPEG to encode yet; convert it on the camera first").arg(info.fileName());
            else
                result.skipped << Text::tr("%1: only JPEGs can be encoded as JPEG XL").arg(info.fileName());
        }
    }
    return result;
}

QString run(const Job &job, const QString &folder, QString *error, int quality) {
    const QDir dir(folder);
    if (!dir.exists()) {
        *error = Text::tr("The folder %1 doesn't exist").arg(folder);
        return {};
    }
    const QString target = dir.filePath(freeName(dir, job.name));
    // Written under a hidden name first, so a file with the real name is
    // always complete, and a failure leaves nothing that looks finished.
    const QString part = dir.filePath("." + QFileInfo(target).fileName() + ".part");
    QFile::remove(part);

    if (job.kind == Job::CopyRaw) {
        if (!QFile::copy(job.source, part) || QFileInfo(part).size() != QFileInfo(job.source).size()) {
            QFile::remove(part);
            *error = Text::tr("Couldn't copy %1 to %2").arg(QFileInfo(job.source).fileName(), folder);
            return {};
        }
    } else {
        QProcess cjxl;
        // --lossless_jpeg=0 re-encodes the pixels (smaller) rather than
        // repacking the JPEG; --compress_boxes=0 keeps the EXIF, with the
        // camera's recipe in it, readable by exiftool and photo apps.
        cjxl.start(Programs::path("cjxl"), {"--lossless_jpeg=0", "-q", QString::number(quality), "--compress_boxes=0",
                            job.source, part});
        if (!cjxl.waitForStarted()) {
#ifdef Q_OS_MACOS
            *error = Text::tr("JPEG XL export needs cjxl. Install it with Homebrew: brew install jpeg-xl");
#else
            *error = Text::tr("JPEG XL export needs cjxl, from the libjxl package");
#endif
            return {};
        }
        cjxl.waitForFinished(-1);
        if (cjxl.exitStatus() != QProcess::NormalExit || cjxl.exitCode() != 0 || QFileInfo(part).size() == 0) {
            QFile::remove(part);
            const QString detail = QString::fromUtf8(cjxl.readAllStandardError()).trimmed().section('\n', -1);
            *error = Text::tr("cjxl couldn't encode %1: %2").arg(QFileInfo(job.source).fileName(), detail);
            return {};
        }
    }
    QFile partFile(part);
    partFile.setFileTime(QFileInfo(job.source).lastModified(), QFileDevice::FileModificationTime);
    if (!QFile::rename(part, target)) {
        QFile::remove(part);
        *error = Text::tr("Couldn't save %1 in %2").arg(QFileInfo(target).fileName(), folder);
        return {};
    }
    return target;
}

} // namespace Exporter
