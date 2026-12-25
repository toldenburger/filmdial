#include "recipetext.h"

#include <QHash>
#include <QObject>
#include <QRegularExpression>

#include <algorithm>
#include <climits>
#include <cmath>
#include <optional>

#include "recipe.h"
#include "recipefields.h"

namespace RecipeText {

namespace {

constexpr quint16 kDynamicRange = 0xD190, kFilm = 0xD192, kMonoWC = 0xD193, kMonoMG = 0xD194, kGrain = 0xD195,
                  kChrome = 0xD196, kChromeBlue = 0xD197, kWhiteBalance = 0xD199, kShiftR = 0xD19A,
                  kShiftB = 0xD19B, kKelvin = 0xD19C, kHighlight = 0xD19D, kShadow = 0xD19E, kColor = 0xD19F,
                  kSharpness = 0xD1A0, kNoise = 0xD1A1, kClarity = 0xD1A2;
constexpr int kWbKelvin = 0x8007;

// What a label is for, besides the settings themselves.
constexpr quint16 kName = 1, kShooting = 2, kBothShifts = 3, kToning = 4, kUnsupported = 5;

using Values = QMap<quint16, int>;

QRegularExpression re(const QString &pattern) {
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption);
}

struct LabelName {
    const char *pattern;
    quint16 code;
};

// The longer label first where one starts with another.
const LabelName kLabels[] = {
    {"film\\s*sim(?:ulation)?(?:\\s*mode)?", kFilm},
    // Only the blue one is called FX, so FX alone will do.
    {"colou?r\\s*chrome\\s*(?:effect\\s*)?(?:fx\\s*blue|fx|blue)(?:\\s*effect)?", kChromeBlue},
    {"colou?r\\s*chrome(?:\\s*effect)?", kChrome},
    {"(?:d(?:ynamic)?[\\s-]*range\\s*priority|drp)", kUnsupported},
    {"(?:dynamic\\s*range|d[\\s-]?range)", kDynamicRange},
    {"grain(?:\\s*effect)?", kGrain},
    {"smooth\\s*skin(?:\\s*effect)?", kUnsupported},
    {"(?:white\\s*balance|wb)\\s*shift\\s*(?:red|r)", kShiftR},
    {"(?:white\\s*balance|wb)\\s*shift\\s*(?:blue|b)", kShiftB},
    {"(?:white\\s*balance|wb)\\s*shift", kBothShifts},
    {"(?:white\\s*balance|wb|colou?r\\s*temp(?:erature)?|kelvin)", kWhiteBalance},
    {"red", kShiftR},
    {"blue", kShiftB},
    {"highlights?(?:\\s*tone)?", kHighlight},
    {"shadows?(?:\\s*tone)?", kShadow},
    {"(?:high\\s*iso\\s*(?:noise\\s*reduction|nr)|noise\\s*reduction|nr)", kNoise},
    {"sharp(?:ness|ening)", kSharpness},
    {"clarity", kClarity},
    {"(?:toning|mono(?:chrom(?:e|atic))?(?:\\s*colou?r)?)?\\s*warm\\s*[/&-]?\\s*cool", kMonoWC},
    {"(?:toning|mono(?:chrom(?:e|atic))?(?:\\s*colou?r)?)?\\s*magenta\\s*[/&-]?\\s*green", kMonoMG},
    {"(?:toning|monochromatic\\s*colou?r)", kToning},
    {"colou?r", kColor},
    {"(?:exposure(?:\\s*comp(?:ensation)?)?|ev|iso)", kShooting},
    {"(?:recipe\\s*name|recipe|name|title)", kName},
};

QString norm(const QString &s) {
    static const QRegularExpression other("[^a-z0-9]");
    return s.toLower().remove(other);
}

QString withoutBrackets(QString s) {
    static const QRegularExpression brackets("\\([^)]*\\)");
    return s.remove(brackets).trimmed();
}

// `loose` takes the camera menu's second names ("Standard"), which mean a
// film only after a "Film simulation" label.
std::optional<int> film(const QString &value, bool loose) {
    static const QHash<QString, int> names = [] {
        QHash<QString, int> n;
        for (int code = 1; code <= 20; ++code)
            n[norm(Recipe::filmName(code))] = code;
        const std::pair<const char *, int> aliases[] = {
            {"proviastandard", 1}, {"proviastd", 1}, {"velviavivid", 2}, {"astiasoft", 3}, {"pronegativehi", 4},
            {"pronegativestd", 5}, {"pronegstandard", 5}, {"mono", 6}, {"monochromeyellow", 7}, {"monoye", 7},
            {"monochromered", 8}, {"monor", 8}, {"monochromegreen", 9}, {"monog", 9}, {"classicnegative", 17},
            {"acrosyellow", 13}, {"acrosred", 14}, {"acrosgreen", 15}, {"eternacinema", 16},
            {"bleachbypass", 18}, {"eternableach", 18}, {"nostalgicnegative", 19}, {"realaace", 20}};
        for (const auto &[alias, code] : aliases)
            n[alias] = code;
        return n;
    }();
    static const QHash<QString, int> second{{"standard", 1}, {"vivid", 2}, {"soft", 3}, {"cinema", 16}, {"reala", 20}};
    for (const QString &form : {value, withoutBrackets(value)}) {
        QString key = norm(form);
        if (key.endsWith("filter"))
            key.chop(6);
        if (names.contains(key))
            return names[key];
        if (loose && second.contains(key))
            return second[key];
    }
    return {};
}

// "+1", "-1.5", "0 (Standard)", in the field's units; nothing when it isn't
// a value the camera has.
std::optional<int> number(quint16 code, const QString &value) {
    static const QRegularExpression plain("^([+-]?\\d+(?:[.,]\\d+)?)$");
    const auto match = plain.match(withoutBrackets(value));
    if (!match.hasMatch())
        return {};
    const RecipeFields::Field f = RecipeFields::field(code);
    const double scaled = match.captured(1).replace(',', '.').toDouble() * f.scale;
    const int units = int(std::lround(scaled));
    if (std::abs(scaled - units) > 1e-6 || units < f.min || units > f.max || (units - f.min) % f.step != 0)
        return {};
    return units;
}

// "+2 Red & -5 Blue", "Red +2, Blue -5", "R: 2 B: -5".
std::optional<Values> shifts(const QString &value, QString *rest = nullptr) {
    static const QString n("([+-]?\\d+)"), gap("[\\s,;&/]*(?:and\\s*)?");
    static const QRegularExpression wordFirst = re("\\b(?:red|r)\\s*[:=]?\\s*" + n + gap + "\\b(?:blue|b)\\s*[:=]?\\s*" + n + "(?!\\d)");
    static const QRegularExpression numberFirst = re("(?<![\\d.])" + n + "\\s*(?:red|r)\\b" + gap + n + "\\s*(?:blue|b)\\b");
    for (const auto &pattern : {wordFirst, numberFirst}) {
        const auto match = pattern.match(value);
        if (!match.hasMatch())
            continue;
        const auto red = number(kShiftR, match.captured(1)), blue = number(kShiftB, match.captured(2));
        if (!red || !blue)
            return {};
        if (rest)
            *rest = value.left(match.capturedStart()) + value.mid(match.capturedEnd());
        return Values{{kShiftR, *red}, {kShiftB, *blue}};
    }
    return {};
}

std::optional<Values> whiteBalance(const QString &value) {
    static const QRegularExpression kelvin = re("(?<!\\d)(\\d{1,2}[.,]?\\d{3})\\s*(?:k|kelvin)?(?![\\w])");
    static const QHash<QString, int> modes{
        {"auto", 0x0002}, {"awb", 0x0002}, {"autowhitebalance", 0x0002}, {"daylight", 0x0004}, {"fine", 0x0004},
        {"daylightfine", 0x0004}, {"sunny", 0x0004}, {"shade", 0x8006}, {"cloudy", 0x8006}, {"cloudyshade", 0x8006},
        {"fluorescent", 0x8001}, {"fluorescent1", 0x8001}, {"fluorescent2", 0x8002}, {"fluorescent3", 0x8003},
        {"fluorescentlight1", 0x8001}, {"fluorescentlight2", 0x8002}, {"fluorescentlight3", 0x8003},
        {"incandescent", 0x0006}, {"tungsten", 0x0006}, {"underwater", 0x0008}, {"custom1", 0x8008},
        {"custom2", 0x8009}, {"custom3", 0x800A}};
    QString rest = value;
    static const QRegularExpression colours = re("\\b(?:red|blue)\\b");
    Values result;
    if (const auto shift = shifts(value, &rest))
        result = *shift;
    else if (value.contains(colours))
        return {};  // a shift that can't be read: don't take half of it

    if (const auto match = kelvin.match(rest); match.hasMatch()) {
        const auto degrees = number(kKelvin, match.captured(1).remove(',').remove('.'));
        if (!degrees)
            return {};
        result[kWhiteBalance] = kWbKelvin;
        result[kKelvin] = *degrees;
        return result;
    }
    const QString mode = norm(rest), bare = norm(withoutBrackets(rest));
    if (mode.contains("whitepriority"))
        result[kWhiteBalance] = 0x8020;
    else if (mode.contains("ambiencepriority") || mode.contains("ambiancepriority"))
        result[kWhiteBalance] = 0x8021;
    else if (modes.contains(mode) || modes.contains(bare))
        result[kWhiteBalance] = modes.contains(mode) ? modes[mode] : modes[bare];
    else if (!mode.isEmpty() || result.isEmpty())
        return {};
    return result;
}

std::optional<int> dynamicRange(const QString &value) {
    const QString v = norm(withoutBrackets(value));
    if (v == "auto" || v == "drauto")
        return 0xFFFF;
    for (int range : {100, 200, 400})
        if (v == QString::number(range) || v == QString("dr%1").arg(range) || v == QString("%1percent").arg(range))
            return range;
    return {};
}

bool isOff(const QString &value) {
    const QString v = norm(withoutBrackets(value));
    return v == "off" || v == "none" || v == "na";
}

std::optional<int> effect(const QString &value) {
    const QString v = norm(withoutBrackets(value));
    if (isOff(value))
        return 1;
    return v == "weak" ? std::optional(2) : v == "strong" ? std::optional(3) : std::nullopt;
}

// Older recipes give no size; small is what those cameras had.
std::optional<int> grain(const QString &value) {
    static const QRegularExpression weak = re("\\bweak\\b"), strong = re("\\bstrong\\b"), large = re("\\blarge\\b");
    if (isOff(value))
        return 1;
    if (value.contains(weak) == value.contains(strong))
        return {};
    return (value.contains(strong) ? 3 : 2) + (value.contains(large) ? 2 : 0);
}

std::optional<Values> toning(const QString &value) {
    static const QRegularExpression wc = re("\\bwc\\s*[:=]?\\s*([+-]?\\d+)"), mg = re("\\bmg\\s*[:=]?\\s*([+-]?\\d+)");
    const auto warm = number(kMonoWC, wc.match(value).captured(1)), magenta = number(kMonoMG, mg.match(value).captured(1));
    if (isOff(value))
        return Values{{kMonoWC, 0}, {kMonoMG, 0}};
    if (!warm || !magenta)
        return {};
    return Values{{kMonoWC, *warm}, {kMonoMG, *magenta}};
}

std::optional<Values> read(quint16 code, const QString &value) {
    std::optional<int> one;
    switch (code) {
    case kWhiteBalance: return whiteBalance(value);
    case kBothShifts: return shifts(value);
    case kToning: return toning(value);
    case kFilm: one = film(value, true); break;
    case kDynamicRange: one = dynamicRange(value); break;
    case kGrain: one = grain(value); break;
    case kChrome: case kChromeBlue: one = effect(value); break;
    case kUnsupported: break;
    default: one = number(code, value);
    }
    return one ? std::optional(Values{{code, *one}}) : std::nullopt;
}

// A line's label, and the value after it.
struct Split {
    quint16 code = 0;
    bool colon = false;
    int valueAt = 0;
    QString value;
};

Split splitLabel(const QString &line) {
    struct Label {
        QRegularExpression pattern;
        quint16 code;
    };
    static const QList<Label> labels = [] {
        QList<Label> all;
        for (const LabelName &label : kLabels)
            all << Label{re(QString("^%1(?:\\s*([:=])\\s*|\\s+|$)(.*)$").arg(label.pattern)), label.code};
        return all;
    }();
    // "WB shift R +4 / B -5" has both: red isn't its label.
    static const QRegularExpression both = re("^((?:white\\s*balance|wb)\\s*shift\\s+)((?:red|r)\\b.*\\b(?:blue|b)\\b.*)$");
    if (const auto match = both.match(line); match.hasMatch())
        return {kBothShifts, false, int(match.capturedStart(2)), match.captured(2)};
    for (const Label &label : labels)
        if (const auto match = label.pattern.match(line); match.hasMatch())
            return {label.code, !match.captured(1).isEmpty(), int(match.capturedStart(2)), match.captured(2)};
    return {};
}

// A line with no label, taken only when it can't be anything else.
std::optional<Values> unlabelled(const QString &line) {
    static const QRegularExpression range = re("^dr\\s*-?\\s*(?:100|200|400|auto)\\b"), kelvin = re("\\d\\s*k\\b");
    if (const auto code = film(line, false))
        return Values{{kFilm, *code}};
    if (line.contains(range))
        if (const auto dr = dynamicRange(line))
            return Values{{kDynamicRange, *dr}};
    if (line.contains(kelvin) || shifts(line))
        return whiteBalance(line);
    return {};
}

// One spelling for what web pages vary: dashes, spaces, bullets, bold.
QStringList tidyLines(QString text) {
    for (int dash : {0x2212, 0x2013, 0x2014, 0x2010, 0x2011, 0xFE63, 0xFF0D})
        text.replace(QChar(dash), '-');
    text.replace(QChar(0xFF0B), '+').replace(QChar(0xFF1A), ':').remove(QChar(0x200B)).remove('*').remove('`');
    text.replace(QChar(0x2028), '\n').replace('\r', '\n').replace('|', '\n').replace(QChar(0x2022), '\n');

    // Several settings to a line: each label with a colon starts its own.
    static const QRegularExpression labelled = [] {
        QStringList all;
        for (const LabelName &label : kLabels)
            all << label.pattern;
        return re("(?<![\\w/&-])((?:" + all.join('|') + ")\\s*[:=])");
    }();
    text.replace(labelled, "\n\\1");

    // Bullets and emoji, but not a sign or a bracket.
    static const QRegularExpression bullet("^(?:[-+]+\\s+|\\d+[.)]\\s+|[^\\p{L}\\p{N}+\\-(]+)+",
                                           QRegularExpression::UseUnicodePropertiesOption),
        tail("[\\s,;]+$");
    QStringList lines;
    for (QString line : text.split('\n')) {
        line = line.simplified().remove(bullet).remove(tail);
        if (!line.isEmpty())
            lines << line;
    }
    return lines;
}

// A title is short, and doesn't carry the site's own wording.
QString asName(QString line) {
    static const QRegularExpression wording = re("\\s+-\\s+.*$|\\b(?:a\\s+)?(?:fuji(?:film)?|film\\s*simulation|recipe)\\b.*$"),
                                    edges("^[\\s\"':,-]+|[\\s\"':,-]+$");
    line = line.remove(wording).remove(edges);
    static const QRegularExpression article = re("^(?:my|the|a|new|this)?$");
    return line.size() <= 40 && !line.contains(article) ? Recipes::recipeName(line) : QString();
}

} // namespace

