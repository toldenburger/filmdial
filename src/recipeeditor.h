#pragma once

#include <QAbstractListModel>
#include <QMap>

#include "recipe.h"
#include "recipefields.h"

// The custom slots, or the saved recipes, as the recipe editor shows them: one row per setting of
// the slot being edited. Edits are kept per slot until they are saved to
// the camera, so moving between C1-C4 loses nothing.
class RecipeEditor : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY changed)
    Q_PROPERTY(QStringList slotTitles READ slotTitles NOTIFY changed)
    // The names alone, edits included.
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool anyDirty READ anyDirty NOTIFY changed)
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)

public:
    enum Role {
        CodeRole = Qt::UserRole + 1, LabelRole, ChoiceRole, OptionsRole, OptionIndexRole, MinRole, MaxRole,
        StepRole, ScaleRole, ValueRole, TextRole, AppliesRole, ChangedRole,
        ShortRole, GroupRole, SavedRole, SavedTextRole
    };

    explicit RecipeEditor(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The slots as the camera has them. Edits stay; one whose slot changed
    // on the camera is moved onto what the camera has now.
    void setSlots(const QList<Slot> &slotList);
    // A slot was saved: what the camera read back replaces it, and its
    // edits are done.
    void saved(const Slot &after);

    int current() const { return m_current; }
    void setCurrent(int index);
    QStringList slotTitles() const;
    QStringList names() const;
    QString name() const;
    void setName(const QString &name);
    bool dirty() const;
    bool anyDirty() const { return !m_edits.isEmpty(); }
    int maxNameLength() const { return 25; }

    // What saving the current slot needs.
    bool hasSlot() const { return m_current >= 0 && m_current < m_slots.size(); }
    Slot currentSlot() const { return hasSlot() ? m_slots[m_current] : Slot{}; }
    QMap<quint16, int> currentRaw() const;

    Q_INVOKABLE void setValue(int code, int value);
    // Puts a recipe (field units) in the current slot, as unsaved edits. An
    // empty name keeps the slot's.
    void apply(const QMap<quint16, int> &values, const QString &name);
    // Drops the current slot's edits.
    Q_INVOKABLE void revert();
    // Field names follow the language.
    void retranslate();

signals:
    void changed();

private:
    struct Edit {
        QString name;
        QMap<quint16, int> raw;
    };
    void rebuild();
    static int rawFor(const Slot &slot, quint16 code, int value);
    void settle();

    QList<Slot> m_slots;
    QMap<int, Edit> m_edits;  // by slot number
    QList<RecipeFields::Field> m_fields;
    int m_current = 0;
};
