#include "advisor.h"

#include <QBuffer>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>

#include "recipecard.h"

namespace {

constexpr int kPicks = 4;
constexpr int kTimeoutMs = 180000;  // a model that has to be loaded first
constexpr qint64 kLongest = 1024 * 1024;

} // namespace

Advisor::Advisor(QObject *parent) : QObject(parent) {
    // Straight to this computer, whatever proxy the desktop has.
    m_net.setProxy(QNetworkProxy::NoProxy);
    m_net.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
}

QUrl Advisor::localServer(const QString &address) {
    QString text = address.trimmed();
    if (!text.contains("://"))
        text.prepend("http://");
    QUrl url(text, QUrl::StrictMode);
    const QHostAddress host(url.host());
    if (!url.isValid() || url.scheme() != "http" || !(url.host() == "localhost" || (!host.isNull() && host.isLoopback())))
        return {};
    // A name could be pointed elsewhere; the number can't.
    if (url.host() == "localhost")
        url.setHost("127.0.0.1");
    QString path = url.path();
    while (path.endsWith('/'))
        path.chop(1);
    if (path.endsWith("/v1"))
        path.chop(3);
    url.setPath(path);
    url.setQuery(QString());
    url.setFragment(QString());
    url.setUserInfo(QString());
    return url;
}

QByteArray Advisor::question(const QString &model, const QImage &photo, const QList<Slot> &recipes, const QString &language) {
    QString list = "These are film simulation recipes for a Fujifilm camera:\n";
    for (int i = 0; i < recipes.size(); ++i) {
        QStringList settings;
        for (const auto &[label, value] : RecipeCard::lines(recipes[i].recipe.values))
            if (label != "Dynamic range" && label != "Sharpness" && label != "Noise reduction")
                settings << (label == "Film" ? value : label + " " + value);
        list += QString("%1. %2: %3\n").arg(QString::number(i + 1), recipes[i].name, settings.join(", "));
    }
    const QString ask = QString("Choose the %1 recipes that suit this photo best: its subject, light, colors and mood. Make them clearly "
                                "different looks, at most one in black and white. First say in a few words what the photo shows. For each "
                                "pick, say in at most ten words why it suits this photo, without repeating the recipe's name. Write in %2.")
                            .arg(kPicks).arg(language);
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    photo.scaled(768, 768, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "JPG", 85);
    const auto text = [](const QString &text) { return QJsonObject{{"type", "text"}, {"text", text}}; };
    const QJsonObject pick{{"type", "object"}, {"required", QJsonArray{"number", "why"}},
                           {"properties", QJsonObject{{"number", QJsonObject{{"type", "integer"}}}, {"why", QJsonObject{{"type", "string"}}}}}};
    const QJsonObject schema{{"type", "object"}, {"required", QJsonArray{"photo", "picks"}},
                             {"properties", QJsonObject{{"photo", QJsonObject{{"type", "string"}}},
                                                        {"picks", QJsonObject{{"type", "array"}, {"minItems", kPicks}, {"maxItems", kPicks}, {"items", pick}}}}}};
    // The list first: it's the same for the next photo, so the server has
    // read it already.
    const QJsonObject picture{{"type", "image_url"},
                              {"image_url", QJsonObject{{"url", "data:image/jpeg;base64," + QString::fromLatin1(jpeg.toBase64())}}}};
    const QJsonObject message{{"role", "user"}, {"content", QJsonArray{text(list), picture, text(ask)}}};
    const QJsonObject format{{"type", "json_schema"}, {"json_schema", QJsonObject{{"name", "picks"}, {"schema", schema}}}};
    const QJsonObject body{{"model", model}, {"temperature", 0.4}, {"max_tokens", 600},
                           {"chat_template_kwargs", QJsonObject{{"enable_thinking", false}}},
                           {"response_format", format}, {"messages", QJsonArray{message}}};
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QList<Advisor::Pick> Advisor::picksFrom(const QByteArray &answer, const QList<Slot> &recipes) {
    const QString content = QJsonDocument::fromJson(answer).object()["choices"].toArray().at(0).toObject()["message"].toObject()["content"].toString();
    QList<Pick> picks;
    for (const QJsonValue &value : QJsonDocument::fromJson(content.toUtf8()).object()["picks"].toArray()) {
        const int index = value["number"].toInt() - 1;
        const bool there = std::any_of(picks.cbegin(), picks.cend(), [&](const Pick &p) { return p.index == index; });
        if (index < 0 || index >= recipes.size() || there || picks.size() == kPicks)
            continue;
        QString why = value["why"].toString().simplified();
        if (why.size() > 120)
            why = why.left(119) + "…";
        picks << Pick{index, why};
    }
    return picks;
}

void Advisor::send(const QNetworkRequest &request, const QByteArray &body, std::function<void(const QByteArray &)> done) {
    m_reply = body.isEmpty() ? m_net.get(request) : m_net.post(request, body);
    connect(m_reply, &QNetworkReply::downloadProgress, m_reply, [reply = m_reply](qint64 got, qint64) {
        if (got > kLongest)
            reply->abort();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply, done] {
        reply->deleteLater();
        if (reply != m_reply)
            return;  // stopped
        m_reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200)
            emit failed(status == 0 ? tr("No model answers at %1. Is its server running?").arg(reply->url().toString(QUrl::RemovePath))
                                    : tr("The model's server answered with an error (%1). It needs a model that can see pictures.").arg(status));
        else
            done(reply->readAll());
    });
}

void Advisor::ask(const QUrl &server, const QImage &photo, const QList<Slot> &recipes, const QString &language) {
    if (busy())
        return;
    const auto request = [&](const QString &path) {
        QUrl url = server;
        url.setPath(server.path() + path);
        QNetworkRequest request(url);
        request.setTransferTimeout(kTimeoutMs);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        return request;
    };
    // Which model it has; the first of several.
    send(request("/v1/models"), {}, [this, to = request("/v1/chat/completions"), photo, recipes, language](const QByteArray &models) {
        const QString model = QJsonDocument::fromJson(models).object()["data"].toArray().at(0).toObject()["id"].toString();
        send(to, question(model, photo, recipes, language), [this, recipes](const QByteArray &answer) {
            const QList<Pick> picks = picksFrom(answer, recipes);
            if (picks.isEmpty())
                emit failed(tr("The model's answer made no sense. Try again."));
            else
                emit picked(picks);
        });
    });
}

void Advisor::stop() {
    if (QNetworkReply *reply = std::exchange(m_reply, nullptr))
        reply->abort();
}