Parsed parse(const QString &text) {
    // "Grain - Weak": a dash between, not a minus.
    static const QRegularExpression dash("^-\\s+(?=[+\\-A-Za-z])");

    Parsed result;
    QString firstLine;
    quint16 waiting = 0;  // a label alone on its line: its value is next
    QString waitingLine;
    auto take = [&result](const Values &values, const QString &line) {
        for (auto it = values.begin(); it != values.end(); ++it) {
            if (result.values.contains(it.key())) {
                result.problems << QObject::tr("%1: given twice, the first is used").arg(line);
                return;
            }
        }
        if (values.contains(kFilm)) {
            bool offered = false;
            for (const auto &option : RecipeFields::field(kFilm).options)
                offered = offered || option.value == values[kFilm];
            if (!offered) {
                result.problems << QObject::tr("%1: this camera doesn't have it").arg(Recipe::filmName(values[kFilm]));
                result.unread[kFilm] = line;
                return;
            }
        }
        result.values.insert(values);
        for (auto it = values.begin(); it != values.end(); ++it)
            result.lines[it.key()] = line;
    };
    auto giveUpWaiting = [&] {
        if (const quint16 code = std::exchange(waiting, 0)) {
            result.problems << waitingLine;
            result.unread[code] = waitingLine;
        }
    };

    for (const QString &line : tidyLines(text)) {
        if (waiting) {
            if (const auto values = read(waiting, line)) {
                take(*values, waitingLine + ": " + line);
                waiting = 0;
                continue;
            }
        }
        const Split split = splitLabel(line);
        const quint16 code = split.code;
        const bool colon = split.colon;
        const QString value = QString(split.value).remove(dash);
        if (code == kName) {
            if (colon && result.name.isEmpty())
                result.name = asName(value);
            continue;
        }
        if (code == kShooting) {
            if (!value.isEmpty() && (colon || value.size() <= 30))
                result.whileShooting << line;
            continue;
        }
        if (code) {
            if (value.isEmpty()) {
                giveUpWaiting();
                waiting = code;
                waitingLine = QString(line).remove(':');
                continue;
            }
            if (const auto values = read(code, value)) {
                giveUpWaiting();
                take(*values, line);
                continue;
            }
            // Without a colon a longer line is as likely a sentence.
            if (colon || (value.size() <= 20 && !line.endsWith('.'))) {
                giveUpWaiting();
                result.problems << line;
                result.unread[code] = line;
                continue;
            }
        }
        if (const auto values = unlabelled(line)) {
            take(*values, line);
            continue;
        }
        if (firstLine.isEmpty() && result.values.isEmpty() && !line.contains(':') && !line.endsWith('.'))
            firstLine = asName(line);
    }
    giveUpWaiting();
    if (result.name.isEmpty())
        result.name = firstLine;
    return result;
}

