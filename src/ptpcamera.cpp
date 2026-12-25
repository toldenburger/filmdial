#include "ptpcamera.h"

#include <QCryptographicHash>
#include <QIODevice>
#include <QObject>
#include <QThread>
#include <QtEndian>

#include <libusb.h>

namespace {

constexpr quint16 kFujiVendor = 0x04cb;
constexpr quint16 kCommand = 1, kData = 2, kResponse = 3;
constexpr quint16 kGetDeviceInfo = 0x1001, kOpenSession = 0x1002, kCloseSession = 0x1003;
constexpr quint16 kGetObjectHandles = 0x1007, kGetObjectInfo = 0x1008, kGetObject = 0x1009;
constexpr quint16 kGetDevicePropValue = 0x1015, kSetDevicePropValue = 0x1016;
constexpr quint16 kDeleteObject = 0x100B, kFujiSendObjectInfo = 0x900C, kFujiSendObject = 0x900D;
constexpr quint16 kSessionAlreadyOpen = 0x201E;
constexpr int kChunk = 1 << 20;  // a multiple of every USB packet size

// Reads little-endian PTP values; a read past the end sets `ok` false.
struct Reader {
    const QByteArray &data;
    qsizetype pos = 0;
    bool ok = true;

    template <typename T> T get() {
        if (pos + qsizetype(sizeof(T)) > data.size()) {
            ok = false;
            return T{};
        }
        const T value = qFromLittleEndian<T>(data.constData() + pos);
        pos += sizeof(T);
        return value;
    }
    QString string() {
        const int count = get<quint8>();
        if (count == 0 || !ok)
            return {};
        if (pos + 2 * count > data.size()) {
            ok = false;
            return {};
        }
        QString text = QString::fromUtf16(reinterpret_cast<const char16_t *>(data.constData() + pos), count);
        pos += 2 * count;
        while (text.endsWith(QChar(0)))
            text.chop(1);
        return text;
    }
    QList<quint16> u16s() {
        QList<quint16> values;
        const quint32 count = get<quint32>();
        for (quint32 i = 0; i < count && ok; ++i)
            values << get<quint16>();
        return values;
    }
};

QByteArray container(quint16 type, quint16 code, quint32 transaction, const QList<quint32> &params,
                     const QByteArray &payload = {}) {
    QByteArray bytes(12 + 4 * params.size(), Qt::Uninitialized);
    qToLittleEndian<quint32>(quint32(bytes.size() + payload.size()), bytes.data());
    qToLittleEndian<quint16>(type, bytes.data() + 4);
    qToLittleEndian<quint16>(code, bytes.data() + 6);
    qToLittleEndian<quint32>(transaction, bytes.data() + 8);
    for (int i = 0; i < params.size(); ++i)
        qToLittleEndian<quint32>(params[i], bytes.data() + 12 + 4 * i);
    return bytes + payload;
}

} // namespace

PtpCamera::~PtpCamera() { close(); }

QString PtpCamera::responseName(quint16 code) {
    switch (code) {
    case 0x2001: return "OK";
    case 0x2002: return "GeneralError";
    case 0x2005: return "OperationNotSupported";
    case 0x2009: return "InvalidObjectHandle";
    case 0x200A: return "DevicePropNotSupported";
    case 0x2019: return "DeviceBusy";
    case 0x201C: return "InvalidDevicePropValue";
    case 0: return "no response";
    default: return QString("0x%1").arg(code, 4, 16, QChar('0'));
    }
}

// Eight seconds in all, on the camera's worker thread.
constexpr int kBusyAttempts = 32;
constexpr int kBusyWaitMs = 250;

