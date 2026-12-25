#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>

// A film simulation recipe, in the camera's own custom-slot encoding (the
// values of properties 0xD190-0xD1A2, see docs/research.md), so a slot read
// over USB and a photo's EXIF can be compared field by field. Settings that
// don't change the look (image size, quality, colour space) are left out.
struct Recipe {
    QMap<quint16, int> values;  // property code -> slot value, normalised

    bool isEmpty() const { return values.isEmpty(); }
    bool sameLook(const Recipe &other) const;
    QString filmName() const;

    // From the slot properties read over USB.
    static Recipe fromSlot(const QMap<quint16, int> &raw);
    // From `exiftool -j -n` output for one photo.
    static Recipe fromExif(const QJsonObject &tags);

    // The exiftool tags fromExif reads.
    static QStringList exifTags();

    // Film simulation codes 6-10 and 12-15 are black and white; all but
    // Sepia (10) take warm/cool and magenta/green toning.
    static bool isMono(int film) { return (film >= 6 && film <= 10) || (film >= 12 && film <= 15); }
    static bool isTonedMono(int film) { return film != 10 && isMono(film); }
    static QString filmName(int film);
};

// A named custom slot, C1 to C7.
struct Slot {
    int number = 0;
    QString name;
    QMap<quint16, int> raw;  // as the camera reports them, kept in the cache
    Recipe recipe;           // Recipe::fromSlot(raw)
    bool favorite = false;   // a saved recipe the user starred
    QString example{};       // the photo chosen to show it, a JPEG; empty for the newest
    QString maker{};         // who made the recipe, as the user or its source names them
    QString link{};          // the web page it comes from
};

class SlotCamera;

namespace Recipes {

// Reads every custom slot the camera has (C1-C4 on the X-S10) in USB RAW
// CONV./BACKUP RESTORE mode. It only moves the slot selector, and puts it
// back where it was.
bool readSlots(SlotCamera &camera, QList<Slot> *slotList, QString *error);

// What writing a slot did.
struct WriteReport {
    Slot after;            // the slot as the camera reads back afterwards
    QStringList problems;  // each setting the camera refused or didn't keep
    QString backup;        // the settings backup taken first
};

// Writes one slot: its name and the settings in `raw` (slot encoding) that
// differ from what the camera has. Nothing is written unless the camera
// first hands over a settings backup, saved in `backupDir`, and the slot on
// the camera is still `expected` (so an edit made on the camera meanwhile
// isn't overwritten). Every setting is read back afterwards, since the
// camera can answer OK and keep the old value, and the slot selector is put
// back. Returns false on `error` (nothing written) or any problem.
bool writeSlot(SlotCamera &camera, const Slot &expected, const QString &name, const QMap<quint16, int> &raw,
               const QString &backupDir, WriteReport *report, QString *error);
QString defaultBackupDir();

// A slot name the camera takes: printable ASCII, at most 25 characters.
QString cleanName(const QString &name);
// A saved recipe's name: any letters, as long as a slot's.
QString recipeName(const QString &name);

// What to call a photo: the names of the slots with its exact look, else
// its film simulation.
QString label(const Recipe &photo, const QList<Slot> &slotList);

// Slot values with a recipe's look put over them. What the recipe doesn't
// change keeps the slot's own spelling, and image size and quality stay.
QMap<quint16, int> withLook(const QMap<quint16, int> &slot, const QMap<quint16, int> &recipe);

// The slots last read from the camera, kept so photos can be labelled while
// the camera is in card reader mode or away.
QList<Slot> loadSlots(const QString &path);
bool saveSlots(const QString &path, const QList<Slot> &slotList);
QString defaultSlotsPath();
// The saved recipes, in the same format: a slot's number is the recipe's own.
QString defaultRecipesPath();

} // namespace Recipes