QMap<quint16, int> neutral(const QMap<quint16, int> &values) {
    QMap<quint16, int> rest;
    const Values defaults{{kGrain, 1}, {kChrome, 1}, {kChromeBlue, 1}, {kWhiteBalance, 0x0002}, {kShiftR, 0},
                          {kShiftB, 0}, {kDynamicRange, 100}, {kHighlight, 0}, {kShadow, 0}, {kColor, 0},
                          {kMonoWC, 0}, {kMonoMG, 0}, {kSharpness, 0}, {kNoise, 0}, {kClarity, 0}};
    Values together = defaults;
    together.insert(values);
    for (auto it = defaults.begin(); it != defaults.end(); ++it)
        if (!values.contains(it.key()) && RecipeFields::applies(it.key(), together))
            rest[it.key()] = it.value();
    return rest;
}

namespace {

// A label's line with the specks around its value gone, if that makes it
// one the camera has. Nothing with a digit or a sign in it is dropped: that
// could turn a value into another.
QString withoutSpecks(const QString &line) {
    const Split split = splitLabel(line);
    if (split.code <= kUnsupported && split.code != kBothShifts && split.code != kToning)
        return line;
    if (split.value.isEmpty() || read(split.code, split.value))
        return line;
    static const QRegularExpression before("^[\\s‘’'\"“”`.,:;|•·*]+(?=[\\s\\w+\\-])", QRegularExpression::UseUnicodePropertiesOption),
        attached("^[‘’'\"“”`]+\\d"), carries("[\\d+\\-−–—=~]"), tail("(?<=\\d)[^\\d\\s.,+\\-−–—]{1,2}$");
    QString value = split.value;
    // A quote touching a number may be what's left of its sign.
    if (!value.contains(attached))
        value.remove(before);
    QStringList words = value.split(' ', Qt::SkipEmptyParts);
    while (!words.isEmpty()) {
        const QString shorter = words.join(' ');
        for (const QString &attempt : {shorter, QString(shorter).remove(tail)})
            if (read(split.code, attempt))
                return line.left(split.valueAt) + attempt;
        if (words.last().contains(carries))
            break;
        words.removeLast();
    }
    return line;
}

} // namespace

