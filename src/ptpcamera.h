#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

#include <functional>

class QCryptographicHash;
class QIODevice;
struct libusb_context;
struct libusb_device_handle;

// What reading and writing custom slots needs from a camera: device
// properties by value. A separate interface so tests can stand in a fake
// camera that keeps the real one's rules.
class SlotCamera {
public:
    virtual ~SlotCamera() = default;
    virtual bool propValue(quint16 prop, QByteArray *value, quint16 *code = nullptr) = 0;
    virtual bool setPropValue(quint16 prop, const QByteArray &value, quint16 *code = nullptr) = 0;
    // The camera's settings backup file (what Fujifilm's X Acquire saves):
    // object 0 in RAW CONV./BACKUP RESTORE mode. Only reads.
    virtual bool settingsBackup(QByteArray *data, QString *error) = 0;
};

// A PTP session with a Fujifilm camera over USB, through libusb. Calls block,
// so use it from a worker thread, one session at a time: the camera answers
// one program only. Protocol notes are in docs/research.md.
class PtpCamera : public SlotCamera {
public:
    static constexpr quint16 OK = 0x2001;

    struct DeviceInfo {
        QString model;
        QString firmware;
        QList<quint16> operations;
        QList<quint16> properties;
    };

    struct ObjectInfo {
        quint32 handle = 0;
        quint16 format = 0;
        quint64 size = 0;
        QString name;
        QDateTime captured;
        bool isFolder() const { return format == 0x3001; }
    };

    PtpCamera() = default;
    ~PtpCamera() override;
    PtpCamera(const PtpCamera &) = delete;
    PtpCamera &operator=(const PtpCamera &) = delete;

    // Opens the first Fujifilm camera that offers PTP and starts a session.
    bool open(QString *error);
    void close();

    bool deviceInfo(DeviceInfo *info, QString *error);
    // Every object on every card, folders included.
    bool objectHandles(QList<quint32> *handles, QString *error);
    bool objectInfo(quint32 handle, ObjectInfo *info, QString *error);
    // Streams an object to `to`, adding each chunk to `hash` on the way.
    bool download(quint32 handle, QIODevice *to, QCryptographicHash *hash, QString *error);

    bool propValue(quint16 prop, QByteArray *value, quint16 *code = nullptr) override;
    bool setPropValue(quint16 prop, const QByteArray &value, quint16 *code = nullptr) override;
    bool settingsBackup(QByteArray *data, QString *error) override;

    // RAW conversion (docs/research.md): hands a RAF to the camera with
    // Fujifilm's own upload pair 0x900C/0x900D.
    bool uploadRaf(const QByteArray &raf, QString *error);
    bool fetch(quint32 handle, QByteArray *data, QString *error);
    bool deleteObject(quint32 handle, QString *error);

    // Parsers, public so tests can feed them bytes.
    static bool parseDeviceInfo(const QByteArray &data, DeviceInfo *info);
    static bool parseObjectInfo(const QByteArray &data, ObjectInfo *info);
    static QString responseName(quint16 code);

private:
    // One transaction: command, an optional data phase either way, response.
    // Incoming data goes to `sink` chunk by chunk when given, else to `in`.
    quint16 transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                        const std::function<bool(const char *, int)> &sink = {}, unsigned timeout = 10000);
    bool writeAll(const QByteArray &bytes, unsigned timeout);
    int readSome(unsigned char *buffer, int size, unsigned timeout);

    libusb_context *m_context = nullptr;
    libusb_device_handle *m_handle = nullptr;
    int m_interface = -1;
    unsigned char m_in = 0;
    unsigned char m_out = 0;
    int m_maxPacket = 512;
    quint32 m_transaction = 0;
    QString m_usbError;
};
