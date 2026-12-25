#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>

class PtpCamera;

// In-camera RAW conversion: the camera's own processor renders a RAF it
// shot, with a recipe, in USB RAW CONV./BACKUP RESTORE mode. Measured on the
// X-S10 in docs/research.md.
namespace RawConvert {

// The conversion profile (property 0xD185) with a slot's recipe written
// into it: int32 cells from offset 0x1FD. Only look settings change; image
// size, quality, file type and anything the recipe leaves open (DR Auto)
// stay as the camera read them for this RAF. Empty if the profile is too
// short to hold the cells.
//
// Dynamic range is capped at what the photo was shot with: more needs the
// darker exposure the camera makes for it, and without that the X-S10
// returns the photo in green instead of refusing (docs/research.md).
QByteArray patchProfile(const QByteArray &profile, const QMap<quint16, int> &slotRaw);

// The dynamic range (100, 200 or 400) a profile says its photo was shot with.
int shotRange(const QByteArray &profile);

// Uploads `raf`, writes the profile, converts at full size, and downloads
// the JPEG. The camera's temporary copy is deleted only once it downloaded
// whole, and only that object: a new JPEG that wasn't listed before.
// `shot` gets the photo's own dynamic range.
bool convert(PtpCamera &camera, const QByteArray &raf, const QMap<quint16, int> &slotRaw, QByteArray *jpeg,
             QString *error, int *shot = nullptr);

// Whether converting with `slotRaw` was held back to the photo's own range.
bool rangeCapped(const QMap<quint16, int> &slotRaw, int shot);

// Where a conversion is saved: beside the RAF, named after the recipe,
// e.g. 2026-12-20/DSCF6637_DAYDREAM.jpg. Never an existing file.
// A recipe's name as it is in a file name: letters, digits and "_".
QString tagFor(const QString &recipeName);

QString outputPath(const QString &rafPath, const QString &recipeName, const QString &folder = {});

} // namespace RawConvert
