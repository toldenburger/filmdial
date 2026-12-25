#include "recipe.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QObject>
#include <QStandardPaths>
#include <QtEndian>

#include <cmath>

#include "ptpcamera.h"
#include "recipefields.h"

namespace {

// Slot property codes (docs/research.md).
constexpr quint16 kDynamicRange = 0xD190, kFilm = 0xD192, kMonoWC = 0xD193, kMonoMG = 0xD194, kGrain = 0xD195,
                  kChrome = 0xD196, kChromeBlue = 0xD197, kWhiteBalance = 0xD199, kShiftR = 0xD19A,
                  kShiftB = 0xD19B, kKelvin = 0xD19C, kHighlight = 0xD19D, kShadow = 0xD19E, kColor = 0xD19F,
                  kSharpness = 0xD1A0, kNoise = 0xD1A1, kClarity = 0xD1A2;
constexpr int kWbKelvin = 0x8007;
constexpr int kDrAuto = 0xFFFF;


// High ISO NR in a slot is a lookup code; store the step, -4..+4.
int noiseStep(int code) {
    static const QMap<int, int> steps{{0x8000, -4}, {0x7000, -3}, {0x4000, -2}, {0x3000, -1}, {0x2000, 0},
                                      {0x1000, 1}, {0x0000, 2}, {0x6000, 3}, {0x5000, 4}};
    return steps.value(code, 0);
}

int signed16(int v) { return v >= 0x8000 ? v - 0x10000 : v; }

} // namespace

QStringList Recipe::exifTags() {
    return {"FilmMode", "Saturation", "Sharpness", "WhiteBalance", "WhiteBalanceFineTune", "ColorTemperature",
            "NoiseReduction", "Clarity", "ShadowTone", "HighlightTone", "GrainEffectRoughness", "GrainEffectSize",
            "ColorChromeEffect", "ColorChromeFXBlue", "DynamicRangeSetting", "DevelopmentDynamicRange",
            "BWAdjustment", "BWMagentaGreen"};
}

Recipe Recipe::fromSlot(const QMap<quint16, int> &raw) {
    Recipe r;
    auto has = [&](quint16 code) { return raw.contains(code); };
    if (!has(kFilm))
        return r;
    const int film = raw[kFilm];
    r.values[kFilm] = film;
    if (has(kDynamicRange))
        r.values[kDynamicRange] = raw[kDynamicRange];
    if (has(kGrain))
        r.values[kGrain] = raw[kGrain] >= 6 ? 1 : raw[kGrain];  // Off may read back as 6 or 7
    for (quint16 code : {kChrome, kChromeBlue, kWhiteBalance})
        if (has(code))
            r.values[code] = raw[code];
    for (quint16 code : {kShiftR, kShiftB, kHighlight, kShadow, kSharpness, kClarity})
        if (has(code))
            r.values[code] = signed16(raw[code]);
    if (has(kKelvin) && raw.value(kWhiteBalance) == kWbKelvin)
        r.values[kKelvin] = raw[kKelvin];
    if (has(kColor) && !isMono(film))
        r.values[kColor] = signed16(raw[kColor]);
    if (has(kNoise))
        r.values[kNoise] = noiseStep(raw[kNoise]);
    if (isTonedMono(film)) {
        if (has(kMonoWC))
            r.values[kMonoWC] = signed16(raw[kMonoWC]);
        if (has(kMonoMG))
            r.values[kMonoMG] = signed16(raw[kMonoMG]);
    }
    return r;
}

