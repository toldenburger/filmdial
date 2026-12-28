#include "devicewatcher.h"

#include <QDir>
#include <QFile>

namespace {

QByteArray readSmall(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

} // namespace

QString DeviceWatcher::fujiDevice(const QString &sysfsDevices) {
    if (sysfsDevices.isEmpty())
        return connectedDevice();
    const QDir root(sysfsDevices);
    for (const QString &name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (!name.contains(':') && readSmall(root.filePath(name + "/idVendor")) == "04cb")
            return readSmall(root.filePath(name + "/busnum")) + "-" + readSmall(root.filePath(name + "/devnum"));
    return {};
}

DeviceWatcher::CameraMode DeviceWatcher::fujiCameraMode(const QString &sysfsDevices) {
    if (sysfsDevices.isEmpty())
        return connectedMode();
    const QDir root(sysfsDevices);
    for (const QString &name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        // Interfaces look like 4-1:1.0; devices like 4-1.
        if (name.contains(':') || readSmall(root.filePath(name + "/idVendor")) != "04cb")
            continue;
        for (const QString &sub : QDir(root.filePath(name)).entryList({name + ":*"}, QDir::Dirs)) {
            const QByteArray cls = readSmall(root.filePath(name + "/" + sub + "/bInterfaceClass"));
            if (cls == "06")
                return CameraMode::Ptp;
            if (cls == "08")
                return CameraMode::CardReader;
        }
    }
    return CameraMode::None;
}
