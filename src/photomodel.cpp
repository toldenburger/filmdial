#include "photomodel.h"

#include <QDate>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QUrl>

#include <algorithm>
#include <utility>

QHash<int, QByteArray> PhotoModel::roleNames() const {
    return {{KindRole, "kind"}, {DayRole, "day"}, {FoldersRole, "folders"}, {PhotosRole, "photos"}};
}

QVariant PhotoModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows[index.row()];
    if (role == KindRole)
        return row.kind;
    if (role == DayRole)
        return row.day;
    QVariantList items;
    if (role == FoldersRole && row.kind == "folders")
        for (int i : row.items)
            items << m_tiles[i];
    if (role != PhotosRole || row.kind != "photos")
        return items;
    for (int i : row.items) {
        const Photo &p = m_photos[i];
        // Asked for together, once the view has laid out what's on screen.
        if (p.preview.isEmpty()) {
            if (m_wanted.isEmpty())
                QMetaObject::invokeMethod(const_cast<PhotoModel *>(this), [this] {
                    emit previewsWanted(std::exchange(m_wanted, {}));
                }, Qt::QueuedConnection);
            m_wanted << p.path;
        }
        items << QVariantMap{{"path", p.path}, {"name", p.name}, {"label", p.label},
                             {"film", p.film}, {"details", p.details}, {"conversions", p.conversions},
                             {"starred", m_stars.contains(p.path)},
                             {"picture", p.preview.isEmpty() ? QString() : QUrl::fromLocalFile(p.preview).toString()},
                             {"time", p.taken.time().toString("HH:mm")}};
    }
    return items;
}

void PhotoModel::setColumns(int columns) {
    columns = std::max(1, columns);
    if (columns == m_columns)
        return;
    m_columns = columns;
    emit columnsChanged();
    rebuild();
}

// Day folders are named yyyy-MM-dd by the importer.
bool PhotoModel::isDay(const QString &dir) const {
    return !m_library.isEmpty() && QFileInfo(dir).absolutePath() == QFileInfo(m_library).absoluteFilePath()
           && QDate::fromString(QFileInfo(dir).fileName(), "yyyy-MM-dd").isValid();
}

bool PhotoModel::isIn(const Photo &photo, const QString &place) const {
    return !place.isEmpty() && (place == m_library ? isDay(photo.dir) : photo.dir == place);
}

QList<int> PhotoModel::sorted(const QString &place) const {
    QList<int> found;
    for (int i = 0; i < m_photos.size(); ++i)
        if (m_photos[i].raw && isIn(m_photos[i], place))
            found << i;
    std::sort(found.begin(), found.end(), [this](int x, int y) {
        const Photo &a = m_photos[x], &b = m_photos[y];
        if (a.dir != b.dir)
            return a.dir > b.dir;
        return a.taken != b.taken ? a.taken > b.taken : a.name > b.name;
    });
    return found;
}

QList<int> PhotoModel::found() const {
    QList<int> found;
    for (int i = 0; i < m_photos.size(); ++i) {
        const Photo &p = m_photos[i];
        if (p.raw && (m_starred ? m_stars.contains(p.path) : m_used.value(p.path).contains(m_recipe)))
            found << i;
    }
    std::sort(found.begin(), found.end(), [this](int x, int y) {
        const Photo &a = m_photos[x], &b = m_photos[y];
        return a.taken != b.taken ? a.taken > b.taken : a.path > b.path;
    });
    return found;
}

void PhotoModel::setRecipe(const QString &name) {
    if (name == m_recipe && !m_starred)
        return;
    m_recipe = name;
    m_starred = false;
    emit filterChanged();
    rebuild();
}

void PhotoModel::setStarred(bool starred) {
    if (starred == m_starred && m_recipe.isEmpty())
        return;
    m_starred = starred;
    m_recipe.clear();
    emit filterChanged();
    rebuild();
}

void PhotoModel::setStars(const QSet<QString> &stars) {
    const QSet<QString> before = std::exchange(m_stars, stars);
    QSet<int> changed;
    for (int i = 0; i < m_photos.size(); ++i)
        if (before.contains(m_photos[i].path) != stars.contains(m_photos[i].path))
            changed << i;
    photosChanged(changed);
    settle();
}

