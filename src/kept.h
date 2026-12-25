#pragma once

#include <QFile>
#include <QJsonDocument>

// A JSON file the app keeps. One that can't be understood is put aside under
// another name, because the next save would replace it.
namespace Kept {

inline QJsonDocument read(const QString &path, QString *aside) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (document.isNull()) {
        QString name = path + ".unreadable";
        for (int n = 2; QFile::exists(name); ++n)
            name = path + QString(".unreadable_%1").arg(n);
        if (QFile::rename(path, name))
            *aside = name;
    }
    return document;
}

} // namespace Kept
