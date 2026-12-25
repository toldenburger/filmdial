#pragma once

#include <QObject>
#include <QStringList>

class QProcess;

// Pulls the JPEG preview the camera embeds in every RAF (full size on the
// X-S10) into a cache, so RAW-only shooting still shows pictures. Runs
// exiftool on a few of a folder's at a time, off the GUI thread.
class Thumbnailer : public QObject {
    Q_OBJECT

public:
    explicit Thumbnailer(const QString &cacheDir, QObject *parent = nullptr)
        : QObject(parent), m_cache(cacheDir) {}

    // Where a RAF's preview is kept: <cache>/<folder>_<name>.jpg.
    QString previewFor(const QString &rafPath) const;
    // Whether it is there, and whole: not one exiftool is still writing.
    bool has(const QString &rafPath) const;
    // Queues RAFs whose preview isn't cached yet.
    void make(const QStringList &rafPaths);
    // The same, ahead of what's queued: these are on screen.
    void makeFirst(const QStringList &rafPaths);

    static QString defaultCache();

signals:
    void ready(const QString &rafPath, const QString &preview);

private:
    QString prefixFor(const QString &folder) const;
    void next();

    QString m_cache;
    QStringList m_queue;
    QStringList m_batch;  // what m_running is working on
    QProcess *m_running = nullptr;
};
