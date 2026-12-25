#include "labeler.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QSaveFile>

#include <utility>

#include "recipefields.h"

namespace {

// The label of one photo from what exiftool said of it; empty without a recipe.
Labeler::Label labelOf(const QString &path, const QJsonObject &tags, const QList<Slot> &slotList) {
    const Recipe recipe = Recipe::fromExif(tags);
    if (recipe.isEmpty())
        return {};
    return {path, Recipes::label(recipe, slotList), recipe.values.value(0xD192), RecipeFields::describe(recipe.values)};
}

} // namespace

QString Labeler::exiftool(const QString &elsewhere) {
    QString found = QStandardPaths::findExecutable("exiftool");
    if (found.isEmpty())
        found = QStandardPaths::findExecutable("exiftool", {elsewhere});
    return found.isEmpty() ? QString("exiftool") : found;
}

QList<Labeler::Label> Labeler::labelsFrom(const QByteArray &json, const QList<Slot> &slotList) {
    QList<Label> labels;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).array()) {
        const QJsonObject tags = value.toObject();
        if (const Label label = labelOf(tags.value("SourceFile").toString(), tags, slotList); !label.path.isEmpty())
            labels << label;
    }
    return labels;
}

void Labeler::label(const QList<File> &files) {
    recall();
    QList<Label> labels;
    QHash<int, Label> made;
    for (File file : files) {
        if (!canRead(file.path))
            continue;
        if (file.changed == 0)
            file.changed = QFileInfo(file.path).lastModified().toMSecsSinceEpoch();
        const auto known = m_read.constFind(file.path);
        if (known == m_read.constEnd() || known->changed != file.changed) {
            m_queue << file;
            continue;
        }
        auto label = made.find(known->tags);
        if (label == made.end())
            label = made.insert(known->tags, labelOf(file.path, m_tags.value(known->tags), m_slots));
        // A photo without a recipe is known too: reading it again won't help.
        if (label->path.isEmpty())
            continue;
        label->path = file.path;
        labels << *label;
    }
    if (!labels.isEmpty())
        emit labelled(labels);
    if (!m_running)
        next();
}

int Labeler::placeOf(const QJsonObject &tags) {
    const QByteArray text = QJsonDocument(tags).toJson(QJsonDocument::Compact);
    const auto place = m_places.constFind(text);
    if (place != m_places.constEnd())
        return *place;
    m_tags << tags;
    return *m_places.insert(text, int(m_tags.size()) - 1);
}

// The file: {asked: the tags asked for, tags: [...], photos: {path: [changed, tags]}}.
void Labeler::recall() {
    if (std::exchange(m_recalled, true))
        return;
    QFile file(m_cache);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject kept = QJsonDocument::fromJson(file.readAll()).object();
    // From a version that asked exiftool for other tags.
    if (kept.value("asked").toString() != Recipe::exifTags().join(' '))
        return;
    for (const QJsonValue &value : kept.value("tags").toArray())
        placeOf(value.toObject());
    const QJsonObject photos = kept.value("photos").toObject();
    for (auto it = photos.begin(); it != photos.end(); ++it) {
        const QJsonArray photo = it.value().toArray();
        if (const int tags = photo.at(1).toInt(-1); tags >= 0 && tags < m_tags.size())
            m_read.insert(it.key(), {photo.at(0).toInteger(), tags});
    }
}

// Only a cache: when it can't be written, the photos are read again next time.
void Labeler::keep() {
    if (!std::exchange(m_unkept, false))
        return;
    QJsonArray tags;
    for (const QJsonObject &set : std::as_const(m_tags))
        tags << set;
    QJsonObject photos;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it)
        photos.insert(it.key(), QJsonArray{it->changed, it->tags});
    QDir().mkpath(QFileInfo(m_cache).path());
    QSaveFile save(m_cache);
    save.setDirectWriteFallback(false);
    const QJsonObject all{{"asked", Recipe::exifTags().join(' ')}, {"tags", tags}, {"photos", photos}};
    if (save.open(QIODevice::WriteOnly) && save.write(QJsonDocument(all).toJson(QJsonDocument::Compact)) > 0)
        save.commit();
}

void Labeler::next() {
    if (m_queue.isEmpty()) {
        keep();
        return;
    }
    // A few hundred files per exiftool run keeps the first labels quick.
    const QList<File> batch = m_queue.mid(0, 200);
    m_queue.remove(0, batch.size());

    m_running = new QProcess(this);
    QStringList args{"-j", "-n", "-fast", "-q", "-q"};
    // Only Fujifilm's maker notes: standard EXIF has its own Sharpness and
    // Saturation tags with other codes, and exiftool would prefer those.
    for (const QString &tag : Recipe::exifTags())
        args << "-FujiFilm:" + tag;
    // File names go through stdin (-@ -), any number of them. canRead() keeps
    // out the ones that could pass for options.
    args << "-@" << "-";
    connect(m_running, &QProcess::finished, this, [this, batch](int, QProcess::ExitStatus) {
        QProcess *done = m_running;
        m_running = nullptr;
        done->deleteLater();
        QHash<QString, qint64> changed;
        for (const File &file : batch)
            changed.insert(file.path, file.changed);
        QList<Label> labels;
        for (const QJsonValue &value : QJsonDocument::fromJson(done->readAllStandardOutput()).array()) {
            QJsonObject tags = value.toObject();
            const QString path = tags.take("SourceFile").toString();
            if (const Label label = labelOf(path, tags, m_slots); !label.path.isEmpty())
                labels << label;
            if (changed.contains(path)) {
                m_read.insert(path, {changed.value(path), placeOf(tags)});
                m_unkept = true;
            }
        }
        if (!labels.isEmpty())
            emit labelled(labels);
        next();
    });
    connect(m_running, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        m_running->deleteLater();
        m_running = nullptr;
        m_queue.clear();
        emit failed(tr("exiftool isn't installed, so photos can't be labelled with their recipe"));
    });
    m_running->start(exiftool(), args);
    QByteArray names;
    for (const File &file : batch)
        names += file.path.toUtf8() + '\n';
    m_running->write(names);
    m_running->closeWriteChannel();
}
