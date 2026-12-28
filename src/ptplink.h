#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <functional>
#include <memory>

class QThreadPool;

// How PTP commands reach the camera. On Linux that's libusb, with the USB
// interface to ourselves. On macOS the system keeps every PTP camera for
// itself and passes commands on (docs/developing.md). PtpCamera knows what to
// say to the camera; a link only carries it.
class PtpLink {
public:
    // Takes incoming data piece by piece; false stops it.
    using Sink = std::function<bool(const char *, int)>;

    static constexpr quint16 kCommand = 1, kData = 2, kResponse = 3;
    static constexpr quint16 kOpenSession = 0x1002;

    static std::unique_ptr<PtpLink> create();
    virtual ~PtpLink() = default;

    // Reaches the first Fujifilm camera that offers PTP. Blocks.
    virtual bool open(QString *error) = 0;
    // The system holds the PTP session, so we neither open nor close one.
    virtual bool keepsSession() const = 0;
    // One transaction: command, an optional data phase either way, response.
    // Incoming data goes to `sink` when given, else to `in`. The camera's
    // response code, or 0 without one, and then error() may say why.
    virtual quint16 transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                                const Sink &sink, unsigned timeout) = 0;
    QString error() const { return m_usbError; }

    // Waits for camera jobs in `pool` from the main thread, which on macOS
    // has to go on passing the camera's answers to them meanwhile.
    static void waitForDone(QThreadPool &pool);

    // The bytes of a PTP container, and the code in a response's.
    static QByteArray container(quint16 type, quint16 code, quint32 transaction, const QList<quint32> &params,
                                const QByteArray &payload = {});
    static quint16 responseCode(const QByteArray &response);

protected:
    QString m_usbError;
};
