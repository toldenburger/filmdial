#include "recipefields.h"

#include <QLocale>
#include <QObject>

#include "recipe.h"

namespace RecipeFields {

namespace {

constexpr quint16 kDynamicRange = 0xD190, kDrPriority = 0xD191, kFilm = 0xD192, kMonoWC = 0xD193,
                  kMonoMG = 0xD194, kGrain = 0xD195, kChrome = 0xD196, kChromeBlue = 0xD197,
                  kWhiteBalance = 0xD199, kShiftR = 0xD19A, kShiftB = 0xD19B, kKelvin = 0xD19C,
                  kHighlight = 0xD19D, kShadow = 0xD19E, kColor = 0xD19F, kSharpness = 0xD1A0, kNoise = 0xD1A1,
                  kClarity = 0xD1A2;
constexpr int kWbKelvin = 0x8007;
constexpr int kDrAuto = 0xFFFF;

// High ISO noise reduction is a lookup, not a number (docs/research.md).
const QList<int> kNoiseCodes{0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000};

QList<Option> offWeakStrong() {
    return {{1, QObject::tr("Off")}, {2, QObject::tr("Weak")}, {3, QObject::tr("Strong")}};
}

Field number(quint16 code, int min, int max, int step, int scale) {
    Field f;
    f.code = code;
    f.label = label(code);
    f.min = min;
    f.max = max;
    f.step = step;
    f.scale = scale;
    return f;
}

Field choice(quint16 code, const QList<Option> &options) {
    Field f;
    f.code = code;
    f.label = label(code);
    f.choice = true;
    f.options = options;
    return f;
}

} // namespace

QString label(quint16 code) {
    switch (code) {
    case kFilm: return QObject::tr("Film simulation");
    case kColor: return QObject::tr("Color");
    case kMonoWC: return QObject::tr("Toning warm/cool");
    case kMonoMG: return QObject::tr("Toning magenta/green");
    case kGrain: return QObject::tr("Grain effect");
    case kChrome: return QObject::tr("Color chrome effect");
    case kChromeBlue: return QObject::tr("Color chrome FX blue");
    case kWhiteBalance: return QObject::tr("White balance");
    case kKelvin: return QObject::tr("Color temperature");
    case kShiftR: return QObject::tr("WB shift red");
    case kShiftB: return QObject::tr("WB shift blue");
    case kDynamicRange: return QObject::tr("Dynamic range");
    case kHighlight: return QObject::tr("Highlight");
    case kShadow: return QObject::tr("Shadow");
    case kSharpness: return QObject::tr("Sharpness");
    case kNoise: return QObject::tr("High ISO noise reduction");
    case kClarity: return QObject::tr("Clarity");
    }
    return QString("0x%1").arg(code, 4, 16, QChar('0')).toUpper();
}

QString shortLabel(quint16 code) {
    switch (code) {
    case kChrome: return QObject::tr("Color chrome");
    case kChromeBlue: return QObject::tr("Chrome FX blue");
    case kGrain: return QObject::tr("Grain");
    case kMonoWC: return QObject::tr("Warm/cool");
    case kMonoMG: return QObject::tr("Magenta/green");
    case kWhiteBalance: return QObject::tr("Mode");
    case kKelvin: return QObject::tr("Temperature");
    case kShiftR: return QObject::tr("Red shift");
    case kShiftB: return QObject::tr("Blue shift");
    case kNoise: return QObject::tr("Noise reduction");
    }
    return label(code);
}

QString group(quint16 code) {
    switch (code) {
    case kWhiteBalance: case kKelvin: case kShiftR: case kShiftB: return QObject::tr("White balance");
    case kDynamicRange: case kHighlight: case kShadow: return QObject::tr("Tone");
    case kSharpness: case kNoise: case kClarity: return QObject::tr("Detail");
    }
    return QObject::tr("Film");
}

QList<Field> all(const QMap<quint16, int> &raw) {
    // Nostalgic Neg. and Reala Ace came after the X-S10; offered only when
    // the slot already has one, as a newer body's would.
    QList<Option> films;
    for (int film = 1; film <= 20; ++film)
        if (film <= 18 || raw.value(kFilm) == film)
            films << Option{film, Recipe::filmName(film)};

    return {
        choice(kFilm, films),
        number(kColor, -40, 40, 10, 10),
        number(kMonoWC, -90, 90, 10, 10),
        number(kMonoMG, -90, 90, 10, 10),
        choice(kGrain, {{1, QObject::tr("Off")}, {2, QObject::tr("Weak, small")}, {3, QObject::tr("Strong, small")},
                        {4, QObject::tr("Weak, large")}, {5, QObject::tr("Strong, large")}}),
        choice(kChrome, offWeakStrong()),
        choice(kChromeBlue, offWeakStrong()),
        choice(kWhiteBalance,
               {{0x0002, QObject::tr("Auto")}, {0x8020, QObject::tr("Auto, white priority")},
                {0x8021, QObject::tr("Auto, ambience priority")}, {kWbKelvin, QObject::tr("Kelvin")},
                {0x0004, QObject::tr("Daylight")}, {0x8006, QObject::tr("Shade")},
                {0x8001, QObject::tr("Fluorescent 1")}, {0x8002, QObject::tr("Fluorescent 2")},
                {0x8003, QObject::tr("Fluorescent 3")}, {0x0006, QObject::tr("Incandescent")},
                {0x0008, QObject::tr("Underwater")}, {0x8008, QObject::tr("Custom 1")},
                {0x8009, QObject::tr("Custom 2")}, {0x800A, QObject::tr("Custom 3")}}),
        number(kKelvin, 2500, 10000, 10, 1),
        number(kShiftR, -9, 9, 1, 1),
        number(kShiftB, -9, 9, 1, 1),
        choice(kDynamicRange, {{kDrAuto, QObject::tr("Auto")}, {100, "DR100"}, {200, "DR200"}, {400, "DR400"}}),
        number(kHighlight, -20, 40, 5, 10),
        number(kShadow, -20, 40, 5, 10),
        number(kSharpness, -40, 40, 10, 10),
        number(kNoise, -4, 4, 1, 1),
        number(kClarity, -50, 50, 10, 10),
    };
}

Field field(quint16 code) {
    for (const Field &f : all())
        if (f.code == code)
            return f;
    return {};
}

QList<quint16> writeOrder() {
    return {kFilm, kDynamicRange, kMonoWC, kMonoMG, kGrain, kChrome, kChromeBlue, kWhiteBalance, kKelvin,
            kShiftR, kShiftB, kHighlight, kShadow, kColor, kSharpness, kNoise, kClarity};
}

int fromRaw(quint16 code, int raw) {
    switch (code) {
    case kNoise: {
        const int index = int(kNoiseCodes.indexOf(raw));
        return index < 0 ? 0 : index - 4;
    }
    case kGrain: return raw >= 6 ? 1 : raw;  // Off may read back as 6 or 7
    case kColor: case kMonoWC: case kMonoMG: case kShiftR: case kShiftB: case kHighlight: case kShadow:
    case kSharpness: case kClarity:
        return raw >= 0x8000 ? raw - 0x10000 : raw;
    }
    return raw;
}

int toRaw(quint16 code, int value) {
    if (code == kNoise)
        return kNoiseCodes.value(qBound(-4, value, 4) + 4);
    return value & 0xFFFF;
}

bool applies(quint16 code, const QMap<quint16, int> &raw) {
    const int film = raw.value(kFilm);
    switch (code) {
    case kKelvin: return raw.value(kWhiteBalance) == kWbKelvin;
    case kColor: return !Recipe::isMono(film);
    case kMonoWC: case kMonoMG: return Recipe::isTonedMono(film);
    case kHighlight: case kShadow: return raw.value(kDrPriority) == 0;
    }
    return true;
}

QString text(quint16 code, int value) {
    const Field f = field(code);
    if (f.choice) {
        for (const Option &o : f.options)
            if (o.value == value)
                return o.text;
        return QString::number(value);
    }
    if (code == kKelvin)
        return QLocale().toString(value) + " K";
    const QString shown = f.scale == 1 ? QLocale().toString(value)
                                       : QLocale().toString(double(value) / f.scale, 'f', value % f.scale ? 1 : 0);
    return value > 0 ? QLocale().positiveSign() + shown : shown;
}

QStringList describe(const QMap<quint16, int> &values) {
    return describe(values, values);
}

QStringList describe(const QMap<quint16, int> &values, const QMap<quint16, int> &whole) {
    QStringList lines;
    for (const Field &f : all(whole)) {
        if (!values.contains(f.code) || !applies(f.code, whole))
            continue;
        lines << QString("%1: %2").arg(f.label, text(f.code, values[f.code]));
    }
    return lines;
}

QVariantList grouped(const QStringList &lines) {
    QVariantList rows;
    QString last;
    const QList<Field> fields = all();
    for (const QString &line : lines) {
        const int colon = line.indexOf(": ");
        QString name = line.left(colon), heading = last;
        for (const Field &f : fields)
            if (f.label == name) {
                heading = group(f.code);
                name = shortLabel(f.code);
                break;
            }
        rows << QVariantMap{{"group", heading == last ? QString() : heading}, {"label", name},
                            {"value", colon < 0 ? QString() : line.mid(colon + 2)}};
        last = heading;
    }
    return rows;
}

} // namespace RecipeFields
