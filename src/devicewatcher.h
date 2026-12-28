#pragma once

#include <QObject>
#include <QString>

#include <memory>

// Tells the app when a USB device comes or goes, or a filesystem is mounted
// or unmounted, so it can look for the camera again. It listens to the system
// (udev and the kernel's mount table; IOKit and Disk Arbitration on macOS)
// rather than polling.
class DeviceWatcher : public QObject {
    Q_OBJECT

public:
    explicit DeviceWatcher(QObject *parent = nullptr);
    ~DeviceWatcher() override;

    enum class CameraMode { None, Ptp, CardReader };

    // How a Fujifilm camera is connected right now, read from sysfs, or
    // from the system itself when no folder is given. A camera in USB RAW
    // CONV./BACKUP RESTORE mode is a PTP device (class 6); in USB CARD READER
    // mode it is mass storage (class 8).
    static CameraMode fujiCameraMode(const QString &sysfsDevices = {});
    // Which connection the camera is on ("<bus>-<device number>"), new each
    // time it's plugged in or changes USB mode; empty when there's none.
    static QString fujiDevice(const QString &sysfsDevices = {});

signals:
    void changed();

private:
    static CameraMode connectedMode();
    static QString connectedDevice();

    struct Watch;
    std::unique_ptr<Watch> m_watch;
};
