#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantList>

// The settings of a custom slot as the recipe editor shows them: names,
// choices and ranges, and how each converts between the camera's own
// encoding (docs/research.md) and what a person sets on the camera.
namespace RecipeFields {

struct Option {
    int value;
    QString text;
};

struct Field {
    quint16 code = 0;
    QString label;
    bool choice = false;
    QList<Option> options;  // a choice's values and names
    // A number's range in field units; shown divided by `scale`.
    int min = 0, max = 0, step = 1, scale = 1;
};

// Every editable setting, in the order the editor lists them. `raw` is the
// slot being edited: a film the body can't pick is only offered when the
// slot already has it.
QList<Field> all(const QMap<quint16, int> &raw = {});
Field field(quint16 code);
QString label(quint16 code);
// The same for the editor, where a heading says what it's about, and what
// the heading is.
QString shortLabel(quint16 code);
QString group(quint16 code);

// The order they are written to the camera: film simulation before what
// depends on it, Kelvin straight after white balance (FilmKit, and the order
// Fujifilm's own app uses).
QList<quint16> writeOrder();

// Slot encoding to field units and back: signed steps, ×10 where the camera
// uses it, noise reduction as -4..+4, grain Off however the camera spells it.
int fromRaw(quint16 code, int raw);
int toRaw(quint16 code, int value);

// Whether a setting means anything with these slot values: Kelvin only with
// Kelvin white balance, colour only for colour films, toning only for toned
// monochrome, the tones only while D-Range priority is off.
bool applies(quint16 code, const QMap<quint16, int> &raw);

// A value as the camera shows it: "+1.5", "5600 K", "Classic Neg.".
QString text(quint16 code, int value);

// A recipe (Recipe::values, in field units) as "Label: value" lines, in
// the editor's order, leaving out what doesn't apply to it.
QStringList describe(const QMap<quint16, int> &values);
// The same for part of a recipe: what applies is decided by `whole`.
QStringList describe(const QMap<quint16, int> &values, const QMap<quint16, int> &whole);

// Such lines for a panel: {group, label, value} with the editor's headings
// and short names, a group's name only on its first line.
QVariantList grouped(const QStringList &lines);

} // namespace RecipeFields