void PhotoModel::settle() {
    // A recipe was used on a RAF when it was shot with it, or when one of
    // its conversions was made with it.
    QHash<QString, QSet<QString>> used;
    QHash<QString, QString> pathOf;
    for (const Photo &p : std::as_const(m_photos))
        if (p.raw)
            pathOf.insert(p.dir + "/" + QFileInfo(p.name).completeBaseName(), p.path);
    int starred = 0;
    for (const Photo &p : std::as_const(m_photos)) {
        starred += p.raw && m_stars.contains(p.path);
        if (p.label.isEmpty())
            continue;
        QString raf = p.raw ? p.path : m_elsewhere.value(p.path);
        QString base = p.dir + "/" + QFileInfo(p.name).completeBaseName();
        while (raf.isEmpty()) {
            raf = pathOf.value(base);
            const int cut = base.lastIndexOf('_');
            if (cut <= p.dir.size() + 1)
                break;
            base.truncate(cut);
        }
        if (!raf.isEmpty())
            for (const QString &name : p.label.split(" / "))
                used[raf] << name;
    }
    m_used = used;
    QMap<QString, int> counts;
    for (const Photo &p : std::as_const(m_photos))
        if (p.raw)
            for (const QString &name : used.value(p.path))
                ++counts[name];
    QVariantList recipes;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        recipes << QVariantMap{{"name", it.key()}, {"count", it.value()}};
    std::sort(recipes.begin(), recipes.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap()["name"].toString().compare(b.toMap()["name"].toString(), Qt::CaseInsensitive) < 0; });
    if (recipes != m_recipes || starred != m_starredCount) {
        m_recipes = recipes;
        m_starredCount = starred;
        emit recipesChanged();
    }
    if (filtered() && found() != m_shown)
        rebuild();
}

void PhotoModel::remove(const QStringList &paths) {
    const QSet<QString> gone(paths.begin(), paths.end());
    // A conversion no longer counts for its RAF.
    for (const QString &path : paths) {
        if (FolderList::isRaw(path))
            continue;
        const QFileInfo info(path);
        QString raf = m_elsewhere.value(path), base = info.completeBaseName();
        Photo *of = nullptr;
        for (int cut = base.lastIndexOf('_'); !of && (cut > 0 || !raf.isEmpty()); cut = base.lastIndexOf('_')) {
            if (raf.isEmpty())
                base.truncate(cut);
            for (Photo &p : m_photos)
                if (p.raw && (raf.isEmpty() ? p.dir == info.path() && QFileInfo(p.name).completeBaseName() == base : p.path == raf))
                    of = &p;
            if (!raf.isEmpty())
                break;
        }
        if (of && of->conversions > 0)
            --of->conversions;
    }
    m_photos.removeIf([&](const Photo &p) { return gone.contains(p.path); });
    readTiles();
    rebuild();
    settle();
}

void PhotoModel::read(const QString &folder) {
    if (folder.isEmpty())
        return;
    // What exiftool said about the photos that are still there is kept.
    QHash<QString, Photo> before;
    m_photos.removeIf([&](const Photo &p) {
        if (p.dir != folder)
            return false;
        before.insert(p.path, p);
        return true;
    });
    QHash<QString, int> raws;
    const int first = m_photos.size();
    for (const FolderList::File &file : listing(folder, true).photos) {
        const QString path = folder + "/" + file.name;
        Photo photo = before.value(path);
        photo.path = path;
        photo.name = file.name;
        photo.dir = folder;
        photo.raw = FolderList::isRaw(file.name);
        photo.taken = file.modified;
        photo.conversions = 0;
        if (photo.raw)
            raws.insert(QFileInfo(file.name).completeBaseName(), m_photos.size());
        m_photos << photo;
    }
    // A conversion is <shot>_<recipe>.jpg, and either may have a "_" in it.
    for (int i = first; i < m_photos.size(); ++i) {
        QString base = QFileInfo(m_photos[i].path).completeBaseName();
        for (int cut = base.lastIndexOf('_'); !m_photos[i].raw && cut > 0; cut = base.lastIndexOf('_')) {
            base.truncate(cut);
            if (const auto raw = raws.constFind(base); raw != raws.constEnd()) {
                ++m_photos[*raw].conversions;
                break;
            }
        }
    }
    for (auto it = m_elsewhere.cbegin(); it != m_elsewhere.cend(); ++it) {
        const QFileInfo raf(it.value());
        if (raf.path() != folder || !QFileInfo::exists(it.key()))
            continue;
        if (const auto raw = raws.constFind(raf.completeBaseName()); raw != raws.constEnd())
            ++m_photos[*raw].conversions;
    }
    m_read.insert(folder);
}

// In the list, though no page lists it, so it gets its label.
void PhotoModel::showElsewhere(const QString &path) {
    const QFileInfo info(path);
    if (!info.exists() || std::any_of(m_photos.cbegin(), m_photos.cend(), [&](const Photo &p) { return p.path == path; }))
        return;
    Photo photo;
    photo.path = path;
    photo.name = info.fileName();
    photo.dir = info.path();
    photo.taken = info.lastModified();
    m_photos << photo;
}

