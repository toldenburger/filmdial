#pragma once

#include <QObject>
#include <QString>

class QSocketNotifier;
struct udev;
struct udev_monitor;

// Tells the app when a USB device comes or goes, or a filesystem is mounted
// or unmounted, so it can look for the camera again. It listens to udev and
// to the kernel's mount table rather than polling.
class DeviceWatcher : public QObject {
    Q_OBJECT

public:
    explicit DeviceWatcher(QObject *parent = nullptr);
    ~DeviceWatcher() override;

    enum class CameraMode { None, Ptp, CardReader };

    // How a Fujifilm camera is connected right now, read from sysfs. A camera
    // in USB RAW CONV./BACKUP RESTORE mode is a PTP device (class 6); in USB
    // CARD READER mode it is mass storage (class 8).
    static CameraMode fujiCameraMode(const QString &sysfsDevices = "/sys/bus/usb/devices");
    // Which connection the camera is on ("<bus>-<device number>"), new each
    // time it's plugged in or changes USB mode; empty when there's none.
    static QString fujiDevice(const QString &sysfsDevices = "/sys/bus/usb/devices");

signals:
    void changed();

private:
    struct udev *m_udev = nullptr;
    struct udev_monitor *m_monitor = nullptr;
    QSocketNotifier *m_usb = nullptr;
    QSocketNotifier *m_mounts = nullptr;
    int m_mountsFd = -1;
};
