#include "rawconvert.h"

#include <QDeadlineTimer>
#include <QFileInfo>
#include <QObject>
#include <QSet>
#include <QThread>
#include <QtEndian>

#include "ptpcamera.h"
#include "recipe.h"

namespace RawConvert {

namespace {

constexpr int kCellBase = 0x1FD;
constexpr quint16 kProfile = 0xD185, kStart = 0xD183;
constexpr quint16 kJpeg = 0x3801;

// Profile cells (zgrimz 06, confirmed for film simulation on the X-S10).
enum Cell {
    DynamicRange = 6, Film = 8, Grain = 9, Chrome = 10, WbSource = 11, WbMode = 12, ShiftR = 13, ShiftB = 14,
    Kelvin = 15, Highlight = 16, Shadow = 17, Color = 18, Sharpness = 19, Noise = 20, MonoWC = 23,
    ChromeBlue = 25, MonoMG = 26, Clarity = 27
};

int signed16(int v) { return v >= 0x8000 ? v - 0x10000 : v; }

} // namespace

int shotRange(const QByteArray &profile) {
    const int range = profile.size() < kCellBase + 4 * (DynamicRange + 1)
                          ? 0 : qFromLittleEndian<qint32>(profile.constData() + kCellBase + 4 * DynamicRange);
    return range == 200 || range == 400 ? range : 100;
}

bool rangeCapped(const QMap<quint16, int> &slotRaw, int shot) {
    const int wanted = slotRaw.value(0xD190, 0xFFFF);
    return shot > 0 && wanted != 0xFFFF && wanted > shot;
}

QByteArray patchProfile(const QByteArray &profile, const QMap<quint16, int> &slotRaw) {
    if (profile.size() < kCellBase + 4 * (Clarity + 1) || !slotRaw.contains(0xD192))
        return {};
    QByteArray out = profile;
    auto set = [&](int cell, int value) { qToLittleEndian<qint32>(value, out.data() + kCellBase + 4 * cell); };
    auto has = [&](quint16 code) { return slotRaw.contains(code); };
    const int film = slotRaw[0xD192];

    set(Film, film);
    // DR Auto has no working profile encoding (zgrimz): keep the shot's.
    if (has(0xD190) && slotRaw[0xD190] != 0xFFFF)
        set(DynamicRange, qMin(slotRaw[0xD190], shotRange(profile)));
    if (has(0xD195))
        set(Grain, slotRaw[0xD195] >= 6 ? 1 : slotRaw[0xD195]);
    if (has(0xD196))
        set(Chrome, slotRaw[0xD196]);
    if (has(0xD197))
        set(ChromeBlue, slotRaw[0xD197]);
    if (has(0xD199)) {
        set(WbSource, 2);  // 2: the mode in cell 12, not the shot's
        set(WbMode, slotRaw[0xD199]);
        if (slotRaw[0xD199] == 0x8007 && has(0xD19C))
            set(Kelvin, slotRaw[0xD19C]);
    }
    for (auto [code, cell] : {std::pair{quint16(0xD19A), ShiftR}, {quint16(0xD19B), ShiftB},
                              {quint16(0xD19D), Highlight}, {quint16(0xD19E), Shadow},
                              {quint16(0xD1A0), Sharpness}, {quint16(0xD1A2), Clarity}})
        if (has(code))
            set(cell, signed16(slotRaw[code]));
    if (has(0xD19F) && !Recipe::isMono(film))
        set(Color, signed16(slotRaw[0xD19F]));
    if (has(0xD1A1))
        set(Noise, slotRaw[0xD1A1]);
    if (Recipe::isTonedMono(film)) {
        if (has(0xD193))
            set(MonoWC, signed16(slotRaw[0xD193]));
        if (has(0xD194))
            set(MonoMG, signed16(slotRaw[0xD194]));
    }
    return out;
}

bool convert(PtpCamera &camera, const QByteArray &raf, const QMap<quint16, int> &slotRaw, QByteArray *jpeg,
             QString *error, int *shot) {
    QList<quint32> listed;
    if (!camera.objectHandles(&listed, error))
        return false;
    QSet<quint32> before(listed.begin(), listed.end());

    if (!camera.uploadRaf(raf, error))
        return false;
    QByteArray profile;
    quint16 code = 0;
    if (!camera.propValue(kProfile, &profile, &code)) {
        // A RAF from another body fails here (docs/research.md).
        *error = QObject::tr("The camera can't convert this RAF (%1). It only converts photos it shot itself.")
                     .arg(PtpCamera::responseName(code));
        return false;
    }
    if (shot)
        *shot = shotRange(profile);
    const QByteArray patched = patchProfile(profile, slotRaw);
    QByteArray back;
    if (patched.isEmpty() || !camera.setPropValue(kProfile, patched, &code) || !camera.propValue(kProfile, &back)
        || back != patched) {
        *error = QObject::tr("The camera didn't take the recipe for the conversion (%1)")
                     .arg(PtpCamera::responseName(code));
        return false;
    }
    QByteArray full(2, '\0');
    qToLittleEndian<quint16>(1, full.data());  // 1 = full size, 0 = reduced
    if (!camera.setPropValue(kStart, full, &code)) {
        *error = QObject::tr("The camera didn't start the conversion (%1)").arg(PtpCamera::responseName(code));
        return false;
    }

    // The result is a new JPEG; the X-S10 also lists the uploaded RAF as a
    // new object. Never start again after a timeout: a late result would
    // be mistaken for the next one's.
    QDeadlineTimer deadline(60000);
    PtpCamera::ObjectInfo result;
    while (result.handle == 0 && !deadline.hasExpired()) {
        QThread::msleep(500);
        if (!camera.objectHandles(&listed, error))
            return false;
        for (quint32 handle : std::as_const(listed)) {
            if (before.contains(handle))
                continue;
            PtpCamera::ObjectInfo info;
            if (camera.objectInfo(handle, &info, error) && info.format == kJpeg) {
                result = info;
                result.handle = handle;
                break;
            }
            before.insert(handle);
        }
    }
    if (result.handle == 0) {
        *error = QObject::tr("The camera didn't finish the conversion within a minute");
        return false;
    }
    if (!camera.fetch(result.handle, jpeg, error))
        return false;
    if (quint64(jpeg->size()) != result.size || !jpeg->startsWith("\xFF\xD8")) {
        *error = QObject::tr("The converted photo arrived incomplete");
        return false;
    }
    // Downloaded whole: the camera's temporary copy can go. Failing to
    // delete it isn't failing the conversion.
    QString ignored;
    camera.deleteObject(result.handle, &ignored);
    return true;
}

QString tagFor(const QString &recipeName) {
    QString tag;
    for (QChar c : recipeName.simplified())
        tag += c.isLetterOrNumber() ? c : QChar('_');
    return tag.isEmpty() ? QString("recipe") : tag;
}

QString outputPath(const QString &rafPath, const QString &recipeName, const QString &folder) {
    const QFileInfo raf(rafPath);
    const QString stem = (folder.isEmpty() ? raf.path() : folder) + "/" + raf.completeBaseName() + "_" + tagFor(recipeName);
    QString path = stem + ".jpg";
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = stem + QString("_%1.jpg").arg(n);
    return path;
}

} // namespace RawConvert