// The EXIF codes are exiftool's (Image::ExifTool::FujiFilm), read with -n.
Recipe Recipe::fromExif(const QJsonObject &tags) {
    Recipe r;
    auto num = [&](const char *tag, int fallback = 0) {
        const QJsonValue v = tags.value(tag);
        return v.isDouble() ? int(std::lround(v.toDouble())) : fallback;
    };
    auto has = [&](const char *tag) { return tags.value(tag).isDouble() || tags.value(tag).isString(); };

    static const QMap<int, int> monoFilms{{0x300, 6}, {0x302, 7}, {0x301, 8}, {0x303, 9}, {0x310, 10},
                                          {0x500, 12}, {0x502, 13}, {0x501, 14}, {0x503, 15}};
    static const QMap<int, int> colorFilms{{0x000, 1}, {0x200, 2}, {0x400, 2}, {0x120, 3}, {0x501, 4},
                                           {0x500, 5}, {0x600, 11}, {0x700, 16}, {0x800, 17}, {0x900, 18},
                                           {0xa00, 19}, {0xb00, 20}};
    static const QMap<int, int> color{{0x0, 0}, {0x80, 10}, {0x100, 20}, {0xc0, 30}, {0xe0, 40},
                                      {0x180, -10}, {0x400, -20}, {0x4c0, -30}, {0x4e0, -40}};
    static const QMap<int, int> sharpness{{0x00, -40}, {0x01, -30}, {0x02, -20}, {0x82, -10}, {0x03, 0},
                                          {0x84, 10}, {0x04, 20}, {0x05, 30}, {0x06, 40}};
    static const QMap<int, int> noise{{0x000, 0}, {0x180, 1}, {0x100, 2}, {0x1c0, 3}, {0x1e0, 4},
                                      {0x280, -1}, {0x200, -2}, {0x2c0, -3}, {0x2e0, -4}};
    static const QMap<int, int> whiteBalance{{0x0, 0x0002}, {0x1, 0x8020}, {0x2, 0x8021}, {0x100, 0x0004},
                                             {0x200, 0x8006}, {0x300, 0x8001}, {0x301, 0x8002}, {0x302, 0x8003},
                                             {0x400, 0x0006}, {0x600, 0x0008}, {0xf00, 0x8008}, {0xf01, 0x8009},
                                             {0xf02, 0x800A}, {0xff0, kWbKelvin}};
    static const QMap<int, int> effect{{0, 1}, {32, 2}, {64, 3}};

    // Monochrome photos carry no FilmMode; their film is in Saturation.
    const int saturation = num("Saturation", -1);
    int film = 0;
    if (monoFilms.contains(saturation))
        film = monoFilms[saturation];
    else if (has("FilmMode") && colorFilms.contains(num("FilmMode")))
        film = colorFilms[num("FilmMode")];
    if (film == 0)
        return r;
    r.values[kFilm] = film;
    if (!isMono(film) && color.contains(saturation))
        r.values[kColor] = color[saturation];

    if (has("DynamicRangeSetting"))
        r.values[kDynamicRange] = num("DynamicRangeSetting") == 0 ? kDrAuto : num("DevelopmentDynamicRange", 100);
    if (has("GrainEffectRoughness")) {
        const int rough = num("GrainEffectRoughness"), size = num("GrainEffectSize");
        r.values[kGrain] = rough == 0 ? 1 : (rough == 32 ? 2 : 3) + (size == 32 ? 2 : 0);
    }
    if (has("ColorChromeEffect"))
        r.values[kChrome] = effect.value(num("ColorChromeEffect"), 1);
    if (has("ColorChromeFXBlue"))
        r.values[kChromeBlue] = effect.value(num("ColorChromeFXBlue"), 1);
    if (has("WhiteBalance") && whiteBalance.contains(num("WhiteBalance"))) {
        r.values[kWhiteBalance] = whiteBalance[num("WhiteBalance")];
        if (r.values[kWhiteBalance] == kWbKelvin)
            r.values[kKelvin] = num("ColorTemperature");
    }
    // Newer bodies store the fine-tune shift as steps x 20.
    const QStringList shift = tags.value("WhiteBalanceFineTune").toString().split(' ', Qt::SkipEmptyParts);
    if (shift.size() == 2) {
        r.values[kShiftR] = shift[0].toInt() / 20;
        r.values[kShiftB] = shift[1].toInt() / 20;
    }
    // Tones are stored as -16 per step; slots use x10.
    if (has("HighlightTone"))
        r.values[kHighlight] = -num("HighlightTone") * 10 / 16;
    if (has("ShadowTone"))
        r.values[kShadow] = -num("ShadowTone") * 10 / 16;
    if (has("Sharpness") && sharpness.contains(num("Sharpness")))
        r.values[kSharpness] = sharpness[num("Sharpness")];
    if (has("NoiseReduction") && noise.contains(num("NoiseReduction")))
        r.values[kNoise] = noise[num("NoiseReduction")];
    if (has("Clarity"))
        r.values[kClarity] = num("Clarity") / 100;
    if (isTonedMono(film)) {
        r.values[kMonoWC] = num("BWAdjustment") * 10;
        r.values[kMonoMG] = num("BWMagentaGreen") * 10;
    }
    return r;
}

