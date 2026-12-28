#include "notifier.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QStringList>
#include <QVariantMap>

void Notifier::send(const QString &title, const QString &body) {
    static uint last = 0;  // the next one takes its place
    QDBusMessage message = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                                          "org.freedesktop.Notifications", "Notify");
    // The body may be read as markup.
    message << QString("Filmdial") << last << QString("filmdial") << title << body.toHtmlEscaped() << QStringList()
            << QVariantMap{{"desktop-entry", "filmdial"}} << -1;
    // Waited for, since the app may quit right after.
    const QDBusMessage reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 1000);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
        last = reply.arguments().constFirst().toUInt();
}
