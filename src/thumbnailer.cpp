#include "thumbnailer.h"

#include "labeler.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

QString Thumbnailer::defaultCache() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/filmdial/previews";
}

// Folders may share a name ("rejects", or a day in two places), and a camera's
// file names repeat, so each gets a mark made from the whole path. exiftool
// reads a "%" as a code, with no way to write a plain one.
QString Thumbnailer::prefixFor(const QString &folder) const {
    const QString name = QFileInfo(folder).fileName().replace("%", "_");
    const QByteArray mark = QCryptographicHash::hash(folder.toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
    return m_cache + "/" + name + "_" + mark + "_";
}

QString Thumbnailer::previewFor(const QString &rafPath) const {
    const QFileInfo info(rafPath);
    return prefixFor(info.path()) + info.completeBaseName() + ".jpg";
}

bool Thumbnailer::has(const QString &rafPath) const {
    return !m_batch.contains(rafPath) && QFileInfo::exists(previewFor(rafPath));
}

void Thumbnailer::make(const QStringList &rafPaths) {
    for (const QString &path : rafPaths) {
        if (!Labeler::canRead(path))
            continue;
        if (has(path))
            emit ready(path, previewFor(path));
        else if (!m_queue.contains(path) && !m_batch.contains(path))
            m_queue << path;
    }
    if (!m_running)
        next();
}

void Thumbnailer::makeFirst(const QStringList &rafPaths) {
    QStringList missing;
    for (const QString &path : rafPaths) {
        if (!Labeler::canRead(path))
            continue;
        m_queue.removeOne(path);
        if (has(path))
            emit ready(path, previewFor(path));
        else if (!m_batch.contains(path))
            missing << path;
    }
    m_queue = missing + m_queue;
    if (!m_running)
        next();
}

void Thumbnailer::next() {
    if (m_running || m_queue.isEmpty())
        return;
    // One folder per run: exiftool names each output from the folder given
    // here and the file's own name. A few at a time, so what's on screen
    // doesn't wait for a whole folder.
    constexpr int kBatch = 24;
    const QString folder = QFileInfo(m_queue.first()).path();
    QStringList batch;
    for (const QString &path : std::as_const(m_queue))
        if (batch.size() < kBatch && QFileInfo(path).path() == folder)
            batch << path;
    for (const QString &path : batch)
        m_queue.removeOne(path);

    m_batch = batch;
    QDir().mkpath(m_cache);
    m_running = new QProcess(this);
    const QString pattern = prefixFor(folder) + "%f.jpg";
    connect(m_running, &QProcess::finished, this, [this, batch] {
        m_running->deleteLater();
        m_running = nullptr;
        m_batch.clear();
        for (const QString &path : batch)
            if (has(path))
                emit ready(path, previewFor(path));
        next();
    });
    connect(m_running, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        m_running->deleteLater();
        m_running = nullptr;
        m_batch.clear();
        m_queue.clear();
    });
    // -w writes each preview to its own file; existing ones are left alone.
    m_running->start(Labeler::exiftool(), {"-q", "-q", "-b", "-PreviewImage", "-w", pattern, "-@", "-"});
    m_running->write(batch.join('\n').toUtf8() + '\n');
    m_running->closeWriteChannel();
}
