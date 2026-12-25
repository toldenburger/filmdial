#include "recipeeditor.h"

#include <QVariantMap>

int RecipeEditor::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_fields.size());
}

QHash<int, QByteArray> RecipeEditor::roleNames() const {
    return {{CodeRole, "code"},   {LabelRole, "label"},     {ChoiceRole, "choice"},
            {OptionsRole, "options"}, {OptionIndexRole, "optionIndex"}, {MinRole, "minimum"},
            {MaxRole, "maximum"}, {StepRole, "step"},       {ScaleRole, "divisor"},
            {ValueRole, "value"}, {TextRole, "valueText"},  {AppliesRole, "applies"},
            {ChangedRole, "edited"}, {ShortRole, "shortLabel"}, {GroupRole, "group"}, {SavedRole, "saved"}, {SavedTextRole, "savedText"}};
}

QVariant RecipeEditor::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_fields.size() || !hasSlot())
        return {};
    const RecipeFields::Field &f = m_fields[index.row()];
    const QMap<quint16, int> raw = currentRaw();
    const int value = RecipeFields::fromRaw(f.code, raw.value(f.code));
    switch (role) {
    case CodeRole: return f.code;
    case LabelRole: return f.label;
    case ChoiceRole: return f.choice;
    case OptionsRole: {
        QVariantList options;
        for (const auto &o : f.options)
            options << QVariantMap{{"value", o.value}, {"text", o.text}};
        return options;
    }
    case OptionIndexRole:
        for (int i = 0; i < f.options.size(); ++i)
            if (f.options[i].value == value)
                return i;
        return -1;
    case MinRole: return f.min;
    case MaxRole: return f.max;
    case StepRole: return f.step;
    case ScaleRole: return f.scale;
    case ValueRole: return value;
    case TextRole: return RecipeFields::text(f.code, value);
    case AppliesRole: return RecipeFields::applies(f.code, raw);
    case ShortRole: return RecipeFields::shortLabel(f.code);
    case GroupRole: return RecipeFields::group(f.code);
    case SavedRole: return RecipeFields::fromRaw(f.code, m_slots[m_current].raw.value(f.code));
    case SavedTextRole:
        return RecipeFields::text(f.code, RecipeFields::fromRaw(f.code, m_slots[m_current].raw.value(f.code)));
    case ChangedRole:
        return value != RecipeFields::fromRaw(f.code, m_slots[m_current].raw.value(f.code));
    }
    return {};
}

void RecipeEditor::setSlots(const QList<Slot> &slotList) {
    // An edit is a set of changes to a slot: if the camera's slot changed
    // meanwhile, the same changes go on top of what it has now.
    for (auto it = m_edits.begin(); it != m_edits.end(); ++it) {
        Slot before, now;
        for (const Slot &s : m_slots)
            if (s.number == it.key())
                before = s;
        for (const Slot &s : slotList)
            if (s.number == it.key())
                now = s;
        QMap<quint16, int> raw = now.raw;
        for (auto v = it->raw.begin(); v != it->raw.end(); ++v)
            if (v.value() != before.raw.value(v.key()))
                raw[v.key()] = v.value();
        it->raw = raw;
        if (it->name == before.name)
            it->name = now.name;
    }
    // The one shown stays the one shown, wherever it is in the list now.
    const int shown = currentSlot().number;
    m_slots = slotList;
    for (int i = 0; i < m_slots.size(); ++i)
        if (shown != 0 && m_slots[i].number == shown)
            m_current = i;
    m_current = qBound(0, m_current, qMax(0, int(m_slots.size()) - 1));
    settle();
    rebuild();
}

void RecipeEditor::saved(const Slot &after) {
    m_edits.remove(after.number);
    for (Slot &s : m_slots)
        if (s.number == after.number)
            s = after;
    rebuild();
}

void RecipeEditor::setCurrent(int index) {
    if (index == m_current || index < 0 || index >= m_slots.size())
        return;
    m_current = index;
    rebuild();
}

QStringList RecipeEditor::slotTitles() const {
    QStringList titles;
    for (const Slot &s : m_slots) {
        const QString name = m_edits.contains(s.number) ? m_edits[s.number].name : s.name;
        titles << QString("C%1  %2").arg(s.number).arg(name);
    }
    return titles;
}

QStringList RecipeEditor::names() const {
    QStringList names;
    for (const Slot &s : m_slots)
        names << (m_edits.contains(s.number) ? m_edits[s.number].name : s.name);
    return names;
}

QString RecipeEditor::name() const {
    if (!hasSlot())
        return {};
    const Slot &s = m_slots[m_current];
    return m_edits.contains(s.number) ? m_edits[s.number].name : s.name;
}

QMap<quint16, int> RecipeEditor::currentRaw() const {
    if (!hasSlot())
        return {};
    const Slot &s = m_slots[m_current];
    return m_edits.contains(s.number) ? m_edits[s.number].raw : s.raw;
}

bool RecipeEditor::dirty() const {
    return hasSlot() && m_edits.contains(m_slots[m_current].number);
}

void RecipeEditor::setName(const QString &name) {
    if (!hasSlot() || name == this->name())
        return;
    const Slot &s = m_slots[m_current];
    m_edits[s.number] = {name, currentRaw()};
    settle();
    emit changed();
}

// Grain Off reads back as 6 or 7; choosing Off again is no change.
int RecipeEditor::rawFor(const Slot &slot, quint16 code, int value) {
    if (slot.raw.contains(code) && RecipeFields::fromRaw(code, slot.raw[code]) == value)
        return slot.raw[code];
    return RecipeFields::toRaw(code, value);
}

void RecipeEditor::apply(const QMap<quint16, int> &values, const QString &name) {
    if (!hasSlot())
        return;
    const Slot &s = m_slots[m_current];
    Edit edit{name.isEmpty() ? this->name() : name, currentRaw()};
    for (auto it = values.begin(); it != values.end(); ++it)
        edit.raw[it.key()] = rawFor(s, it.key(), it.value());
    m_edits[s.number] = edit;
    settle();
    rebuild();
}

void RecipeEditor::setValue(int code, int value) {
    if (!hasSlot())
        return;
    const Slot &s = m_slots[m_current];
    Edit edit{name(), currentRaw()};
    edit.raw[quint16(code)] = rawFor(s, quint16(code), value);
    m_edits[s.number] = edit;
    settle();
    // Another setting may now apply or not (Kelvin with white balance).
    if (!m_fields.isEmpty())
        emit dataChanged(index(0), index(int(m_fields.size()) - 1));
    emit changed();
}

void RecipeEditor::revert() {
    if (!hasSlot())
        return;
    m_edits.remove(m_slots[m_current].number);
    rebuild();
}

void RecipeEditor::retranslate() {
    rebuild();
}

// An edit that ends where the slot is isn't one.
void RecipeEditor::settle() {
    for (const Slot &s : std::as_const(m_slots))
        if (m_edits.contains(s.number) && (Recipes::cleanName(m_edits[s.number].name) == s.name || Recipes::recipeName(m_edits[s.number].name) == s.name)
            && m_edits[s.number].raw == s.raw)
            m_edits.remove(s.number);
    for (auto it = m_edits.begin(); it != m_edits.end();) {
        bool known = false;
        for (const Slot &s : std::as_const(m_slots))
            known = known || s.number == it.key();
        it = known ? std::next(it) : m_edits.erase(it);
    }
}

void RecipeEditor::rebuild() {
    beginResetModel();
    m_fields = hasSlot() ? RecipeFields::all(currentRaw()) : QList<RecipeFields::Field>{};
    endResetModel();
    emit changed();
}