bool PtpCamera::open(QString *error) {
    close();
    if (libusb_init(&m_context) != 0) {
        *error = QObject::tr("Can't start libusb");
        return false;
    }
    libusb_device **list = nullptr;
    const ssize_t count = libusb_get_device_list(m_context, &list);
    int lastError = 0;
    for (ssize_t i = 0; i < count && !m_handle; ++i) {
        libusb_device_descriptor descriptor;
        if (libusb_get_device_descriptor(list[i], &descriptor) != 0 || descriptor.idVendor != kFujiVendor)
            continue;
        libusb_config_descriptor *config = nullptr;
        if (libusb_get_active_config_descriptor(list[i], &config) != 0)
            continue;
        for (int n = 0; n < config->bNumInterfaces && !m_handle; ++n) {
            const libusb_interface_descriptor &alt = config->interface[n].altsetting[0];
            if (alt.bInterfaceClass != LIBUSB_CLASS_IMAGE)
                continue;
            for (int e = 0; e < alt.bNumEndpoints; ++e) {
                const libusb_endpoint_descriptor &ep = alt.endpoint[e];
                if ((ep.bmAttributes & 3) != LIBUSB_TRANSFER_TYPE_BULK)
                    continue;
                if (ep.bEndpointAddress & LIBUSB_ENDPOINT_IN)
                    m_in = ep.bEndpointAddress;
                else
                    m_out = ep.bEndpointAddress;
                m_maxPacket = ep.wMaxPacketSize;
            }
            libusb_device_handle *handle = nullptr;
            lastError = libusb_open(list[i], &handle);
            if (lastError != 0)
                continue;
            libusb_set_auto_detach_kernel_driver(handle, 1);
            // The desktop's own camera detector (gvfs-gphoto2) takes a camera
            // for a moment as it's plugged in, so busy is worth waiting out.
            for (int attempt = 0; attempt < kBusyAttempts; ++attempt) {
                lastError = libusb_claim_interface(handle, alt.bInterfaceNumber);
                if (lastError != LIBUSB_ERROR_BUSY)
                    break;
                QThread::msleep(kBusyWaitMs);
            }
            if (lastError != 0) {
                libusb_close(handle);
                continue;
            }
            m_handle = handle;
            m_interface = alt.bInterfaceNumber;
        }
        libusb_free_config_descriptor(config);
    }
    libusb_free_device_list(list, 1);

    if (!m_handle) {
        if (lastError == LIBUSB_ERROR_BUSY)
            *error = QObject::tr("Another program is using the camera (a file manager, gvfs or a browser tab). Close it and plug the camera in again.");
        else if (lastError == LIBUSB_ERROR_ACCESS)
            *error = QObject::tr("No permission to open the camera's USB device");
        else
            *error = QObject::tr("No Fujifilm camera found on USB");
        close();
        return false;
    }

    m_transaction = 0;
    quint16 code = transaction(kOpenSession, {1}, nullptr, nullptr);
    if (code == kSessionAlreadyOpen) {
        transaction(kCloseSession, {}, nullptr, nullptr);
        m_transaction = 0;
        code = transaction(kOpenSession, {1}, nullptr, nullptr);
    }
    if (code != OK) {
        *error = QObject::tr("The camera didn't start a session (%1)").arg(responseName(code) + m_usbError);
        close();
        return false;
    }
    return true;
}

void PtpCamera::close() {
    if (m_handle) {
        transaction(kCloseSession, {}, nullptr, nullptr, {}, 2000);
        libusb_release_interface(m_handle, m_interface);
        libusb_close(m_handle);
        m_handle = nullptr;
    }
    if (m_context) {
        libusb_exit(m_context);
        m_context = nullptr;
    }
}

bool PtpCamera::writeAll(const QByteArray &bytes, unsigned timeout) {
    // In 1 MiB pieces: Linux refuses one transfer over its usbfs buffer limit
    // (16 MB by default) with ENOMEM, and a RAF is ~58 MB. The camera reads
    // one stream, ended by the container's length.
    constexpr qsizetype kPiece = 1 << 20;
    for (qsizetype start = 0; start < bytes.size(); start += kPiece) {
        const int size = int(qMin(kPiece, bytes.size() - start));
        int sent = 0;
        const int rc = libusb_bulk_transfer(
            m_handle, m_out, reinterpret_cast<unsigned char *>(const_cast<char *>(bytes.constData() + start)),
            size, &sent, timeout);
        if (rc != 0 || sent != size) {
            m_usbError = QString(": ") + libusb_error_name(rc);
            return false;
        }
    }
    int sent = 0;
    // A transfer that fills its last packet exactly needs a zero-length
    // packet to tell the camera it ended.
    if (bytes.size() % m_maxPacket == 0)
        libusb_bulk_transfer(m_handle, m_out, nullptr, 0, &sent, timeout);
    return true;
}