QString tidyReading(const QString &text) {
    static const QRegularExpression iso = re("\\b[1l|]s[o0]\\b"), word("\\p{L}{4,}"), letters("\\p{L}{3,}");
    static const QRegularExpression label = [] {
        QStringList all;
        for (const LabelName &name : kLabels)
            all << name.pattern;
        return re("(?<![\\w])(?:" + all.join('|') + ")(?=\\s*[:=]|\\s|$)");
    }();
    QStringList lines;
    for (QString line : text.split('\n')) {
        line = line.simplified().replace(iso, "ISO");
        const auto found = label.match(line);
        // Real words before a label make it a sentence, not an icon.
        if (found.hasMatch() && !line.left(found.capturedStart()).contains(word))
            line = withoutSpecks(line.mid(found.capturedStart()));
        else if (!line.contains(letters) && !line.contains(QRegularExpression("\\d")))
            continue;
        lines << line;
    }
    return lines.join('\n');
}

namespace {

int distance(const QString &a, const QString &b) {
    QList<int> row(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j)
        row[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        int diagonal = std::exchange(row[0], i);
        for (int j = 1; j <= b.size(); ++j)
            diagonal = std::exchange(row[j], qMin(qMin(row[j], row[j - 1]) + 1, diagonal + (a[i - 1] != b[j - 1])));
    }
    return row[b.size()];
}

} // namespace

