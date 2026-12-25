#pragma once

#include <QImage>
#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

// A recipe as a picture to share: a photo made with it, who made it, and
// its settings. Filmdial can read one back when it's pasted. For that, and
// because recipes are shared in English everywhere, it's always in English.
namespace RecipeCard {

inline constexpr QSize kSize{1080, 1350};  // 4:5, the tallest social media show

struct Card {
    QString name;
    QMap<quint16, int> values;  // field units, as in Recipe::values
    QString maker;
    QString link;
    QImage photo;  // may be null
};

// The settings as {label, value}, leaving out what doesn't apply.
using Line = QPair<QString, QString>;
QList<Line> lines(const QMap<quint16, int> &values);

// The recipe as text, name first, as RecipeText::parse reads it.
QString text(const Card &card);

// Draws it. The text travels inside the picture too, for as long as nobody
// makes the file anew.
QImage draw(const Card &card);

// The text such a picture carries, empty for any other picture.
QString textIn(const QImage &picture);

// A card that lost its text on the way (a screenshot, a post) is still read
// better than any picture, its layout being known: this is the line that
// names it and the two columns, one under the other. Null when it isn't a card.
QImage column(const QImage &picture);

// The short labels on the card, as RecipeText knows them.
QString longLabels(const QString &text);

// What the recipe is called, from readings of the column.
QString nameIn(const QStringList &readings);

} // namespace RecipeCard