void PhotoModel::addElsewhere(const QString &path, const QString &raf) {
    m_elsewhere.insert(path, raf);
    showElsewhere(path);
    for (int i = 0; i < m_photos.size(); ++i) {
        if (m_photos[i].path != raf)
            continue;
        ++m_photos[i].conversions;
        photosChanged({i});
        return;
    }
}

QStringList PhotoModel::elsewhere(const QString &raf) const {
    QFileInfoList files;
    for (auto it = m_elsewhere.cbegin(); it != m_elsewhere.cend(); ++it)
        if (it.value() == raf && QFileInfo::exists(it.key()))
            files << QFileInfo(it.key());
    std::sort(files.begin(), files.end(),
              [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() < b.lastModified(); });
    QStringList paths;
    for (const QFileInfo &file : std::as_const(files))
        paths << file.filePath();
    return paths;
}

void PhotoModel::load(const QString &library, const QStringList &folders) {
    m_library = library;
    m_folders.clear();
    for (const QString &folder : folders)
        m_folders << QFileInfo(folder).absoluteFilePath();
    m_photos.clear();
    m_read.clear();
    for (const QString &day : listing(library, false).folders)
        if (isDay(day))
            read(day);
    for (const QString &folder : std::as_const(m_folders))
        read(folder);
    for (auto it = m_elsewhere.cbegin(); it != m_elsewhere.cend(); ++it)
        showElsewhere(it.key());
    open(m_place);
}

void PhotoModel::open(const QString &place) {
    m_place = place;
    if (!place.isEmpty() && place != m_library)
        read(place);
    readTiles();
    rebuild();
}

FolderList PhotoModel::listing(const QString &folder, bool dated) const {
    const auto known = m_lists.constFind(folder);
    return known != m_lists.constEnd() && (known->dated || !dated) ? *known : FolderList::read(folder, dated);
}

void PhotoModel::expect(const QString &place) {
    m_place = place;
    m_tiles.clear();
    beginResetModel();
    m_shown.clear();
    m_rows.clear();
    endResetModel();
    emit photoCountChanged();
}

void PhotoModel::readTiles() {
    m_tiles.clear();
    const auto tile = [this](const QString &path) {
        const FolderList list = listing(path, false);
        return QVariantMap{{"path", path}, {"name", QFileInfo(path).fileName()}, {"raws", list.raws},
                           {"folders", int(list.folders.size())}, {"missing", !list.exists}, {"imported", false}};
    };
    if (m_place.isEmpty()) {
        const int imported = sorted(m_library).size();
        if (imported > 0 || !m_folders.isEmpty())
            m_tiles << QVariantMap{{"path", m_library}, {"name", QString()}, {"raws", imported},
                                   {"folders", 0}, {"missing", false}, {"imported", true}};
        for (const QString &folder : std::as_const(m_folders))
            m_tiles << tile(folder);
    } else if (m_place != m_library) {
        for (const QString &folder : listing(m_place, false).folders)
            m_tiles << tile(folder);
    }
}

void PhotoModel::rebuild() {
    beginResetModel();
    m_shown = filtered() ? found() : sorted(m_place);
    m_rows.clear();
    for (int i = 0; !filtered() && i < m_tiles.size(); ++i) {
        if (i % m_columns == 0)
            m_rows.append(Row{"folders", {}, {}});
        m_rows.last().items << i;
    }
    QString dir;
    for (int i : std::as_const(m_shown)) {
        const Photo &p = m_photos[i];
        const bool begins = filtered() ? dir.isEmpty() : p.dir != dir;
        if (m_place == m_library && begins && !filtered())
            m_rows.append(Row{"day", QFileInfo(p.dir).fileName(), {}});
        if (begins || m_rows.last().items.size() == m_columns)
            m_rows.append(Row{"photos", {}, {}});
        dir = p.dir;
        m_rows.last().items << i;
    }
    endResetModel();
    emit photoCountChanged();
}

QString PhotoModel::photoFrom(int row) const {
    for (int i = qMax(0, row); i < m_rows.size(); ++i)
        if (m_rows[i].kind == "photos" && !m_rows[i].items.isEmpty())
            return m_photos[m_rows[i].items.first()].path;
    return {};
}

int PhotoModel::rowOf(const QString &path) const {
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].kind == "photos")
            for (int item : m_rows[i].items)
                if (m_photos[item].path == path)
                    return i;
    return -1;
}