QString consensus(const QStringList &spellings) {
    const auto cost = [&](const QString &s) {
        int total = 0;
        for (const QString &other : spellings)
            total += distance(s, other);
        return total;
    };
    QString best;
    int least = INT_MAX;
    QString alphabet;
    for (const QString &s : spellings) {
        if (const int c = cost(s); c < least) {
            best = s;
            least = c;
        }
        for (QChar c : s)
            if (!alphabet.contains(c))
                alphabet += c;
    }
    // From the most typical reading, one letter at a time for as long as
    // that brings it closer to the rest.
    for (bool better = true; better;) {
        better = false;
        QString next = best;
        const auto consider = [&](const QString &s) {
            if (const int c = cost(s); c < least) {
                next = s;
                least = c;
                better = true;
            }
        };
        for (int i = 0; i <= best.size(); ++i) {
            for (QChar c : std::as_const(alphabet)) {
                consider(QString(best).insert(i, c));
                if (i < best.size())
                    consider(QString(best).replace(i, 1, c));
            }
            if (i < best.size())
                consider(QString(best).remove(i, 1));
        }
        best = next;
    }
    return best;
}

QString merge(const QStringList &readings, const QString &title, QList<quint16> *doubtful) {
    doubtful->clear();
    QList<Parsed> parsed;
    for (const QString &reading : readings)
        parsed << parse(tidyReading(reading));
    // The fullest first: it wins where they're evenly split.
    std::stable_sort(parsed.begin(), parsed.end(), [](const Parsed &a, const Parsed &b) {
        return a.values.size() * 10 - a.problems.size() > b.values.size() * 10 - b.problems.size();
    });

    QMap<quint16, QString> chosen;
    for (const RecipeFields::Field &field : RecipeFields::all()) {
        QMap<int, int> votes;
        for (const Parsed &p : std::as_const(parsed))
            if (p.values.contains(field.code))
                ++votes[p.values[field.code]];
        if (votes.isEmpty())
            continue;
        int most = 0;
        for (const Parsed &p : std::as_const(parsed)) {
            if (p.values.contains(field.code) && votes[p.values[field.code]] > most) {
                most = votes[p.values[field.code]];
                chosen[field.code] = p.lines[field.code];
            }
        }
        if (parsed.size() > 1 && (votes.size() > 1 || most == 1))
            *doubtful << field.code;
    }

    QStringList lines;
    QMap<quint16, int> have;
    QString name = title;
    if (name.isEmpty() || !parse(name).values.isEmpty()) {
        name.clear();
        for (const Parsed &p : std::as_const(parsed))
            if (name.isEmpty())
                name = p.name;
    }
    if (!name.isEmpty())
        lines << "Name: " + name;
    for (const RecipeFields::Field &field : RecipeFields::all()) {
        // One line often has several settings: a shift, both its colours.
        if (have.contains(field.code) || !chosen.contains(field.code))
            continue;
        lines << chosen[field.code];
        have.insert(parse(chosen[field.code]).values);
    }
    QStringList shooting;
    for (const Parsed &p : std::as_const(parsed)) {
        for (auto it = p.unread.begin(); it != p.unread.end(); ++it) {
            const quint16 code = it.key() == kBothShifts ? kShiftR : it.key() == kToning ? kMonoWC : it.key();
            if (!have.contains(code)) {
                lines << it.value();
                have[code] = 0;
            }
        }
        if (shooting.isEmpty())
            shooting = p.whileShooting;
    }
    return (lines + shooting).join('\n');
}

} // namespace RecipeText
