#pragma once

#include <QFileOpenEvent>
#include <QObject>

#include <functional>

// A photo opened with the app from Finder. macOS tells a running app about it
// with an event, where Linux starts the app with the path.
class FileOpener : public QObject {
public:
    explicit FileOpener(std::function<void(const QString &)> open, QObject *parent = nullptr)
        : QObject(parent), m_open(std::move(open)) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() != QEvent::FileOpen)
            return QObject::eventFilter(watched, event);
        if (const QString path = static_cast<QFileOpenEvent *>(event)->file(); !path.isEmpty())
            m_open(path);
        return true;
    }

private:
    std::function<void(const QString &)> m_open;
};
