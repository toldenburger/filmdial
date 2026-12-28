#pragma once

#include <QLocalServer>
#include <QObject>

// One Filmdial at a time: the camera answers one program only, and an import
// goes on after its window is closed. Starting the app again shows the one
// that's running instead.
class SingleWindow : public QObject {
    Q_OBJECT
public:
    explicit SingleWindow(const QString &socket = defaultSocket(), QObject *parent = nullptr);

    static QString defaultSocket();

    // Asks the Filmdial that's running to show its window, with `file` in it
    // when there is one. False when none answers: this one is the first.
    // `token` is the launcher's permission to take the focus, on Wayland.
    bool passOn(const QString &file, const QString &token, int patienceMs = 3000);
    // From now on, this is the one that's asked.
    bool listen();

signals:
    void asked(const QString &file, const QString &token);

private:
    void answer();

    QString m_socket;
    QLocalServer m_server;
};
