#include "fourup.h"

#include "rawconvert.h"

#include <QDir>
#include <QFile>
#include <QPointer>
#include <QRandomGenerator>
#include <QSet>
#include <QUrl>

#include <algorithm>

FourUp::FourUp(const QString &cache, Render render, QObject *parent)
    : QObject(parent), m_cache(cache), m_render(std::move(render)) {}

QString FourUp::key(int cell) const {
    if (m_raf.isEmpty() || m_cells.value(cell, -1) < 0)
        return {};
    QString key = m_raf;
    const QMap<quint16, int> raw = recipe(cell).raw;
    for (auto it = raw.begin(); it != raw.end(); ++it)
        key += QString("|%1=%2").arg(it.key(), 0, 16).arg(it.value());
    return key;
}

QString FourUp::file(int cell) const {
    return m_files.value(key(cell));
}

QVariantList FourUp::cells() const {
    QVariantList cells;
    for (int i = 0; i < kCells; ++i) {
        const int index = m_cells.value(i, -1);
        if (index < 0) {
            cells << QVariantMap{{"index", -1}, {"name", QString()}, {"picture", QString()}, {"waiting", false}, {"error", QString()}, {"note", QString()}, {"why", QString()}};
            continue;
        }
        const Slot slot = m_recipes[index];
        const QString picture = file(i), error = m_errors.value(key(i));
        const int shot = m_ranges.value(key(i));
        const QString note = picture.isEmpty() || !RawConvert::rangeCapped(slot.raw, shot) ? QString()
            : tr("Shown at DR%1, which this photo was shot with. DR%2 only works on photos taken with it.").arg(shot).arg(slot.raw.value(0xD190));
        cells << QVariantMap{{"index", index},
                             {"name", slot.name.isEmpty() ? QString("C%1").arg(slot.number) : slot.name},
                             {"film", slot.recipe.values.value(0xD192)},
                             {"filmName", slot.recipe.filmName()},
                             {"picture", picture.isEmpty() ? QString() : QUrl::fromLocalFile(picture).toString()},
                             {"waiting", picture.isEmpty() && error.isEmpty()},
                             {"error", error},
                             {"note", note},
                             {"why", m_reasons.value(key(i))}};
    }
    return cells;
}

void FourUp::setRecipes(const QList<Slot> &recipes) {
    // Slots and saved recipes both count from one, so a cell's recipe is
    // known by its name as well.
    QList<int> cells;
    for (int cell : std::as_const(m_cells)) {
        const Slot &had = m_recipes[cell];
        int found = -1;
        for (int i = 0; i < recipes.size() && found < 0; ++i)
            if (recipes[i].number == had.number && recipes[i].name == had.name)
                found = i;
        for (int i = 0; i < recipes.size() && found < 0; ++i)
            if (recipes[i].raw == had.raw && !cells.contains(i))
                found = i;
        if (found >= 0 && !cells.contains(found))
            cells << found;
    }
    m_recipes = recipes;
    m_cells = cells;
    if (!m_raf.isEmpty())
        choose({});
    emit changed();
    next();
}

void FourUp::setReady(bool ready) {
    if (ready == m_ready)
        return;
    m_ready = ready;
    // What failed for want of a camera gets another go.
    if (ready)
        m_errors.clear();
    emit changed();
    next();
}

// Fills the empty cells: with `from`, then favorites, then the rest, a film
// that isn't there yet before one that is.
void FourUp::choose(QList<int> from, bool only) {
    for (const bool favorite : {true, false})
        for (int i = 0; i < m_recipes.size(); ++i)
            if (!only && m_recipes[i].favorite == favorite && !from.contains(i))
                from << i;
    for (const bool newFilm : {true, false})
        for (int i : std::as_const(from)) {
            if (m_cells.size() >= kCells)
                return;
            const bool filmThere = std::any_of(m_cells.cbegin(), m_cells.cend(), [&](int cell) {
                return m_recipes[cell].recipe.filmName() == m_recipes[i].recipe.filmName();
            });
            const bool lookThere = std::any_of(m_cells.cbegin(), m_cells.cend(), [&](int cell) { return m_recipes[cell].raw == m_recipes[i].raw; });
            if (!m_cells.contains(i) && !lookThere && !(newFilm && filmThere))
                m_cells << i;
        }
}

void FourUp::open(const QString &raf) {
    m_raf = raf;
    m_errors.clear();
    choose({});
    emit changed();
    next();
}

void FourUp::setShot(const QString &picture) {
    m_shot = picture;
    emit changed();
}

void FourUp::close() {
    m_raf.clear();
    emit changed();
}

void FourUp::setRecipe(int cell, int index) {
    if (cell < 0 || cell >= m_cells.size() || index < 0 || index >= m_recipes.size() || m_cells[cell] == index)
        return;
    const int other = int(m_cells.indexOf(index));
    if (other >= 0)
        m_cells[other] = m_cells[cell];
    m_cells[cell] = index;
    m_errors.remove(key(cell));
    emit changed();
    next();
}

void FourUp::shuffle() {
    QList<int> others;
    for (int i = 0; i < m_recipes.size(); ++i)
        if (!m_cells.contains(i))
            others << i;
    std::shuffle(others.begin(), others.end(), *QRandomGenerator::global());
    // With few recipes some of the four have to stay.
    const QList<int> were = m_cells;
    m_cells.clear();
    choose(others, true);
    choose(were);
    emit changed();
    next();
}

void FourUp::suggest(const QList<QPair<int, QString>> &picks) {
    if (m_raf.isEmpty())
        return;
    const QList<int> were = m_cells;
    m_cells.clear();
    m_reasons.clear();
    for (const auto &[index, why] : picks) {
        if (index < 0 || index >= m_recipes.size() || m_cells.contains(index) || m_cells.size() == kCells)
            continue;
        m_cells << index;
        m_reasons[key(int(m_cells.size()) - 1)] = why;
    }
    choose(were);
    emit changed();
    next();
}

void FourUp::retry() {
    m_errors.clear();
    emit changed();
    next();
}

void FourUp::next() {
    if (!m_ready || !m_rendering.isEmpty() || m_raf.isEmpty())
        return;
    for (int i = 0; i < m_cells.size(); ++i) {
        const QString wanted = key(i);
        if (m_files.contains(wanted) || m_errors.contains(wanted))
            continue;
        m_rendering = wanted;
        const QString target = QDir(m_cache).filePath(QString("four_%1.jpg").arg(++m_count));
        QPointer<FourUp> self(this);
        m_render(m_raf, recipe(i).raw, target, [self, wanted, target](const QString &error, int shot) {
            if (!self)
                return;
            self->m_rendering.clear();
            if (error.isEmpty()) {
                self->m_files[wanted] = target;
                self->m_ranges[wanted] = shot;
                self->m_order << wanted;
            } else {
                self->m_errors[wanted] = error;
            }
            // The oldest go, but none that is on screen.
            QSet<QString> shown;
            for (int cell = 0; cell < kCells; ++cell)
                shown << self->key(cell);
            for (int at = 0; self->m_order.size() > kKept && at < self->m_order.size();) {
                if (shown.contains(self->m_order[at])) {
                    ++at;
                    continue;
                }
                const QString old = self->m_order.takeAt(at);
                self->m_ranges.remove(old);
                QFile::remove(self->m_files.take(old));
            }
            emit self->changed();
            self->next();
        });
        return;
    }
}
