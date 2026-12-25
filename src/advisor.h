#pragma once

#include <QImage>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

#include "recipe.h"

// Asks a model running on this computer which recipes suit a photo, over
// the API that llama.cpp, Ollama and LM Studio share. The photo never leaves
// the computer: any other address is refused, and so is being sent on.
class Advisor : public QObject {
    Q_OBJECT

public:
    struct Pick {
        int index;    // into the recipes asked about
        QString why;  // a few words, plain text
    };

    explicit Advisor(QObject *parent = nullptr);

    // The address as a server's, or empty when it isn't on this computer.
    static QUrl localServer(const QString &address);
    // `language` is what the reasons are written in, by its English name.
    static QByteArray question(const QString &model, const QImage &photo, const QList<Slot> &recipes, const QString &language);
    // What it picked, leaving out what makes no sense.
    static QList<Pick> picksFrom(const QByteArray &answer, const QList<Slot> &recipes);

    bool busy() const { return m_reply != nullptr; }
    void ask(const QUrl &server, const QImage &photo, const QList<Slot> &recipes, const QString &language);
    void stop();

signals:
    void picked(const QList<Advisor::Pick> &picks);
    void failed(const QString &message);

private:
    void send(const QNetworkRequest &request, const QByteArray &body, std::function<void(const QByteArray &)> done);

    QNetworkAccessManager m_net;
    QNetworkReply *m_reply = nullptr;
};
