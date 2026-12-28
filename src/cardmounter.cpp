#include "cardmounter.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace {

bool isFuji(const QJsonObject &disk) {
    return disk.value("vendor").toString().contains("FUJI", Qt::CaseInsensitive)
        || disk.value("model").toString().contains("FUJI", Qt::CaseInsensitive);
}

bool mounted(const QJsonObject &device) {
    for (const QJsonValue &point : device.value("mountpoints").toArray())
        if (!point.toString().isEmpty())
            return true;
    return false;
}

} // namespace

QStringList CardMounter::unmountedFujiFilesystems(const QJsonArray &blockdevices) {
    QStringList paths;
    for (const QJsonValue &value : blockdevices) {
        const QJsonObject disk = value.toObject();
        if (!isFuji(disk))
            continue;
        // A card is usually one partition; some are formatted without any.
        QJsonArray candidates = disk.value("children").toArray();
        if (candidates.isEmpty())
            candidates.append(disk);
        for (const QJsonValue &child : candidates) {
            const QJsonObject fs = child.toObject();
            if (!fs.value("fstype").toString().isEmpty() && !mounted(fs))
                paths << fs.value("path").toString();
        }
    }
    return paths;
}

void CardMounter::mountCards() {
#ifdef Q_OS_MACOS
    // macOS mounts a card by itself. One that isn't mounted was ejected.
    return;
#endif
    if (m_busy)
        return;
    m_busy = true;
    auto *lsblk = new QProcess(this);
    connect(lsblk, &QProcess::finished, this, [this, lsblk] {
        lsblk->deleteLater();
        m_busy = false;
        const QJsonArray devices = QJsonDocument::fromJson(lsblk->readAllStandardOutput())
                                       .object().value("blockdevices").toArray();
        for (const QString &path : unmountedFujiFilesystems(devices)) {
            auto *mount = new QProcess(this);
            connect(mount, &QProcess::finished, this, [this, mount, path](int code) {
                mount->deleteLater();
                if (code != 0)
                    emit failed(tr("Couldn't mount the camera's card (%1): %2")
                                    .arg(path, QString::fromUtf8(mount->readAllStandardError()).trimmed()));
            });
            mount->start("udisksctl", {"mount", "--no-user-interaction", "-b", path});
        }
    });
    connect(lsblk, &QProcess::errorOccurred, this, [this, lsblk](QProcess::ProcessError) {
        lsblk->deleteLater();
        m_busy = false;
        emit failed(tr("Couldn't run lsblk to find the camera's card"));
    });
    lsblk->start("lsblk", {"-J", "-o", "PATH,VENDOR,MODEL,FSTYPE,MOUNTPOINTS"});
}
