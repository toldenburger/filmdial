// Listens to udev and to the kernel's mount table.
#include "devicewatcher.h"

#include <QSocketNotifier>

#include <fcntl.h>
#include <libudev.h>
#include <unistd.h>

namespace {

const QString kSysfsDevices = QStringLiteral("/sys/bus/usb/devices");

} // namespace

struct DeviceWatcher::Watch {
    struct udev *udev = nullptr;
    struct udev_monitor *monitor = nullptr;
    int mountsFd = -1;
};

DeviceWatcher::DeviceWatcher(QObject *parent) : QObject(parent), m_watch(new Watch) {
    m_watch->udev = udev_new();
    if (m_watch->udev)
        m_watch->monitor = udev_monitor_new_from_netlink(m_watch->udev, "udev");
    if (m_watch->monitor) {
        udev_monitor_filter_add_match_subsystem_devtype(m_watch->monitor, "usb", "usb_device");
        udev_monitor_filter_add_match_subsystem_devtype(m_watch->monitor, "block", "partition");
        udev_monitor_filter_add_match_subsystem_devtype(m_watch->monitor, "block", "disk");
        udev_monitor_enable_receiving(m_watch->monitor);
        auto *usb = new QSocketNotifier(udev_monitor_get_fd(m_watch->monitor), QSocketNotifier::Read, this);
        connect(usb, &QSocketNotifier::activated, this, [this] {
            // Drain the event; which device it was doesn't matter, the app
            // looks at everything again.
            if (udev_device *device = udev_monitor_receive_device(m_watch->monitor))
                udev_device_unref(device);
            emit changed();
        });
    }

    // The kernel marks /proc/self/mountinfo with an exceptional condition
    // whenever the mount table changes.
    m_watch->mountsFd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (m_watch->mountsFd >= 0) {
        auto *mounts = new QSocketNotifier(m_watch->mountsFd, QSocketNotifier::Exception, this);
        connect(mounts, &QSocketNotifier::activated, this, [this] {
            char buffer[4096];
            ::lseek(m_watch->mountsFd, 0, SEEK_SET);
            while (::read(m_watch->mountsFd, buffer, sizeof buffer) > 0) {
            }
            emit changed();
        });
    }
}

DeviceWatcher::~DeviceWatcher() {
    if (m_watch->mountsFd >= 0)
        ::close(m_watch->mountsFd);
    if (m_watch->monitor)
        udev_monitor_unref(m_watch->monitor);
    if (m_watch->udev)
        udev_unref(m_watch->udev);
}

DeviceWatcher::CameraMode DeviceWatcher::connectedMode() { return fujiCameraMode(kSysfsDevices); }

QString DeviceWatcher::connectedDevice() { return fujiDevice(kSysfsDevices); }
