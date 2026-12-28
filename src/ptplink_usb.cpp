// PTP straight over USB, through libusb: everywhere but on macOS.
#include "ptplink.h"

#include <QObject>
#include <QThread>
#include <QThreadPool>
#include <QtEndian>

#include <libusb.h>

namespace {

constexpr quint16 kFujiVendor = 0x04cb;
constexpr int kChunk = 1 << 20;  // a multiple of every USB packet size
// Eight seconds in all, on the camera's worker thread.
constexpr int kBusyAttempts = 32;
constexpr int kBusyWaitMs = 250;

class UsbLink : public PtpLink {
public:
    ~UsbLink() override;
    bool open(QString *error) override;
    bool keepsSession() const override { return false; }
    quint16 transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                        const Sink &sink, unsigned timeout) override;

private:
    bool writeAll(const QByteArray &bytes, unsigned timeout);
    int readSome(unsigned char *buffer, int size, unsigned timeout);

    libusb_context *m_context = nullptr;
    libusb_device_handle *m_handle = nullptr;
    int m_interface = -1;
    unsigned char m_in = 0;
    unsigned char m_out = 0;
    int m_maxPacket = 512;
    quint32 m_transaction = 0;
};

UsbLink::~UsbLink() {
    if (m_handle) {
        libusb_release_interface(m_handle, m_interface);
        libusb_close(m_handle);
    }
    if (m_context)
        libusb_exit(m_context);
}

bool UsbLink::open(QString *error) {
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
        return false;
    }
    return true;
}

bool UsbLink::writeAll(const QByteArray &bytes, unsigned timeout) {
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

int UsbLink::readSome(unsigned char *buffer, int size, unsigned timeout) {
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

quint16 UsbLink::transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                               const Sink &sink, unsigned timeout) {
    if (!m_handle)
        return 0;
    m_usbError.clear();
    // A session counts its commands from its own start.
    if (op == kOpenSession)
        m_transaction = 0;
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

} // namespace

std::unique_ptr<PtpLink> PtpLink::create() { return std::make_unique<UsbLink>(); }

void PtpLink::waitForDone(QThreadPool &pool) { pool.waitForDone(); }
