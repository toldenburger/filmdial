#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QStringList>

#include "programs.h"
#include "recipe.h"

class QProcess;

// Labels photos with the recipe they were shot with, by reading their
// Fujifilm maker notes with exiftool (one process per batch, off the GUI
// thread) and matching them against the camera's custom slots. What exiftool
// read is kept in `cache`, so a photo is only read again when it changed.
class Labeler : public QObject {
    Q_OBJECT

public:
    // The program: on the PATH, or where Arch keeps it, which only a login
    // shell's PATH has. `elsewhere` stands in for that folder in tests.
    static QString exiftool(const QStringList &elsewhere = Programs::folders());

    // Whether exiftool can be given this path. It reads the names it's sent a
    // line at a time, and takes a line that starts with a dash for an option,
    // some of which run code: a name with a line break in it could do that.
    static bool canRead(const QString &path) { return path.startsWith('/') && !path.contains('\n') && !path.contains('\r'); }

    explicit Labeler(const QString &cache, QObject *parent = nullptr) : QObject(parent), m_cache(cache) {}
    ~Labeler() override { keep(); }

    void setSlots(const QList<Slot> &slotList) { m_slots = slotList; }
    struct File {
        QString path;
        qint64 changed = 0;  // ms since the epoch; 0 to look it up
    };
    // Labels photos: the ones read before at once, the rest as exiftool
    // gets to them. Labels arrive through labelled(), many at a time.
    void label(const QList<File> &files);
    // Whether labels are still to come.
    bool working() const { return m_running || !m_queue.isEmpty(); }

    // What a photo was shot with.
    struct Label {
        QString path;
        QString label;          // the slot(s) it matches, or the film's name
        int film = 0;           // the film simulation's code (Recipe::filmName)
        QStringList details;    // the recipe, "Setting: value" per line
    };
    // Parses `exiftool -j -n` output into a label per file.
    static QList<Label> labelsFrom(const QByteArray &json, const QList<Slot> &slotList);

signals:
    void labelled(const QList<Labeler::Label> &labels);
    void failed(const QString &message);

private:
    void next();
    void recall();
    void keep();

    // Many photos share their settings, so each set of tags is there once.
    struct Read {
        qint64 changed = 0;
        int tags = -1;  // its place in m_tags
    };
    int placeOf(const QJsonObject &tags);
    QString m_cache;
    bool m_recalled = false;
    bool m_unkept = false;
    QHash<QString, Read> m_read;
    QList<QJsonObject> m_tags;
    QHash<QByteArray, int> m_places;
    QList<Slot> m_slots;
    QList<File> m_queue;
    QProcess *m_running = nullptr;
};