int PtpCamera::readSome(unsigned char *buffer, int size, unsigned timeout) {
    int got = 0;
    // Skip the zero-length packet that ends a transfer filling its last
    // packet exactly.
    for (int tries = 0; tries < 3; ++tries) {
        const int rc = libusb_bulk_transfer(m_handle, m_in, buffer, size, &got, timeout);
        if (rc != 0) {
            m_usbError = QString(": ") + libusb_error_name(rc);
            return -1;
        }
        if (got > 0)
            return got;
    }
    return 0;
}

quint16 PtpCamera::transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                               const std::function<bool(const char *, int)> &sink, unsigned timeout) {
    if (!m_handle)
        return 0;
    m_usbError.clear();
    const quint32 id = op == kOpenSession ? 0 : ++m_transaction;
    if (!writeAll(container(kCommand, op, id, params), timeout))
        return 0;
    if (out && !writeAll(container(kData, op, id, {}, *out), timeout))
        return 0;

    QByteArray buffer(kChunk, Qt::Uninitialized);
    auto *bytes = reinterpret_cast<unsigned char *>(buffer.data());
    for (;;) {
        int got = readSome(bytes, kChunk, timeout);
        if (got < 12)
            return 0;
        const quint32 length = qFromLittleEndian<quint32>(bytes);
        const quint16 type = qFromLittleEndian<quint16>(bytes + 4);
        const quint16 code = qFromLittleEndian<quint16>(bytes + 6);
        if (type == kResponse)
            return code;
        if (type != kData)
            continue;
        // The data phase: the first chunk carries the 12-byte header.
        quint64 remaining = length > 12 ? length - 12 : 0;
        const char *payload = buffer.constData() + 12;
        int size = got - 12;
        for (;;) {
            const int take = int(qMin<quint64>(quint64(size), remaining));
            if (sink) {
                if (!sink(payload, take))
                    return 0;
            } else if (in) {
                in->append(payload, take);
            }
            remaining -= take;
            if (remaining == 0)
                break;
            got = readSome(bytes, kChunk, timeout);
            if (got <= 0)
                return 0;
            payload = buffer.constData();
            size = got;
        }
    }
}

bool PtpCamera::parseDeviceInfo(const QByteArray &data, DeviceInfo *info) {
    Reader r{data};
    r.get<quint16>();
    r.get<quint32>();
    r.get<quint16>();
    r.string();
    r.get<quint16>();
    info->operations = r.u16s();
    r.u16s();
    info->properties = r.u16s();
    r.u16s();
    r.u16s();
    r.string();
    info->model = r.string();
    info->firmware = r.string();
    return r.ok;
}

bool PtpCamera::parseObjectInfo(const QByteArray &data, ObjectInfo *info) {
    Reader r{data};
    r.get<quint32>();
    info->format = r.get<quint16>();
    r.get<quint16>();
    info->size = r.get<quint32>();
    r.get<quint16>();  // thumb format
    r.get<quint32>();  // thumb size
    for (int i = 0; i < 5; ++i)
        r.get<quint32>();  // thumb width, height, image width, height, bit depth
    r.get<quint32>();  // parent
    r.get<quint16>();  // association type
    r.get<quint32>();  // association desc
    r.get<quint32>();  // sequence number
    info->name = r.string();
    const QString captured = r.string();
    // PTP dates look like 20261220T134530, sometimes with tenths or a zone.
    info->captured = QDateTime::fromString(captured.left(15), "yyyyMMdd'T'HHmmss");
    return r.ok;
}

