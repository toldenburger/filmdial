#pragma once

#include <QHash>
#include <QAbstractListModel>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QVariantList>
#include <QVariantMap>

#include "folderlist.h"
#include "labeler.h"

// The library as a folder browser: one place at a time, its folders first
// and then its RAFs, newest first, laid out in rows of up to `columns`. The
// places are the top (the imported photos and each folder the user added),
// the imported photos (under a heading for each day), and any folder inside
// an added one. Nothing is read before its folder is opened, bar the added
// folders themselves. A ListView of rows only creates what's on screen.
//
// Only RAFs are shown, since those are what a recipe can be used on. The
// JPEGs beside them are known too: they are a RAF's conversions, and the
// pictures on the recipes' cards.
class PhotoModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int photoCount READ photoCount NOTIFY photoCountChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY photoCountChanged)
    // Looking for photos: those a recipe was used on, or the starred ones.
    // They come from every folder read so far, newest first; the open place
    // is back when neither is asked for.
    Q_PROPERTY(QString recipe READ recipe WRITE setRecipe NOTIFY filterChanged)
    Q_PROPERTY(bool starred READ starred WRITE setStarred NOTIFY filterChanged)
    Q_PROPERTY(bool filtered READ filtered NOTIFY filterChanged)
    // What there is to look for: {name, count}, by name.
    Q_PROPERTY(QVariantList recipes READ recipes NOTIFY recipesChanged)
    Q_PROPERTY(int starredCount READ starredCount NOTIFY recipesChanged)
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY columnsChanged)

public:
    enum Role { KindRole = Qt::UserRole + 1, DayRole, FoldersRole, PhotosRole };

    explicit PhotoModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    // KindRole is "folders", "day" or "photos". The row's tiles are in the
    // role of their own kind and the other is empty, so a row used again for
    // another kind never takes one for the other halfway.
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The RAFs and the folders in the open place.
    int photoCount() const { return m_shown.size(); }
    int folderCount() const { return m_tiles.size(); }
    int columns() const { return m_columns; }
    void setColumns(int columns);

    QString recipe() const { return m_recipe; }
    void setRecipe(const QString &name);
    bool starred() const { return m_starred; }
    void setStarred(bool starred);
    bool filtered() const { return m_starred || !m_recipe.isEmpty(); }
    QVariantList recipes() const { return m_recipes; }
    int starredCount() const { return m_starredCount; }
    // The RAFs with a star.
    void setStars(const QSet<QString> &stars);
    // Takes in the labels and photos that came since; they come a few
    // hundred at a time, so not after each.
    void settle();
    // Files that are gone. Their folders aren't read again.
    void remove(const QStringList &paths);

    // Folders read beforehand, off the GUI thread: used instead of the disk
    // until they're taken away again.
    void setLists(const FolderLists &lists) { m_lists = lists; }
    FolderList listing(const QString &folder, bool dated) const;
    bool hasRead(const QString &folder) const { return m_read.contains(folder); }
    // Turns to a place that is still being read: empty for now.
    void expect(const QString &place);

    // Reads the imported photos and the added `folders` again from disk.
    void load(const QString &library, const QStringList &folders = {});
    // Shows a place: empty for the top, the library, or a folder's path.
    void open(const QString &place);
    // Reads a folder's photos without showing it.
    void read(const QString &folder);
    // Adds one file that just arrived without reading its folder again.
    void add(const QString &path);
    // Conversions saved in another folder than their RAF: {JPEG, RAF}. They
    // count, and are labelled, as the ones beside it are.
    void setElsewhere(const QHash<QString, QString> &rafs) { m_elsewhere = rafs; }
    void addElsewhere(const QString &path, const QString &raf);
    // A RAF's JPEGs beside it, in a folder that has been read: the camera's
    // own first, then conversions, oldest first.
    QStringList beside(const QString &raf) const;
    bool isRaw(const QString &path) const;
    // Those of one RAF that are there now, oldest first.
    QStringList elsewhere(const QString &raf) const;
    QString rafOf(const QString &path) const { return m_elsewhere.value(path); }
    // What exiftool read: the recipe's name, its film, and its settings.
    void setLabels(const QList<Labeler::Label> &labels);
    void setLabel(const QString &path, const QString &label, int film = 0, const QStringList &details = {}) {
        setLabels({{path, label, film, details}});
    }
    // The picture to show for a RAF: the preview pulled out of it.
    void setPreview(const QString &path, const QString &preview);

    // The RAFs in the open place, in the order shown.
    Q_INVOKABLE QStringList paths() const;
    // The first photo from a row on, and the row a photo is in (-1: none).
    Q_INVOKABLE QString photoFrom(int row) const;
    Q_INVOKABLE int rowOf(const QString &path) const;
    // The RAFs directly in a folder that has been read, or in the library.
    QStringList rawsIn(const QString &place) const;
    // Every photo read so far, JPEGs included; or those without a label.
    QStringList known(bool unlabelled = false) const;
    // The same, with the time each was changed, as its folder said.
    QList<Labeler::File> toLabel(bool unlabelled = false) const;
    // {label, film, details} for a photo, as the grid has them.
    QVariantMap recipeOf(const QString &path) const;
    // The newest photo made with the recipe named `name`, or empty.
    QString newestWith(const QString &name) const;

signals:
    void photoCountChanged();
    void columnsChanged();
    void filterChanged();
    void recipesChanged();
    // RAFs on screen that have no picture yet.
    void previewsWanted(const QStringList &paths) const;

private:
    struct Photo {
        QString path;
        QString name;
        QString dir;
        QString label;
        int film = 0;
        QStringList details;
        QString preview;
        int conversions = 0;
        bool raw = false;
        bool labelled = false;
        QDateTime taken;
    };
    struct Row {
        QString kind;
        QString day;
        QList<int> items;  // indexes into m_photos, or into m_tiles
    };
    bool isDay(const QString &dir) const;
    bool isIn(const Photo &photo, const QString &place) const;
    QList<int> sorted(const QString &place) const;
    FolderLists m_lists;
    void readTiles();
    void rebuild();
    void photosChanged(const QSet<int> &photos);

    QString m_library;
    QStringList m_folders;
    QString m_place;
    QSet<QString> m_read;  // the folders whose photos are in m_photos
    QList<Photo> m_photos;
    QList<int> m_shown;
    QVariantList m_tiles;
    QList<Row> m_rows;
    int m_columns = 4;
    mutable QStringList m_wanted;
    QHash<QString, QString> m_elsewhere;
    QString m_recipe;
    bool m_starred = false;
    QSet<QString> m_stars;
    QHash<QString, QSet<QString>> m_used;  // RAF to the recipes used on it
    QVariantList m_recipes;
    int m_starredCount = 0;
    QList<int> found() const;
    void showElsewhere(const QString &path);
};
