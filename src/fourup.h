#pragma once

#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantList>

#include <functional>

#include "recipe.h"

// One photo in four recipes at once, to choose between. The camera renders
// them one after another; what it has made is kept for as long as the app
// runs, so going back to a recipe or a photo shows it at once.
class FourUp : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString raf READ raf NOTIFY changed)
    // The photo as shot, to look at until the recipes are there.
    Q_PROPERTY(QString shot READ shot NOTIFY changed)
    // Four of {name, film, filmName, picture, waiting, error, note, why, index},
    // index being the recipe's place among those a photo can be converted
    // with, and -1 for a cell there is no recipe for.
    Q_PROPERTY(QVariantList cells READ cells NOTIFY changed)

public:
    static constexpr int kCells = 4;
    static constexpr int kKept = 16;  // a render is about 15 MB

    // What went wrong, if anything, and the dynamic range of the photo.
    using Done = std::function<void(const QString &error, int shot)>;
    // Renders `raf` with `raw` into the file `target`, without blocking.
    using Render = std::function<void(const QString &raf, const QMap<quint16, int> &raw, const QString &target, Done done)>;

    FourUp(const QString &cache, Render render, QObject *parent = nullptr);

    QString raf() const { return m_raf; }
    QString shot() const { return m_shot; }
    void setShot(const QString &picture);
    QVariantList cells() const;

    // The recipes there are now. A cell keeps its recipe, edits included,
    // while there is one by that number.
    void setRecipes(const QList<Slot> &recipes);
    // Whether the camera can render; it goes on when it's back.
    void setReady(bool ready);

    void open(const QString &raf);
    // Nothing more is rendered; the four recipes stay for the next photo.
    Q_INVOKABLE void close();
    // Shows recipe `index` in a cell. One already in another changes places.
    Q_INVOKABLE void setRecipe(int cell, int index);
    // Four others, of different films as far as that goes.
    Q_INVOKABLE void shuffle();
    // Shows these recipes first, each with why.
    void suggest(const QList<QPair<int, QString>> &picks);
    // Renders what failed again.
    Q_INVOKABLE void retry();

    // A cell's render, empty until it's there, and its recipe.
    QString file(int cell) const;
    Slot recipe(int cell) const { return m_recipes.value(m_cells.value(cell, -1)); }

signals:
    void changed();

private:
    QString key(int cell) const;
    void choose(QList<int> from, bool only = false);
    void next();

    QString m_cache;
    Render m_render;
    QString m_raf;
    QString m_shot;
    QList<Slot> m_recipes;
    QList<int> m_cells;  // places in m_recipes
    QMap<QString, QString> m_files;   // by photo and settings
    QMap<QString, int> m_ranges;      // the dynamic range of their photos
    QStringList m_order;              // m_files' keys, oldest first
    QMap<QString, QString> m_reasons;  // why a recipe was suggested
    QMap<QString, QString> m_errors;
    QString m_rendering;
    bool m_ready = false;
    int m_count = 0;
};
