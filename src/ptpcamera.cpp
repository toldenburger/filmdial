#include "ptpcamera.h"

#include <QCryptographicHash>
#include <QIODevice>
#include <QObject>
#include <QtEndian>

namespace {

constexpr quint16 kGetDeviceInfo = 0x1001, kOpenSession = PtpLink::kOpenSession, kCloseSession = 0x1003;
constexpr quint16 kGetObjectHandles = 0x1007, kGetObjectInfo = 0x1008, kGetObject = 0x1009;
constexpr quint16 kGetDevicePropValue = 0x1015, kSetDevicePropValue = 0x1016;
constexpr quint16 kDeleteObject = 0x100B, kFujiSendObjectInfo = 0x900C, kFujiSendObject = 0x900D;
constexpr quint16 kSessionAlreadyOpen = 0x201E;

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

bool PtpCamera::open(QString *error) {
    close();
    auto link = PtpLink::create();
    if (!link->open(error))
        return false;
    m_link = std::move(link);
    if (m_link->keepsSession())
        return true;

    quint16 code = transaction(kOpenSession, {1}, nullptr, nullptr);
    if (code == kSessionAlreadyOpen) {
        transaction(kCloseSession, {}, nullptr, nullptr);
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
    if (m_link && !m_link->keepsSession())
        transaction(kCloseSession, {}, nullptr, nullptr, {}, 2000);
    m_link.reset();
}

quint16 PtpCamera::transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                               const PtpLink::Sink &sink, unsigned timeout) {
    if (!m_link)
        return 0;
    const quint16 code = m_link->transaction(op, params, out, in, sink, timeout);
    m_usbError = m_link->error();
    return code;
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