// The file alone: reading its folder again could take many seconds.
void PhotoModel::add(const QString &path) {
    const QFileInfo info(path);
    const QString dir = info.absolutePath();
    if (!FolderList::isPhoto(info.fileName()) || !info.exists() || !(m_read.contains(dir) || isDay(dir)))
        return;
    if (std::any_of(m_photos.cbegin(), m_photos.cend(), [&](const Photo &p) { return p.path == path; }))
        return;
    m_read.insert(dir);
    Photo photo;
    photo.path = path;
    photo.name = info.fileName();
    photo.dir = dir;
    photo.raw = FolderList::isRaw(photo.name);
    photo.taken = info.lastModified();
    m_photos << photo;
    if (photo.raw) {
        if (m_place.isEmpty())
            readTiles();
        rebuild();
        return;
    }
    // A conversion counts for its RAF.
    QString base = info.completeBaseName();
    for (int cut = base.lastIndexOf('_'); cut > 0; cut = base.lastIndexOf('_')) {
        base.truncate(cut);
        for (int i = 0; i < m_photos.size(); ++i) {
            if (!m_photos[i].raw || m_photos[i].dir != dir || QFileInfo(m_photos[i].name).completeBaseName() != base)
                continue;
            ++m_photos[i].conversions;
            photosChanged({i});
            return;
        }
    }
}

bool PhotoModel::isRaw(const QString &path) const {
    return FolderList::isRaw(path)
           && std::any_of(m_photos.cbegin(), m_photos.cend(), [&](const Photo &p) { return p.path == path; });
}

QStringList PhotoModel::beside(const QString &raf) const {
    const QFileInfo info(raf);
    const QString dir = info.path(), base = info.completeBaseName();
    QStringList own;
    QList<const Photo *> conversions;
    for (const Photo &p : m_photos) {
        if (p.raw || p.dir != dir || !p.name.startsWith(base))
            continue;
        const QFileInfo file(p.name);
        if (!file.suffix().startsWith("jp", Qt::CaseInsensitive))
            continue;
        if (file.completeBaseName() == base)
            own << p.path;
        else if (p.name.startsWith(base + "_") && QFileInfo::exists(p.path))
            conversions << &p;
    }
    std::sort(conversions.begin(), conversions.end(), [](const Photo *a, const Photo *b) { return a->taken < b->taken; });
    for (const Photo *p : std::as_const(conversions))
        own << p->path;
    return own;
}

void PhotoModel::photosChanged(const QSet<int> &photos) {
    for (int r = 0; r < m_rows.size(); ++r)
        if (m_rows[r].kind == "photos"
            && std::any_of(m_rows[r].items.cbegin(), m_rows[r].items.cend(), [&](int i) { return photos.contains(i); }))
            emit dataChanged(index(r), index(r), {PhotosRole});
}

void PhotoModel::setLabels(const QList<Labeler::Label> &labels) {
    QHash<QString, const Labeler::Label *> byPath;
    for (const Labeler::Label &label : labels)
        byPath.insert(label.path, &label);
    QSet<int> changed;
    for (int i = 0; i < m_photos.size() && !byPath.isEmpty(); ++i) {
        Photo &p = m_photos[i];
        const Labeler::Label *label = byPath.take(p.path);
        if (!label)
            continue;
        p.labelled = true;
        if (p.label == label->label && p.film == label->film && p.details == label->details)
            continue;
        p.label = label->label;
        p.film = label->film;
        p.details = label->details;
        changed << i;
    }
    if (!changed.isEmpty())
        photosChanged(changed);
}

void PhotoModel::setPreview(const QString &path, const QString &preview) {
    for (int i = 0; i < m_photos.size(); ++i) {
        if (m_photos[i].path != path)
            continue;
        if (m_photos[i].preview == preview)
            return;
        m_photos[i].preview = preview;
        photosChanged({i});
        return;
    }
}

QVariantMap PhotoModel::recipeOf(const QString &path) const {
    for (const Photo &p : m_photos)
        if (p.path == path)
            return {{"label", p.label}, {"film", p.film}, {"details", p.details}};
    return {};
}

QString PhotoModel::newestWith(const QString &name) const {
    const Photo *best = nullptr;
    for (const Photo &p : m_photos)
        if (!name.isEmpty() && p.label.split(" / ").contains(name) && (!best || p.taken > best->taken))
            best = &p;
    return best ? best->path : QString();
}

QStringList PhotoModel::paths() const {
    QStringList all;
    for (int i : m_shown)
        all << m_photos[i].path;
    return all;
}

QStringList PhotoModel::rawsIn(const QString &place) const {
    QStringList all;
    for (int i : sorted(place))
        all << m_photos[i].path;
    return all;
}

QStringList PhotoModel::known(bool unlabelled) const {
    QStringList all;
    for (const Labeler::File &file : toLabel(unlabelled))
        all << file.path;
    return all;
}

QList<Labeler::File> PhotoModel::toLabel(bool unlabelled) const {
    QList<Labeler::File> all;
    for (const Photo &p : m_photos)
        if (!unlabelled || !p.labelled)
            all << Labeler::File{p.path, p.taken.isValid() ? p.taken.toMSecsSinceEpoch() : 0};
    return all;
}
