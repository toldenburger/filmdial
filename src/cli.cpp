#include "cli.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextStream>

#include "exporter.h"
#include "ptpcamera.h"
#include "rawconvert.h"
#include "recipe.h"

namespace Cli {

namespace {

int usage(QTextStream &err) {
    err << "usage: filmdial [photo]\n"
           "  Opens the app, showing the photo if one is given.\n"
           "usage: filmdial convert <RAF>... --slot C<n>|NAME [--json]\n"
           "       filmdial convert <RAF>... --recipe NAME [--json]\n"
           "  Converts on the camera (PC CONNECTION MODE: USB RAW CONV./BACKUP RESTORE)\n"
           "  with a custom slot's recipe or a saved one, and saves the JPEG beside the RAF.\n"
           "usage: filmdial export <photo>... --to <folder> [--raw] [--jxl] [--json]\n"
           "  Copies each photo's original RAF (--raw) and/or encodes its JPEG as\n"
           "  JPEG XL (--jxl) into the folder; both when neither is given. Nothing\n"
           "  there is overwritten.\n";
    return 1;
}

} // namespace

bool handles(const QStringList &args) {
    // Any option too: one it doesn't know must not open the window.
    return args.value(1) == "convert" || args.value(1) == "export" || args.value(1) == "help" || args.value(1).startsWith("-");
}

namespace {

int exportPhotos(const QStringList &args) {
    QTextStream out(stdout), err(stderr);
    QStringList photos;
    QString folder;
    bool raw = false, jxl = false, json = false;
    for (int i = 2; i < args.size(); ++i) {
        if (args[i] == "--json")
            json = true;
        else if (args[i] == "--raw")
            raw = true;
        else if (args[i] == "--jxl")
            jxl = true;
        else if (args[i] == "--to" && i + 1 < args.size())
            folder = args[++i];
        else if (args[i].startsWith("-"))
            return usage(err);
        else
            photos << QFileInfo(args[i]).absoluteFilePath();
    }
    if (photos.isEmpty() || folder.isEmpty())
        return usage(err);
    if (!raw && !jxl)
        raw = jxl = true;

    const Exporter::Plan plan = Exporter::plan(photos, raw, jxl);
    QJsonArray written, failed;
    for (const QString &skip : plan.skipped)
        err << "skipped " << skip << "\n";
    for (const Exporter::Job &job : plan.jobs) {
        QString error;
        const QString path = Exporter::run(job, folder, &error);
        if (path.isEmpty()) {
            err << error << "\n";
            failed.append(QJsonObject{{"source", job.source}, {"error", error}});
        } else {
            if (!json)
                out << path << "\n";
            written.append(path);
        }
        out.flush();
    }
    if (json)
        out << QJsonDocument(QJsonObject{{"written", written}, {"failed", failed},
                                         {"skipped", QJsonArray::fromStringList(plan.skipped)}})
                   .toJson(QJsonDocument::Compact) << "\n";
    return failed.isEmpty() && !written.isEmpty() ? 0 : 1;
}

} // namespace

int run(const QStringList &args) {
    QTextStream out(stdout), err(stderr);
    if (args.value(1) == "help" || args.contains("--help") || args.contains("-h")) {
        usage(out);
        return 0;
    }
    if (args.value(1) == "--version") {
        out << "filmdial " << version << "\n";
        return 0;
    }
    if (args.value(1).startsWith("-"))
        return usage(err);
    if (args.value(1) == "export")
        return exportPhotos(args);
    QStringList rafs;
    QString slotName;
    bool json = false, saved = false;
    for (int i = 2; i < args.size(); ++i) {
        if (args[i] == "--json")
            json = true;
        else if ((args[i] == "--slot" || args[i] == "--recipe") && i + 1 < args.size()) {
            saved = args[i] == "--recipe";
            slotName = args[++i];
        }
        else if (args[i].startsWith("-"))
            return usage(err);
        else
            rafs << args[i];
    }
    if (rafs.isEmpty() || slotName.isEmpty())
        return usage(err);

    const QList<Slot> slotList = Recipes::loadSlots(saved ? Recipes::defaultRecipesPath() : Recipes::defaultSlotsPath());
    Slot slot;
    for (const Slot &s : slotList)
        if ((!saved && QString("C%1").arg(s.number).compare(slotName, Qt::CaseInsensitive) == 0)
            || s.name.compare(slotName, Qt::CaseInsensitive) == 0)
            slot = s;
    if (slot.number == 0 && saved) {
        err << "No saved recipe is called " << slotName << ".\n";
        return 1;
    }
    if (slot.number == 0) {
        err << "No slot " << slotName << " known. Connect the camera in RAW CONV. mode and open filmdial "
            << "once to read its slots.\n";
        return 1;
    }
    const QString recipeName = slot.name.isEmpty() ? QString("C%1").arg(slot.number) : slot.name;

    PtpCamera camera;
    QString error;
    if (!camera.open(&error)) {
        err << error << "\n";
        return 1;
    }
    QJsonArray results;
    int failures = 0;
    for (const QString &path : std::as_const(rafs)) {
        QFile file(path);
        QByteArray jpeg;
        QString target;
        int shot = 0;
        error.clear();
        if (!file.open(QIODevice::ReadOnly)) {
            error = "can't read " + path;
        } else if (RawConvert::convert(camera, file.readAll(), slot.raw, &jpeg, &error, &shot)) {
            target = RawConvert::outputPath(path, recipeName);
            QSaveFile save(target);
            save.setDirectWriteFallback(false);
            if (!save.open(QIODevice::WriteOnly) || save.write(jpeg) != jpeg.size() || !save.commit())
                error = "can't write " + target;
        }
        if (error.isEmpty()) {
            if (!json)
                out << target << "\n";
            if (RawConvert::rangeCapped(slot.raw, shot))
                err << path << ": converted at DR" << shot << ", which it was shot with, not the recipe's DR"
                    << slot.raw.value(0xD190) << "\n";
        } else {
            ++failures;
            err << path << ": " << error << "\n";
        }
        results.append(QJsonObject{{"raf", path}, {"jpeg", error.isEmpty() ? target : QString()},
                                   {"error", error}, {"recipe", recipeName}});
        out.flush();
    }
    camera.close();
    if (json)
        out << QJsonDocument(results).toJson(QJsonDocument::Compact) << "\n";
    return failures == 0 ? 0 : 1;
}

} // namespace Cli
