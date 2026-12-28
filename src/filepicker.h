#pragma once

#include <QObject>
#include <QString>

// Asks the user for a folder. Abstract so tests can answer without a desktop.
class FilePicker : public QObject {
    Q_OBJECT

public:
    // What the folder is for, handed back with the answer.
    enum Purpose { AddToLibrary, ExportTo, ConvertTo, ExportAlwaysTo, ImportAlwaysTo, CardTo };

    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    // The desktop's own file chooser.
    static FilePicker *create(QObject *parent);

    virtual void chooseFolder(const QString &title, const QString &accept, const QString &start, Purpose purpose) = 0;

signals:
    void folderChosen(const QString &path, FilePicker::Purpose purpose);
    void failed(const QString &message);
};