bool Recipe::sameLook(const Recipe &other) const {
    if (isEmpty() || other.isEmpty())
        return false;
    // Compare what both know; a field only one side has can't tell them apart.
    for (auto it = values.begin(); it != values.end(); ++it)
        if (other.values.contains(it.key()) && other.values[it.key()] != it.value())
            return false;
    return values.value(kFilm) == other.values.value(kFilm);
}

QString Recipe::filmName() const {
    return filmName(values.value(kFilm));
}

// Brand names, kept as they are in every language.
QString Recipe::filmName(int film) {
    static const QStringList names{
        QString(), "Provia", "Velvia", "Astia", "Pro Neg. Hi", "Pro Neg. Std", "Monochrome", "Monochrome+Ye",
        "Monochrome+R", "Monochrome+G", "Sepia", "Classic Chrome", "Acros", "Acros+Ye", "Acros+R", "Acros+G",
        "Eterna", "Classic Neg.", "Eterna Bleach Bypass", "Nostalgic Neg.", "Reala Ace"};
    return names.value(film);
}

namespace Recipes {

namespace {

QByteArray u16(int value) {
    QByteArray bytes(2, Qt::Uninitialized);
    qToLittleEndian<quint16>(quint16(value), bytes.data());
    return bytes;
}

// A PTP string: a count of UTF-16 units including the final NUL, then the text.
QString ptpString(const QByteArray &data) {
    if (data.isEmpty() || data.size() < 1 + 2 * quint8(data[0]))
        return {};
    QString text = QString::fromUtf16(reinterpret_cast<const char16_t *>(data.constData() + 1), quint8(data[0]));
    while (text.endsWith(QChar(0)))
        text.chop(1);
    return text;
}

QByteArray packPtpString(const QString &text) {
    QByteArray bytes(1, char(text.size() + 1));
    for (QChar c : text + QChar(0))
        bytes += u16(c.unicode());
    return bytes;
}

constexpr quint16 kSelect = 0xD18C, kName = 0xD18D;

bool selected(SlotCamera &camera, int *number) {
    QByteArray value;
    if (!camera.propValue(kSelect, &value) || value.size() != 2)
        return false;
    *number = qFromLittleEndian<quint16>(value.constData());
    return true;
}

// Selects a slot and checks it took: the camera refuses one it doesn't
// have (C5 on the X-S10).
bool select(SlotCamera &camera, int number) {
    int now = 0;
    return camera.setPropValue(kSelect, u16(number)) && selected(camera, &now) && now == number;
}

Slot readSelected(SlotCamera &camera, int number) {
    Slot slot;
    slot.number = number;
    QByteArray value;
    if (camera.propValue(kName, &value))
        slot.name = ptpString(value);
    for (quint16 code = 0xD18E; code <= 0xD1A4; ++code)
        if (camera.propValue(code, &value) && value.size() == 2)
            slot.raw[code] = qFromLittleEndian<quint16>(value.constData());
    slot.recipe = Recipe::fromSlot(slot.raw);
    return slot;
}

bool restore(SlotCamera &camera, int original, QString *error) {
    if (select(camera, original))
        return true;
    *error = QObject::tr("Couldn't put the camera's slot selector back to C%1").arg(original);
    return false;
}

} // namespace

bool readSlots(SlotCamera &camera, QList<Slot> *slotList, QString *error) {
    int original = 0;
    if (!selected(camera, &original)) {
        *error = QObject::tr("The camera doesn't offer its custom slots in this USB mode");
        return false;
    }
    slotList->clear();
    for (int number = 1; number <= 7 && select(camera, number); ++number)
        slotList->append(readSelected(camera, number));
    if (!restore(camera, original, error))
        return false;
    if (slotList->isEmpty()) {
        *error = QObject::tr("The camera didn't let us read any custom slot");
        return false;
    }
    return true;
}

QString recipeName(const QString &name) {
    QString clean;
    for (QChar c : name)
        if (c.isPrint() || c.isSpace() || c.isSurrogate())
            clean += c;
    clean = clean.simplified().left(25);
    if (!clean.isEmpty() && clean.back().isHighSurrogate())
        clean.chop(1);
    return clean;
}

// The camera only knows plain letters, so others become their nearest.
QString cleanName(const QString &name) {
    QString plain = name;
    for (const auto &[letter, nearest] : {std::pair{u'æ', "ae"}, {u'Æ', "AE"}, {u'ø', "o"}, {u'Ø', "O"}, {u'ß', "ss"}, {u'œ', "oe"}, {u'ł', "l"}, {u'Ł', "L"}, {u'’', "'"}, {u'–', "-"}})
        plain.replace(QChar(letter), QLatin1String(nearest));
    QString clean;
    for (QChar c : plain.normalized(QString::NormalizationForm_KD))
        if (c.unicode() >= 0x20 && c.unicode() < 0x7F)
            clean += c;
    return clean.simplified().left(25);
}

QString defaultRecipesPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/filmdial/recipes.json";
}

