#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include "exporter.h"
#include "kept.h"

void Settings::load(const QString &path) {
    m_path = path;
    QString aside;
    m_values = Kept::read(path, &aside).object();
    m_lost = !aside.isEmpty();
    if (m_lost)
        emit failed(tr("%1 couldn't be read, so it starts afresh. The old file is kept as %2.").arg(path, aside));
    emit changed();
}

QString Settings::convertPlace() const {
    const QString place = text("convert_place");
    return place == "beside" || place == "folder" ? place : QString("ask");
}

QString Settings::convertFolder() const {
    const QString folder = text("convert_folder");
    return folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : folder;
}

int Settings::jxlQuality() const {
    return qBound(50, m_values.value("jxl_quality").toInt(Exporter::kJxlQuality), 100);
}

QString Settings::look() const {
    const QString look = text("look");
    return look == "darkroom" || look == "paper" || look == "desktop" ? look : QString("filmbox");
}

int Settings::tileSize() const {
    return qBound(120, m_values.value("tile_size").toInt(220), 480);
}

QString Settings::page(const QString &key, bool last) const {
    const QString page = text(key);
    return page == "photos" || page == "recipes" || (last && page == "last") ? page : QString("camera");
}

QStringList Settings::earlierLibraries() const {
    QStringList folders;
    for (const QJsonValue &folder : m_values.value("earlier_libraries").toArray())
        folders << folder.toString();
    return folders;
}

void Settings::setLibrary(const QString &folder, const QStringList &earlier) {
    m_values["library"] = folder;
    m_values["earlier_libraries"] = QJsonArray::fromStringList(earlier);
    save();
}

void Settings::set(const QString &key, const QJsonValue &value) {
    if (m_values.value(key) == value)
        return;
    m_values[key] = value;
    save();
}

void Settings::save() {
    QDir().mkpath(QFileInfo(m_path).path());
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    // It still counts until the app closes, so it's worth saying.
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(m_values).toJson()) < 0 || !file.commit())
        emit failed(tr("Couldn't save the settings in %1").arg(QFileInfo(m_path).path()));
    emit changed();
}
