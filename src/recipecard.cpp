#include "recipecard.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QIcon>
#include <QLocale>
#include <QPainter>
#include <QRegularExpression>
#include <QUrl>

#include "recipe.h"
#include "recipefields.h"
#include "recipetext.h"

namespace RecipeCard {

namespace {

constexpr int kMargin = 60, kColumn = 440, kGap = 80, kFirst = 950, kStep = 48;
// The name again in plain letters: no reader makes sense of the pixel ones.
const QString kUse("Paste this picture in Filmdial to use ");
constexpr auto kKey = "Filmdial recipe";
const QColor kPaper("#f4eedd"), kInk("#161816"), kSoft("#625c50"), kRed("#e0382e");

QString number(int value, int scale) {
    const QString shown = QLocale::c().toString(double(value) / scale, 'f', value % scale ? 1 : 0);
    return value > 0 ? "+" + shown : shown;
}

QString strength(int value) {
    return value == 2 ? "Weak" : value == 3 ? "Strong" : "Off";
}

QString whiteBalance(const QMap<quint16, int> &values) {
    static const QMap<int, QString> names{
        {0x0002, "Auto"}, {0x8020, "White priority"}, {0x8021, "Ambience priority"}, {0x0004, "Daylight"},
        {0x8006, "Shade"}, {0x8001, "Fluorescent 1"}, {0x8002, "Fluorescent 2"}, {0x8003, "Fluorescent 3"},
        {0x0006, "Incandescent"}, {0x0008, "Underwater"}, {0x8008, "Custom 1"}, {0x8009, "Custom 2"}, {0x800A, "Custom 3"}};
    const int mode = values.value(0xD199);
    return mode == 0x8007 ? QString("%1 K").arg(values.value(0xD19C)) : names.value(mode, "Auto");
}

QFont display(int pixels) {
    static const QString family = [] {
        const int id = QFontDatabase::addApplicationFont(":/DepartureMono-Regular.otf");
        return QFontDatabase::applicationFontFamilies(id).value(0, "monospace");
    }();
    QFont font(family);
    font.setPixelSize(pixels);
    return font;
}

QFont sans(int pixels, QFont::Weight weight = QFont::Normal) {
    QFont font(QStringList{"Inter", "Liberation Sans", "Noto Sans", "DejaVu Sans", "sans-serif"});
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

QString credit(const Card &card) {
    QString site = QUrl(card.link).host();
    if (site.startsWith("www."))
        site.remove(0, 4);
    if (card.maker.isEmpty())
        return site.isEmpty() ? QString() : "Recipe from " + site;
    return "Recipe by " + card.maker + (site.isEmpty() ? QString() : ", " + site);
}

} // namespace

QList<Line> lines(const QMap<quint16, int> &values) {
    QList<Line> lines;
    const auto has = [&](quint16 code) { return values.contains(code) && RecipeFields::applies(code, values); };
    const auto add = [&](quint16 code, const char *label, const QString &value) {
        if (has(code))
            lines << Line{QString(label), value};
    };
    static const QStringList grains{"Off", "Weak, small", "Strong, small", "Weak, large", "Strong, large"};
    const int range = values.value(0xD190);
    add(0xD192, "Film", Recipe::filmName(values.value(0xD192)));
    add(0xD19F, "Color", number(values.value(0xD19F), 10));
    add(0xD193, "Warm/cool", number(values.value(0xD193), 10));
    add(0xD194, "Magenta/green", number(values.value(0xD194), 10));
    add(0xD195, "Grain", grains.value(values.value(0xD195) - 1, "Off"));
    add(0xD196, "Color chrome", strength(values.value(0xD196)));
    add(0xD197, "Chrome FX blue", strength(values.value(0xD197)));
    add(0xD199, "White balance", whiteBalance(values));
    if (has(0xD19A) || has(0xD19B))
        lines << Line{QString("WB shift"), QString("R %1  B %2").arg(number(values.value(0xD19A), 1), number(values.value(0xD19B), 1))};
    add(0xD190, "Dynamic range", range == 0xFFFF ? "Auto" : QString("DR%1").arg(range));
    if (const int priority = values.value(0xD191))
        lines << Line{QString("D-Range priority"), priority == 1 ? QString("Weak") : priority == 2 ? QString("Strong") : QString("Auto")};
    add(0xD19D, "Highlight", number(values.value(0xD19D), 10));
    add(0xD19E, "Shadow", number(values.value(0xD19E), 10));
    add(0xD1A0, "Sharpness", number(values.value(0xD1A0), 10));
    add(0xD1A1, "Noise reduction", number(values.value(0xD1A1), 1));
    add(0xD1A2, "Clarity", number(values.value(0xD1A2), 10));
    return lines;
}

QString text(const Card &card) {
    QString text = card.name + "\n";
    for (const auto &[label, value] : lines(card.values))
        text += label + ": " + value + "\n";
    return longLabels(text);
}

QString longLabels(const QString &text) {
    static const QRegularExpression film("^Film(?= |:)", QRegularExpression::MultilineOption);
    static const QRegularExpression blue("^Chrome FX", QRegularExpression::MultilineOption);
    // Beside its letters, a nought looks like one.
    static const QRegularExpression nought("^(WB shift\\b.*?)([RB]) ?[Oo](?=\\s|$|B)", QRegularExpression::MultilineOption);
    QString fixed = text;
    for (int i = 0; i < 2; ++i)
        fixed.replace(nought, "\\1\\2 0 ");
    return fixed.replace(film, "Film simulation").replace(blue, "Color chrome FX");
}

QString nameIn(const QStringList &readings) {
    static const QRegularExpression line("Filmdial to use (.+)$", QRegularExpression::MultilineOption);
    QStringList names;
    for (const QString &reading : readings)
        if (const auto match = line.match(reading); match.hasMatch())
            names << match.captured(1).trimmed();
    return names.isEmpty() ? QString() : RecipeText::consensus(names);
}

QImage column(const QImage &picture) {
    const double scale = double(picture.width()) / kSize.width();
    if (picture.width() < 400 || qAbs(picture.height() - kSize.height() * scale) > picture.height() * 0.01)
        return {};
    const auto like = [&](int x, int y, const QColor &color) {
        const QColor there = picture.pixelColor(qMin(int(x * scale), picture.width() - 1), qMin(int(y * scale), picture.height() - 1));
        return qAbs(there.red() - color.red()) + qAbs(there.green() - color.green()) + qAbs(there.blue() - color.blue()) < 60;
    };
    if (!like(540, 733, kRed) || !like(20, 1000, kPaper) || !like(1060, 1000, kPaper) || !like(540, 1100, kPaper) || !like(20, 1330, kPaper))
        return {};
    const QImage card = picture.scaled(kSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    constexpr int name = 100, height = 320 + 48;
    const int wide = kSize.width();
    QImage column(wide, name + 2 * height, QImage::Format_RGB32);
    column.fill(kPaper);
    QPainter p(&column);
    p.drawImage(QRect(kMargin, 20, 990, 52), card, QRect(320, 1289, 710, 37));
    for (int i : {0, 1})
        p.drawImage(kMargin, name + i * height, card, kMargin + i * (kColumn + kGap), kFirst - 36, kColumn + 10, height - 20);
    return column;
}

QString textIn(const QImage &picture) {
    return picture.text(kKey);
}

QImage draw(const Card &card) {
    constexpr int margin = kMargin, photoHeight = 760;
    QImage image(kSize, QImage::Format_RGB32);
    image.fill(kPaper);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    const int width = kSize.width();
    const QIcon icon(":/filmdial.svg");

    // The photo fills the top, cut to fit, with a slanted red band under it.
    const QRect top(0, 0, width, photoHeight);
    if (card.photo.isNull()) {
        p.fillRect(top, QColor("#e4dcc6"));
        icon.paint(&p, QRect(width / 2 - 110, 250, 220, 220));
    } else {
        const QImage fitted = card.photo.scaled(top.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        p.drawImage(top, fitted, QRect(QPoint((fitted.width() - width) / 2, (fitted.height() - photoHeight) / 2), top.size()));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(kPaper);
    p.drawPolygon(QPolygonF{{0, 757}, {qreal(width), 709}, {qreal(width), 830}, {0, 830}});
    p.setBrush(kRed);
    p.drawPolygon(QPolygonF{{0, 746}, {qreal(width), 698}, {qreal(width), 720}, {0, 768}});

    // The name as large as fits.
    const QString name = card.name.toUpper();
    int size = 66;
    while (size > 33 && QFontMetricsF(display(size)).horizontalAdvance(name) > width - 2 * margin)
        size -= 1;
    p.setPen(kInk);
    p.setFont(display(size));
    p.drawText(QPointF(margin, 852), QFontMetricsF(p.font()).elidedText(name, Qt::ElideRight, width - 2 * margin));
    p.setPen(kSoft);
    p.setFont(sans(26));
    p.drawText(QPointF(margin + 2, 894), QFontMetricsF(p.font()).elidedText(credit(card), Qt::ElideRight, width - 2 * margin));

    // The settings in two columns.
    const auto rows = lines(card.values);
    const int half = int(rows.size() + 1) / 2;
    for (int i = 0; i < rows.size(); ++i) {
        const int x = margin + (i < half ? 0 : kColumn + kGap), y = kFirst + (i % half) * kStep;
        p.setPen(kSoft);
        p.setFont(sans(27));
        p.drawText(QPointF(x, y), rows[i].first);
        p.setPen(kInk);
        p.setFont(sans(27, QFont::Bold));
        p.drawText(QPointF(x + kColumn - QFontMetricsF(p.font()).horizontalAdvance(rows[i].second), y), rows[i].second);
    }

    p.fillRect(QRect(margin, 1268, width - 2 * margin, 2), QColor("#b9b09a"));
    icon.paint(&p, QRect(margin, 1285, 44, 44));
    p.setPen(kInk);
    p.setFont(display(28));
    p.drawText(QPointF(margin + 60, 1316), "Filmdial");
    const QString how = kUse + card.name;
    p.setPen(kSoft);
    p.setFont(sans(21));
    p.drawText(QPointF(width - margin - QFontMetricsF(p.font()).horizontalAdvance(how), 1314), how);
    p.end();
    image.setText(kKey, text(card));
    return image;
}

} // namespace RecipeCard
