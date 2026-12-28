#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

class PtpCamera;

// Copies photos off a camera card into the library, one folder per day.
// Nothing on the card is ever changed or deleted: the card is only read.
// The card is either a mounted drive (older bodies) or, as on the X-S10 in
// USB CARD READER mode, served by the camera over PTP.
namespace Importer {

struct CardFile {
    QString path;          // on a mounted card
    QString name;
    qint64 size = 0;
    QDateTime modified;    // when the camera took it
    quint32 handle = 0;    // over PTP
};

// The photos and videos a PTP camera holds, oldest first.
bool listCamera(PtpCamera &camera, QList<CardFile> *files, QString *error);

// Downloads one photo over PTP and checks the copy on disk against the bytes
// the camera sent.
enum class Outcome;
Outcome importFromCamera(PtpCamera &camera, const CardFile &file, const QString &library, QString *destination,
                         QString *error);

enum class Outcome { Copied, AlreadyThere, Failed };

// The DCIM folders of mounted Fujifilm cards under the given mount roots
// (/run/media/<user> by default, /Volumes on macOS). A Fujifilm card has DCIM/<nnn>_FUJI.
QStringList findCards(const QStringList &mountRoots);

// Every photo and video on a card, oldest first.
QList<CardFile> listCard(const QString &dcim);

// Where a card file belongs: <library>/<yyyy-MM-dd>/<name>, by the time the
// camera stamped on the file.
QString destinationFor(const CardFile &file, const QString &library);

// True when the library already has this file (same name and size on the
// same day). Cheap, for counting what is new; importFile checks the bytes.
bool isImported(const CardFile &file, const QString &library);

// Copies one file and reads the copy back to check it matches the card byte
// for byte. A different file with the same name gets a numbered name rather
// than overwriting anything.
Outcome importFile(const CardFile &file, const QString &library, QString *destination, QString *error);

QString defaultLibrary();
QStringList defaultMountRoots();

} // namespace Importer
