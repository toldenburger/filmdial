#include "ptplink.h"

#include <QtEndian>

QByteArray PtpLink::container(quint16 type, quint16 code, quint32 transaction, const QList<quint32> &params,
                              const QByteArray &payload) {
    QByteArray bytes(12 + 4 * params.size(), Qt::Uninitialized);
    qToLittleEndian<quint32>(quint32(bytes.size() + payload.size()), bytes.data());
    qToLittleEndian<quint16>(type, bytes.data() + 4);
    qToLittleEndian<quint16>(code, bytes.data() + 6);
    qToLittleEndian<quint32>(transaction, bytes.data() + 8);
    for (int i = 0; i < params.size(); ++i)
        qToLittleEndian<quint32>(params[i], bytes.data() + 12 + 4 * i);
    return bytes + payload;
}

quint16 PtpLink::responseCode(const QByteArray &response) {
    if (response.size() < 12 || qFromLittleEndian<quint16>(response.constData() + 4) != kResponse)
        return 0;
    return qFromLittleEndian<quint16>(response.constData() + 6);
}