QString defaultBackupDir() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/filmdial/backups";
}

bool writeSlot(SlotCamera &camera, const Slot &expected, const QString &name, const QMap<quint16, int> &raw,
               const QString &backupDir, WriteReport *report, QString *error) {
    *report = {};
    int original = 0;
    if (!selected(camera, &original)) {
        *error = QObject::tr("The camera doesn't offer its custom slots in this USB mode");
        return false;
    }

    // 1. A backup of every camera setting, on disk, before anything changes.
    // The slot as it was goes beside it, readable, for putting it back.
    QByteArray backup;
    if (!camera.settingsBackup(&backup, error))
        return false;
    const QString stem = backupDir + "/" + QDateTime::currentDateTime().toString("yyyy-MM-dd_HHmmss")
                         + QString("_C%1").arg(expected.number);
    QDir().mkpath(backupDir);
    QSaveFile file(stem + ".dat");
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(backup) != backup.size() || !file.commit()
        || !saveSlots(stem + ".json", {expected})) {
        *error = QObject::tr("Couldn't save the settings backup in %1, so nothing was written").arg(backupDir);
        return false;
    }
    report->backup = stem + ".dat";

    // 2. The slot must still be what the editor started from.
    if (!select(camera, expected.number)) {
        *error = QObject::tr("The camera didn't let us select C%1").arg(expected.number);
        restore(camera, original, error);
        return false;
    }
    const Slot current = readSelected(camera, expected.number);
    if (current.name != expected.name || current.raw != expected.raw) {
        report->after = current;
        *error = QObject::tr("C%1 was changed on the camera since it was read, so nothing was written. "
                             "Your changes are now on top of what the camera has: check them and save again.")
                     .arg(expected.number);
        restore(camera, original, error);
        return false;
    }

    // 3. Only what changed, in an order the camera accepts.
    QList<quint16> written;
    const QString newName = cleanName(name);
    bool nameWritten = false;
    if (newName != current.name) {
        quint16 code = 0;
        nameWritten = camera.setPropValue(kName, packPtpString(newName), &code);
        if (!nameWritten)
            report->problems << QObject::tr("Name: the camera refused it (%1)").arg(PtpCamera::responseName(code));
    }
    for (quint16 field : RecipeFields::writeOrder()) {
        if (!raw.contains(field) || raw[field] == current.raw.value(field) || !RecipeFields::applies(field, raw))
            continue;
        quint16 code = 0;
        if (camera.setPropValue(field, u16(raw[field]), &code))
            written << field;
        else
            report->problems << QObject::tr("%1: the camera refused it (%2)")
                                    .arg(RecipeFields::label(field), PtpCamera::responseName(code));
    }

    // 4. Read it all back: an OK answer doesn't prove the value landed.
    report->after = readSelected(camera, expected.number);
    if (nameWritten && report->after.name != newName)
        report->problems << QObject::tr("Name: the camera kept “%1”").arg(report->after.name);
    for (quint16 field : std::as_const(written)) {
        const int asked = RecipeFields::fromRaw(field, raw[field]);
        const int kept = RecipeFields::fromRaw(field, report->after.raw.value(field));
        if (asked != kept)
            report->problems << QObject::tr("%1: asked for %2, the camera kept %3")
                                    .arg(RecipeFields::label(field), RecipeFields::text(field, asked),
                                         RecipeFields::text(field, kept));
    }
    if (!restore(camera, original, error))
        return false;
    return report->problems.isEmpty();
}

