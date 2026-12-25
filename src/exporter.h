#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// Exporting photos to a folder: the camera's original RAF, copied as is,
// and/or its JPEGs (the camera's own and conversions) re-encoded as JPEG XL.
// Nothing in the library changes, and nothing in the destination is
// overwritten: a name already taken gets _2, _3 and so on.
namespace Exporter {

struct Job {
    enum Kind { CopyRaw, EncodeJxl };
    Kind kind;
    QString source;
    QString name;  // the file name wanted in the destination
};

struct Plan {
    QList<Job> jobs;
    // Photos that gave nothing for a format asked for, each "<name>: <why>".
    QStringList skipped;
};

// The RAF a photo came from: itself, the RAF beside its JPEG, or for a
// conversion (DSCF6637_DAYDREAM.jpg) the DSCF6637.RAF it was made from.
QString rawFor(const QString &path);

// The JPEGs made from a RAF, beside it: the camera's own, then conversions.
QStringList jpegsOf(const QString &raf);

// What exporting `paths` writes: for a RAF, its JPEGs with it. Several conversions of one RAF copy that
// RAF once.
// `known` gives a RAF's JPEGs, when they're known without asking the disk.
Plan plan(const QStringList &paths, bool raw, bool jxl,
          const std::function<QStringList(const QString &raf)> &known = {});

// The JPEG XL quality unless another is chosen: visually lossless, about a
// third of the JPEG.
inline constexpr int kJxlQuality = 90;

// Does one job into `folder`, written beside the target and renamed into
// place only when complete. Blocking: call it off the GUI thread. Returns
// the path written, or empty with `error` set.
QString run(const Job &job, const QString &folder, QString *error, int quality = kJxlQuality);

} // namespace Exporter
