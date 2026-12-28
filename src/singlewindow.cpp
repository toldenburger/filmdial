#include "singlewindow.h"

#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStandardPaths>

SingleWindow::SingleWindow(const QString &socket, QObject *parent) : QObject(parent), m_socket(socket) {
    connect(&m_server, &QLocalServer::newConnection, this, &SingleWindow::answer);
}

QString SingleWindow::defaultSocket() {
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/filmdial.socket";
}

bool SingleWindow::passOn(const QString &file, const QString &token, int patienceMs) {
    const QDeadlineTimer patience(patienceMs);
    QLocalSocket other;
    other.connectToServer(m_socket);
    if (!other.waitForConnected(int(patience.remainingTime())))
        return false;
    other.write(QJsonDocument(QJsonObject{{"file", file}, {"token", token}}).toJson(QJsonDocument::Compact) + '\n');
    // One that hangs takes the connection but says nothing.
    while (!other.canReadLine())
        if (patience.hasExpired() || !other.waitForReadyRead(int(patience.remainingTime())))
            return false;
    return other.readLine() == "shown\n";
}

bool SingleWindow::listen() {
    // What's left of one that crashed would be in the way.
    QLocalServer::removeServer(m_socket);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    return m_server.listen(m_socket);
}

void SingleWindow::answer() {
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        const auto read = [this, socket] {
            if (!socket->canReadLine())
                return;
            const QJsonDocument request = QJsonDocument::fromJson(socket->readLine());
            if (!request.isObject())
                return;
            emit asked(request["file"].toString(), request["token"].toString());
            socket->write("shown\n");
            socket->flush();
        };
        connect(socket, &QLocalSocket::readyRead, this, read);
        read();  // it may be here already
    }
}