QString label(const Recipe &photo, const QList<Slot> &slotList) {
    QStringList matches;
    for (const Slot &slot : slotList)
        // A slot and a saved recipe are often the same one.
        if (const QString name = slot.name.isEmpty() ? QString("C%1").arg(slot.number) : slot.name;
            photo.sameLook(slot.recipe) && !matches.contains(name)) {
            // Its name in the slot has plain letters only.
            matches.removeIf([&](const QString &m) { return m == cleanName(name); });
            matches << name;
        }
    // A conversion can't have more dynamic range than its photo was shot
    // with, so with less than the recipe's it is still that recipe.
    if (matches.isEmpty() && photo.values.contains(kDynamicRange)) {
        for (const Slot &slot : slotList) {
            const int wanted = slot.recipe.values.value(kDynamicRange);
            if (wanted == 0xFFFF || wanted <= photo.values[kDynamicRange])
                continue;
            Recipe capped = slot.recipe;
            capped.values[kDynamicRange] = photo.values[kDynamicRange];
            const QString name = slot.name.isEmpty() ? QString("C%1").arg(slot.number) : slot.name;
            if (photo.sameLook(capped) && !matches.contains(name))
                matches << name;
        }
    }
    return matches.isEmpty() ? photo.filmName() : matches.join(" / ");
}

QMap<quint16, int> withLook(const QMap<quint16, int> &slot, const QMap<quint16, int> &recipe) {
    QMap<quint16, int> raw = slot;
    for (quint16 code : RecipeFields::writeOrder())
        if (recipe.contains(code)
            && RecipeFields::fromRaw(code, recipe[code]) != RecipeFields::fromRaw(code, slot.value(code)))
            raw[code] = recipe[code];
    return raw;
}

QList<Slot> loadSlots(const QString &path) {
    QFile file(path);
    QList<Slot> slotList;
    if (!file.open(QIODevice::ReadOnly))
        return slotList;
    for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).array()) {
        const QJsonObject o = value.toObject();
        QMap<quint16, int> raw;
        const QJsonObject props = o.value("values").toObject();
        for (auto it = props.begin(); it != props.end(); ++it)
            raw[quint16(it.key().toUShort(nullptr, 16))] = it.value().toInt();
        slotList.append({o.value("slot").toInt(), o.value("name").toString(), raw, Recipe::fromSlot(raw),
                         o.value("favorite").toBool(), o.value("example").toString(),
                         o.value("maker").toString(), o.value("link").toString()});
    }
    return slotList;
}

bool saveSlots(const QString &path, const QList<Slot> &slotList) {
    QJsonArray array;
    for (const Slot &slot : slotList) {
        QJsonObject props;
        for (auto it = slot.raw.begin(); it != slot.raw.end(); ++it)
            props[QString::number(it.key(), 16).toUpper()] = it.value();
        QJsonObject o{{"slot", slot.number}, {"name", slot.name}, {"values", props}};
        if (slot.favorite)
            o["favorite"] = true;
        if (!slot.example.isEmpty())
            o["example"] = slot.example;
        if (!slot.maker.isEmpty())
            o["maker"] = slot.maker;
        if (!slot.link.isEmpty())
            o["link"] = slot.link;
        array.append(o);
    }
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(array).toJson()) >= 0 && file.commit();
}

QString defaultSlotsPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/filmdial/slots.json";
}

} // namespace Recipes
