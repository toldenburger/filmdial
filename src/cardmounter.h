#pragma once

#include <QJsonArray>
#include <QObject>
#include <QStringList>

// Mounts the card of a Fujifilm camera in USB CARD READER mode, through
// UDisks2 like a file manager would, so it lands under /run/media/<user>.
// On macOS the system does that itself, under /Volumes.
// Only the camera's own filesystems are touched, never other drives.
class CardMounter : public QObject {
    Q_OBJECT

public:
    explicit CardMounter(QObject *parent = nullptr) : QObject(parent) {}

    // Looks for unmounted filesystems on a Fujifilm drive and mounts them.
    void mountCards();

    // From `lsblk -J` output: the device paths of filesystems on a Fujifilm
    // disk that aren't mounted yet.
    static QStringList unmountedFujiFilesystems(const QJsonArray &blockdevices);

signals:
    void failed(const QString &message);

private:
    bool m_busy = false;
};