bool PtpCamera::deviceInfo(DeviceInfo *info, QString *error) {
    QByteArray data;
    const quint16 code = transaction(kGetDeviceInfo, {}, nullptr, &data);
    if (code != OK || !parseDeviceInfo(data, info)) {
        *error = QObject::tr("The camera didn't describe itself (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::objectHandles(QList<quint32> *handles, QString *error) {
    QByteArray data;
    // All storages, any format, parent 0 = every object (0xFFFFFFFF would
    // mean only the top level, just the DCIM folder).
    const quint16 code = transaction(kGetObjectHandles, {0xFFFFFFFF, 0, 0}, nullptr, &data, {}, 60000);
    Reader r{data};
    const quint32 count = r.get<quint32>();
    handles->clear();
    for (quint32 i = 0; i < count && r.ok; ++i)
        handles->append(r.get<quint32>());
    if (code != OK || !r.ok) {
        *error = QObject::tr("The camera didn't list its photos (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::objectInfo(quint32 handle, ObjectInfo *info, QString *error) {
    QByteArray data;
    const quint16 code = transaction(kGetObjectInfo, {handle}, nullptr, &data);
    info->handle = handle;
    if (code != OK || !parseObjectInfo(data, info)) {
        *error = QObject::tr("The camera didn't describe a photo (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::download(quint32 handle, QIODevice *to, QCryptographicHash *hash, QString *error) {
    bool writeFailed = false;
    const quint16 code = transaction(kGetObject, {handle}, nullptr, nullptr, [&](const char *bytes, int size) {
        hash->addData(QByteArrayView(bytes, size));
        writeFailed = to->write(bytes, size) != size;
        return !writeFailed;
    }, 120000);
    if (code != OK) {
        *error = writeFailed ? QObject::tr("Couldn't write the photo to disk")
                             : QObject::tr("The camera stopped sending the photo (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::uploadRaf(const QByteArray &raf, QString *error) {
    // ObjectInfo as X RAW Studio sends it: format 0xF802 or the camera
    // ignores the upload; name FUP_FILE.dat; dates and keywords empty.
    QByteArray info;
    auto u16 = [&](quint16 v) { info.append(reinterpret_cast<const char *>(&v), 2); };
    auto u32 = [&](quint32 v) { info.append(reinterpret_cast<const char *>(&v), 4); };
    u32(0); u16(0xF802); u16(0); u32(quint32(raf.size()));
    u16(0); for (int i = 0; i < 7; ++i) u32(0);  // thumbnail, image size, depth, parent
    u16(0); u32(0); u32(0);                     // association, sequence
    const QString name = "FUP_FILE.dat";
    info.append(char(name.size() + 1));
    for (QChar c : name + QChar(0))
        u16(c.unicode());
    info.append(3, '\0');

    quint16 code = transaction(kFujiSendObjectInfo, {0, 0, 0}, &info, nullptr);
    if (code == OK)
        code = transaction(kFujiSendObject, {}, &raf, nullptr, {}, 180000);
    if (code != OK) {
        *error = QObject::tr("The camera didn't take the RAF (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::fetch(quint32 handle, QByteArray *data, QString *error) {
    data->clear();
    const quint16 code = transaction(kGetObject, {handle}, nullptr, data, {}, 60000);
    if (code != OK) {
        *error = QObject::tr("The camera stopped sending the photo (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::deleteObject(quint32 handle, QString *error) {
    const quint16 code = transaction(kDeleteObject, {handle}, nullptr, nullptr);
    if (code != OK) {
        *error = QObject::tr("The camera kept its converted copy (%1)").arg(responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::settingsBackup(QByteArray *data, QString *error) {
    data->clear();
    QByteArray info;
    quint16 code = transaction(kGetObjectInfo, {0}, nullptr, &info);
    if (code == OK)
        code = transaction(kGetObject, {0}, nullptr, data, {}, 60000);
    // The file names itself; anything else is not a backup to rely on.
    if (code != OK || !data->startsWith("FUJIFILMX-BACKUP")) {
        *error = QObject::tr("The camera didn't hand over its settings backup (%1)")
                     .arg(code == OK ? QStringLiteral("not a backup file") : responseName(code) + m_usbError);
        return false;
    }
    return true;
}

bool PtpCamera::propValue(quint16 prop, QByteArray *value, quint16 *code) {
    value->clear();
    const quint16 c = transaction(kGetDevicePropValue, {prop}, nullptr, value);
    if (code)
        *code = c;
    return c == OK;
}

bool PtpCamera::setPropValue(quint16 prop, const QByteArray &value, quint16 *code) {
    const quint16 c = transaction(kSetDevicePropValue, {prop}, &value, nullptr);
    if (code)
        *code = c;
    return c == OK;
}
