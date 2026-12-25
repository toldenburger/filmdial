#include "devicewatcher.h"

#include <QDir>
#include <QFile>
#include <QSocketNotifier>

#include <fcntl.h>
#include <libudev.h>
#include <unistd.h>

namespace {

QByteArray readSmall(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

} // namespace

DeviceWatcher::DeviceWatcher(QObject *parent) : QObject(parent) {
    m_udev = udev_new();
    if (m_udev)
        m_monitor = udev_monitor_new_from_netlink(m_udev, "udev");
    if (m_monitor) {
        udev_monitor_filter_add_match_subsystem_devtype(m_monitor, "usb", "usb_device");
        udev_monitor_filter_add_match_subsystem_devtype(m_monitor, "block", "partition");
        udev_monitor_filter_add_match_subsystem_devtype(m_monitor, "block", "disk");
        udev_monitor_enable_receiving(m_monitor);
        m_usb = new QSocketNotifier(udev_monitor_get_fd(m_monitor), QSocketNotifier::Read, this);
        connect(m_usb, &QSocketNotifier::activated, this, [this] {
            // Drain the event; which device it was doesn't matter, the app
            // looks at everything again.
            if (udev_device *device = udev_monitor_receive_device(m_monitor))
                udev_device_unref(device);
            emit changed();
        });
    }

    // The kernel marks /proc/self/mountinfo with an exceptional condition
    // whenever the mount table changes.
    m_mountsFd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (m_mountsFd >= 0) {
        m_mounts = new QSocketNotifier(m_mountsFd, QSocketNotifier::Exception, this);
        connect(m_mounts, &QSocketNotifier::activated, this, [this] {
            char buffer[4096];
            ::lseek(m_mountsFd, 0, SEEK_SET);
            while (::read(m_mountsFd, buffer, sizeof buffer) > 0) {
            }
            emit changed();
        });
    }
}

DeviceWatcher::~DeviceWatcher() {
    if (m_mountsFd >= 0)
        ::close(m_mountsFd);
    if (m_monitor)
        udev_monitor_unref(m_monitor);
    if (m_udev)
        udev_unref(m_udev);
}

QString DeviceWatcher::fujiDevice(const QString &sysfsDevices) {
    const QDir root(sysfsDevices);
    for (const QString &name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (!name.contains(':') && readSmall(root.filePath(name + "/idVendor")) == "04cb")
            return readSmall(root.filePath(name + "/busnum")) + "-" + readSmall(root.filePath(name + "/devnum"));
    return {};
}

DeviceWatcher::CameraMode DeviceWatcher::fujiCameraMode(const QString &sysfsDevices) {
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
