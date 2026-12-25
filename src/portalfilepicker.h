#pragma once

// Adapted from Omacut's src/portalfilepicker.h
// (https://github.com/omacom/omacut, MIT License), reduced to choosing folders.

#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

// Folders chosen through xdg-desktop-portal's FileChooser, so the desktop's
// own dialog is used, never Qt's fallback.
class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void chooseFolder(const QString &title, const QString &accept, const QString &start, Purpose purpose) override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    bool connectToRequestPath(const QString &path);
    void clearPending();
    // Best-effort Close of the pending portal request, if there is one.
    void closePendingRequest();

    QString m_pendingPath;
    bool m_pending = false;
    Purpose m_purpose = AddToLibrary;
    // Bumped per request, so a late reply for a replaced request is ignored.
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
