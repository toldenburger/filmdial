#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

// Reads a film simulation recipe as people publish it: "Highlight: -1",
// "White Balance: Daylight, +2 Red & -5 Blue", one setting to a line, or
// several, or each label above its value. The labels and aliases follow
// FilmKit's text parser (github.com/eggricesoy/filmkit, MIT), but an
// unlabelled number is never guessed at: a wrong guess looks like a recipe.
namespace RecipeText {

struct Parsed {
    QString name;                // what the text calls it, when it says
    QMap<quint16, int> values;   // property code -> field units
    QMap<quint16, QString> lines;  // the line each value came from
    QMap<quint16, QString> unread; // labels whose value couldn't be read
    QStringList problems;        // settings it names that couldn't be used
    QStringList whileShooting;   // ISO and exposure: not part of a slot
    // It names a film simulation, so it's a whole recipe and not a tweak.
    bool whole() const { return values.contains(0xD192); }
};

Parsed parse(const QString &text);

// The settings a whole recipe leaves out, at neutral: what its author had
// is the camera's default, not whatever the slot had before.
QMap<quint16, int> neutral(const QMap<quint16, int> &values);

// Tidies the text read from a picture: icons beside the labels and specks
// after the values come out as stray letters and signs, and I as 1.
QString tidyReading(const QString &text);

// The spelling a few readings of the same words come closest to: each slips
// on another letter.
QString consensus(const QStringList &spellings);

// One text from several readings of the same picture: each setting's line
// from the readings that agree on it most, and the labels none could read
// the value of. `title` is its name, when it has one. `doubtful` gets the
// settings the readings differ on, or only one of them has.
QString merge(const QStringList &readings, const QString &title, QList<quint16> *doubtful);

} // namespace RecipeText
