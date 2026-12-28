#include <QScopeGuard>
#include <cmath>
#include <QClipboard>
#include <QSignalSpy>
#include <QPainter>
#include <QDir>
#include <QDirIterator>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QMimeData>
#include <QMutex>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include "advisor.h"
#include "backend.h"
#include "cropper.h"
#include "devicewatcher.h"
#include "exporter.h"
#include "fileopener.h"
#include "filepicker.h"
#include "importer.h"
#include "keynames.h"
#include "labeler.h"
#include "ptpcamera.h"
#include "rawconvert.h"
#include "recipe.h"
#include "recipeeditor.h"
#include "recipecard.h"
#include "recipefields.h"
#include "recipetext.h"
#include "singlewindow.h"
#include "smallpictures.h"
#include "theme.h"
#include "thumbnailer.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.mm", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Asks nobody: records what was asked; the test answers with folderChosen.
class FakePicker : public FilePicker {
public:
    QList<Purpose> asked;
    void chooseFolder(const QString &, const QString &, const QString &, Purpose purpose) override { asked << purpose; }
};

// A camera in RAW CONV. mode with four slots, keeping the rules the X-S10
// keeps (docs/research.md): it refuses a slot it doesn't have, Kelvin
// unless white balance is Kelvin, and toning on a colour film. It can also
// answer OK and keep the old value, as cameras do.
class FakeSlotCamera : public SlotCamera {
public:
    static constexpr quint16 Refused = 0x201C;  // Invalid_DevicePropValue
    QMap<int, Slot> slots_;
    int selector = 3;
    bool backupWorks = true;
    QSet<quint16> ignores;  // OK, but the value doesn't change
    QList<quint16> writes;  // every property set, in order

    FakeSlotCamera() {
        const QMap<quint16, int> daydream{
            {0xD18E, 7}, {0xD18F, 4}, {0xD190, 100}, {0xD191, 0}, {0xD192, 17}, {0xD193, 0}, {0xD194, 0},
            {0xD195, 2}, {0xD196, 2}, {0xD197, 2}, {0xD199, 0x8007}, {0xD19A, 2}, {0xD19B, 0xFFFD},
            {0xD19C, 5600}, {0xD19D, 5}, {0xD19E, 0xFFF6}, {0xD19F, 20}, {0xD1A0, 0xFFF6}, {0xD1A1, 0x8000},
            {0xD1A2, 0}, {0xD1A3, 1}, {0xD1A4, 1}};
        for (int n = 1; n <= 4; ++n)
            slots_[n] = {n, n == 1 ? "DAYDREAM" : QString("C%1").arg(n), daydream, Recipe::fromSlot(daydream)};
    }

    static int u16(const QByteArray &b) { return qFromLittleEndian<quint16>(b.constData()); }
    static QByteArray u16(int v) {
        QByteArray b(2, Qt::Uninitialized);
        qToLittleEndian<quint16>(quint16(v), b.data());
        return b;
    }

    bool propValue(quint16 prop, QByteArray *value, quint16 *code) override {
        if (code)
            *code = PtpCamera::OK;
        const Slot &slot = slots_[selector];
        if (prop == 0xD18C) {
            *value = u16(selector);
        } else if (prop == 0xD18D) {
            *value = QByteArray(1, char(slot.name.size() + 1));
            for (QChar c : slot.name + QChar(0))
                *value += u16(c.unicode());
        } else if (slot.raw.contains(prop)) {
            *value = u16(slot.raw.value(prop));
        } else {
            // Like D198 Smooth Skin on the X-S10: not there, so refused.
            if (code)
                *code = 0x200A;
            return false;
        }
        return true;
    }

    bool setPropValue(quint16 prop, const QByteArray &value, quint16 *code) override {
        writes << prop;
        Slot &slot = slots_[selector];
        const int film = slot.raw.value(0xD192);
        const bool refused = (prop == 0xD18C && !slots_.contains(u16(value)))
                          || (prop == 0xD19C && slot.raw.value(0xD199) != 0x8007)
                          || ((prop == 0xD193 || prop == 0xD194) && !Recipe::isTonedMono(film));
        if (code)
            *code = refused ? Refused : PtpCamera::OK;
        if (refused || ignores.contains(prop))
            return !refused;
        if (prop == 0xD18C)
            selector = u16(value);
        else if (prop == 0xD18D)
            slot.name = QString::fromUtf16(reinterpret_cast<const char16_t *>(value.constData() + 1),
                                           quint8(value[0]) - 1);
        else
            slot.raw[prop] = u16(value);
        return true;
    }

    bool settingsBackup(QByteArray *data, QString *error) override {
        if (!backupWorks) {
            *error = "no backup";
            return false;
        }
        *data = "FUJIFILMX-BACKUP0100X-S10";
        return true;
    }
};

class FilmdialTests : public QObject {
    Q_OBJECT

    // Writes a real JPEG, small, for cjxl to read.
    static bool writeJpeg(const QString &path) {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(QColor(200, 120, 40));
        return image.save(path, "JPG");
    }

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    // Numbers are otherwise written the way this computer's language does.
    void init() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void photoModelGroupsByDayNewestFirst() {
        QTemporaryDir library;
        QVERIFY(QDir(library.path()).mkpath("2026-12-19"));
        QVERIFY(QDir(library.path()).mkpath("2026-12-20"));
        for (const char *name : {"2026-12-19/DSCF0001.JPG", "2026-12-19/DSCF0001.RAF", "2026-12-19/DSCF0002.RAF",
                                 "2026-12-20/DSCF0003.RAF", "2026-12-20/DSCF0004.RAF", "2026-12-20/DSCF0005.RAF",
                                 "2026-12-20/DSCF0006.JPG", "2026-12-20/._DSCF0005.RAF", "2026-12-20/notes.txt"})
            QVERIFY(write(library.filePath(name), "x"));

        PhotoModel model;
        model.setColumns(2);
        model.load(library.path());
        model.open(library.path());
        // The RAFs only: a JPEG can't take a recipe.
        QCOMPARE(model.photoCount(), 5);
        // 20th: heading, 2 + 1 photos; 19th: heading, 2 photos.
        QCOMPARE(model.rowCount(), 5);
        auto row = [&](int r, int role) { return model.data(model.index(r), role); };
        QCOMPARE(row(0, PhotoModel::KindRole).toString(), QString("day"));
        QCOMPARE(row(0, PhotoModel::DayRole).toString(), QString("2026-12-20"));
        QCOMPARE(row(1, PhotoModel::PhotosRole).toList().size(), 2);
        QCOMPARE(row(2, PhotoModel::PhotosRole).toList().size(), 1);
        QCOMPARE(row(3, PhotoModel::DayRole).toString(), QString("2026-12-19"));

        // A conversion counts on its RAF, without moving the view.
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QVERIFY(write(library.filePath("2026-12-19/DSCF0002_WET_STONE.jpg"), "x"));
        model.add(library.filePath("2026-12-19/DSCF0002_WET_STONE.jpg"));
        QCOMPARE(model.photoCount(), 5);
        QCOMPARE(resets.size(), 0);
        int conversions = 0;
        for (const QVariant &item : row(4, PhotoModel::PhotosRole).toList())
            if (item.toMap().value("name") == "DSCF0002.RAF")
                conversions = item.toMap().value("conversions").toInt();
        QCOMPARE(conversions, 1);
        // An import joins its day.
        QVERIFY(write(library.filePath("2026-12-19/DSCF0007.RAF"), "x"));
        model.add(library.filePath("2026-12-19/DSCF0007.RAF"));
        QCOMPARE(model.photoCount(), 6);
    }

    void photoModelBrowsesFolders() {
        QTemporaryDir library, shoot, empty;
        QVERIFY(QDir(library.path()).mkpath("2026-12-20") && QDir(shoot.path()).mkpath("autumn/rejects") && QDir(shoot.path()).mkpath("winter"));
        QVERIFY(write(library.filePath("2026-12-20/DSCF0001.RAF"), "x"));
        for (const char *name : {"DSCF0100.RAF", "DSCF0101.RAF", "DSCF0102.JPG", "autumn/DSCF0200.raf", "autumn/rejects/DSCF0300.RAF"})
            QVERIFY(write(shoot.filePath(name), "x"));
        PhotoModel model;
        model.setColumns(2);
        model.load(library.path(), {shoot.path(), empty.path()});
        const auto kind = [&](int r) { return model.data(model.index(r), PhotoModel::KindRole).toString(); };
        // A row's tiles are in the role of its kind, and never in the other.
        const auto items = [&](int r) {
            const QVariantList folders = model.data(model.index(r), PhotoModel::FoldersRole).toList();
            const QVariantList photos = model.data(model.index(r), PhotoModel::PhotosRole).toList();
            return kind(r) == "folders" && photos.isEmpty() ? folders : folders.isEmpty() ? photos : QVariantList();
        };

        // The top: the imported photos, then each added folder.
        QCOMPARE(model.photoCount(), 0);
        QCOMPARE(model.folderCount(), 3);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(kind(0), QString("folders"));
        QVERIFY(items(0)[0].toMap().value("imported").toBool());
        QCOMPARE(items(0)[0].toMap().value("raws").toInt(), 1);
        QCOMPARE(items(0)[1].toMap().value("path").toString(), shoot.path());
        QCOMPARE(items(0)[1].toMap().value("raws").toInt(), 2);
        QCOMPARE(items(0)[1].toMap().value("folders").toInt(), 2);

        // In a folder: its folders by name, then its own RAFs only.
        model.open(shoot.path());
        QCOMPARE(model.folderCount(), 2);
        QCOMPARE(items(0)[0].toMap().value("name").toString(), QString("autumn"));
        QCOMPARE(kind(1), QString("photos"));
        QCOMPARE(model.photoCount(), 2);
        model.setLabel(shoot.filePath("autumn/DSCF0200.raf"), "too early");  // not read yet
        model.open(shoot.filePath("autumn"));
        QCOMPARE(model.paths(), QStringList{shoot.filePath("autumn/DSCF0200.raf")});
        QCOMPARE(model.folderCount(), 1);
        // A label is kept when the folder is opened again.
        model.setLabel(shoot.filePath("autumn/DSCF0200.raf"), "DAYDREAM", 17);
        model.open(shoot.path());
        model.open(shoot.filePath("autumn"));
        QCOMPARE(model.recipeOf(shoot.filePath("autumn/DSCF0200.raf")).value("label").toString(), QString("DAYDREAM"));
        QVERIFY(!model.known(true).contains(shoot.filePath("autumn/DSCF0200.raf")));

        // A file from a folder nobody opened doesn't join.
        const int known = model.known().size();
        QTemporaryDir elsewhere;
        QVERIFY(write(elsewhere.filePath("DSCF0200.RAF"), "x"));
        model.add(elsewhere.filePath("DSCF0200.RAF"));
        QCOMPARE(model.known().size(), known);
    }

    void previewsOfFoldersWithOneNameDiffer() {
        const Thumbnailer thumbs("/cache");
        QVERIFY(thumbs.previewFor("/a/2026-12-20/DSCF0001.RAF") != thumbs.previewFor("/b/2026-12-20/DSCF0001.RAF"));
        QVERIFY(!thumbs.previewFor("/a/50% off/DSCF0001.RAF").contains('%'));
        QVERIFY(thumbs.previewFor("/a/rejects/DSCF0001.RAF") != thumbs.previewFor("/b/rejects/DSCF0001.RAF"));
    }

    void exportPlanFindsEachPhotosRaw() {
        QTemporaryDir dir;
        for (const char *name : {"DSCF0100.RAF", "DSCF0100_DAYDREAM.jpg", "DSCF0100_WET_STONE.jpg",
                                 "DSCF0101.JPG", "DSCF0101.raf", "DSCF0102.JPG", "DSCF0103.RAF"})
            QVERIFY(write(dir.filePath(name), "x"));
        const auto at = [&](const char *name) { return QFileInfo(dir.filePath(name)).absoluteFilePath(); };
        QCOMPARE(Exporter::rawFor(at("DSCF0100_DAYDREAM.jpg")), at("DSCF0100.RAF"));
        QCOMPARE(Exporter::rawFor(at("DSCF0101.JPG")), at("DSCF0101.raf"));
        QCOMPARE(Exporter::rawFor(at("DSCF0102.JPG")), QString());

        const Exporter::Plan plan = Exporter::plan({at("DSCF0100_DAYDREAM.jpg"), at("DSCF0100_WET_STONE.jpg"),
                                                    at("DSCF0102.JPG"), at("DSCF0103.RAF")}, true, true);
        QStringList jobs;
        for (const auto &job : plan.jobs)
            jobs << QString("%1 %2").arg(job.kind == Exporter::Job::CopyRaw ? "raw" : "jxl", job.name);
        // Both conversions bring DSCF0100.RAF, once.
        QCOMPARE(jobs, QStringList({"raw DSCF0100.RAF", "jxl DSCF0100_DAYDREAM.jxl", "jxl DSCF0100_WET_STONE.jxl",
                                    "jxl DSCF0102.jxl", "raw DSCF0103.RAF"}));
        // A RAF brings the camera's JPEG and its conversions, each once.
        jobs.clear();
        for (const auto &job : Exporter::plan({at("DSCF0100.RAF"), at("DSCF0101.raf"), at("DSCF0100_DAYDREAM.jpg")}, false, true).jobs)
            jobs << job.name;
        QCOMPARE(jobs, QStringList({"DSCF0100_DAYDREAM.jxl", "DSCF0100_WET_STONE.jxl", "DSCF0101.jxl"}));
        // DSCF0102 has no RAF; DSCF0103 is a RAF with no JPEG yet.
        QCOMPARE(plan.skipped.size(), 2);
        QVERIFY(plan.skipped[0].startsWith("DSCF0102.JPG"));
        QVERIFY(plan.skipped[1].startsWith("DSCF0103.RAF"));
    }

    void exportWritesWithoutOverwriting() {
        QTemporaryDir from, to;
        QVERIFY(write(from.filePath("DSCF0100.RAF"), "raw bytes"));
        QVERIFY(writeJpeg(from.filePath("DSCF0100_DAYDREAM.jpg")));
        QVERIFY(write(to.filePath("DSCF0100.RAF"), "someone else's"));

        QString error;
        const QString raw = Exporter::run({Exporter::Job::CopyRaw, from.filePath("DSCF0100.RAF"), "DSCF0100.RAF"}, to.path(), &error);
        QVERIFY2(!raw.isEmpty(), qPrintable(error));
        // The file already there is left alone.
        QCOMPARE(QFileInfo(raw).fileName(), QString("DSCF0100_2.RAF"));
        QCOMPARE(read(to.filePath("DSCF0100.RAF")), QByteArray("someone else's"));
        QCOMPARE(read(raw), QByteArray("raw bytes"));

        // cjxl is a dependency: without it this fails rather than skips.
        const QString jxl = Exporter::run({Exporter::Job::EncodeJxl, from.filePath("DSCF0100_DAYDREAM.jpg"), "DSCF0100_DAYDREAM.jxl"},
                                          to.path(), &error);
        QVERIFY2(!jxl.isEmpty(), qPrintable(error));
        QFile file(jxl);
        QVERIFY(file.open(QIODevice::ReadOnly));
        // JPEG XL: a bare codestream (FF 0A), or a container (its signature
        // box) when there's metadata to carry.
        const QByteArray head = file.read(12);
        QVERIFY2(head.startsWith("\xff\x0a") || head == QByteArray::fromHex("0000000c4a584c200d0a870a"), head.toHex().constData());
        // Nothing half-written is left behind.
        QCOMPARE(QDir(to.path()).entryList(QDir::Files | QDir::Hidden).filter(".part").size(), 0);
    }

    void livePreviewRendersTheRecipeOnScreen() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("library/2026-12-20"));
        QVERIFY(write(dir.filePath("library/2026-12-20/DSCF0001.RAF"), "raw bytes"));
        const QMap<quint16, int> classicNeg{{0xD192, 17}, {0xD19F, 20}, {0xD1A0, 0}};
        QVERIFY(Recipes::saveSlots(dir.filePath("slots.json"), {{1, "DAYDREAM", classicNeg, Recipe::fromSlot(classicNeg)}}));
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                         dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                         dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});

        // A stand-in for the camera, slow enough for edits to land meanwhile.
        QList<QMap<quint16, int>> rendered;
        backend.setRenderer([&](const QByteArray &raf, const QMap<quint16, int> &raw, QByteArray *jpeg, QString *) {
            QThread::msleep(300);
            QMetaObject::invokeMethod(this, [&, raw] { rendered << raw; }, Qt::BlockingQueuedConnection);
            *jpeg = "jpeg of " + raf;
            return true;
        });
        // The newest RAF is the test photo; nothing renders while the page is hidden.
        QTRY_COMPARE(backend.previewRaw(), QFileInfo(dir.filePath("library/2026-12-20/DSCF0001.RAF")).absoluteFilePath());
        QTest::qWait(900);
        QVERIFY(rendered.isEmpty());

        // Shown: it renders the slot once.
        backend.setPreviewShown(true);
        QTRY_COMPARE_WITH_TIMEOUT(rendered.size(), 1, 5000);
        QTRY_VERIFY(!backend.previewing());
        QVERIFY(!backend.previewStale());
        QCOMPARE(read(QUrl(backend.previewPicture()).toLocalFile()), QByteArray("jpeg of raw bytes"));

        // Five quick clicks render once, with the last value.
        for (int sharpness = 1; sharpness <= 5; ++sharpness)
            backend.editor()->setValue(0xD1A0, sharpness * 10);
        QVERIFY(backend.previewStale());
        QTRY_COMPARE_WITH_TIMEOUT(rendered.size(), 2, 5000);
        QCOMPARE(rendered.last().value(0xD1A0), 50);
        QTRY_VERIFY(!backend.previewing());

        // An edit during a render gets its own render once that one is done.
        backend.editor()->setValue(0xD1A0, 0);
        QTRY_VERIFY_WITH_TIMEOUT(backend.previewing(), 3000);
        backend.editor()->setValue(0xD19F, 0);
        QTRY_COMPARE_WITH_TIMEOUT(rendered.size(), 4, 8000);
        QCOMPARE(rendered.last().value(0xD19F), 0);
        QTRY_VERIFY(!backend.previewing());
        QVERIFY(!backend.previewStale());
        // Only the newest render is kept; nothing was written to the slot.
        QCOMPARE(QDir(dir.filePath("live")).entryList(QDir::Files).size(), 1);
        QVERIFY(backend.editor()->dirty());

        // Live off: changes wait for Render.
        backend.setLivePreview(false);
        backend.editor()->setValue(0xD1A0, 10);
        QTest::qWait(1200);
        QCOMPARE(rendered.size(), 4);
        backend.renderPreview();
        QTRY_COMPARE_WITH_TIMEOUT(rendered.size(), 5, 5000);
        QTRY_VERIFY(!backend.previewing());

        // Up to date: saving is a copy beside the RAF, with no render.
        const QDir day(dir.filePath("library/2026-12-20"));
        backend.savePreview();
        QCOMPARE(read(day.filePath("DSCF0001_DAYDREAM.jpg")), QByteArray("jpeg of raw bytes"));
        QCOMPARE(rendered.size(), 5);
        QVERIFY(!backend.messageIsError());

        // Out of date: it renders first, and never overwrites.
        backend.editor()->setValue(0xD1A0, 20);
        backend.savePreview();
        QVERIFY(backend.previewSaving());
        QVERIFY(!day.exists("DSCF0001_DAYDREAM_2.jpg"));
        // Changed again meanwhile: what's saved is the recipe on screen.
        backend.editor()->setValue(0xD1A0, 30);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.previewSaving(), 8000);
        QCOMPARE(rendered.size(), 7);
        QCOMPARE(rendered.last().value(0xD1A0), 30);
        QVERIFY(day.exists("DSCF0001_DAYDREAM_2.jpg"));
        QVERIFY(!day.exists("DSCF0001_DAYDREAM_3.jpg"));

        // Another recipe picked while it renders: the one asked for is saved.
        QMap<quint16, int> other = rendered.last();
        other[0xD1A0] = -20;
        backend.savedEditor()->setSlots({{7, "MARBLE", other, Recipe::fromSlot(other)}});
        QVERIFY(!backend.addFolder("/nope"));  // an error of its own
        backend.editor()->setValue(0xD1A0, 40);
        backend.savePreview();
        backend.setPreviewSaved(true);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.previewSaving(), 8000);
        QCOMPARE(rendered.last().value(0xD1A0), 40);
        QVERIFY(day.exists("DSCF0001_DAYDREAM_3.jpg"));
        QVERIFY(day.entryList({"*MARBLE*"}).isEmpty());

        // Converting waits for a render, rather than doing nothing.
        QVERIFY(!backend.addFolder("/nope"));  // an error of its own
        backend.renderPreview();
        QVERIFY(backend.previewing());
        backend.setViewing(day.filePath("DSCF0001.RAF"));
        backend.convertViewing(0);
        QVERIFY(backend.converting());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.converting(), 8000);
        QVERIFY(day.exists("DSCF0001_DAYDREAM_4.jpg"));
    }

    void readsAPublishedRecipe() {
        // As most recipe sites write one, with their typographic minus.
        const auto r = RecipeText::parse(QString::fromUtf8(
            "Market Days \u2014 Fujifilm X-Trans IV Recipe\n\n"
            "I made this one on a sunny day in the park, and the color is lovely.\n"
            "Film Simulation: Classic Chrome\n"
            "Grain Effect: Weak, Small\n"
            "Color Chrome Effect: Strong\n"
            "Color Chrome Effect Blue: Weak\n"
            "White Balance: Daylight, +2 Red & \u22125 Blue\n"
            "Dynamic Range: DR400\n"
            "Highlight: \u22121\n"
            "Shadow: -1.5\n"
            "Color: +1\n"
            "Sharpness: 0 (Standard)\n"
            "High ISO NR: \u22124\n"
            "Clarity: -2\n"
            "ISO: Auto, up to ISO 6400\n"
            "Exposure Compensation: 0 to +2/3 (typically)\n"));
        const QMap<quint16, int> expected{{0xD192, 11}, {0xD195, 2}, {0xD196, 3}, {0xD197, 2}, {0xD199, 4},
                                          {0xD19A, 2}, {0xD19B, -5}, {0xD190, 400}, {0xD19D, -10}, {0xD19E, -15},
                                          {0xD19F, 10}, {0xD1A0, 0}, {0xD1A1, -4}, {0xD1A2, -20}};
        QCOMPARE(r.values, expected);
        QCOMPARE(r.name, QString("Market Days"));
        QCOMPARE(r.problems, QStringList());
        QCOMPARE(r.whileShooting.size(), 2);
        QVERIFY(r.whole());
        QVERIFY(RecipeText::neutral(r.values).isEmpty());
    }

    void readsRecipesInOtherShapes_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QMap<quint16, int>>("values");
        QTest::addColumn<int>("problems");
        using V = QMap<quint16, int>;
        QTest::newRow("one line") << "Film Simulation: Acros+R; Grain: Strong, Large; High ISO Noise Reduction: -4, Highlight: +1"
                                  << V{{0xD192, 14}, {0xD195, 5}, {0xD1A1, -4}, {0xD19D, 10}} << 0;
        QTest::newRow("label above value") << "Film Simulation\nClassic Negative\nHighlight\n-1\nWhite Balance\n5,600K, Red +2, Blue -3"
                                           << V{{0xD192, 17}, {0xD19D, -10}, {0xD199, 0x8007}, {0xD19C, 5600}, {0xD19A, 2}, {0xD19B, -3}} << 0;
        QTest::newRow("no labels") << "Eterna Bleach Bypass\nDR200\n6500 K, 0 Red & +1 Blue"
                                   << V{{0xD192, 18}, {0xD190, 200}, {0xD199, 0x8007}, {0xD19C, 6500}, {0xD19A, 0}, {0xD19B, 1}} << 0;
        QTest::newRow("no colons") << "Highlight +1.5\nShadow -2\nSharpness - -1\nGrain - Off"
                                   << V{{0xD19D, 15}, {0xD19E, -20}, {0xD1A0, -10}, {0xD195, 1}} << 0;
        QTest::newRow("markdown") << "- **Film simulation**: PRO Neg. Std\n- **WB**: Auto White Priority\n- **WB Shift**: R: 2 B: -4"
                                  << V{{0xD192, 5}, {0xD199, 0x8020}, {0xD19A, 2}, {0xD19B, -4}} << 0;
        QTest::newRow("toning") << "Film Simulation: Acros (Standard)\nMonochromatic Color: WC +2 & MG -1"
                                << V{{0xD192, 12}, {0xD193, 20}, {0xD194, -10}} << 0;
        QTest::newRow("bare numbers are not guessed") << "Velvia\n+1\n-2" << V{{0xD192, 2}} << 0;
        QTest::newRow("prose") << "The shadows are deep and the color is warm.\nHighlight detail is kept." << V{} << 0;
        QTest::newRow("out of range") << "Highlight: +5\nShadow: 0.3\nWhite Balance: Auto, +12 Red & 0 Blue\nColor: +1"
                                      << V{{0xD19F, 10}} << 3;
        QTest::newRow("newer film") << "Film Simulation: Reala Ace\nColor: +1" << V{{0xD19F, 10}} << 1;
        QTest::newRow("two recipes") << "Film Simulation: Velvia\nColor: +1\nFilm Simulation: Astia\nColor: +2"
                                     << V{{0xD192, 2}, {0xD19F, 10}} << 2;
        QTest::newRow("FX without blue") << "Color Chrome FX Weak\nColor Chrome Effect: Strong" << V{{0xD197, 2}, {0xD196, 3}} << 0;
        QTest::newRow("empty") << "" << V{} << 0;
    }

    void readsRecipesInOtherShapes() {
        QFETCH(QString, text);
        using Values = QMap<quint16, int>;
        QFETCH(Values, values);
        QFETCH(int, problems);
        const auto r = RecipeText::parse(text);
        QCOMPARE(r.values, values);
        QVERIFY2(r.problems.size() == problems, qPrintable(r.problems.join(" / ")));
    }

    // What the app itself writes about a recipe reads back the same.
    void readsItsOwnDescriptions() {
        QMap<quint16, int> values{{0xD192, 17}, {0xD19F, -20}, {0xD195, 5}, {0xD196, 3}, {0xD197, 1}, {0xD199, 0x8007},
                                  {0xD19C, 5600}, {0xD19A, 2}, {0xD19B, -3}, {0xD190, 200}, {0xD19D, 15},
                                  {0xD19E, -10}, {0xD1A0, 10}, {0xD1A1, -4}, {0xD1A2, -30}};
        QCOMPARE(RecipeText::parse(RecipeFields::describe(values).join('\n')).values, values);
    }

    // What tesseract made of a recipe card with an icon beside each label.
    void readsThroughTheIconsOfACard() {
        const QString first = QString::fromUtf8(
            "— MY FUJIFILM RECNMPSE Vi\n!\n]\niy\nLAST LIG b,\nEVENING SUN + DEEP COLORS s QUIET FEELIN o\n"
            "| FILM SIMULATION Classic Negative\nDR} DYNAMIC RANGE DR400\n0= WHITE BALANCE 5900 K\na WB SHIFT R+2/B-1\n"
            "- HIGHLIGHT -2\n0 SHADOW -0.5\n\" & coLoR +3\n£ Y PAN SHARPNESS -1\nscs = CLARITY 0\n"
            "% .' GRAIN EFFECT Weak / Large\n[6) COLOR CHROME EFFECT Weak\nVO COLOR CHROME FX BLUE Weak\nWl HIGH 1SO NR -4\n3\n");
        const QString second = QString::fromUtf8(
            "MY FUJIFILM RECEPSE\nEVENING SUM . DEEP COLORS . QUIET FEELFNG\n(w7 FILM SIMULATION Classic Negative\n"
            "DR DYNAMIC RANGE DR400\nO WHITE BALANCE 5900 K\nGD WB SHIFT R+2/8B-1\n.:é:- HIGHLIGHT -2\nq ) SHADOW -0.5\n"
            "&) COLOR +3\nFAN SHARPNESS -1\nE CLARITY 0\nGRAIN EFFECT Weak / Large\nR O COLOR CHROME EFFECT Weak\n"
            "O COLOR CHROME FX BLUE Weak\n.nl HIGH ISO NR -4\n");
        const QMap<quint16, int> expected{{0xD192, 17}, {0xD190, 400}, {0xD199, 0x8007}, {0xD19C, 5900}, {0xD19A, 2},
                                          {0xD19B, -1}, {0xD19D, -20}, {0xD19E, -5}, {0xD19F, 30}, {0xD1A0, -10},
                                          {0xD1A2, 0}, {0xD195, 4}, {0xD196, 2}, {0xD197, 2}, {0xD1A1, -4}};
        QList<quint16> doubtful;
        for (const QStringList &readings : {QStringList{first, second}, QStringList{second, first}}) {
            const auto r = RecipeText::parse(RecipeText::merge(readings, "LAST LIGHT", &doubtful));
            QCOMPARE(r.values, expected);
            QCOMPARE(r.name, QString("LAST LIGHT"));
            QCOMPARE(r.problems, QStringList());
            // The shift, garbled in one reading, is the only thing to check.
            QCOMPARE(doubtful, (QList<quint16>{0xD19A, 0xD19B}));
        }
        QCOMPARE(RecipeText::consensus({"LASI LIGHT", "AST LIGHT", "LAST LTGHT", "LAST LIG"}), QString("LAST LIGHT"));
        QCOMPARE(RecipeText::consensus({}), QString());
        // A sentence keeps its words.
        QCOMPARE(RecipeText::tidyReading("Raise the color +1 for skin"), QString("Raise the color +1 for skin"));
    }

    void dropsSpecksButNeverPartOfAValue() {
        const auto values = [](const char *line) { return RecipeText::parse(RecipeText::tidyReading(QString::fromUtf8(line))).values; };
        using V = QMap<quint16, int>;
        QCOMPARE(values("DYNAMIC RANGE DR400 ﬁ.’«!#’.;"), (V{{0xD190, 400}}));
        QCOMPARE(values("HIGHLIGHT ’ -2"), (V{{0xD19D, -20}}));
        QCOMPARE(values("HIGH ISO NR -4y \" ."), (V{{0xD1A1, -4}}));
        QCOMPARE(values(". WB SHIFT R +4 / B -5 é\" ."), (V{{0xD19A, 4}, {0xD19B, -5}}));
        QCOMPARE(values("WB SHIFT R +4 / B"), V{});
        // Each might have lost a sign, or be two values.
        QCOMPARE(values("SHADOW ‘1"), V{});
        QCOMPARE(values("SHADOW - 1"), V{});
        QCOMPARE(values("HIGHLIGHT +1 to +2"), V{});
        // A label nobody could read the value of is still mentioned.
        QList<quint16> doubtful;
        const auto r = RecipeText::parse(RecipeText::merge({"FILM SIMULATION Velvia\nWB SHIFT R +4 / B", "FILM SIMULATION Velvia\nCOLOR ¥ :4"}, "", &doubtful));
        QCOMPARE(r.values, (V{{0xD192, 2}}));
        QCOMPARE(r.problems.size(), 2);
        // Two of three agree: theirs, whichever reading is fullest.
        const auto v = RecipeText::parse(RecipeText::merge({"FILM SIMULATION Velvia\nSHADOW 1\nCOLOR +2", "SHADOW -1", "SHADOW -1"}, "", &doubtful));
        QCOMPARE(v.values[0xD19E], -10);
        QVERIFY(doubtful.contains(0xD19E));
    }

    void labelsAConversionHeldToItsPhotosRange() {
        const QMap<quint16, int> raw{{0xD190, 400}, {0xD192, 17}, {0xD19D, 0x10000 - 20}};
        const QList<Slot> recipes{{1, "VELVET", raw, Recipe::fromSlot(raw)}};
        Recipe photo = Recipe::fromSlot(raw);
        photo.values[0xD190] = 100;
        QCOMPARE(Recipes::label(photo, recipes), QString("VELVET"));
        photo.values[0xD19D] = 0;
        QCOMPARE(Recipes::label(photo, recipes), QString("Classic Neg."));
    }

    void mergesTwoReadingsOfAPicture() {
        QList<quint16> doubtful;
        // The second lost a minus and garbled a line, but has the shadow.
        const QString text = RecipeText::merge({"Film Simulation: Velvia\nHighlight: -1\nColor: +2\nClarity: -2",
                                                "Film Simulation: Velvia\nHighlight: 1\nColor: EELS\nShadow: +1"}, "", &doubtful);
        const auto r = RecipeText::parse(text);
        QCOMPARE(r.values, (QMap<quint16, int>{{0xD192, 2}, {0xD19D, -10}, {0xD19F, 20}, {0xD1A2, -20}, {0xD19E, 10}}));
        std::sort(doubtful.begin(), doubtful.end());
        QCOMPARE(doubtful, (QList<quint16>{0xD19D, 0xD19E, 0xD19F, 0xD1A2}));
    }

    void pastesARecipeFromTextAndPicture() {
        QTemporaryDir dir;
        // A slot with a grain Off spelt 7, and a clarity the recipe won't mention.
        const QMap<quint16, int> before{{0xD190, 100}, {0xD191, 0}, {0xD192, 1}, {0xD195, 7}, {0xD199, 2}, {0xD19D, 0},
                                        {0xD19E, 0}, {0xD19F, 0}, {0xD1A0, 0}, {0xD1A1, 0x2000}, {0xD1A2, 30}};
        QVERIFY(Recipes::saveSlots(dir.filePath("slots.json"), {{1, "DAYDREAM", before, Recipe::fromSlot(before)}}));
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                         dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                         dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});
        const QString text = "Film Simulation: Classic Negative\nGrain: Off\nHighlight: -1.5\nHigh ISO NR: -4\n"
                             "White Balance: 5600K, +2 Red & -5 Blue";
        backend.useRecipe(text, "Test");
        auto raw = backend.editor()->currentRaw();
        QCOMPARE(raw[0xD192], 17);
        QCOMPARE(raw[0xD195], 7);  // still off, so not a change
        QCOMPARE(raw[0xD19D], 0x10000 - 15);
        QCOMPARE(raw[0xD1A1], 0x8000);
        QCOMPARE(raw[0xD19B], 0x10000 - 5);
        QCOMPARE(raw[0xD19C], 5600);
        QCOMPARE(raw[0xD1A2], 0);  // a whole recipe: neutral, not the slot's
        QCOMPARE(backend.editor()->name(), QString("Test"));
        QVERIFY(backend.editor()->dirty());

        // One setting is a tweak: the rest of the slot stays.
        backend.editor()->revert();
        backend.useRecipe("Highlight: +1", "");
        raw = backend.editor()->currentRaw();
        QCOMPARE(raw[0xD19D], 10);
        QCOMPARE(raw[0xD1A2], 30);
        QCOMPARE(backend.editor()->name(), QString("DAYDREAM"));

        // A picture: light text on dark, read by the real tesseract.
        QImage picture(900, 420, QImage::Format_RGB32);
        picture.fill(QColor("#20242c"));
        {
            QPainter painter(&picture);
            painter.setPen(Qt::white);
            QFont font("Noto Sans");
            font.setPixelSize(34);
            painter.setFont(font);
            painter.drawText(picture.rect().adjusted(40, 30, -40, -30), Qt::AlignLeft, text);
        }
        QSignalSpy read(&backend, &Backend::recipeTextRead);
        backend.readPicture(picture);
        QVERIFY(backend.readingPicture());
        QTRY_COMPARE_WITH_TIMEOUT(read.size(), 1, 30000);
        QCOMPARE(read[0][2].toString(), QString());
        QCOMPARE(RecipeText::parse(read[0][0].toString()).values, RecipeText::parse(text).values);
        QVERIFY(QFile::exists(QUrl(backend.recipePicture()).toLocalFile()));
        const QString file = QUrl(backend.recipePicture()).toLocalFile();
        backend.dropPicture();
        QVERIFY(!QFile::exists(file));
    }

    void keepsRecipesOfItsOwn() {
        QTemporaryDir dir;
        const QMap<quint16, int> slot{{0xD18E, 7}, {0xD190, 100}, {0xD191, 0}, {0xD192, 1}, {0xD195, 7}, {0xD199, 2},
                                      {0xD19D, 0}, {0xD19E, 0}, {0xD19F, 0}, {0xD1A0, 0}, {0xD1A1, 0x2000}, {0xD1A2, 0}};
        QVERIFY(Recipes::saveSlots(dir.filePath("slots.json"), {{1, "EVERYDAY", slot, Recipe::fromSlot(slot)}}));
        const Backend::Paths paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                                   dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                   dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        {
            Backend backend(paths);
            QVERIFY(!backend.saveRecipe("Highlight: +1", "Half"));  // no film: not a whole recipe
            QVERIFY(backend.saveRecipe("Film Simulation: Velvia\nHighlight: -1", "Vivid Day"));
            QVERIFY(!backend.slotIsSaved(0));
            QVERIFY(backend.saveSlotAsRecipe());
            QVERIFY(backend.slotIsSaved(0));
            QVERIFY(backend.saveSlotAsRecipe());  // again: still one
            QCOMPARE(backend.savedEditor()->names(), QStringList({"EVERYDAY", "Vivid Day"}));
            QCOMPARE(backend.savedCards().size(), 2);
            QCOMPARE(backend.convertNames(), QStringList({"C1 EVERYDAY", "EVERYDAY", "Vivid Day"}));

            // An edit is kept when saved, and a revert forgets it.
            backend.savedEditor()->setCurrent(1);
            backend.savedEditor()->setValue(0xD19F, 20);
            backend.savedEditor()->setName("Vivid Night");
            QVERIFY(backend.updateRecipe());
            QVERIFY(!backend.savedEditor()->anyDirty());
            backend.savedEditor()->setValue(0xD19F, 40);
            backend.savedEditor()->revert();
            // No camera: nothing is sent, and the slot isn't touched.
            backend.sendRecipe(0, true);
            QVERIFY(!backend.writing());
            QCOMPARE(backend.editor()->currentRaw(), slot);
        }
        {
            Backend backend(paths);
            QCOMPARE(backend.savedEditor()->names(), QStringList({"EVERYDAY", "Vivid Night"}));
            backend.savedEditor()->setCurrent(1);
            const auto raw = backend.savedEditor()->currentRaw();
            QCOMPARE(raw[0xD192], 2);
            QCOMPARE(raw[0xD19D], 0x10000 - 10);
            QCOMPARE(raw[0xD19F], 20);
            // Over a slot: the look changes, the rest is the slot's own.
            const auto over = Recipes::withLook(slot, raw);
            QCOMPARE(over[0xD18E], 7);
            QCOMPARE(over[0xD195], 7);  // off, as the slot spells it
            QCOMPARE(over[0xD192], 2);
            QVERIFY(Recipe::fromSlot(over).sameLook(Recipe::fromSlot(raw)));
            QVERIFY(backend.deleteRecipe());
            QCOMPARE(backend.savedEditor()->names(), QStringList{"EVERYDAY"});
        }
        // A damaged file is set aside, not saved over.
        QVERIFY(write(dir.filePath("recipes.json"), "[{\"slot\": 1, \"na"));
        Backend backend(paths);
        QVERIFY(backend.messageIsError());
        QCOMPARE(read(dir.filePath("recipes.json.unreadable")), QByteArray("[{\"slot\": 1, \"na"));
        QVERIFY(backend.saveRecipe("Film Simulation: Astia", ""));
        QCOMPARE(backend.savedEditor()->names(), QStringList{"Astia"});
    }

    void favoritesComeFirstAndGoBackToTheirPlace() {
        QTemporaryDir dir;
        QList<Slot> saved;
        for (int number : {9, 2, 1, 5}) {  // not in the order of their numbers
            const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, number}, {0xD195, 1}, {0xD199, 2}};
            saved << Slot{number, QString("R%1").arg(number), raw, Recipe::fromSlot(raw)};
        }
        QVERIFY(Recipes::saveSlots(dir.filePath("recipes.json"), saved));
        const Backend::Paths paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                                   dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                   dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        const auto names = [](Backend &b) { return b.savedEditor()->names().join(' '); };
        {
            Backend backend(paths);
            backend.savedEditor()->setCurrent(1);  // R2, with an edit not saved
            backend.savedEditor()->setValue(0xD19F, 20);
            // The editor never shows another recipe on the way, which would
            // have the camera render it.
            QStringList shown;
            connect(backend.savedEditor(), &RecipeEditor::changed, this, [&] { shown << backend.savedEditor()->name(); });
            backend.toggleFavorite(3);
            backend.toggleFavorite(3);  // R1, after R5 moved up
            QCOMPARE(shown.count("R2"), shown.size());
            backend.savedEditor()->disconnect(this);
            QCOMPARE(names(backend), QString("R1 R5 R9 R2"));
            QCOMPARE(backend.convertNames().join(' '), names(backend));
            QCOMPARE(backend.savedEditor()->name(), QString("R2"));
            QVERIFY(backend.savedEditor()->dirty());
            // Saving an edit, or a new name, keeps the star.
            backend.savedEditor()->setCurrent(0);
            backend.savedEditor()->setName("R1 b");
            QVERIFY(backend.updateRecipe());
            // A new recipe comes after the favorites, and is the one shown.
            QVERIFY(backend.saveRecipe("Film Simulation: Astia", "NEW"));
            QCOMPARE(names(backend), QString("R1 b R5 NEW R9 R2"));
            QCOMPARE(backend.savedEditor()->name(), QString("NEW"));
        }
        Backend again(paths);
        QCOMPARE(names(again), QString("R1 b R5 NEW R9 R2"));
        QVERIFY(again.savedCards().first().toMap().value("favorite").toBool());
        again.toggleFavorite(0);
        again.toggleFavorite(0);
        QCOMPARE(names(again), QString("NEW R9 R2 R1 b R5"));
        again.toggleFavorite(99);
    }

    void readsFoldersInTheBackground() {
        QTemporaryDir dir;
        const QString shoot = QFileInfo(dir.path()).canonicalFilePath() + "/shoot", other = shoot + "/other";
        QVERIFY(QDir(dir.path()).mkpath("shoot/other") && QDir(dir.path()).mkpath("library/2026-12-20"));
        QVERIFY(write(dir.path() + "/library/2026-12-20/DSCF0009.RAF", "raw"));
        for (const char *name : {"DSCF0001.RAF", "DSCF0002.RAF", "DSCF0001_MARBLE.jpg", "other/DSCF0003.RAF"})
            QVERIFY(write(shoot + "/" + name, "raw"));
        Backend::Paths paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                             dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                             dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        paths.background = true;
        {
            Backend backend(paths);
            // Nothing is waited for: neither starting, nor adding, nor opening.
            QVERIFY(backend.reading());
            QVERIFY(backend.addFolder(shoot));
            QVERIFY(backend.reading());
            QCOMPARE(backend.photos()->photoCount(), 0);
            QTRY_VERIFY(!backend.reading());
            QCOMPARE(backend.photos()->photoCount(), 2);
            QCOMPARE(backend.photos()->folderCount(), 1);
            QCOMPARE(backend.raws()->count(), 2);
            // Going on before a folder is in shows the last one asked for.
            QVERIFY(backend.openPlace(other));
            QVERIFY(backend.openPlace(""));
            QVERIFY(backend.openPlace(other));
            QTRY_VERIFY(!backend.reading());
            QCOMPARE(backend.photos()->paths(), QStringList{other + "/DSCF0003.RAF"});
            QCOMPARE(backend.rawFolder(), other);
            QCOMPARE(backend.rawFolders().size(), 3);
            // One that comes from the camera meanwhile isn't lost to a list
            // made before it.
            const QString extra = QFileInfo(dir.path()).canonicalFilePath() + "/extra";
            QVERIFY(QDir().mkpath(extra) && backend.addFolder(extra));
            QVERIFY(backend.reading());
            const QString arrived = dir.path() + "/library/2026-12-20/DSCF0010.RAF";
            QTest::qSleep(200);
            QVERIFY(write(arrived, "raw"));
            emit backend.imported(arrived);
            QTRY_VERIFY(!backend.reading());
            QVERIFY(backend.photos()->rawsIn(dir.path() + "/library").contains(arrived));
            backend.removeFolder(extra);
            QVERIFY(backend.openPlace(other));
            QTRY_VERIFY(!backend.reading());
        }
        QVERIFY(QDir(other).removeRecursively());
        Backend again(paths);
        QCOMPARE(again.place(), other);
        QTRY_VERIFY(!again.reading());
        // Its last folder has gone, so it starts at the top, and the strip
        // turns to one that has photos.
        QCOMPARE(again.place(), QString());
        QCOMPARE(again.photos()->folderCount(), 2);
        QTRY_VERIFY(again.raws()->count() > 0 && !again.reading());
        // Closing while it reads is fine.
        again.openPlace(shoot);
    }

    void savesConversionsWhereAsked() {
        QTemporaryDir dir;
        const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, 2}, {0xD195, 1}, {0xD199, 2}};
        QVERIFY(Recipes::saveSlots(dir.filePath("recipes.json"), {{1, "Wet Stone", raw, Recipe::fromSlot(raw)}}));
        for (const char *folder : {"library/2026-12-20", "show", "exports"})
            QVERIFY(QDir(dir.path()).mkpath(folder));
        const QString raf = dir.path() + "/library/2026-12-20/DSCF0001.RAF", show = dir.path() + "/show";
        QVERIFY(write(raf, "raw bytes"));
        const Backend::Paths paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                                   dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                   dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        const auto renderer = [](const QByteArray &, const QMap<quint16, int> &, QByteArray *jpeg, QString *) {
            *jpeg = "a jpeg";
            return true;
        };
        const auto paths_of = [](Backend &b) {
            QStringList all;
            for (const QVariant &v : b.versions())
                all << v.toMap().value("path").toString();
            return all;
        };
        const QString first = show + "/DSCF0001_Wet_Stone.jpg", second = show + "/Wet_Stone/DSCF0001_Wet_Stone.jpg";
        {
            Backend backend(paths);
            backend.setRenderer(renderer);
            QCOMPARE(backend.settings()->convertPlace(), QString("ask"));
            backend.setViewing(raf);
            backend.convertViewing(0, show);
            QTRY_VERIFY(!backend.converting());
            QCOMPARE(read(first), QByteArray("a jpeg"));
            backend.settings()->setRecipeFolders(true);
            backend.convertPhotos({raf}, 0, show);
            QTRY_VERIFY(!backend.converting());
            QCOMPARE(read(second), QByteArray("a jpeg"));
            QCOMPARE(paths_of(backend), QStringList({raf, first, second}));
            // Nothing beside the RAF, and a folder that has gone isn't made.
            QCOMPARE(QDir(dir.path() + "/library/2026-12-20").entryList(QDir::Files), QStringList{"DSCF0001.RAF"});
            backend.convertViewing(0, dir.path() + "/gone");
            QTRY_VERIFY(!backend.converting());
            QVERIFY(backend.messageIsError());
            QVERIFY(!QFileInfo::exists(dir.path() + "/gone"));
        }
        // Found again after a restart: in the viewer, the counts, the export.
        Backend again(paths);
        QVERIFY(again.settings()->recipeFolders());
        again.setViewing(raf);
        QCOMPARE(paths_of(again), QStringList({raf, first, second}));
        QVERIFY(again.openPlace(again.library()));
        QCOMPARE(again.photos()->index(1).data(PhotoModel::PhotosRole).toList().first().toMap().value("conversions").toInt(), 2);
        QCOMPARE(again.rawsOf({second}), QStringList{raf});
        QCOMPARE(Exporter::plan({raf}, false, true, [&](const QString &r) { return again.photos()->elsewhere(r); }).jobs.size(), 2);
        // One that was deleted is no version any more.
        QVERIFY(QFile::remove(first));
        QCOMPARE(again.photos()->elsewhere(raf), QStringList{second});
    }

    void importsToAnotherFolderWithoutImportingAgain() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("media/CARD/DCIM/100_FUJI"));
        QVERIFY(QDir(dir.path()).mkpath("new_place"));
        const QString card = dir.path() + "/media/CARD/DCIM/100_FUJI/";
        QVERIFY(write(card + "DSCF0001.RAF", "first"));
        const QString before = dir.path() + "/library", after = QFileInfo(dir.path() + "/new_place").canonicalFilePath();
        const Backend::Paths paths{{dir.path() + "/media"}, before, dir.path() + "/sysfs", false,
                                   dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                   dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        const auto count = [](const QString &folder) {
            int n = 0;
            for (QDirIterator it(folder, {"*.RAF"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext(); it.next())
                ++n;
            return n;
        };
        {
            Backend backend(paths);
            QTRY_COMPARE(count(before), 1);  // by itself
            QTRY_VERIFY(!backend.importing());
            QVERIFY(!backend.setLibrary(dir.path() + "/nowhere"));
            QVERIFY(backend.setLibrary(after));
            QCOMPARE(backend.library(), after);
            QCOMPARE(backend.folders(), QStringList{before});
            backend.settings()->setAutoImport(false);
        }
        QVERIFY(write(card + "DSCF0002.RAF", "second"));
        Backend again(paths);
        QCOMPARE(again.library(), after);
        QTRY_COMPARE(again.cardCount(), 2);
        QCOMPARE(again.newCount(), 1);  // the first is in the old folder
        QTest::qWait(100);
        QVERIFY(!again.importing());  // not by itself any more
        again.importNew();
        QTRY_COMPARE(count(after), 1);
        QTRY_VERIFY(!again.importing());
        QCOMPARE(count(before), 1);
    }

    void windowAsksWhereToSave() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, 2}, {0xD195, 1}, {0xD196, 1}, {0xD199, 2}};
        QVERIFY(Recipes::saveSlots(dir.filePath("recipes.json"), {{1, "MARBLE", raw, Recipe::fromSlot(raw)}}));
        QVERIFY(QDir(dir.path()).mkpath("library/2026-12-20") && QDir(dir.path()).mkpath("show"));
        QVERIFY(write(dir.filePath("library/2026-12-20/DSCF0001.RAF"), "raw bytes"));
        FakePicker picker;
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"},
                        nullptr, &picker);
        backend.setRenderer([](const QByteArray &, const QMap<quint16, int> &, QByteArray *jpeg, QString *) {
            *jpeg = "a jpeg";
            return true;
        });
        backend.settings()->setStartPage("recipes");
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QCOMPARE(window->property("page").toString(), QString("recipes"));
        const auto click = [&](const QString &name) {
            QQuickItem *i = nullptr;
            const bool there = QTest::qWaitFor([&] { i = item(window->contentItem(), name); return i && i->isVisible() && i->isEnabled(); });
            QTest::qWait(250);  // a dialog fades in
            if (there)
                QTest::mouseClick(window, Qt::LeftButton, {}, i->mapToScene({qMin(i->width() / 2, 60.0), i->height() / 2}).toPoint());
            return there;
        };
        auto *dialog = window->findChild<QObject *>("placeDialog");
        const auto saved = [&](const char *folder) { return QDir(dir.path() + folder).entryList({"*.jpg"}, QDir::Files).size(); };
        QTRY_VERIFY(!backend.previewStale() && !backend.previewing());

        // Asked, and nothing is saved until it's answered.
        QVERIFY(click("savePreview"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(click("convertFolder"));
        QCOMPARE(picker.asked, QList<FilePicker::Purpose>{FilePicker::ConvertTo});
        emit picker.folderChosen(dir.path() + "/show", FilePicker::ConvertTo);
        QCOMPARE(saved("/show"), 0);
        QVERIFY(click("placeSave"));
        QTRY_COMPARE(saved("/show"), 1);
        // Asked again, until there's a default.
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(click("savePreview"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(click("placeAlways"));
        QVERIFY(click("placeSave"));
        QTRY_COMPARE(saved("/show"), 2);
        QCOMPARE(backend.settings()->convertPlace(), QString("folder"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(click("savePreview"));
        QTRY_COMPARE(saved("/show"), 3);
        QVERIFY(!dialog->property("visible").toBool());

        // The settings change it back.
        QVERIFY(click("settingsButton"));
        auto *settings = window->findChild<QObject *>("settingsDialog");
        QTRY_VERIFY(settings->property("opened").toBool());
        auto *place = item(window->contentItem(), "convertPlace");
        QVERIFY(place);
        QTest::mouseClick(window, Qt::LeftButton, {}, place->mapToScene({10, place->height() / 2}).toPoint());
        QCOMPARE(backend.settings()->convertPlace(), QString("ask"));
        QCOMPARE(theme.look(), QString("filmbox"));
        backend.settings()->setLook("paper");
        QVERIFY(theme.light());
        QVERIFY(click("settingsDone"));
        QTRY_VERIFY(!settings->property("visible").toBool());
        warnings.removeIf([](const QString &w) { return w.contains("Error decoding"); });
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void keepsWhoMadeARecipe() {
        QCOMPARE(Backend::webAddress(" fujixweekly.com/2020 "), QString("https://fujixweekly.com/2020"));
        for (const char *no : {"", "file:///etc/passwd", "javascript:alert(1)", "two words.com", "nodots"})
            QCOMPARE(Backend::webAddress(no), QString());
        QTemporaryDir dir;
        const QString root = dir.path();
        const auto make = [&] {
            return std::make_unique<Backend>(Backend::Paths{{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json",
                                                            root + "/previews", root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        };
        const QMap<quint16, int> raw{{0xD192, 17}, {0xD190, 100}, {0xD199, 2}};
        Slot slot{1, "VELVET", raw, Recipe::fromSlot(raw)};
        slot.favorite = true;
        QVERIFY(Recipes::saveSlots(root + "/recipes.json", {slot}));
        make()->setCredit(0, "  Ann   Example ", "instagram.com/ann.example");
        auto again = make();
        const QVariantMap card = again->savedCards().first().toMap();
        QCOMPARE(card["maker"].toString(), QString("Ann Example"));
        QCOMPARE(card["link"].toString(), QString("https://instagram.com/ann.example"));
        QVERIFY(card["favorite"].toBool());
        // Changing the recipe keeps its maker.
        again->savedEditor()->setName("VELVET 2");
        QVERIFY(again->updateRecipe());
        QCOMPARE(make()->savedCards().first().toMap()["maker"].toString(), QString("Ann Example"));
        again->setCredit(0, "", "file:///etc/passwd");
        QCOMPARE(make()->savedCards().first().toMap()["link"].toString(), QString());
    }

    void groupsAPhotosSettings() {
        Recipe r;
        r.values = {{0xD192, 11}, {0xD19F, 20}, {0xD199, 4}, {0xD19A, 2}, {0xD190, 400}, {0xD1A2, -20}};
        const QVariantList rows = RecipeFields::grouped(RecipeFields::describe(r.values));
        QStringList seen;
        for (const QVariant &row : rows) {
            const QVariantMap m = row.toMap();
            seen << m["group"].toString() + "|" + m["label"].toString() + "|" + m["value"].toString();
        }
        QCOMPARE(seen, (QStringList{"Film|Film simulation|Classic Chrome", "|Color|+2", "White balance|Mode|Daylight",
                                    "|Red shift|+2", "Tone|Dynamic range|DR400", "Detail|Clarity|-2"}));
        // A line it doesn't know stays as it is.
        QCOMPARE(RecipeFields::grouped({"Odd: 1"}).first().toMap().value("label").toString(), QString("Odd"));
    }

    void windowShowsFilmNamesInFull() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        QDir().mkpath(root + "/trip");
        for (int film = 1; film <= 20; ++film)
            QVERIFY(write(QString("%1/trip/DSCF%2.RAF").arg(root).arg(film, 4, 10, QChar('0')), "raw"));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QVERIFY(backend.addFolder(root + "/trip"));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->resize(1240, 1400);
        window->setProperty("page", "photos");
        QVERIFY(QMetaObject::invokeMethod(window, "openPlace", Q_ARG(QVariant, root + "/trip")));
        QTest::qWait(300);
        QSet<QString> names;
        for (int film = 1; film <= 20; ++film) {
            Recipe recipe;
            recipe.values[0xD192] = film;
            names << recipe.filmName();
            backend.photos()->setLabel(QString("%1/trip/DSCF%2.RAF").arg(root).arg(film, 4, 10, QChar('0')), recipe.filmName(), film);
        }
        QTest::qWait(300);
        QSet<QString> whole;
        const std::function<void(QQuickItem *)> look = [&](QQuickItem *from) {
            for (auto *child : from->childItems()) {
                if (child->isVisible() && child->objectName() == "chipText" && !child->property("truncated").toBool())
                    whole << child->property("text").toString();
                look(child);
            }
        };
        look(window->contentItem());
        QVERIFY(names.size() >= 18);
        QVERIFY2(whole.contains(names), qPrintable("cut off: " + QStringList((names - whole).values()).join(", ")));
    }

    // Rows of the list are used again for other kinds of rows: a folder's tile
    // must never be taken for a photo on the way.
    void windowReusesRowsQuietly() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        for (int i = 0; i < 40; ++i)
            QVERIFY(QDir().mkpath(QString("%1/trip/day_%2").arg(root).arg(i)));
        for (int i = 0; i < 90; ++i)
            QVERIFY(write(QString("%1/trip/DSCF%2.RAF").arg(root).arg(i, 4, 10, QChar('0')), "raw"));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QVERIFY(backend.addFolder(root + "/trip"));
        backend.settings()->setStartPage("photos");
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *rows = item(window->contentItem(), "rows");
        QVERIFY(rows);
        QTRY_VERIFY(rows->property("contentHeight").toDouble() > 3 * rows->height());
        for (int turn = 0; turn < 2; ++turn) {
            for (double y : {400.0, 800.0, 1200.0, 2000.0, 1200.0, 800.0, 400.0, 0.0}) {
                rows->setProperty("contentY", y);
                QTest::qWait(30);
            }
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n').left(600)));
    }

    void windowShowsAPhotoInFourRecipes() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        QDir().mkpath(root + "/trip");
        QVERIFY(write(root + "/trip/DSCF0001.RAF", "one") && write(root + "/trip/DSCF0002.RAF", "two"));
        // Six recipes, of three films; the last is a favorite.
        QJsonArray recipes;
        for (int i = 1; i <= 6; ++i) {
            QJsonObject raw{{"D192", 1 + i % 3}, {"D190", 100}, {"D195", i}};
            QJsonObject recipe{{"slot", i}, {"name", QString("LOOK %1").arg(i)}, {"values", raw}};
            if (i == 6)
                recipe["favorite"] = true;
            recipes << recipe;
        }
        QVERIFY(write(root + "/recipes.json", QJsonDocument(recipes).toJson()));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QCOMPARE(backend.convertNames().size(), 6);
        QVERIFY(backend.addFolder(root + "/trip"));
        std::atomic_int renders = 0;
        std::atomic_bool broken = false;
        backend.setRenderer([&](const QByteArray &raf, const QMap<quint16, int> &raw, QByteArray *jpeg, QString *error) {
            ++renders;
            if (broken) {
                *error = "The camera is busy";
                return false;
            }
            *jpeg = raf + ":" + QByteArray::number(raw.value(0xD195));
            return true;
        });
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                if (!error.toString().contains("live/four_"))  // the stand-in's pictures aren't any
                    warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->resize(1200, 800);
        backend.settings()->setConvertPlace("beside");
        window->setProperty("page", "photos");
        QVERIFY(QMetaObject::invokeMethod(window, "openPlace", Q_ARG(QVariant, root + "/trip")));
        const auto names = [&] {
            QStringList names;
            for (const QVariant &cell : backend.four()->cells())
                names << cell.toMap().value("name").toString();
            return names;
        };
        const auto done = [&] {
            for (const QVariant &cell : backend.four()->cells())
                if (cell.toMap().value("picture").toString().isEmpty())
                    return false;
            return true;
        };

        // One photo picked: 4 opens it, the favorite first, then other films.
        window->setProperty("selection", QStringList{root + "/trip/DSCF0001.RAF"});
        QTest::keyClick(window, Qt::Key_4);
        QCOMPARE(window->property("page").toString(), "four");
        QCOMPARE(names(), QStringList({"LOOK 6", "LOOK 1", "LOOK 2", "LOOK 3"}));
        QTRY_VERIFY(done());
        QCOMPARE(renders.load(), 4);

        // Nothing to save until one is chosen; then that one is saved.
        auto *save = item(window->contentItem(), "saveFour");
        QVERIFY(save && !save->isEnabled());
        auto *second = item(window->contentItem(), "look1");
        QTest::mouseClick(window, Qt::LeftButton, {}, second->mapToScene({60, 60}).toPoint());
        QVERIFY(second->property("chosen").toBool());
        QTRY_VERIFY(save->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, {}, save->mapToScene({save->width() / 2, save->height() / 2}).toPoint());
        QFile saved(root + "/trip/DSCF0001_LOOK_1.jpg");
        QTRY_VERIFY(saved.exists());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), "one:1");
        QCOMPARE(renders.load(), 4);

        // One already there changes places, which renders nothing; another does.
        backend.four()->setRecipe(0, backend.convertNames().indexOf("LOOK 3"));
        QCOMPARE(names(), QStringList({"LOOK 3", "LOOK 1", "LOOK 2", "LOOK 6"}));
        QVERIFY(done());
        backend.four()->setRecipe(0, backend.convertNames().indexOf("LOOK 5"));
        QTRY_VERIFY(done());
        QCOMPARE(renders.load(), 5);

        // Shuffling brings the two that weren't there; nothing stays chosen.
        const QStringList before = names();
        QTest::keyClick(window, Qt::Key_S);
        for (const char *name : {"LOOK 3", "LOOK 4"})
            QVERIFY2(names().contains(name), qPrintable(names().join(",")));
        QCOMPARE(QStringList(names()).removeDuplicates(), 0);
        QVERIFY(!save->isEnabled());
        QTRY_VERIFY(done());

        // Escape goes back; the next photo gets the same four recipes.
        const QStringList shuffled = names();
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(window->property("page").toString(), "photos");
        window->setProperty("selection", QStringList{root + "/trip/DSCF0002.RAF"});
        broken = true;
        QTest::keyClick(window, Qt::Key_4);
        QCOMPARE(names(), shuffled);
        // What fails says so, and can be tried again.
        QTRY_COMPARE(backend.four()->cells().last().toMap().value("error").toString(), "The camera is busy");
        broken = false;
        backend.four()->retry();
        QTRY_VERIFY(done());
        QTest::qWait(100);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }

    // Every value a recipe can have, there and back through the card's text.
    void cardsSayWhatTheRecipeSays() {
        QMap<quint16, int> color{{0xD192, 17}, {0xD190, 400}, {0xD191, 0}, {0xD195, 2}, {0xD196, 2}, {0xD197, 3}, {0xD199, 0x8007},
                                 {0xD19C, 5600}, {0xD19A, 2}, {0xD19B, -5}, {0xD19D, -15}, {0xD19E, 5}, {0xD19F, 20}, {0xD1A0, -40},
                                 {0xD1A1, -4}, {0xD1A2, 30}};
        QMap<quint16, int> mono = color;
        mono.remove(0xD19F);
        mono[0xD192] = 13;
        mono[0xD193] = 10;
        mono[0xD194] = -20;
        for (const auto &base : {color, mono}) {
            for (const RecipeFields::Field &field : RecipeFields::all(base)) {
                QList<int> values;
                for (const auto &option : field.options)
                    values << option.value;
                for (int v = field.min; !field.choice && v <= field.max; v += field.step)
                    values << v;
                for (int value : values) {
                    RecipeCard::Card card{"Wigan Pier", base, "Someone", "https://www.example.org/a", {}};
                    card.values[field.code] = value;
                    if (!RecipeFields::applies(field.code, card.values))
                        continue;
                    if (field.code == 0xD192 && Recipe::isTonedMono(value) != Recipe::isTonedMono(base[0xD192]))
                        continue;
                    const RecipeText::Parsed read = RecipeText::parse(RecipeCard::text(card));
                    QCOMPARE(read.name, "Wigan Pier");
                    QVERIFY2(read.problems.isEmpty(), qPrintable(read.problems.join("\n")));
                    QVERIFY2(read.values.value(field.code, -999) == value,
                             qPrintable(RecipeCard::text(card) + QString::number(read.values.value(field.code, -999))));
                }
            }
        }
    }

    // One that went through a post has lost its hidden text, and is smaller.
    void cardsAreReadFromThePictureToo() {
        RecipeCard::Card card{"Wigan Pier", {{0xD192, 16}, {0xD190, 400}, {0xD195, 2}, {0xD196, 2}, {0xD197, 2}, {0xD199, 0x8002},
                                             {0xD19A, 0}, {0xD19B, -5}, {0xD19D, 0}, {0xD19E, -10}, {0xD19F, -20}, {0xD1A0, 0},
                                             {0xD1A1, -4}, {0xD1A2, 0}}, "Bob Example", "https://film.recipes/x", QImage(900, 600, QImage::Format_RGB32)};
        card.photo.fill(Qt::darkGreen);
        const QImage made = RecipeCard::draw(card);
        QCOMPARE(made.size(), RecipeCard::kSize);
        QVERIFY(RecipeCard::textIn(made).startsWith("Wigan Pier\n"));
        QVERIFY(RecipeCard::column(card.photo).isNull());
        QImage posted = made.convertToFormat(QImage::Format_RGB888).scaledToWidth(960, Qt::SmoothTransformation);
        for (const QString &key : posted.textKeys())
            posted.setText(key, {});
        QTemporaryDir dir;
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live",
                         dir.path() + "/recipes.json"});
        QSignalSpy read(&backend, &Backend::recipeTextRead);
        for (const QImage &picture : {made, posted}) {
            backend.readPicture(picture);
            QTRY_COMPARE_WITH_TIMEOUT(read.size(), 1, 30000);
            const QList<QVariant> got = read.takeFirst();
            QCOMPARE(got[2].toString(), QString());
            const RecipeText::Parsed parsed = RecipeText::parse(got[0].toString());
            QCOMPARE(parsed.name, "Wigan Pier");
            for (auto it = card.values.begin(); it != card.values.end(); ++it)
                QVERIFY2(parsed.values.value(it.key(), -999) == it.value(), qPrintable(RecipeFields::label(it.key()) + "\n" + got[0].toString()));
        }
    }

    void cardsAreSavedAndNeverOverwritten() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/recipes.json", R"([{"slot": 1, "name": "A/B: test", "maker": "Someone", "values": {"D192": 17, "D190": 200}}])"));
        FakePicker picker;
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live",
                         dir.path() + "/recipes.json"}, nullptr, &picker);
        backend.saveCard(dir.path());  // none made yet
        QVERIFY(QDir(dir.path()).entryList({"*card*"}).isEmpty());
        backend.makeCard();
        QVERIFY(!backend.card().isEmpty());
        backend.copyCard();
        QVERIFY(RecipeCard::textIn(qvariant_cast<QImage>(QGuiApplication::clipboard()->mimeData()->imageData())).startsWith("A/B: test\n"));
        for (int i = 0; i < 2; ++i) {
            backend.chooseCardFolder();
            QCOMPARE(picker.asked.last(), FilePicker::CardTo);
            emit picker.folderChosen(dir.path(), FilePicker::CardTo);
        }
        QCOMPARE(QDir(dir.path()).entryList({"*card*"}), QStringList({"A_B_test_card.png", "A_B_test_card_2.png"}));
        QCOMPARE(QImage(dir.path() + "/A_B_test_card.png").size(), RecipeCard::kSize);
        QVERIFY(!backend.messageIsError());
    }

    void windowFindsStarsAndTrashesPhotos() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath(), a = root + "/trip/", b = root + "/town/";
        QDir().mkpath(a);
        QDir().mkpath(b);
        // DSCF0001_2 is a photo of its own, not made from DSCF0001.
        for (const QString &file : {a + "DSCF0001.RAF", a + "DSCF0001_GOLD.jpg", a + "DSCF0001_2.RAF", a + "DSCF0001_2.JPG",
                                    a + "DSCF0001_2_GOLD.jpg", a + "DSCF0003.RAF", b + "DSCF0004.RAF", b + "DSCF0005.RAF"})
            QVERIFY(write(file, "x"));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QMutex lock;
        QStringList trashed;
        QString stuck;
        backend.setTrash([&](const QString &file) {
            QMutexLocker hold(&lock);
            if (file == stuck)
                return false;
            trashed << QFileInfo(file).fileName();
            return QFile::remove(file);
        });
        QVERIFY(backend.addFolder(root + "/town"));
        QVERIFY(backend.addFolder(root + "/trip"));
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                if (!error.toString().contains("Error decoding") && !error.toString().contains("Unsupported image"))  // they aren't pictures
                    warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->resize(1200, 800);
        window->setProperty("page", "photos");
        PhotoModel *photos = backend.photos();
        const auto names = [&] {
            QStringList names;
            for (const QString &path : photos->paths())
                names << QFileInfo(path).fileName();
            names.sort();
            return names;
        };

        // By recipe: shot with it, or converted with it; in every folder.
        photos->setLabels({{a + "DSCF0001_GOLD.jpg", "GOLD", 0, {}}});
        photos->setLabels({{a + "DSCF0001_2_GOLD.jpg", "GOLD", 0, {}}});
        photos->setLabels({{a + "DSCF0003.RAF", "Provia", 0, {}}});
        photos->setLabels({{b + "DSCF0004.RAF", "GOLD / GOLD v2", 0, {}}});
        photos->settle();
        QCOMPARE(photos->recipes().size(), 3);
        QCOMPARE(photos->recipes()[0].toMap()["count"].toInt(), 3);
        QVERIFY(QMetaObject::invokeMethod(window, "showRecipe", Q_ARG(QVariant, "GOLD")));
        QCOMPARE(names(), QStringList({"DSCF0001.RAF", "DSCF0001_2.RAF", "DSCF0004.RAF"}));
        QTRY_VERIFY(item(window->contentItem(), "photoFilter")->property("displayText").toString().startsWith("GOLD ("));
        // One more that turns out to be made with it joins them.
        photos->setLabels({{b + "DSCF0005.RAF", "GOLD", 0, {}}});
        photos->settle();
        QCOMPARE(photos->photoCount(), 4);
        // Escape is back where one was.
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(names(), QStringList({"DSCF0001.RAF", "DSCF0001_2.RAF", "DSCF0003.RAF"}));

        // Stars are kept, and found again.
        window->setProperty("selection", QStringList{a + "DSCF0001.RAF", a + "DSCF0003.RAF"});
        QTest::keyClick(window, Qt::Key_F);
        QCOMPARE(photos->starredCount(), 2);
        QTest::keyClick(window, Qt::Key_Escape);
        backend.toggleStars({a + "DSCF0001.RAF"});
        QVERIFY(QMetaObject::invokeMethod(window, "showStarred"));
        QCOMPARE(names(), QStringList({"DSCF0003.RAF"}));
        {
            Backend again({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                           root + "/backups", root + "/folders.json", root + "/live2", root + "/recipes.json"});
            again.photos()->settle();
            QCOMPARE(again.photos()->starredCount(), 1);
        }
        QVERIFY(QMetaObject::invokeMethod(window, "openPlace", Q_ARG(QVariant, root + "/trip")));
        QCOMPARE(photos->photoCount(), 3);

        // The trash asks first; cancelling keeps everything.
        auto *dialog = window->findChild<QObject *>("trashDialog");
        window->setProperty("selection", QStringList{a + "DSCF0001.RAF"});
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(dialog->property("extra").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(trashed.isEmpty());
        // Its own picture goes along, the other photo's don't.
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!backend.trashing());
        QCOMPARE(trashed, QStringList({"DSCF0001.RAF", "DSCF0001_GOLD.jpg"}));
        QCOMPARE(names(), QStringList({"DSCF0001_2.RAF", "DSCF0003.RAF"}));
        QVERIFY(!backend.messageIsError());
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // In the viewer a version goes alone, and the photo stays open.
        trashed.clear();
        backend.setViewing(a + "DSCF0001_2.RAF");
        window->setProperty("page", "viewer");
        QCOMPARE(backend.versions().size(), 2);
        item(window->contentItem(), "viewer")->setProperty("current", 1);
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!backend.trashing());
        QCOMPARE(trashed, QStringList({"DSCF0001_2_GOLD.jpg"}));
        QCOMPARE(window->property("page").toString(), "viewer");
        QCOMPARE(backend.versions().size(), 1);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // What can't go stays, with its pictures, and that is said.
        stuck = a + "DSCF0001_2.RAF";
        backend.moveToTrash({stuck});
        QTRY_VERIFY(!backend.trashing());
        QVERIFY(QFile::exists(stuck) && QFile::exists(a + "DSCF0001_2.JPG"));
        QVERIFY(backend.messageIsError() && backend.message().contains(stuck));
        QCOMPARE(photos->photoCount(), 2);
        stuck.clear();
        backend.moveToTrash({a + "DSCF0001_2.RAF"});
        QTRY_COMPARE(window->property("page").toString(), "photos");
        QCOMPARE(names(), QStringList({"DSCF0003.RAF"}));
        QTest::qWait(100);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }

    void tipsOnlyComeFromThisComputer() {
        for (const char *address : {"http://127.0.0.1:8080", "127.0.0.1:8080/", "localhost:8080/v1/", " http://[::1]:8080 "})
            QVERIFY2(!Advisor::localServer(address).isEmpty(), address);
        QCOMPARE(Advisor::localServer("localhost:8080/v1/").toString(), "http://127.0.0.1:8080");
        for (const char *address : {"", "http://192.168.1.5:8080", "https://example.org", "http://localhost.example.org:8080",
                                    "http://127.0.0.1@example.org", "http://127.0.0.1.example.org", "file:///etc", "http://0.0.0.0:8080"})
            QVERIFY2(Advisor::localServer(address).isEmpty(), address);
        // Picks that aren't there, come twice or are too many are left out.
        const QList<Slot> recipes{Slot{}, Slot{}, Slot{}};
        const auto answer = [](const QByteArray &content) {
            return QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", QJsonObject{{"content", QString::fromUtf8(content)}}}}}}}).toJson();
        };
        const auto picks = Advisor::picksFrom(answer(R"({"picks":[{"number":3,"why":" a\nb "},{"number":3,"why":"x"},{"number":0},{"number":9},{"number":1,"why":7}]})"), recipes);
        QCOMPARE(picks.size(), 2);
        QCOMPARE(picks[0].index, 2);
        QCOMPARE(picks[0].why, "a b");
        QCOMPARE(picks[1].index, 0);
        QVERIFY(Advisor::picksFrom(answer("sure! here"), recipes).isEmpty());
        QVERIFY(Advisor::picksFrom("<html>", recipes).isEmpty());
    }

    void windowSuggestsRecipesWhenAsked() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath(), raf = root + "/trip/DSCF0001.RAF";
        QDir().mkpath(root + "/trip");
        QVERIFY(write(raf, "one"));
        QJsonArray recipes;
        for (int i = 1; i <= 6; ++i)
            recipes << QJsonObject{{"slot", i}, {"name", QString("LOOK %1").arg(i)}, {"values", QJsonObject{{"D192", i}, {"D190", 100}}}};
        QVERIFY(write(root + "/recipes.json", QJsonDocument(recipes).toJson()));
        // A model that always likes the last ones best.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray asked;
        int requests = 0;
        bool broken = false;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            QTcpSocket *socket = server.nextPendingConnection();
            auto got = std::make_shared<QByteArray>();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, got] {
                *got += socket->readAll();
                const qsizetype head = got->indexOf("\r\n\r\n");
                static const QRegularExpression length("content-length: (\\d+)", QRegularExpression::CaseInsensitiveOption);
                if (head < 0 || got->size() < head + 4 + length.match(QString::fromLatin1(got->left(head))).captured(1).toLongLong())
                    return;
                ++requests;
                QByteArray body = R"({"data":[{"id":"tiny"}]})";
                if (got->startsWith("POST")) {
                    asked = got->mid(head + 4);
                    const QByteArray content = R"({\"photo\":\"a\",\"picks\":[{\"number\":6,\"why\":\"Soft light\"},{\"number\":5,\"why\":\"<b>Calm</b>\"},{\"number\":4,\"why\":\"c\"},{\"number\":3,\"why\":\"d\"}]})";
                    body = broken ? QByteArray("{}") : R"({"choices":[{"message":{"content":")" + content + R"("}}]})";
                }
                got->clear();
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QVERIFY(backend.addFolder(root + "/trip"));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->resize(1200, 800);
        backend.settings()->setTipsServer(QString("http://127.0.0.1:%1").arg(server.serverPort()));
        window->setProperty("page", "photos");
        QVERIFY(QMetaObject::invokeMethod(window, "openFour", Q_ARG(QVariant, raf)));
        QImage shot(900, 600, QImage::Format_RGB32);
        shot.fill(Qt::darkCyan);
        QVERIFY(shot.save(root + "/shot.jpg"));
        backend.four()->setShot(QUrl::fromLocalFile(root + "/shot.jpg").toString());

        // Off, there is no button, and nothing is ever asked.
        auto *button = item(window->contentItem(), "suggestButton");
        QVERIFY(button && !button->isVisible());
        backend.suggestFour();
        QTest::qWait(100);
        QCOMPARE(requests, 0);

        backend.settings()->setTips(true);
        QTRY_VERIFY(button->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene({button->width() / 2, button->height() / 2}).toPoint());
        QVERIFY(backend.suggesting());
        QTRY_VERIFY(!backend.suggesting());
        QVERIFY2(backend.message().isEmpty(), qPrintable(backend.message()));
        QCOMPARE(backend.four()->cells()[0].toMap()["name"].toString(), "LOOK 6");
        QCOMPARE(backend.four()->cells()[0].toMap()["why"].toString(), "Soft light");
        QCOMPARE(backend.four()->cells()[3].toMap()["name"].toString(), "LOOK 3");
        const QJsonObject question = QJsonDocument::fromJson(asked).object();
        QCOMPARE(question["model"].toString(), "tiny");
        const QJsonArray content = question["messages"][0]["content"].toArray();
        QVERIFY(content[0]["text"].toString().contains("6. LOOK 6: Monochrome"));
        const QImage sent = QImage::fromData(QByteArray::fromBase64(content[1]["image_url"]["url"].toString().section(',', 1).toLatin1()));
        QCOMPARE(sent.size(), QSize(768, 512));  // no larger than it has to be

        // Nonsense is said to be, and what's there stays.
        broken = true;
        backend.suggestFour();
        QTRY_VERIFY(!backend.suggesting());
        QVERIFY(backend.messageIsError());
        QCOMPARE(backend.four()->cells()[0].toMap()["name"].toString(), "LOOK 6");
        // Leaving the page stops it.
        backend.suggestFour();
        window->setProperty("page", "photos");
        QVERIFY(!backend.suggesting());
        QTest::qWait(150);
        // And another address is never asked.
        requests = 0;
        backend.settings()->setTipsServer("http://192.168.1.5:8080");
        QVERIFY(QMetaObject::invokeMethod(window, "openFour", Q_ARG(QVariant, raf)));
        backend.suggestFour();
        QVERIFY(!backend.suggesting() && backend.messageIsError());
    }

    void startingAgainAsksTheOneThatRuns() {
        QTemporaryDir dir;
        const QString socket = dir.path() + "/filmdial.socket";
        SingleWindow first(socket);
        QVERIFY(!first.passOn({}, {}));  // nobody there yet
        QVERIFY(first.listen());
        QSignalSpy asked(&first, &SingleWindow::asked);
        // Another program, so another thread here: it waits for the answer.
        const auto start = [&](const QString &file) {
            bool passed = false;
            std::unique_ptr<QThread> other(QThread::create([&] { passed = SingleWindow(socket).passOn(file, "token"); }));
            other->start();
            if (!QTest::qWaitFor([&] { return other->isFinished(); }))
                other->wait();
            return passed;
        };
        QVERIFY(start("/photos/DSCF0001.RAF"));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked[0], QVariantList({"/photos/DSCF0001.RAF", "token"}));
        QVERIFY(start({}));
        QCOMPARE(asked.size(), 2);
        // One that hangs isn't waited for forever, and one that crashed
        // leaves its socket behind.
        SingleWindow late(socket);
        QVERIFY(!late.passOn({}, {}, 200));
        QVERIFY(late.listen());
        QSignalSpy lateAsked(&late, &SingleWindow::asked);
        QVERIFY(start({}));
        QCOMPARE(lateAsked.size(), 1);
    }

    void windowClosedDuringAnImportComesBack() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        const auto cleanup = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath(), card = root + "/media/CARD/DCIM/100_FUJI/";
        QVERIFY(QDir().mkpath(card));
        for (const char *name : {"DSCF0001.RAF", "DSCF0002.RAF", "DSCF0003.RAF"})
            QVERIFY(write(card + name, name));
        QVERIFY(write(root + "/settings.json", "{\"auto_import\": false}"));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QStringList said;
        backend.setNotifier([&](const QString &title, const QString &body) { said << title + ": " + body; });
        QTRY_COMPARE(backend.newCount(), 3);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));

        // Nothing going on: closing says nothing.
        QVERIFY(window->close());
        QVERIFY(said.isEmpty());
        window->show();

        // Closed on the way, it says so, and again when it's done.
        backend.importNew();
        QVERIFY(backend.importing());
        QVERIFY(window->close());
        QCOMPARE(said.size(), 1);
        QVERIFY2(said[0].startsWith("Still importing photos"), qPrintable(said[0]));
        QTRY_VERIFY(!backend.importing());
        QCOMPARE(said.size(), 2);
        QCOMPARE(said[1], QString("Import finished: 3 photos were copied."));

        // With the window back, it's all in there.
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY(write(card + "DSCF0004.RAF", "4"));
        backend.importNew();
        QTRY_VERIFY(!backend.importing());
        QVERIFY(QFileInfo::exists(root + "/library"));
        QCOMPARE(said.size(), 2);
    }

    void cropFramesStayInsideThePhoto() {
        Cropper crop;
        crop.open("/x/DSCF0001_GOLD.jpg", "/x/DSCF0001_GOLD.jpg", {6240, 4160});
        QVERIFY(!crop.cropped());
        QCOMPARE(crop.size(), QSize(6240, 4160));
        // Turned, the largest frame touches the edges and goes no further.
        for (const double angle : {-15.0, -3.3, 0.1, 7.0, 15.0})
            for (const double ratio : {1.5, 1.0, 0.8, 16 / 9.0, 9 / 16.0}) {
                const QRectF frame = Crop::largest(1.5, angle, ratio);
                QVERIFY(Crop::holds(1.5, angle, frame));
                QVERIFY(!Crop::holds(1.5, angle, QRectF(frame.x() * 1.001, frame.y() * 1.001, frame.width() * 1.001, frame.height() * 1.001)));
                QVERIFY(std::abs(frame.width() / frame.height() - ratio) < 1e-9);
            }
        crop.setAngle(5);
        QVERIFY(crop.cropped());
        QVERIFY(crop.size().width() < 6240);
        crop.setAngle(0);  // back to all of it
        QCOMPARE(crop.size(), QSize(6240, 4160));
        crop.setAngle(99);
        QCOMPARE(crop.angle(), Cropper::kMaxAngle);
        crop.reset();
        crop.setRatio("5:4");
        QCOMPARE(crop.size(), QSize(5200, 4160));
        crop.turn();
        QCOMPARE(crop.size(), QSize(3328, 4160));
        // Whatever the mouse does, the frame stays in and keeps its shape.
        crop.setAngle(4);
        auto *random = QRandomGenerator::global();
        for (int i = 0; i < 500; ++i) {
            const double x = random->generateDouble() * 2 - 1, y = random->generateDouble() * 2 - 1;
            if (i % 3 == 0)
                crop.moveTo(x, y);
            else
                crop.drag(i % 2 ? 1 : -1, i % 5 > 2 ? 1 : -1, x, y);
            QVERIFY(Crop::holds(1.5, 4, crop.frame()));
            QVERIFY2(std::abs(crop.frame().width() / crop.frame().height() - 0.8) < 1e-6, qPrintable(QString::number(i)));
        }
        QVERIFY(!crop.setCustom(0, 5) && !crop.setCustom(100, 1) && !crop.setCustom(-3, 2));
        QCOMPARE(crop.ratio(), QString("5:4"));
        QVERIFY(crop.setCustom(1080, 1350) && crop.custom() && crop.upright());
        QVERIFY(Crop::holds(1.5, 4, crop.frame()));
        crop.setRatio("free");
        for (int i = 0; i < 500; ++i) {
            crop.drag(random->bounded(3) - 1, random->bounded(3) - 1, random->generateDouble() * 2 - 1, random->generateDouble() * 2 - 1);
            QVERIFY(Crop::holds(1.5, 4, crop.frame()));
            QVERIFY(crop.frame().width() > 0.01 && crop.frame().height() > 0.01);
        }
        // The next version of the photo gets the same frame, another photo's
        // shape doesn't.
        const QString kept = crop.kept();
        const QRectF frame = crop.frame();
        crop.open("/x/DSCF0001.RAF", "/x/p.jpg", {4416, 2944});
        crop.bringBack(kept);
        QCOMPARE(crop.angle(), 4.0);
        QVERIFY(std::abs(crop.frame().x() - frame.x()) < 0.001 && std::abs(crop.frame().width() - frame.width()) < 0.001);
        crop.open("/x/DSCF0002.RAF", "/x/p.jpg", {4160, 6240});
        crop.bringBack(kept);
        QVERIFY(!crop.cropped());
        crop.bringBack("nonsense");
        QVERIFY(!crop.cropped());
    }

    void croppingKeepsPixelsAndDetails() {
        QImage photo(300, 200, QImage::Format_RGB32);
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 300; ++x)
                photo.setPixel(x, y, qRgb(x % 256, y, (x * y) % 256));
        // Not turned: the very same pixels.
        QCOMPARE(Crop::cut(photo, 0, {-50 / 300.0, -40 / 300.0, 100 / 300.0, 80 / 300.0}), photo.copy(100, 60, 100, 80));
        // Turned clockwise: a dot right of the middle goes down.
        QImage dot(301, 201, QImage::Format_RGB32);
        dot.fill(Qt::black);
        for (int y = 98; y <= 102; ++y)
            for (int x = 248; x <= 252; ++x)
                dot.setPixel(x, y, qRgb(255, 255, 255));
        const QImage turned = Crop::cut(dot, 10, Crop::largest(301 / 201.0, 10, 1.2));
        const double a = qDegreesToRadians(10.0);
        QVERIFY(qRed(turned.pixel(int(turned.width() / 2.0 + 100 * std::cos(a)), int(turned.height() / 2.0 + 100 * std::sin(a)))) > 200);
        // Nothing from outside the photo comes in, not even at the corners.
        QImage white(300, 200, QImage::Format_RGB32);
        white.fill(Qt::white);
        const QImage all = Crop::cut(white, -7, Crop::largest(1.5, -7, 1.5));
        for (const QPoint &p : {QPoint(0, 0), QPoint(all.width() - 1, 0), QPoint(0, all.height() - 1), QPoint(all.width() - 1, all.height() - 1)})
            QCOMPARE(all.pixel(p), qRgb(255, 255, 255));

        // The copy has the photo's details, lies upright and says its size.
        QTemporaryDir dir;
        const QString shot = dir.path() + "/DSCF0001_GOLD.jpg";
        QVERIFY(photo.save(shot, "jpg", 95));
        QProcess tag;
        tag.start(Labeler::exiftool(), {"-q", "-overwrite_original", "-Model=X-S10", "-DateTimeOriginal=2026:12:20 10:11:12", "-Orientation#=6", shot});
        QVERIFY(tag.waitForFinished() && tag.exitCode() == 0);
        QFile original(shot);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray before = original.readAll();
        QString error;
        // Held upright, so its width is 200.
        const QString made = Crop::save(shot, shot, shot, 0, {-0.25, -0.25, 0.5, 0.5}, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(made, dir.path() + "/DSCF0001_GOLD_crop.jpg");
        QImageReader reader(made);
        QCOMPARE(reader.size(), QSize(100, 100));
        QCOMPARE(reader.transformation(), QImageIOHandler::TransformationNone);
        tag.start(Labeler::exiftool(), {"-s3", "-Model", "-DateTimeOriginal", "-ExifImageWidth", made});
        QVERIFY(tag.waitForFinished());
        QCOMPARE(tag.readAllStandardOutput().simplified(), QByteArray("X-S10 2026:12:20 10:11:12 100"));
        // Never over another, and a crop of a crop is still called that.
        QCOMPARE(Crop::save(made, made, made, 0, {-0.25, -0.25, 0.5, 0.5}, &error), dir.path() + "/DSCF0001_GOLD_crop_2.jpg");
        original.seek(0);
        QCOMPARE(original.readAll(), before);
        QVERIFY(Crop::isCrop(made) && !Crop::isCrop(shot) && !Crop::isCrop("/x/DSCF1_cropped.jpg"));
        QVERIFY(Crop::save(shot, "/x/a\nb.jpg", shot, 0, {-0.25, -0.25, 0.5, 0.5}, &error).isEmpty());
        QVERIFY(Crop::save(shot, shot, dir.path() + "/nowhere/DSCF0001.jpg", 0, {-0.25, -0.25, 0.5, 0.5}, &error).isEmpty());
    }

    void windowCropsACopy() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        const auto cleanup = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath(), day = root + "/library/2026-12-20/";
        QVERIFY(QDir().mkpath(day));
        QVERIFY(write(day + "DSCF0001.RAF", "raw"));
        const QString example = qEnvironmentVariable("CROP_EXAMPLE");
        QImage photo(1500, 1000, QImage::Format_RGB32);
        photo.fill(QColor("#6a8caf"));
        for (const char *recipe : {"GOLD", "TEAL"})
            QVERIFY(example.isEmpty() ? photo.save(day + "DSCF0001_" + recipe + ".jpg", "jpg") : QFile::copy(example, day + "DSCF0001_" + recipe + ".jpg"));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        backend.setViewing(day + "DSCF0001.RAF");
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->resize(1240, 800);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        const auto find = [&](const char *name) { return item(window->contentItem(), name); };
        const auto click = [&](const char *name) {
            auto *i = find(name);
            QTest::mouseClick(window, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
        };
        const auto look = [&](const QString &name) {
            if (!qEnvironmentVariableIsSet("CROP_LOOK"))
                return;
            QTest::qWait(900);
            window->grabWindow().save(qEnvironmentVariable("CROP_LOOK") + "/" + name + ".png");
        };
        QCOMPARE(backend.versions().size(), 3);
        QObject *viewer = find("viewer");
        // As shot there is no picture of this RAF, so nothing to crop.
        QCOMPARE(window->property("page").toString(), QString("viewer"));
        QVERIFY(!find("cropButton")->isEnabled());
        viewer->setProperty("current", 1);
        look("viewer");
        click("cropButton");
        QCOMPARE(window->property("page").toString(), QString("crop"));
        QVERIFY(!find("cropSave")->isEnabled());
        look("whole");

        // A corner dragged in, then the whole frame moved.
        Cropper *crop = backend.crop();
        auto *stage = find("cropStage");
        // The page is laid out with the next frame.
        QTRY_VERIFY(stage->width() > 800 && stage->height() > 400);
        QVERIFY(QTest::qWaitFor([&, last = QSizeF()]() mutable { return stage->size() == std::exchange(last, stage->size()); }));
        const double unit = stage->property("unit").toDouble();
        const auto at = [&](double x, double y) {
            return stage->mapToScene({stage->width() / 2 + x * unit, stage->height() / 2 + y * unit}).toPoint();
        };
        const auto pull = [&](QPoint from, QPoint to) {
            QTest::mousePress(window, Qt::LeftButton, {}, from);
            QTest::mouseMove(window, (from + to) / 2);
            QTest::mouseMove(window, to);
            QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        };
        pull(at(0.5, 1 / 3.0), at(0.1, 0.2));
        QVERIFY2(std::abs(crop->frame().right() - 0.3) < 0.01, qPrintable(QString::number(crop->frame().right())));
        QVERIFY(std::abs(crop->frame().width() / crop->frame().height() - 1.5) < 1e-6);
        const double wide = crop->frame().width();
        pull(at(-0.1, 0), at(0.9, 0));
        QVERIFY(std::abs(crop->frame().right() - 0.5) < 1e-6);
        QVERIFY(std::abs(crop->frame().width() - wide) < 1e-6);
        // The arrows straighten, X turns the frame, 0 starts afresh.
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(crop->angle(), 0.2);
        QCOMPARE(find("cropAngle")->property("text").toString(), "+" + QLocale().toString(0.2, 'f', 1) + QChar(0xb0));
        QTest::keyClick(window, Qt::Key_X);
        QVERIFY(crop->frame().height() > crop->frame().width());
        QTest::keyClick(window, Qt::Key_0);
        QVERIFY(!crop->cropped());
        // The shapes beside it, and one of one's own.
        click("shape:65:24");
        QCOMPARE(crop->ratio(), QString("65:24"));
        QVERIFY(std::abs(crop->frame().width() / crop->frame().height() - 65 / 24.0) < 1e-6);
        look("panel");
        click("ownWidth");
        for (const char key : {'1', '0', '8', '0'})
            QTest::keyClick(window, key);
        QCOMPARE(crop->ratio(), QString("65:24"));  // half of it is nothing yet
        click("ownHeight");
        for (const char key : {'1', '3', '5', '0'})
            QTest::keyClick(window, key);
        QCOMPARE(crop->ratio(), QString("1350:1080"));
        QVERIFY(std::abs(crop->frame().width() / crop->frame().height() - 0.8) < 1e-6);
        look("own");
        click("panelTurn");
        QVERIFY(crop->frame().width() > crop->frame().height());
        QCOMPARE(find("ownWidth")->property("text").toString(), QString("1350"));
        click("shape:1:1");
        QCOMPARE(find("ownWidth")->property("text").toString(), QString());
        QCOMPARE(crop->frame().width(), crop->frame().height());
        QTest::keyClick(window, Qt::Key_0);
        QVERIFY(!crop->cropped());
        crop->setRatio("5:4");
        crop->setAngle(-3.5);
        crop->moveTo(-0.05, 0);
        look("straightened");
        const QRectF frame = crop->frame();
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(backend.cropping());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.cropping(), 20000);
        QVERIFY2(!backend.messageIsError(), qPrintable(backend.message()));
        const QString made = day + "DSCF0001_GOLD_crop.jpg";
        QVERIFY(QFileInfo::exists(made));
        // It comes into view, marked, and isn't laid over the whole photo.
        QCOMPARE(window->property("page").toString(), QString("viewer"));
        QCOMPARE(backend.versions().size(), 4);
        QCOMPARE(viewer->property("shown").toMap().value("path").toString(), made);
        QVERIFY(viewer->property("shown").toMap().value("cropped").toBool());
        QVERIFY(!find("compareButton")->isEnabled());
        look("cropped");

        // The other recipe's version starts with the same frame.
        for (int i = 0; i < 4; ++i)
            if (backend.versions()[i].toMap().value("path").toString().endsWith("_TEAL.jpg"))
                viewer->setProperty("current", i);
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(window->property("page").toString(), QString("crop"));
        QCOMPARE(crop->angle(), -3.5);
        QCOMPARE(crop->ratio(), QString("5:4"));
        QVERIFY(std::abs(crop->frame().x() - frame.x()) < 0.001);
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(window->property("page").toString(), QString("viewer"));
        for (const int width : {640, 860}) {
            window->resize(width, 560);
            window->setProperty("page", "crop");
            look(QString("narrow_%1").arg(width));
            QTRY_VERIFY(find("cropSave")->mapToScene({find("cropSave")->width(), 0}).x() <= width);
            window->setProperty("page", "viewer");
            look(QString("viewer_%1").arg(width));
            QTRY_VERIFY(find("convertButton")->mapToScene({find("convertButton")->width(), 0}).x() <= width);
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    // Trying recipes on a photo and coming back finds the page as it was left.
    void windowComesBackToTheSamePhotos() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        QVERIFY(QDir().mkpath(root + "/trip"));
        for (int i = 0; i < 150; ++i)
            QVERIFY(write(QString("%1/trip/DSCF%2.RAF").arg(root).arg(i, 4, 10, QChar('0')), "raw"));
        // Folders are read as in the app, off the GUI thread.
        Backend::Paths paths{{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                             root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"};
        paths.background = true;
        Backend backend(paths);
        QVERIFY(backend.addFolder(root + "/trip"));
        QTRY_VERIFY(!backend.reading());
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->setProperty("page", "photos");
        QVERIFY(QMetaObject::invokeMethod(window, "openPlace", Q_ARG(QVariant, root + "/trip")));
        QTRY_VERIFY(!backend.reading() && backend.photos()->photoCount() == 150);
        auto *rows = item(window->contentItem(), "rows");
        QVERIFY(rows);
        const auto y = [&] { return rows->property("contentY").toReal() - rows->property("originY").toReal(); };
        const auto there = [&](const QString &raf) {
            QMetaObject::invokeMethod(window, "tryOn", Q_ARG(QVariant, raf));
            QTest::qWait(200);
            QVERIFY(window->property("page").toString() != "photos");
            QCOMPARE(backend.previewRaw(), raf);
            QVERIFY(backend.rawIndex() >= 0);  // and the strip has it
            window->setProperty("page", "photos");
            QTest::qWait(200);
        };
        QTest::qWait(150);
        rows->setProperty("contentY", 1500 + rows->property("originY").toReal());
        QTest::qWait(150);
        const qreal left = y();
        QVERIFY(left > 1000);
        there(root + "/trip/DSCF0070.RAF");
        QCOMPARE(y(), left);
        // From the starred ones, those are still shown.
        backend.toggleStars({root + "/trip/DSCF0003.RAF", root + "/trip/DSCF0070.RAF"});
        QMetaObject::invokeMethod(window, "showStarred");
        QCOMPARE(backend.photos()->photoCount(), 2);
        there(root + "/trip/DSCF0003.RAF");
        QCOMPARE(backend.photos()->photoCount(), 2);
        QCOMPARE(backend.raws()->count(), 150);
        QCoreApplication::removeTranslator(&translator);
    }

    void windowKeepsPhotosInView() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        const auto fill = [&](const QString &folder, int from, int count) {
            QDir().mkpath(root + "/" + folder);
            for (int i = from; i < from + count; ++i)
                if (!write(QString("%1/%2/DSCF%3.RAF").arg(root, folder).arg(i, 4, 10, QChar('0')), "raw"))
                    return false;
            return true;
        };
        QVERIFY(fill("library/2026-12-18", 0, 90) && fill("library/2026-12-19", 100, 90) && fill("library/2026-12-20", 200, 40) && fill("trip", 0, 120));
        Backend backend({{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json", root + "/previews",
                         root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        QVERIFY(backend.addFolder(root + "/trip"));
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->setProperty("page", "photos");
        auto *rows = item(window->contentItem(), "rows");
        QVERIFY(rows);
        const auto y = [&] { return rows->property("contentY").toReal() - rows->property("originY").toReal(); };
        const auto open = [&](const QString &place) {
            QVERIFY(QMetaObject::invokeMethod(window, "openPlace", Q_ARG(QVariant, place)));
            QTest::qWait(150);
        };
        const auto scroll = [&](qreal to) {
            rows->setProperty("contentY", to + rows->property("originY").toReal());
            QTest::qWait(150);
        };
        // The first photo in view, as the model has it.
        const auto top = [&] {
            int row = -1;
            QMetaObject::invokeMethod(rows, "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, 50), Q_ARG(qreal, rows->property("contentY").toReal() + 20));
            return row;
        };
        // Photos come in above; the same ones stay in view.
        open(root + "/library");
        QCOMPARE(y(), 0);
        scroll(3000);
        const QString seen = backend.photos()->photoFrom(top());
        QVERIFY(!seen.isEmpty());
        for (int i = 0; i < 12; ++i) {
            QVERIFY(fill("library/2026-12-20", 300 + i, 1));
            emit backend.imported(QString("%1/library/2026-12-20/DSCF0%2.RAF").arg(root).arg(300 + i));
            QTest::qWait(20);
        }
        QTest::qWait(150);
        QVERIFY2(qAbs(backend.photos()->rowOf(seen) - top()) <= 1, qPrintable(QString("%1 %2").arg(backend.photos()->rowOf(seen)).arg(top())));
        // Another folder starts at its top, wherever this one was.
        for (int round = 0; round < 2; ++round) {
            open(root + "/trip");
            QCOMPARE(y(), 0);
            scroll(1500);
            open(root + "/library");
            QCOMPARE(y(), 0);
            scroll(3000);
        }
        // At the top, a new one is seen.
        scroll(0);
        QVERIFY(fill("library/2026-12-20", 400, 1));
        emit backend.imported(root + "/library/2026-12-20/DSCF0400.RAF");
        QTest::qWait(100);
        QCOMPARE(y(), 0);
        warnings.removeIf([](const QString &w) { return w.contains("Error decoding"); });
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void readsAShiftOfMinusOne() {
        // The camera keeps it as 65535, which means Auto for the dynamic range.
        const Recipe r = Recipe::fromSlot({{0xD190, 0xFFFF}, {0xD192, 17}, {0xD19A, 2}, {0xD19B, 0xFFFF}});
        QCOMPARE(r.values.value(0xD19B), -1);
        QCOMPARE(r.values.value(0xD190), 0xFFFF);
        QVERIFY(Recipe::fromExif(QJsonObject{{"FilmMode", 0x800}, {"WhiteBalanceFineTune", "40 -20"}}).sameLook(r));
    }

    void keepsSmallCopiesOfPhotos() {
        QTemporaryDir dir;
        const QString photo = dir.filePath("photo.jpg"), cache = dir.filePath("small");
        QImage large(1300, 1000, QImage::Format_RGB32);
        large.fill(Qt::red);
        QVERIFY(large.save(photo, "JPG"));
        QCOMPARE(SmallPictures::read(cache, photo, 260).size(), QSize(260, 200));
        const QString copy = SmallPictures::copyFor(cache, photo);
        QCOMPARE(QImage(copy).width(), SmallPictures::kWidth);
        QCOMPARE(QFileInfo(copy).lastModified(), QFileInfo(photo).lastModified());
        // The copy is what's read from then on, until the photo changes.
        QImage marked(520, 400, QImage::Format_RGB32);
        marked.fill(Qt::blue);
        const QDateTime then = QFileInfo(photo).lastModified();
        const auto stamp = [](const QString &path, const QDateTime &time) {
            QFile file(path);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(time, QFileDevice::FileModificationTime);
        };
        QVERIFY(marked.save(copy, "JPG") && stamp(copy, then));
        QVERIFY(SmallPictures::read(cache, photo, 260).pixelColor(100, 100).blue() > 200);
        QVERIFY(stamp(photo, then.addSecs(5)));
        QVERIFY(SmallPictures::read(cache, photo, 260).pixelColor(100, 100).red() > 200);
        // Larger than a copy is, the photo itself is read.
        QCOMPARE(SmallPictures::read(cache, photo, 1200).width(), 1200);
        QVERIFY(SmallPictures::read(cache, dir.filePath("none.jpg"), 260).isNull());
    }

    // Held upright, the camera saves the photo lying down with a note to turn it.
    void showsUprightPhotosUpright() {
        QTemporaryDir dir;
        const QString photo = dir.filePath("DSCF0001.JPG"), cache = dir.filePath("small");
        // Turned to the left, as saved: what belongs on top, red, is on the right.
        QImage lying(1500, 1000, QImage::Format_RGB32);
        lying.fill(Qt::blue);
        for (int y = 0; y < 1000; ++y)
            for (int x = 1200; x < 1500; ++x)
                lying.setPixelColor(x, y, Qt::red);
        QImageWriter writer(photo, "JPG");
        writer.setTransformation(QImageIOHandler::TransformationRotate270);
        QVERIFY(writer.write(lying));
        for (int i = 0; i < 2; ++i) {  // made, then from the copy
            const QImage small = SmallPictures::read(cache, photo, 200);
            QCOMPARE(small.size(), QSize(200, 300));
            QVERIFY(small.pixelColor(100, 20).red() > 200 && small.pixelColor(100, 280).blue() > 200);
        }
        QCOMPARE(SmallPictures::read(cache, photo, 800).size(), QSize(800, 1200));
        // The viewer lays it out standing too.
        Backend backend({{dir.filePath("media")}, dir.filePath("library"), dir.filePath("sysfs"), false, dir.filePath("slots.json"),
                         dir.filePath("previews"), dir.filePath("backups"), dir.filePath("folders.json"), dir.filePath("live"),
                         dir.filePath("recipes.json")});
        backend.setViewing(photo);
        const QVariantMap first = backend.versions().first().toMap();
        QCOMPARE(QSize(first.value("width").toInt(), first.value("height").toInt()), QSize(1000, 1500));
    }

    void startsWithTheCollection() {
        QTemporaryDir dir;
        const auto make = [&](const QString &recipes) {
            Backend::Paths paths{{dir.filePath("media")}, dir.filePath("library"), dir.filePath("sysfs"), false, dir.filePath("slots.json"),
                                 dir.filePath("previews"), dir.filePath("backups"), dir.filePath("folders.json"), dir.filePath("live"),
                                 dir.filePath(recipes)};
            paths.collection = ":/collection.json";
            return std::make_unique<Backend>(paths);
        };
        const QList<Slot> collection = Recipes::loadSlots(":/collection.json");
        QVERIFY(collection.size() >= 31);
        QSet<int> numbers;
        QSet<QString> names;
        for (const Slot &s : collection) {
            numbers << s.number;
            names << s.name;
            QVERIFY2(!s.maker.isEmpty() && s.example.isEmpty(), qPrintable(s.name));
            // It's whole: a film, and every other setting that goes with it.
            for (quint16 code : RecipeFields::writeOrder())
                if (RecipeFields::applies(code, s.recipe.values))
                    QVERIFY2(s.recipe.values.contains(code), qPrintable(s.name + " has no " + RecipeFields::label(code)));
        }
        QCOMPARE(numbers.size(), collection.size());
        QCOMPARE(names.size(), collection.size());
        {
            auto backend = make("recipes.json");
            QCOMPARE(backend->savedCards().size(), collection.size());
            QVERIFY(backend->deleteRecipe());
        }
        // It's the user's from then on: what was deleted stays away.
        QCOMPARE(make("recipes.json")->savedCards().size(), collection.size() - 1);
        QVERIFY(write(dir.filePath("empty.json"), "[]"));
        QCOMPARE(make("empty.json")->savedCards().size(), 0);
    }

    // A made-up file name can't pass an option to exiftool, or leave the library.
    void trustsNoFileName() {
        QTemporaryDir dir;
        const QString root = QFileInfo(dir.path()).canonicalFilePath(), proof = root + "/ran";
        const QString good = root + "/DSCF0001.RAF";
        // exiftool runs what comes after -if.
        const QString bad = root + "/a\n-if\nopen(F,'>ran')\nb.RAF";
        const QString here = QDir::currentPath();
        const auto restore = qScopeGuard([&] { QDir::setCurrent(here); });
        QVERIFY(QDir::setCurrent(root));
        QVERIFY(write(good, "raw") && write(bad, "raw"));
        QVERIFY(Labeler::canRead(good) && !Labeler::canRead(bad) && !Labeler::canRead(root + "/a\rb.RAF") && !Labeler::canRead("-ver"));
        const QString other = root + "/x\n" + good;
        Labeler labeler(dir.filePath("labels.json"));
        labeler.label({{bad}, {other}, {good}});
        Thumbnailer thumbs(dir.filePath("previews"));
        thumbs.make({bad, other, good});
        thumbs.makeFirst({bad});
        QTRY_VERIFY_WITH_TIMEOUT(!labeler.working(), 20000);
        QTest::qWait(1000);
        QVERIFY(!QFile::exists(proof));
        const QDateTime taken(QDate(2026, 12, 20), QTime(12, 0));
        const QString library = "/photos/library";
        for (const char *name : {"DSCF0001.JPG", "../../DSCF0001.JPG", "/etc/DSCF0001.JPG"})
            QCOMPARE(Importer::destinationFor({{}, name, 1, taken}, library), library + "/2026-12-20/DSCF0001.JPG");
    }

    // How a command goes to the camera, and the code read back from its answer.
    void ptpContainers() {
        const QByteArray command = PtpLink::container(PtpLink::kCommand, 0x1016, 7, {0xD18C});
        QCOMPARE(command.toHex(), QByteArray("100000000100161007000000" "8cd10000"));
        // With data, the length counts it though it follows separately.
        QCOMPARE(PtpLink::container(PtpLink::kData, 0x1016, 7, {}, "ab").toHex(), QByteArray("0e0000000200161007000000" "6162"));
        QCOMPARE(PtpLink::responseCode(PtpLink::container(PtpLink::kResponse, 0x2001, 9, {})), quint16(0x2001));
        QCOMPARE(PtpLink::responseCode(PtpLink::container(PtpLink::kResponse, 0x200A, 9, {1, 2})), quint16(0x200A));
        QCOMPARE(PtpLink::responseCode(command), quint16(0));
        QCOMPARE(PtpLink::responseCode({}), quint16(0));
    }

    // Which mode the camera is in, from a stand-in for sysfs.
    void readsTheCamerasMode() {
        QTemporaryDir dir;
        QCOMPARE(DeviceWatcher::fujiCameraMode(dir.path()), DeviceWatcher::CameraMode::None);
        QVERIFY(QDir(dir.path()).mkpath("4-1/4-1:1.0"));
        for (const auto &[name, value] : {std::pair{"idVendor", "04cb"}, {"busnum", "4"}, {"devnum", "12"}, {"4-1:1.0/bInterfaceClass", "06"}})
            QVERIFY(write(dir.path() + "/4-1/" + name, QByteArray(value) + "\n"));
        QCOMPARE(DeviceWatcher::fujiCameraMode(dir.path()), DeviceWatcher::CameraMode::Ptp);
        QCOMPARE(DeviceWatcher::fujiDevice(dir.path()), QString("4-12"));
        QVERIFY(write(dir.path() + "/4-1/4-1:1.0/bInterfaceClass", "08\n"));
        QCOMPARE(DeviceWatcher::fujiCameraMode(dir.path()), DeviceWatcher::CameraMode::CardReader);
    }

    void findsExiftoolOffThePath() {
        QTemporaryDir dir;
        const QByteArray path = qgetenv("PATH");
        const auto restore = qScopeGuard([&] { qputenv("PATH", path); });
        qputenv("PATH", dir.path().toUtf8());
        QCOMPARE(Labeler::exiftool({dir.path() + "/perl"}), QString("exiftool"));
        QVERIFY(QDir(dir.path()).mkpath("perl") && write(dir.path() + "/perl/exiftool", "#!/bin/sh\n"));
        QVERIFY(QFile::setPermissions(dir.path() + "/perl/exiftool", QFile::ReadOwner | QFile::ExeOwner));
        QCOMPARE(Labeler::exiftool({dir.path() + "/perl"}), dir.path() + "/perl/exiftool");
        // One on the PATH comes first.
        QVERIFY(QFile::copy(dir.path() + "/perl/exiftool", dir.path() + "/exiftool"));
        QCOMPARE(Labeler::exiftool({dir.path() + "/perl"}), dir.path() + "/exiftool");
    }

    // What exiftool read is kept: the next start reads only what changed.
    void readsAPhotoOnce() {
        QTemporaryDir dir;
        const QString calls = dir.filePath("calls"), tool = dir.filePath("bin/exiftool");
        QVERIFY(QDir(dir.path()).mkpath("bin"));
        QVERIFY(write(tool, "#!/bin/bash\necho >> '" + calls.toUtf8() + "'\nsep='['\nwhile read -r f; do\n"
                            "printf '%s{\"SourceFile\":\"%s\",\"FilmMode\":2048}' \"$sep\" \"$f\"; sep=','\ndone\necho ']'\n"));
        QVERIFY(QFile::setPermissions(tool, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", (dir.path() + "/bin:").toUtf8() + path);
        const auto back = qScopeGuard([&] { qputenv("PATH", path); });
        const QString one = dir.filePath("one.RAF"), two = dir.filePath("two.RAF");
        QVERIFY(write(one, "raw") && write(two, "raw"));
        const auto read = [&](const QList<Labeler::File> &files) {
            Labeler labeler(dir.filePath("cache/labels.json"));
            QStringList labels;
            connect(&labeler, &Labeler::labelled, this, [&](const QList<Labeler::Label> &some) {
                for (const auto &l : some)
                    labels << QFileInfo(l.path).fileName() + " " + l.label;
            });
            labeler.label(files);
            [&] { QTRY_COMPARE(labels.size(), files.size()); }();
            labels.sort();
            return labels;
        };
        const QStringList both{"one.RAF Classic Neg.", "two.RAF Classic Neg."};
        QCOMPARE(read({{one}, {two}}), both);
        QCOMPARE(lines(calls), 1);
        QCOMPARE(read({{one}, {two}}), both);
        QCOMPARE(lines(calls), 1);
        // A photo changed since is read again.
        QCOMPARE(read({{one}, {two, 12345}}), both);
        QCOMPARE(lines(calls), 2);
    }

    void showsARecipeWithThePhotoChosen() {
        QTemporaryDir dir;
        const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, 2}, {0xD195, 1}, {0xD199, 2}};
        QVERIFY(Recipes::saveSlots(dir.filePath("recipes.json"), {{1, "MARBLE", raw, Recipe::fromSlot(raw)}}));
        QVERIFY(QDir(dir.path()).mkpath("library/2026-12-20"));
        const QString day = dir.path() + "/library/2026-12-20/", first = day + "DSCF0001_MARBLE.jpg", second = day + "DSCF0002_MARBLE.jpg";
        for (const QString &name : {day + "DSCF0001.RAF", day + "DSCF0002.RAF", first, second})
            QVERIFY(write(name, "a photo"));
        QFile old(first);
        QVERIFY(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime));
        old.close();
        const Backend::Paths paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                                   dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                   dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        const auto picture = [](Backend &b) { return QUrl(b.savedCards().first().toMap().value("picture").toString()).toLocalFile(); };
        {
            Backend backend(paths);
            backend.setExample(first, true);  // no label yet: whose is it?
            QVERIFY(!backend.isExample(first));
            for (const QString &path : {first, second})
                backend.photos()->setLabel(path, "MARBLE", 2);
            QCOMPARE(backend.recipeOf(first), 0);
            backend.setExample(first, true);
            QCOMPARE(picture(backend), first);
            // Kept through an edit.
            backend.savedEditor()->setValue(0xD19F, 20);
            QVERIFY(backend.updateRecipe());
            QVERIFY(backend.isExample(first));
            // By now it looks like no recipe, and can still be taken off.
            backend.photos()->setLabel(first, "Velvia", 2, {"Color: 0"});
            backend.setExample(first, false);
            QVERIFY(!backend.isExample(first));
            backend.photos()->setLabel(first, "MARBLE", 2);
            backend.setExample(first, true);

            // Two of the same name: it goes to the one with its look.
            QMap<quint16, int> other = raw;
            other[0xD19F] = -40;
            QVERIFY(Recipes::saveSlots(dir.filePath("twins.json"), {{1, "MARBLE", other, Recipe::fromSlot(other)}, {2, "MARBLE", raw, Recipe::fromSlot(raw)}}));
            Backend::Paths twins = paths;
            twins.recipesPath = dir.filePath("twins.json");
            Backend two(twins);
            two.photos()->setLabel(first, "MARBLE", 2, RecipeFields::describe(Recipe::fromSlot(raw).values));
            QCOMPARE(two.recipeOf(first), 1);
        }
        Backend again(paths);
        QCOMPARE(picture(again), first);
        for (const QString &path : {first, second})
            again.photos()->setLabel(path, "MARBLE", 2);
        again.setExample(first, false);
        QCOMPARE(picture(again), second);
        // One that has gone gives way to the newest.
        again.setExample(first, true);
        QVERIFY(QFile::remove(first));
        QCOMPARE(QFileInfo::exists(first), false);
        again.toggleFavorite(0);
        QCOMPARE(picture(again), second);
    }

    void putsDamagedFilesAsideAndMissesAnUnpluggedLibrary() {
        QTemporaryDir dir;
        const auto paths = [&] {
            return Backend::Paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                                  dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                  dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        };
        for (const char *name : {"settings.json", "folders.json", "conversions.json"}) {
            QVERIFY(write(dir.filePath(name), "{\"library\": \"/x"));
            Backend backend(paths());
            QVERIFY2(backend.messageIsError() && backend.message().contains(QString(name) + ".unreadable"), qPrintable(backend.message()));
            QCOMPARE(read(dir.filePath(QString(name) + ".unreadable")), QByteArray("{\"library\": \"/x"));
        }
        // The disk of the folder chosen for imports has gone: no folder is
        // made in its place, and the card's photo waits.
        const QString disk = QFileInfo(dir.path()).canonicalFilePath() + "/disk";
        QVERIFY(QDir().mkpath(disk) && QDir(dir.path()).mkpath("media/CARD/DCIM/100_FUJI"));
        {
            Backend backend(paths());
            QVERIFY(backend.setLibrary(disk));
        }
        QVERIFY(QDir().rmdir(disk));
        QVERIFY(write(dir.path() + "/media/CARD/DCIM/100_FUJI/DSCF0001.RAF", "raw"));
        Backend backend(paths());
        QTRY_COMPARE(backend.newCount(), 1);
        backend.importNew();
        QTRY_VERIFY(!backend.importing());
        QVERIFY2(backend.message().contains(disk), qPrintable(backend.message()));
        QVERIFY(!QFileInfo::exists(disk));
        QVERIFY(backend.openPlace(disk));
        QVERIFY(backend.placeMissing());
    }

    void convertsASelectionOneByOne() {
        QTemporaryDir dir;
        const QString day = dir.filePath("library/2026-12-20/");
        QVERIFY(QDir().mkpath(day));
        for (const char *name : {"DSCF0001", "DSCF0002", "DSCF0003"})
            QVERIFY(write(day + name + ".RAF", name));
        QVERIFY(write(day + "DSCF0001.JPG", "as shot"));
        QVERIFY(write(day + "DSCF0009.JPG", "no raw"));
        const QMap<quint16, int> classicNeg{{0xD192, 17}};
        QVERIFY(Recipes::saveSlots(dir.filePath("slots.json"), {{1, "DAYDREAM", classicNeg, Recipe::fromSlot(classicNeg)}}));
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                         dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                         dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});
        QStringList rendered;
        QString refuse;
        backend.setRenderer([&](const QByteArray &raf, const QMap<quint16, int> &, QByteArray *jpeg, QString *error) {
            QMetaObject::invokeMethod(this, [&] { rendered << raf; }, Qt::BlockingQueuedConnection);
            QThread::msleep(100);
            if (raf == refuse) {
                *error = "refused";
                return false;
            }
            *jpeg = "jpeg of " + raf;
            return true;
        });

        // A photo and its RAF are one conversion; one without a RAF is
        // skipped, and a refused one doesn't hold up the rest.
        refuse = "DSCF0002";
        const QStringList all{day + "DSCF0001.JPG", day + "DSCF0001.RAF", day + "DSCF0002.RAF", day + "DSCF0009.JPG",
                              day + "DSCF0003.RAF"};
        QCOMPARE(backend.rawsOf(all).size(), 3);
        backend.convertPhotos(all, 0);
        QCOMPARE(backend.convertTotal(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.converting(), 5000);
        QCOMPARE(rendered, QStringList({"DSCF0001", "DSCF0002", "DSCF0003"}));
        QCOMPARE(read(day + "DSCF0001_DAYDREAM.jpg"), QByteArray("jpeg of DSCF0001"));
        QVERIFY(!QFile::exists(day + "DSCF0002_DAYDREAM.jpg"));
        QVERIFY(QFile::exists(day + "DSCF0003_DAYDREAM.jpg"));
        QVERIFY(backend.messageIsError());
        QVERIFY2(backend.message().contains("DSCF0002.RAF: refused"), qPrintable(backend.message()));
        QVERIFY2(backend.message().contains("DSCF0009.JPG"), qPrintable(backend.message()));
        QCOMPARE(backend.convertTotal(), 0);

        // A folder that takes nothing ends it: another render won't help.
        rendered.clear();
        const QString shut = dir.filePath("shut");
        QVERIFY(QDir().mkpath(shut) && QFile::setPermissions(shut, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        backend.convertPhotos(all, 0, shut);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.converting(), 5000);
        QCOMPARE(rendered.size(), 1);
        QVERIFY(backend.messageIsError());
        QVERIFY(QFile::setPermissions(shut, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        rendered.clear();

        // Stop lets the photo being converted finish, and starts no other.
        refuse.clear();
        rendered.clear();
        backend.convertPhotos(all, 0);
        QTRY_COMPARE(rendered.size(), 1);
        backend.stopConverting();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.converting(), 5000);
        QCOMPARE(rendered.size(), 1);
        QVERIFY(QFile::exists(day + "DSCF0001_DAYDREAM_2.jpg"));
        QVERIFY(!backend.messageIsError());

        // Nothing with a RAF: it says so and starts nothing.
        backend.convertPhotos({day + "DSCF0009.JPG"}, 0);
        QVERIFY(!backend.converting());
        QVERIFY(backend.messageIsError());
    }

    void backendAddsFoldersAndExportsThroughThePicker() {
        QTemporaryDir dir, shoot, out;
        QVERIFY(write(shoot.filePath("DSCF0100.RAF"), "raw bytes"));
        QVERIFY(writeJpeg(shoot.filePath("DSCF0100_DAYDREAM.jpg")));
        FakePicker picker;
        const Backend::Paths paths{{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false,
                                   dir.path() + "/slots.json", dir.path() + "/previews", dir.path() + "/backups",
                                   dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"};
        {
            Backend backend(paths, nullptr, &picker);
            backend.chooseFolder();
            QCOMPARE(picker.asked, QList<FilePicker::Purpose>{FilePicker::AddToLibrary});
            emit picker.folderChosen(shoot.path(), FilePicker::AddToLibrary);
            QCOMPARE(backend.folders(), QStringList{QFileInfo(shoot.path()).canonicalFilePath()});
            // It opens, with its RAF; the conversion belongs to that.
            QCOMPARE(backend.place(), QFileInfo(shoot.path()).canonicalFilePath());
            QCOMPARE(backend.photos()->photoCount(), 1);
            // The library itself can't be added.
            QVERIFY(QDir().mkpath(paths.library));
            QVERIFY(!backend.addFolder(paths.library));

            backend.exportPhotos({shoot.filePath("DSCF0100_DAYDREAM.jpg")}, true, true);
            QCOMPARE(picker.asked.last(), FilePicker::ExportTo);
            emit picker.folderChosen(out.path(), FilePicker::ExportTo);
            QVERIFY(backend.exporting());
            QTRY_VERIFY_WITH_TIMEOUT(!backend.exporting(), 30000);
            QVERIFY2(!backend.messageIsError(), qPrintable(backend.message()));
            QCOMPARE(QDir(out.path()).entryList(QDir::Files), QStringList({"DSCF0100.RAF", "DSCF0100_DAYDREAM.jxl"}));
            // The originals are untouched.
            QCOMPARE(read(shoot.filePath("DSCF0100.RAF")), QByteArray("raw bytes"));
        }
        // The folder is remembered, and removing it keeps its files.
        Backend again(paths, nullptr, &picker);
        QCOMPARE(again.folders().size(), 1);
        again.removeFolder(again.folders().first());
        QCOMPARE(again.photos()->photoCount(), 0);
        QVERIFY(QFile::exists(shoot.filePath("DSCF0100.RAF")));
        Backend third(paths, nullptr, &picker);
        QVERIFY(third.folders().isEmpty());
    }

    void backendImportsANewCardByItself() {
        QTemporaryDir media, library;
        QVERIFY(QDir(media.path()).mkpath("X-S10/DCIM/100_FUJI"));
        for (const char *name : {"DSCF0001.JPG", "DSCF0001.RAF", "DSCF0002.JPG"})
            QVERIFY(write(media.filePath(QString("X-S10/DCIM/100_FUJI/") + name), name));

        Backend backend({{media.path()}, library.path(), media.path() + "/nosysfs", false, library.path() + "/slots.json",
                         library.path() + "/previews", library.path() + "/backups", library.path() + "/folders.json",
                         library.path() + "/live", library.path() + "/recipes.json"});
        QVERIFY(backend.cardFound());
        QVERIFY(backend.openPlace(library.path()));
        QTRY_COMPARE(backend.photos()->photoCount(), 1);
        QTRY_VERIFY(!backend.importing());
        QTRY_COMPARE(backend.newCount(), 0);
        QCOMPARE(backend.cardCount(), 3);
        QVERIFY(backend.message().isEmpty());
        // The card still has everything.
        QCOMPARE(QDir(media.path() + "/X-S10/DCIM/100_FUJI").entryList(QDir::Files).size(), 3);
    }

    void importerFindsFujiCardsOnly() {
        QTemporaryDir media;
        QVERIFY(QDir(media.path()).mkpath("X-S10/DCIM/100_FUJI"));
        QVERIFY(QDir(media.path()).mkpath("USBSTICK/DCIM/100CANON"));
        QVERIFY(QDir(media.path()).mkpath("EMPTY"));
        QCOMPARE(Importer::findCards({media.path(), media.path() + "/missing"}),
                 QStringList{media.path() + "/X-S10/DCIM"});
    }

    void importerCopiesIntoDayFoldersAndChecksTheBytes() {
        QTemporaryDir card, library;
        QVERIFY(QDir(card.path()).mkpath("DCIM/100_FUJI"));
        const QString photo = card.path() + "/DCIM/100_FUJI/DSCF0001.JPG";
        QVERIFY(write(photo, QByteArray(3'000'000, 'x')));
        QVERIFY(write(card.path() + "/DCIM/100_FUJI/notes.txt", "not a photo"));
        {
            QFile f(photo);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(QDateTime(QDate(2026, 12, 20), QTime(14, 3)), QFileDevice::FileModificationTime));
        }

        const auto files = Importer::listCard(card.path() + "/DCIM");
        QCOMPARE(files.size(), 1);
        QVERIFY(!Importer::isImported(files[0], library.path()));

        QString destination, error;
        QCOMPARE(Importer::importFile(files[0], library.path(), &destination, &error), Importer::Outcome::Copied);
        QCOMPARE(destination, library.path() + "/2026-12-20/DSCF0001.JPG");
        QCOMPARE(QFileInfo(destination).size(), 3'000'000);
        QCOMPARE(QFileInfo(destination).lastModified(), files[0].modified);
        QVERIFY(Importer::isImported(files[0], library.path()));

        // Again: nothing new, and the card is untouched.
        QCOMPARE(Importer::importFile(files[0], library.path(), &destination, &error), Importer::Outcome::AlreadyThere);
        QVERIFY(QFile::exists(photo));
        QCOMPARE(QDir(library.path() + "/2026-12-20").entryList(QDir::Files).size(), 1);
    }

    void importerNeverOverwritesADifferentPhoto() {
        QTemporaryDir card, library;
        QVERIFY(QDir(card.path()).mkpath("DCIM/100_FUJI"));
        QVERIFY(write(card.path() + "/DCIM/100_FUJI/DSCF0001.JPG", "new photo"));
        const auto files = Importer::listCard(card.path() + "/DCIM");
        const QString taken = Importer::destinationFor(files[0], library.path());
        QVERIFY(QDir().mkpath(QFileInfo(taken).path()));
        QVERIFY(write(taken, "old photo"));  // same size, other bytes

        QString destination, error;
        QCOMPARE(Importer::importFile(files[0], library.path(), &destination, &error), Importer::Outcome::Copied);
        QVERIFY(destination.endsWith("/DSCF0001_2.JPG"));
        QFile old(taken);
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("old photo"));
    }

    void recipeMatchesAPhotoToItsSlot() {
        // C1 DAYDREAM as the X-S10 reported it (probe, 2026-12-21): u16 values.
        const QMap<quint16, int> daydream{
            {0xD190, 100}, {0xD191, 0}, {0xD192, 17}, {0xD193, 0}, {0xD194, 0}, {0xD195, 2}, {0xD196, 2},
            {0xD197, 2}, {0xD199, 0x8007}, {0xD19A, 2}, {0xD19B, 0xFFFD}, {0xD19C, 5600}, {0xD19D, 5},
            {0xD19E, 0xFFF6}, {0xD19F, 20}, {0xD1A0, 0xFFF6}, {0xD1A1, 0x8000}, {0xD1A2, 0}};
        // The BIRD slots are camera defaults.
        const QMap<quint16, int> bird{
            {0xD190, 0xFFFF}, {0xD192, 1}, {0xD195, 7}, {0xD196, 1}, {0xD197, 1}, {0xD199, 4}, {0xD19A, 0},
            {0xD19B, 0}, {0xD19C, 7350}, {0xD19D, 0}, {0xD19E, 0}, {0xD19F, 0}, {0xD1A0, 0}, {0xD1A1, 0x2000},
            {0xD1A2, 0}};
        const QList<Slot> slotList{{1, "DAYDREAM", daydream, Recipe::fromSlot(daydream)},
                                   {3, "BIRD SINGLE", bird, Recipe::fromSlot(bird)},
                                   {4, "BIRD CONTINUOUS", bird, Recipe::fromSlot(bird)}};

        // A photo shot with DAYDREAM, as exiftool -n reports its tags.
        const QJsonObject shot{
            {"FilmMode", 0x800}, {"Saturation", 0x100}, {"GrainEffectRoughness", 32}, {"GrainEffectSize", 16},
            {"ColorChromeEffect", 32}, {"ColorChromeFXBlue", 32}, {"WhiteBalance", 0xff0},
            {"ColorTemperature", 5600}, {"WhiteBalanceFineTune", "40 -60"}, {"HighlightTone", -8},
            {"ShadowTone", 16}, {"Sharpness", 0x82}, {"NoiseReduction", 0x2e0}, {"Clarity", 0},
            {"DynamicRangeSetting", 1}, {"DevelopmentDynamicRange", 100}};
        QCOMPARE(Recipes::label(Recipe::fromExif(shot), slotList), QString("DAYDREAM"));

        // Half a stop more highlight is another recipe: named by its film.
        QJsonObject other = shot;
        other["HighlightTone"] = -16;
        QCOMPARE(Recipes::label(Recipe::fromExif(other), slotList), QString("Classic Neg."));

        // The real DSCF6637.RAF from the card (exiftool -n -FujiFilm:*):
        // camera defaults, which both BIRD slots hold. Fujifilm's Sharpness
        // code 3 is "normal"; the standard EXIF tag of that name says 0.
        const QJsonObject raf{
            {"FilmMode", 0}, {"Saturation", 0}, {"Sharpness", 3}, {"WhiteBalance", 256},
            {"WhiteBalanceFineTune", "0 0"}, {"NoiseReduction", 0}, {"Clarity", 0}, {"ShadowTone", 0},
            {"HighlightTone", 0}, {"GrainEffectRoughness", 0}, {"GrainEffectSize", 0}, {"ColorChromeEffect", 0},
            {"ColorChromeFXBlue", 0}, {"DynamicRangeSetting", 0}};
        QCOMPARE(Recipes::label(Recipe::fromExif(raf), slotList), QString("BIRD SINGLE / BIRD CONTINUOUS"));

        // Acros+Ye has no FilmMode tag; its film is in Saturation.
        const QJsonObject mono{{"Saturation", 0x502}, {"BWAdjustment", 1}, {"BWMagentaGreen", -1}};
        QCOMPARE(Recipe::fromExif(mono).filmName(), QString("Acros+Ye"));
        QCOMPARE(Recipe::fromExif(mono).values.value(0xD193), 10);

        // The labeler hands on the film and the recipe in words, read the
        // same from a photo as from its slot.
        QJsonObject tagged = shot;
        tagged["SourceFile"] = "/photos/DSCF0001.JPG";
        const auto labels = Labeler::labelsFrom(QJsonDocument(QJsonArray{tagged}).toJson(), slotList);
        QCOMPARE(labels.size(), 1);
        QCOMPARE(labels[0].label, QString("DAYDREAM"));
        QCOMPARE(labels[0].film, 17);
        QVERIFY(labels[0].details.contains("Film simulation: Classic Neg."));
        QVERIFY(labels[0].details.contains("Color temperature: 5,600 K"));
        QVERIFY(labels[0].details.contains("Highlight: +0.5"));
        QCOMPARE(labels[0].details, RecipeFields::describe(slotList[0].recipe.values));
        // Toning only for toned monochrome; colour only for colour films.
        const QStringList monoLines = RecipeFields::describe(Recipe::fromExif(mono).values);
        QCOMPARE(monoLines.first(), QString("Film simulation: Acros+Ye"));
        QCOMPARE(monoLines.size(), 3);  // the film, and its two toning settings
        QVERIFY(monoLines.filter(QRegularExpression("^Color:")).isEmpty());
    }

    void photoModelFindsARecipesNewestPicture() {
        QTemporaryDir library;
        QVERIFY(QDir(library.path()).mkpath("2026-12-19"));
        QVERIFY(QDir(library.path()).mkpath("2026-12-20"));
        for (const char *name : {"2026-12-19/DSCF0001.JPG", "2026-12-20/DSCF0002.JPG", "2026-12-20/DSCF0003.RAF"})
            QVERIFY(write(library.filePath(name), "x"));
        PhotoModel model;
        model.load(library.path());
        const auto at = [&](const char *name) { return QFileInfo(library.filePath(name)).absoluteFilePath(); };
        QFile::setPermissions(at("2026-12-19/DSCF0001.JPG"), QFile::ReadOwner | QFile::WriteOwner);
        model.setLabel(at("2026-12-19/DSCF0001.JPG"), "DAYDREAM", 17, {"Film simulation: Classic Neg."});
        QCOMPARE(model.newestWith("DAYDREAM"), at("2026-12-19/DSCF0001.JPG"));
        // A photo matching two slots counts for both.
        model.setLabel(at("2026-12-20/DSCF0002.JPG"), "BIRD SINGLE / BIRD CONTINUOUS", 1);
        QCOMPARE(model.newestWith("BIRD CONTINUOUS"), at("2026-12-20/DSCF0002.JPG"));
        QCOMPARE(model.recipeOf(at("2026-12-19/DSCF0001.JPG")).value("film").toInt(), 17);
        QCOMPARE(model.newestWith(""), QString());
    }

    void slotCacheRoundTrips() {
        QTemporaryDir dir;
        const QMap<quint16, int> raw{{0xD192, 13}, {0xD193, 10}, {0xD194, 0xFFF6}};
        QVERIFY(Recipes::saveSlots(dir.path() + "/sub/slots.json", {{2, "WET STONE", raw, Recipe::fromSlot(raw)}}));
        const QList<Slot> loaded = Recipes::loadSlots(dir.path() + "/sub/slots.json");
        QCOMPARE(loaded.size(), 1);
        QCOMPARE(loaded[0].name, QString("WET STONE"));
        QCOMPARE(loaded[0].raw, raw);
        QCOMPARE(loaded[0].recipe.values.value(0xD194), -10);
    }

    void ptpObjectInfoParses() {
        // An ObjectInfo laid out as the X-S10 sends it for DSCF6637.RAF.
        QByteArray data;
        auto u16 = [&](quint16 v) { data.append(reinterpret_cast<const char *>(&v), 2); };
        auto u32 = [&](quint32 v) { data.append(reinterpret_cast<const char *>(&v), 4); };
        auto str = [&](const QString &s) {
            data.append(char(s.size() + 1));
            for (QChar c : s + QChar(0))
                u16(c.unicode());
        };
        u32(0x10000001); u16(0xB103); u16(0); u32(57840960);
        u16(0x3801); u32(0); u32(160); u32(120); u32(6240); u32(4160); u32(0);
        u32(2); u16(0); u32(0); u32(0);
        str("DSCF6637.RAF"); str("20261220T134530"); data.append(char(0)); data.append(char(0));
        PtpCamera::ObjectInfo info;
        QVERIFY(PtpCamera::parseObjectInfo(data, &info));
        QCOMPARE(info.name, QString("DSCF6637.RAF"));
        QCOMPARE(info.size, quint64(57840960));
        QCOMPARE(info.captured, QDateTime(QDate(2026, 12, 20), QTime(13, 45, 30)));
        QVERIFY(!info.isFolder());
        QCOMPARE(Importer::destinationFor({{}, info.name, qint64(info.size), info.captured, 3}, "/lib"),
                 QString("/lib/2026-12-20/DSCF6637.RAF"));
    }

    void writeSlotWritesOnlyWhatChangedThenReadsBack() {
        QTemporaryDir backups;
        FakeSlotCamera camera;
        const Slot before = camera.slots_[1];
        QMap<quint16, int> raw = before.raw;
        raw[0xD192] = 11;      // Classic Chrome
        raw[0xD199] = 0x0004;  // Daylight: the Kelvin value stays, unwritten
        raw[0xD19D] = 15;      // highlight +1.5
        raw[0xD1A1] = RecipeFields::toRaw(0xD1A1, -2);

        Recipes::WriteReport report;
        QString error;
        QVERIFY2(Recipes::writeSlot(camera, before, "  Chrome  day ★ ", raw, backups.path(), &report, &error),
                 qPrintable(error + report.problems.join('\n')));
        // The selection, the name, then the changes in write order, then the
        // selector back to where it was (C3).
        QCOMPARE(camera.writes,
                 (QList<quint16>{0xD18C, 0xD18D, 0xD192, 0xD199, 0xD19D, 0xD1A1, 0xD18C}));
        QCOMPARE(camera.selector, 3);
        QCOMPARE(camera.slots_[1].name, QString("Chrome day"));
        QCOMPARE(report.after.name, QString("Chrome day"));
        QCOMPARE(report.after.raw.value(0xD1A1), 0x4000);
        QCOMPARE(report.after.recipe.filmName(), QString("Classic Chrome"));
        QCOMPARE(camera.slots_[2].raw, before.raw);  // other slots untouched

        // The backup came first, with the slot as it was beside it.
        QVERIFY(QFile::exists(report.backup));
        QFile dat(report.backup);
        QVERIFY(dat.open(QIODevice::ReadOnly));
        QVERIFY(dat.readAll().startsWith("FUJIFILMX-BACKUP"));
        const QList<Slot> saved = Recipes::loadSlots(QString(report.backup).replace(".dat", ".json"));
        QCOMPARE(saved.value(0).raw, before.raw);
    }

    void writeSlotRefusesWithoutBackupOrWhenTheCameraChanged() {
        QTemporaryDir backups;
        FakeSlotCamera camera;
        Recipes::WriteReport report;
        QString error;
        QMap<quint16, int> raw = camera.slots_[1].raw;
        raw[0xD192] = 1;

        camera.backupWorks = false;
        QVERIFY(!Recipes::writeSlot(camera, camera.slots_[1], "DAYDREAM", raw, backups.path(), &report, &error));
        QVERIFY(camera.writes.isEmpty());

        // Changed on the camera after it was read: nothing is written, and
        // the report has what the camera has now.
        camera.backupWorks = true;
        const Slot stale = camera.slots_[1];
        camera.slots_[1].raw[0xD195] = 5;
        error.clear();
        QVERIFY(!Recipes::writeSlot(camera, stale, "DAYDREAM", raw, backups.path(), &report, &error));
        QVERIFY(error.contains("C1"));
        QCOMPARE(camera.writes, (QList<quint16>{0xD18C, 0xD18C}));
        QCOMPARE(camera.slots_[1].raw.value(0xD192), 17);
        QCOMPARE(report.after.raw.value(0xD195), 5);
        QCOMPARE(camera.selector, 3);
    }

    void writeSlotReportsWhatTheCameraDidntKeep() {
        QTemporaryDir backups;
        FakeSlotCamera camera;
        camera.ignores = {0xD1A2};  // says OK, keeps clarity 0
        const Slot before = camera.slots_[1];
        QMap<quint16, int> raw = before.raw;
        raw[0xD1A2] = 0xFFEC;  // clarity -2
        raw[0xD195] = 5;       // strong, large grain

        Recipes::WriteReport report;
        QString error;
        QVERIFY(!Recipes::writeSlot(camera, before, before.name, raw, backups.path(), &report, &error));
        QVERIFY(error.isEmpty());
        QCOMPARE(report.problems.size(), 1);
        QVERIFY2(report.problems[0].contains("Clarity"), qPrintable(report.problems[0]));
        QCOMPARE(camera.slots_[1].raw.value(0xD195), 5);  // the rest still landed
        QCOMPARE(camera.selector, 3);
    }

    void recipeEditorKeepsEditsPerSlot() {
        FakeSlotCamera camera;
        RecipeEditor editor;
        editor.setSlots({camera.slots_[1], camera.slots_[2]});
        auto row = [&](quint16 code) {
            for (int r = 0; r < editor.rowCount(); ++r)
                if (editor.data(editor.index(r), RecipeEditor::CodeRole).toInt() == code)
                    return editor.index(r);
            return QModelIndex();
        };
        QVERIFY(!editor.dirty());
        QVERIFY(editor.data(row(0xD19C), RecipeEditor::AppliesRole).toBool());  // Kelvin WB

        editor.setValue(0xD199, 0x0004);  // Daylight: Kelvin no longer applies
        QVERIFY(editor.dirty());
        QVERIFY(!editor.data(row(0xD19C), RecipeEditor::AppliesRole).toBool());
        QVERIFY(editor.data(row(0xD199), RecipeEditor::ChangedRole).toBool());
        editor.setValue(0xD195, 5);

        // Another slot and back: the edits are still there.
        editor.setCurrent(1);
        QVERIFY(!editor.dirty());
        editor.setCurrent(0);
        QVERIFY(editor.dirty() && editor.anyDirty());

        // The camera's slot changed meanwhile (new name, sharper): the edits
        // go on top of it.
        Slot changed = camera.slots_[1];
        changed.name = "DAYDREAM 2";
        changed.raw[0xD1A0] = 20;
        editor.setSlots({changed, camera.slots_[2]});
        QCOMPARE(editor.name(), QString("DAYDREAM 2"));
        QCOMPARE(editor.currentRaw().value(0xD1A0), 20);
        QCOMPARE(editor.currentRaw().value(0xD199), 0x0004);
        QCOMPARE(editor.currentSlot().raw.value(0xD1A0), 20);

        // Setting a value back is no change.
        editor.setValue(0xD199, 0x8007);
        editor.setValue(0xD195, 2);
        QVERIFY(!editor.dirty());

        editor.setName("NEW NAME");
        QVERIFY(editor.dirty());
        editor.revert();
        QVERIFY(!editor.anyDirty());
        QCOMPARE(editor.name(), QString("DAYDREAM 2"));
    }

    void conversionProfileTakesTheRecipe() {
        // The X-S10's profile for a default Provia shot (docs/research.md):
        // 621 bytes, 28 int32 cells from 0x1FD.
        const QList<int> asShot{0, 2, 7, 7, 2, 0, 100, 0, 1, 1, 1, 1, 0, 0,
                                0, 0, 0, 0, 0, 0, 8192, 1, 1, 0, 1, 1, 0, 0};
        QByteArray profile(621, '\0');
        qToLittleEndian<quint16>(28, profile.data());
        for (int i = 0; i < asShot.size(); ++i)
            qToLittleEndian<qint32>(asShot[i], profile.data() + 0x1FD + 4 * i);
        auto cell = [](const QByteArray &p, int i) { return qFromLittleEndian<qint32>(p.constData() + 0x1FD + 4 * i); };

        FakeSlotCamera camera;
        const QByteArray daydream = RawConvert::patchProfile(profile, camera.slots_[1].raw);
        QCOMPARE(daydream.size(), 621);
        QCOMPARE(daydream.left(0x1FD), profile.left(0x1FD));  // header untouched
        QCOMPARE(cell(daydream, 8), 17);      // Classic Neg.
        QCOMPARE(cell(daydream, 11), 2);      // WB from cell 12, not as shot
        QCOMPARE(cell(daydream, 12), 0x8007);
        QCOMPARE(cell(daydream, 15), 5600);
        QCOMPARE(cell(daydream, 14), -3);     // WB shift blue, signed
        QCOMPARE(cell(daydream, 17), -10);    // shadow -1
        QCOMPARE(cell(daydream, 20), 0x8000); // NR -4, the camera's code
        QCOMPARE(cell(daydream, 2), 7);       // file type, size, quality as read
        QCOMPARE(cell(daydream, 3), 7);
        QCOMPARE(cell(daydream, 4), 2);

        // DR Auto leaves the shot's DR; a colour setting stays off a mono film.
        QMap<quint16, int> mono = camera.slots_[1].raw;
        mono[0xD192] = 13;
        mono[0xD190] = 0xFFFF;
        mono[0xD193] = 10;
        const QByteArray acros = RawConvert::patchProfile(profile, mono);
        QCOMPARE(cell(acros, 6), 100);
        QCOMPARE(cell(acros, 18), 0);
        QCOMPARE(cell(acros, 23), 10);

        // Never more dynamic range than the photo was shot with; less is fine.
        QMap<quint16, int> wide = camera.slots_[1].raw;
        QByteArray shot200 = profile;
        qToLittleEndian<qint32>(200, shot200.data() + 0x1FD + 4 * 6);
        for (const auto &[wanted, on100, on200] : {std::tuple{100, 100, 100}, {200, 100, 200}, {400, 100, 200}}) {
            wide[0xD190] = wanted;
            QCOMPARE(cell(RawConvert::patchProfile(profile, wide), 6), on100);
            QCOMPARE(cell(RawConvert::patchProfile(shot200, wide), 6), on200);
        }
        QVERIFY(RawConvert::rangeCapped(wide, 200));
        QVERIFY(!RawConvert::rangeCapped(wide, 400));

        QVERIFY(RawConvert::patchProfile(profile.left(600), camera.slots_[1].raw).isEmpty());

        QTemporaryDir dir;
        QVERIFY(QFile(dir.path() + "/DSCF6637_DAYDREAM.jpg").open(QIODevice::WriteOnly));
        QCOMPARE(RawConvert::outputPath(dir.path() + "/DSCF6637.RAF", "WET STONE"),
                 dir.path() + "/DSCF6637_WET_STONE.jpg");
        QCOMPARE(RawConvert::outputPath(dir.path() + "/DSCF6637.RAF", "DAYDREAM"),
                 dir.path() + "/DSCF6637_DAYDREAM_2.jpg");
    }

    void recipeFieldsConvert() {
        QCOMPARE(RecipeFields::fromRaw(0xD19E, 0xFFF6), -10);
        QCOMPARE(RecipeFields::toRaw(0xD19E, -10), 0xFFF6);
        QCOMPARE(RecipeFields::fromRaw(0xD1A1, 0x8000), -4);
        QCOMPARE(RecipeFields::fromRaw(0xD1A1, 0x0000), 2);
        QCOMPARE(RecipeFields::toRaw(0xD1A1, 0), 0x2000);
        QCOMPARE(RecipeFields::fromRaw(0xD195, 7), 1);
        QCOMPARE(RecipeFields::text(0xD19D, 15), QString("+1.5"));
        QCOMPARE(RecipeFields::text(0xD19A, -3), QString("-3"));
        QCOMPARE(RecipeFields::text(0xD192, 17), QString("Classic Neg."));
        QVERIFY(!RecipeFields::applies(0xD19C, {{0xD199, 4}}));
        QVERIFY(!RecipeFields::applies(0xD19F, {{0xD192, 12}}));
        QVERIFY(RecipeFields::applies(0xD193, {{0xD192, 13}}));
        QCOMPARE(Recipes::cleanName("Ünïcode café 1234567890123456789"), QString("Unicode cafe 123456789012"));
        QCOMPARE(Recipes::cleanName("Blåbær Øl"), QString("Blabaer Ol"));
        QCOMPARE(Recipes::cleanName("Łódź"), QString("Lodz"));
        QCOMPARE(Recipes::recipeName(" Blåbær\n Café "), QString("Blåbær Café"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        // A look of the app's own goes before the desktop's theme, and its
        // text reads on both of its backgrounds.
        const auto light = [](const QColor &c) {
            const auto part = [](qreal v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
            return .2126 * part(c.redF()) + .7152 * part(c.greenF()) + .0722 * part(c.blueF());
        };
        const auto contrast = [&](const QColor &a, const QColor &b) {
            return (std::max(light(a), light(b)) + .05) / (std::min(light(a), light(b)) + .05);
        };
        for (const char *look : {"filmbox", "darkroom", "paper"}) {
            Theme own(dir.path());
            QSignalSpy changed(&own, &Theme::changed);
            own.setLook(look);
            QVERIFY(changed.count() > 0);
            QCOMPARE(own.light(), QString(look) == "paper");
            const QColor panel = own.colors().value("lighter_background").value<QColor>();
            for (const QColor &back : {own.background(), panel}) {
                QVERIFY2(contrast(own.foreground(), back) > 7, look);
                QVERIFY2(contrast(own.accent(), back) > 4.5, look);
                QVERIFY2(contrast(own.colors().value("red").value<QColor>(), back) > 4.5, look);
            }
            QVERIFY2(contrast(own.accentForeground(), own.accent()) > 4.5, look);
            own.setLook("desktop");
            QCOMPARE(own.accent(), QColor("#FFD60A"));
        }
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);
        // The second answer may still be on its way.
        QTest::qWait(500);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    // macOS has no language file: the app takes the first of the user's
    // languages it knows, with the region its dates go by.
    void translatorPicksASystemLanguage() {
        QTemporaryDir dir;
        for (const char *code : {"en", "da", "zh"})
            QVERIFY(write(dir.path() + "/" + code + ".json", "{}"));
        const auto picked = [&](const QStringList &languages) { return Translator::systemLanguage(languages, dir.path()); };
        QCOMPARE(picked({"da-DK", "en-US"}), QString("da-DK"));
        QCOMPARE(picked({"de-DE", "en-GB", "da-DK"}), QString("en-GB"));
        QCOMPARE(picked({"zh-Hans-CN"}), QString("zh-CN"));
        QCOMPARE(picked({"zh-Hans"}), QString("zh"));
        QCOMPARE(picked({"da"}), QString("da"));
        QCOMPARE(picked({"de-DE"}), QString("en"));
        QCOMPARE(picked({}), QString("en"));
    }

    void namesKeysAsAMacDoes() {
        QCOMPARE(keyNames("Ctrl+Shift+C", false), QString("Ctrl+Shift+C"));
        QCOMPARE(keyNames("Ctrl+Shift+C", true), QString("⇧⌘C"));
        QCOMPARE(keyNames("Ctrl+,", true), QString("⌘,"));
        QCOMPARE(keyNames("Ctrl+Enter", true), QString("⌘↩"));
        QCOMPARE(keyNames("Delete", true), QString("⌘⌫"));
        QCOMPARE(keyNames("Space", true), QString("Space"));
    }

    void opensAPhotoTheSystemHandsIt() {
        QStringList opened;
        FileOpener opener([&](const QString &path) { opened << path; });
        QObject app;
        app.installEventFilter(&opener);
        QFileOpenEvent photo(QString("/photos/DSCF0001.RAF"));
        QCoreApplication::sendEvent(&app, &photo);
        QFileOpenEvent link(QUrl("https://example.org/"));
        QCoreApplication::sendEvent(&app, &link);
        QCOMPARE(opened, QStringList{"/photos/DSCF0001.RAF"});
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowScrollsItsListsAndPlacesItsButtons() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QVERIFY(QDir(dir.path()).mkpath("library/2026-12-20"));
        for (int i = 10; i < 34; ++i)
            QVERIFY(write(dir.filePath(QString("library/2026-12-20/DSCF00%1.RAF").arg(i)), "raw bytes"));
        QList<Slot> saved;
        for (int i = 1; i <= 40; ++i) {
            const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, 11}, {0xD195, 1}, {0xD199, 2}, {0xD19F, 0}, {0xD1A2, 0}};
            saved << Slot{i, QString("RECIPE %1").arg(i), raw, Recipe::fromSlot(raw)};
        }
        QVERIFY(Recipes::saveSlots(dir.filePath("recipes.json"), saved));
        QVERIFY(Recipes::saveSlots(dir.filePath("slots.json"), saved.mid(0, 4)));
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                if (!error.toString().contains("Error decoding"))  // the RAFs aren't real
                    warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        const auto find = [&](const char *name) { return item(window->contentItem(), name); };
        const auto at = [](QQuickItem *i, qreal x, qreal y) { return i->mapToScene({i->width() * x, i->height() * y}).toPoint(); };
        const auto wheel = [&](QQuickItem *over, int delta) {
            const QPointF p = at(over, 0.5, 0.5);
            QWheelEvent event(p, window->mapToGlobal(p), {}, {0, delta}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(window, &event);
        };

        // Four slots fit, so there is no bar; forty recipes don't.
        QTRY_COMPARE(find("slotList")->property("count").toInt(), 4);
        QTRY_VERIFY(!find("slotBar")->isVisible());
        QTest::keyClick(window, '3');
        auto *list = find("slotList"), *bar = find("slotBar");
        QTRY_VERIFY(bar->isVisible());
        // Beside the list, not over it.
        QVERIFY(bar->mapToScene({0, 0}).x() >= list->mapToScene({list->width(), 0}).x());

        // Dragged to its end, it shows the last recipe, which a click picks.
        QTest::mousePress(window, Qt::LeftButton, {}, at(bar, 0.5, 0.05));
        for (qreal y : {0.3, 0.6, 0.9, 1.1})
            QTest::mouseMove(window, at(bar, 0.5, y));
        QTest::mouseRelease(window, Qt::LeftButton, {}, at(bar, 0.5, 1.1));
        QTRY_VERIFY(list->property("atYEnd").toBool());
        QTest::mouseClick(window, Qt::LeftButton, {}, at(list, 0.5, 0.97));
        QTRY_COMPARE(backend.savedEditor()->name(), QString("RECIPE 40"));

        // The film strip has a bar too, and the mouse wheel moves it.
        auto *strip = find("previewRaws");
        QTRY_VERIFY(find("rawBar")->isVisible());
        wheel(strip, -120);
        QTRY_VERIFY(strip->property("contentX").toReal() > 0);
        for (int i = 0; i < 60; ++i)
            wheel(strip, -120);
        QTRY_VERIFY(strip->property("atXEnd").toBool());
        for (int i = 0; i < 60; ++i)
            wheel(strip, 120);
        QTRY_VERIFY(strip->property("atXBeginning").toBool());

        // Save and Revert are there only when there is something to save.
        QVERIFY(!find("updateButton")->isVisible() && !find("revertButton")->isVisible());
        backend.savedEditor()->setValue(0xD19F, 20);
        QTRY_VERIFY(find("updateButton")->isVisible() && find("revertButton")->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, at(find("revertButton"), 0.5, 0.5));
        QTRY_VERIFY(!backend.savedEditor()->dirty() && !find("revertButton")->isVisible());

        // Every button of a page is inside the window, small ones included.
        for (const QSize &size : {QSize(1100, 760), QSize(900, 600), QSize(640, 460)}) {
            window->resize(size);
            for (const char key : {'1', '3', '2'}) {
                QTest::keyClick(window, key);
                backend.savedEditor()->setValue(0xD19F, 20);
                QTest::qWait(50);
                for (const char *name : {"pasteButton", "deleteButton", "keepButton", "revertButton", "updateButton", "sendButton",
                                         "saveButton", "savePreview", "addFolderButton", "helpButton"}) {
                    auto *button = find(name);
                    if (!button->isVisible())
                        continue;
                    const QRectF place = button->mapRectToScene({0, 0, button->width(), button->height()});
                    QVERIFY2(QRectF({0, 0}, QSizeF(size)).contains(place),
                             qPrintable(QString("%1 at %2 wide: %3 to %4").arg(name).arg(size.width()).arg(place.left()).arg(place.right())));
                    QVERIFY2(button->width() + 0.5 >= button->implicitWidth(), name);
                }
            }
        }

        // A message goes away when dismissed.
        backend.convertPhotos({}, 0);
        backend.dismissMessage();
        QCOMPARE(backend.message(), QString());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowTriesRecipesOnAnyPhoto() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        QVERIFY(QDir(root).mkpath("library/2026-12-20") && QDir(root).mkpath("trips/autumn"));
        for (int i = 10; i < 40; ++i)
            QVERIFY(write(root + QString("/library/2026-12-20/DSCF00%1.RAF").arg(i), "raw bytes"));
        for (int i = 10; i < 13; ++i)
            QVERIFY(write(root + QString("/trips/autumn/DSCF20%1.RAF").arg(i), "raw bytes"));
        // One of the folder's RAFs is behind its JPEG and a conversion.
        for (int i = 10; i < 30; ++i)
            QVERIFY(write(root + QString("/trips/DSCF10%1.RAF").arg(i), "raw bytes"));
        QVERIFY(write(root + "/trips/DSCF1015.JPG", "jpeg") && write(root + "/trips/DSCF1015_SOFT.jpg", "jpeg"));
        QVERIFY(write(root + "/trips/alone.jpg", "jpeg"));
        const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, 11}, {0xD195, 1}, {0xD199, 2}, {0xD19F, 0}, {0xD1A2, 0}};
        QVERIFY(Recipes::saveSlots(root + "/recipes.json", {{1, "SOFT", raw, Recipe::fromSlot(raw)}}));
        QVERIFY(Recipes::saveSlots(root + "/slots.json", {{1, "EVERYDAY", raw, Recipe::fromSlot(raw)}}));
        const auto make = [&] {
            return std::make_unique<Backend>(Backend::Paths{{root + "/media"}, root + "/library", root + "/sysfs", false, root + "/slots.json",
                                                            root + "/previews", root + "/backups", root + "/folders.json", root + "/live", root + "/recipes.json"});
        };
        {
            auto backend = make();
            QVERIFY(backend->addFolder(root + "/trips"));
            // The strip has the folder that is open.
            QTRY_COMPARE(backend->raws()->count(), 20);
            QCOMPARE(backend->rawIndex(), 0);
            QQmlApplicationEngine engine;
            QStringList warnings;
            connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
                for (const auto &error : errors)
                    if (!error.toString().contains("Error decoding"))
                        warnings << error.toString();
            });
            engine.rootContext()->setContextProperty("translator", &translator);
            engine.rootContext()->setContextProperty("theme", &theme);
            engine.rootContext()->setContextProperty("backend", backend.get());
            engine.load(QUrl("qrc:/Main.qml"));
            QVERIFY(!engine.rootObjects().isEmpty());
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            QVERIFY(window && QTest::qWaitForWindowExposed(window));
            window->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(window));
            const auto find = [&](const char *name) { return item(window->contentItem(), name); };
            const auto click = [&](const char *name) {
                auto *i = find(name);
                QTest::mouseClick(window, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
            };

            // The arrows, on screen and on the keyboard, step through it.
            QTest::keyClick(window, '3');
            QTRY_VERIFY(find("nextRaw")->isVisible());
            QVERIFY(!find("previousRaw")->isEnabled());
            click("nextRaw");
            QCOMPARE(backend->rawIndex(), 1);
            QTest::keyClick(window, Qt::Key_Right);
            QCOMPARE(backend->rawIndex(), 2);
            QTest::keyClick(window, Qt::Key_Left);
            click("previousRaw");
            QCOMPARE(backend->rawIndex(), 0);
            QCOMPARE(find("rawPlace")->property("text").toString(), QString("1 of 20"));

            // The menu turns the strip to another folder.
            QCOMPARE(backend->rawFolders().size(), 3);
            QCOMPARE(backend->rawFolders().last().toMap().value("trail").toString(), QString::fromUtf8("trips \u203a autumn"));
            click("folderPicker");
            QTRY_VERIFY(find("folderPicker")->property("popup").value<QObject *>()->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_Down);
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_COMPARE(backend->rawFolder(), root + "/trips/autumn");
            QCOMPARE(backend->raws()->count(), 3);
            QTRY_VERIFY(!find("folderPicker")->property("popup").value<QObject *>()->property("visible").toBool());

            // The Photos page is there too; its trail and Backspace lead out.
            QTest::keyClick(window, '2');
            QCOMPARE(backend->trail().size(), 2);
            QCOMPARE(backend->photos()->photoCount(), 3);
            QTRY_VERIFY(find("step1") && find("step1")->isVisible());
            QTest::qWait(50);
            click("step1");
            QCOMPARE(backend->place(), root + "/trips");
            QTRY_VERIFY(find("removeFolderButton")->isVisible());
            QTest::keyClick(window, Qt::Key_Backspace);
            QCOMPARE(backend->place(), QString());
            // The top has no photos, so the strip keeps the folder it had.
            QCOMPARE(backend->rawFolder(), root + "/trips");
            // Into the folders by clicking them.
            QTRY_VERIFY(find("folder:trips"));
            QTest::qWait(50);
            click("folder:trips");
            QCOMPARE(backend->place(), root + "/trips");
            QTRY_VERIFY(find("folder:autumn"));
            QTest::qWait(50);
            click("folder:autumn");
            QCOMPARE(backend->raws()->count(), 3);
            // Selecting everything takes this folder's RAFs, and leaving drops it.
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            QCOMPARE(window->property("selection").toStringList().size(), 3);
            QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
            QCOMPARE(window->property("selection").toStringList().size(), 0);
            QVERIFY(!backend->openPlace(root));
            QVERIFY(backend->openPlace(root + "/trips/unplugged") && backend->placeMissing());
            QVERIFY(backend->openPlace(root + "/trips") && !backend->placeMissing());

            // A selected photo goes to the recipes, and the strip to its
            // folder; a JPEG counts as the RAF beside it.
            window->setProperty("selection", QStringList{root + "/trips/alone.jpg"});
            QTRY_VERIFY(find("exportButton")->isVisible());
            QVERIFY(!find("trySelected")->isVisible());
            window->setProperty("selection", QStringList{root + "/trips/DSCF1015.JPG"});
            QTRY_VERIFY(find("trySelected")->isVisible());
            QTest::qWait(50);
            click("trySelected");
            QCOMPARE(window->property("page").toString(), QString("recipes"));
            QCOMPARE(backend->previewRaw(), root + "/trips/DSCF1015.RAF");
            QCOMPARE(backend->rawFolder(), root + "/trips");
            QCOMPARE(backend->raws()->count(), 20);
            // It is in sight in the strip.
            auto *strip = find("previewRaws");
            QTRY_VERIFY(strip->property("currentItem").value<QQuickItem *>());
            const auto inSight = [&] {
                auto *current = strip->property("currentItem").value<QQuickItem *>();
                const qreal x = current->mapToItem(strip, {0, 0}).x();
                return x >= -1 && x + current->width() <= strip->width() + 1;
            };
            QTRY_VERIFY(inSight());

            // And from an open photo, with its key.
            backend->photos()->setLabel(root + "/library/2026-12-20/DSCF0020.RAF", "Astia", 3, {"Film simulation: Astia", "Clarity: 0"});
            backend->setCredit(0, "Ann & Bo", "example.org/recipe");
            QCOMPARE(window->findChild<QObject *>("makers")->property("names").toString(), QString("Ann, Bo"));
            backend->setViewing(root + "/library/2026-12-20/DSCF0020.RAF");
            window->setProperty("page", "viewer");
            QTRY_VERIFY(find("tryButton")->isVisible());
            // Its recipe is beside it when there's room, and under it when not.
            const QSize size = window->size();
            window->resize(1400, 860);
            QTRY_VERIFY(find("recipePanel")->isVisible());
            QCOMPARE(find("recipePanelName")->property("text").toString(), QString("Astia"));
            QCOMPARE(find("recipePanelRows")->property("count").toInt(), 2);
            window->resize(900, 700);
            QTRY_VERIFY(!find("recipePanel")->isVisible());
            window->resize(size);
            QTest::qWait(50);
            QTest::keyClick(window, 't');
            QCOMPARE(window->property("page").toString(), QString("recipes"));
            QCOMPARE(backend->previewRaw(), root + "/library/2026-12-20/DSCF0020.RAF");
            QCOMPARE(backend->rawFolder(), backend->library());
            QTRY_VERIFY(inSight());
            QVERIFY(backend->openPlace(root + "/trips"));
            QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        }
        // Remembered the next time, until the folder is removed.
        auto again = make();
        QCOMPARE(again->rawFolder(), root + "/trips");
        QCOMPARE(again->place(), root + "/trips");
        QTRY_COMPARE(again->raws()->count(), 20);
        again->removeFolder(root + "/trips");
        QCOMPARE(again->place(), QString());
        QTRY_COMPARE(again->rawFolder(), again->library());
        QTRY_COMPARE(again->raws()->count(), 30);
        QCoreApplication::removeTranslator(&translator);
    }

    void windowEditsARecipeByHand() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QList<Slot> saved;
        for (int i = 1; i <= 12; ++i) {
            // Kelvin at 5600, every other one on Velvia.
            const QMap<quint16, int> raw{{0xD190, 100}, {0xD192, i % 2 ? 2 : 11}, {0xD195, 1}, {0xD196, 1}, {0xD199, 0x8007}, {0xD19C, 5600}, {0xD19F, 0}};
            saved << Slot{i, QString("RECIPE %1").arg(i), raw, Recipe::fromSlot(raw)};
        }
        QVERIFY(Recipes::saveSlots(dir.filePath("recipes.json"), saved));
        QVERIFY(QDir(dir.path()).mkpath("library/2026-12-20"));
        for (int i = 0; i < 3; ++i)
            QVERIFY(write(dir.filePath(QString("library/2026-12-20/DSCF000%1.RAF").arg(i)), "raw bytes"));
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        const auto find = [&](const QString &name) { return item(window->contentItem(), name); };
        const auto at = [](QQuickItem *i, qreal x, qreal y) { return i->mapToScene({i->width() * x, i->height() * y}).toPoint(); };
        const auto setting = [](int code) { return "tuner" + QString::number(code); };
        const auto value = [&](quint16 code) { return RecipeFields::fromRaw(code, backend.savedEditor()->currentRaw().value(code)); };
        QTest::keyClick(window, '3');
        QTRY_VERIFY(find(setting(0xD19F)) && find(setting(0xD19F))->isVisible());
        QTRY_COMPARE(backend.rawIndex(), 0);

        // The photo has the most room, between the recipes and the settings.
        auto *stage = find("previewStage"), *settings = find("settings");
        QVERIFY(stage->width() > settings->width() && stage->width() > find("slotList")->width());
        QVERIFY(at(find("slotList"), 1, 0).x() < at(stage, 0, 0).x() && at(stage, 1, 0).x() < at(settings, 0, 0).x());

        // Dragged to its end a slider sets the most; its undo brings back
        // what was saved, and nothing else.
        auto *color = find(setting(0xD19F));
        QTest::mousePress(window, Qt::LeftButton, {}, at(color, 0.5, 0.5));
        for (qreal x : {0.6, 0.8, 1.0})
            QTest::mouseMove(window, at(color, x, 0.5));
        QTest::mouseRelease(window, Qt::LeftButton, {}, at(color, 1.0, 0.5));
        QCOMPARE(value(0xD19F), 40);
        // The arrows still step through the photos after a drag...
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.rawIndex(), 1);
        QCOMPARE(value(0xD19F), 40);
        // ...and move the slider when Tab went to it.
        color->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(value(0xD19F), 30);
        QCOMPARE(backend.rawIndex(), 1);
        backend.savedEditor()->setValue(0xD1A0, 20);
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, {}, at(find("undo" + QString::number(0xD19F)), 0.5, 0.5));
        QCOMPARE(value(0xD19F), 0);
        QCOMPARE(value(0xD1A0), 20);
        backend.savedEditor()->revert();

        // A temperature is typed, in tens; digits don't switch pages then.
        auto *kelvin = find("kelvin");
        QVERIFY(kelvin && kelvin->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, at(kelvin, 0.5, 0.5));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const char c : {'3', '2', '1', '0'})
            QTest::keyClick(window, c);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(value(0xD19C), 3210);
        QCOMPARE(window->property("page").toString(), QString("recipes"));
        backend.savedEditor()->revert();
        // Without Enter it counts too, and stays with its own recipe.
        const auto type = [&](const char *text) {
            QTest::qWait(50);
            QTest::mouseClick(window, Qt::LeftButton, {}, at(find("kelvin"), 0.5, 0.5));
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            for (const char *c = text; *c; ++c)
                QTest::keyClick(window, *c);
        };
        type("4500");
        QCOMPARE(value(0xD19C), 4500);
        const int was = backend.savedEditor()->current();
        for (const char *partial : {"4500", "45"}) {
            type(partial);
            backend.savedEditor()->setCurrent(was + 2);
            QTest::qWait(50);
            QCOMPARE(value(0xD19C), 5600);
            backend.savedEditor()->setCurrent(was);
            QCOMPARE(value(0xD19C), 4500);
        }
        // Nothing typed leaves the temperature as it was.
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, {}, at(find("kelvin"), 0.5, 0.5));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Backspace);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(value(0xD19C), 4500);
        backend.savedEditor()->revert();

        // A star puts a recipe under Favorites at the top; F takes it off.
        QTest::mouseClick(window, Qt::LeftButton, {}, at(find("star2"), 0.5, 0.5));
        QCOMPARE(backend.savedEditor()->names().first(), QString("RECIPE 3"));
        QCOMPARE(backend.savedEditor()->name(), QString("RECIPE 1"));
        QTRY_VERIFY(find("recipeHeading") && find("recipeHeading")->property("text").toString() == "Favorites");
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, {}, at(find("slotList"), 0.4, 0.1));
        QCOMPARE(backend.savedEditor()->name(), QString("RECIPE 3"));
        QTest::keyClick(window, 'f');
        QCOMPARE(backend.savedEditor()->names().first(), QString("RECIPE 1"));
        QCOMPARE(backend.savedEditor()->name(), QString("RECIPE 3"));

        // Searching leaves the ones it finds; Enter takes the first, Escape
        // shows them all again.
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(find("recipeSearch")->hasActiveFocus());
        for (const char c : {'e', ' ', '1', '2'})
            QTest::keyClick(window, c);
        QTRY_VERIFY(find("slotList")->property("contentHeight").toReal() < 200);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.savedEditor()->name(), QString("RECIPE 12"));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(find("slotList")->property("contentHeight").toReal() > 700);

        // Words in any order; stepping stays among the ones found.
        find("recipeSearch")->setProperty("text", "chrome  recipe");
        const auto film = [&] { return backend.savedEditor()->currentRaw().value(0xD192); };
        backend.savedEditor()->setCurrent(int(backend.savedEditor()->names().indexOf("RECIPE 2")));
        for (int i = 0; i < 3; ++i) {
            QTest::keyClick(window, Qt::Key_PageDown, Qt::ControlModifier);
            QCOMPARE(film(), 11);
        }
        QVERIFY(backend.savedEditor()->name() != "RECIPE 2");
        // One it hides isn't deleted by a key.
        backend.savedEditor()->setCurrent(int(backend.savedEditor()->names().indexOf("RECIPE 3")));
        QTest::keyClick(window, Qt::Key_Delete);
        QTest::qWait(50);
        QVERIFY(!window->findChild<QObject *>("deleteDialog")->property("visible").toBool());

        // A click on a recipe takes the keyboard from the search.
        find("recipeSearch")->setProperty("text", "");
        find("recipeSearch")->forceActiveFocus();
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, {}, at(find("slotList"), 0.4, 0.5));
        QTRY_VERIFY(!find("recipeSearch")->hasActiveFocus());
        QTest::keyClick(window, 'e');
        QCOMPARE(find("recipeSearch")->property("text").toString(), QString());

        // Renaming keeps the letters, and leaves the list where it is.
        backend.savedEditor()->setCurrent(11);
        QTest::qWait(400);
        const qreal scrolled = find("slotList")->property("contentY").toReal();
        QVERIFY(scrolled > 700);
        find("nameField")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const QChar c : QString("Blåbær"))
            QTest::sendKeyEvent(QTest::Click, window, Qt::Key_unknown, QString(c), Qt::NoModifier);
        QCOMPARE(find("slotList")->property("contentY").toReal(), scrolled);
        QVERIFY(backend.updateRecipe());
        QCOMPARE(backend.savedEditor()->names().last(), QString("Blåbær"));
        QVERIFY(!backend.savedEditor()->anyDirty());
        warnings.removeIf([](const QString &w) { return w.contains("Error decoding"); });
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowPastesARecipe() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QMap<quint16, int> provia{{0xD190, 100}, {0xD191, 0}, {0xD192, 1}, {0xD195, 1}, {0xD199, 2}};
        QVERIFY(Recipes::saveSlots(dir.filePath("slots.json"), {{1, "EVERYDAY", provia, Recipe::fromSlot(provia)}}));
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Text: understood at once, named after its first line, used in the slot.
        QGuiApplication::clipboard()->setText("Harbour Fog\nFilm Simulation: Classic Chrome\nHighlight: -1\nISO: up to 3200");
        QTest::keySequence(window, QKeySequence::Paste);
        auto *dialog = window->findChild<QObject *>("pasteDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *name = window->findChild<QObject *>("pasteName");
        auto *text = window->findChild<QObject *>("pasteText");
        auto *use = window->findChild<QQuickItem *>("pasteUse");
        QVERIFY(name && text && use);
        QCOMPARE(name->property("text").toString(), QString("Harbour Fog"));
        QVERIFY(use->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.editor()->currentRaw()[0xD192], 11);
        QCOMPARE(backend.editor()->name(), QString("Harbour Fog"));

        // Saved instead: it's kept, and the Recipes page shows it.
        QTest::keySequence(window, QKeySequence::Paste);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keySequence(window, QKeySequence::Paste);
        QVERIFY(QMetaObject::invokeMethod(dialog, "save"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(window->property("page").toString(), QString("recipes"));
        QCOMPARE(backend.savedEditor()->names(), QStringList{"Harbour Fog"});
        QVERIFY(backend.previewSaved());
        // With no camera it can't be sent, and nothing pretends otherwise.
        QVERIFY(!window->findChild<QQuickItem *>("sendButton")->isEnabled());

        // Something else on the clipboard: it opens empty, with nothing to use.
        QGuiApplication::clipboard()->setText("a shopping list");
        QTest::keySequence(window, QKeySequence::Paste);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(text->property("text").toString(), QString());
        QVERIFY(!use->isEnabled());

        // Tab goes on to the name; it isn't typed.
        window->findChild<QQuickItem *>("pasteText")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Tab);
        QCOMPARE(text->property("text").toString(), QString());
        QVERIFY(!window->findChild<QQuickItem *>("pasteText")->hasActiveFocus());
        window->findChild<QQuickItem *>("pasteText")->forceActiveFocus();

        // A picture pasted into the open dialog is read into the text.
        QImage picture(800, 260, QImage::Format_RGB32);
        picture.fill(Qt::white);
        {
            QPainter painter(&picture);
            QFont font("Noto Sans");
            font.setPixelSize(32);
            painter.setFont(font);
            painter.drawText(picture.rect().adjusted(30, 30, -30, -30), Qt::AlignLeft, "Film Simulation: Velvia\nShadow: -2\nColor: +3");
        }
        QGuiApplication::clipboard()->setImage(picture);
        QTest::keySequence(window, QKeySequence::Paste);
        QTRY_VERIFY(backend.readingPicture());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.readingPicture(), 30000);
        QTRY_VERIFY(use->isEnabled());
        QCOMPARE(RecipeText::parse(text->property("text").toString()).values,
                 (QMap<quint16, int>{{0xD192, 2}, {0xD19E, -20}, {0xD19F, 30}}));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.recipePicture(), QString());
        QGuiApplication::clipboard()->clear();

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        // No camera, no card, an empty library, and no device watching.
        Backend backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"});

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // The camera's page comes first; the photos are on 2.
        QCOMPARE(window->property("page").toString(), QString("camera"));
        QTest::keyClick(window, '2');
        // No camera and an empty library: the window says what to do.
        auto *status = item(window->contentItem(), "status");
        QVERIFY(status);
        QCOMPARE(status->property("text").toString(), QString("Connect the camera in USB CARD READER mode to import"));
        auto *empty = item(window->contentItem(), "empty");
        QVERIFY(empty && empty->isVisible());
        QTest::keyClick(window, Qt::Key_Space);  // nothing to import; does nothing
        QVERIFY(!backend.importing());

        // Nothing to import, so the button is off and its caption muted
        // rather than drawn as if it could be pressed.
        auto *button = item(window->contentItem(), "importButton");
        QVERIFY(button);
        QVERIFY(!button->isEnabled());
        QVERIFY(button->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>()
                != theme.accentForeground());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowIntroducesItselfOnce() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("language"), "en"));
        QVERIFY(write(dir.filePath("DSCF0001.RAF"), "raw bytes"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QStringList warnings;
        // Every start is a window and a backend of its own, on the same files.
        struct Start {
            std::unique_ptr<Backend> backend;
            std::unique_ptr<QQmlApplicationEngine> engine;
            QQuickWindow *window = nullptr;
            QObject *welcome() const { return window->findChild<QObject *>("welcome"); }
            bool shown() const { return welcome() && welcome()->property("opened").toBool(); }
            int page() const { return welcome() ? welcome()->property("page").toInt() : -1; }
        };
        const auto start = [&](const QString &photo = {}, bool greets = true) {
            Start s;
            s.backend.reset(new Backend({{dir.path() + "/media"}, dir.path() + "/library", dir.path() + "/sysfs", false, dir.path() + "/slots.json",
                                         dir.path() + "/previews", dir.path() + "/backups", dir.path() + "/folders.json", dir.path() + "/live", dir.path() + "/recipes.json"}));
            if (!photo.isEmpty())
                s.backend->setViewing(photo);
            s.engine.reset(new QQmlApplicationEngine);
            connect(s.engine.get(), &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
                for (const auto &error : errors)
                    warnings << error.toString();
            });
            s.engine->rootContext()->setContextProperty("translator", &translator);
            s.engine->rootContext()->setContextProperty("theme", &theme);
            s.engine->rootContext()->setContextProperty("backend", s.backend.get());
            if (greets)
                s.engine->setInitialProperties({{"greets", true}});
            s.engine->load(QUrl("qrc:/Main.qml"));
            s.window = s.engine->rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(s.engine->rootObjects().first());
            if (s.window && QTest::qWaitForWindowExposed(s.window)) {
                s.window->requestActivate();
                (void)QTest::qWaitForWindowActive(s.window);
            }
            return s;
        };
        const auto click = [](const Start &s, const QString &name) {
            QQuickItem *i = nullptr;
            const bool there = QTest::qWaitFor([&] { i = item(s.window->contentItem(), name); return i && i->isVisible() && i->isEnabled(); });
            QTest::qWait(250);  // a dialog fades in
            if (there)
                QTest::mouseClick(s.window, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
            return there;
        };

        // Not over a photo the app was started with, and that doesn't count
        // as having seen it. Without being asked for it stays away too.
        for (const auto &[photo, greets] : {std::pair(dir.filePath("DSCF0001.RAF"), true), std::pair(QString(), false)}) {
            const Start s = start(photo, greets);
            QVERIFY(s.window);
            QTest::qWait(300);
            QVERIFY(!s.welcome());
            QVERIFY(!s.backend->settings()->introduced());
        }
        {
            const Start s = start();
            QVERIFY(s.window);
            QTRY_VERIFY(s.shown());
            QCOMPARE(s.page(), 0);
            QVERIFY(!s.backend->settings()->introduced());
            // Nothing to go back to; the arrows stop at the ends.
            QVERIFY(!item(s.window->contentItem(), "welcomeBack")->isEnabled());
            QTest::keyClick(s.window, Qt::Key_Left);
            QCOMPARE(s.page(), 0);
            QTest::keyClick(s.window, Qt::Key_Right);
            QCOMPARE(s.page(), 1);
            QTest::keyClick(s.window, Qt::Key_Left);
            QCOMPARE(s.page(), 0);
            // Next has the keyboard.
            QTest::keyClick(s.window, Qt::Key_Space);
            QCOMPARE(s.page(), 1);
            QTest::keyClick(s.window, Qt::Key_Return);
            QCOMPARE(s.page(), 2);
            QTest::keyClick(s.window, Qt::Key_Right);
            QCOMPARE(s.page(), 2);
            QVERIFY(click(s, "welcomeBack"));
            QCOMPARE(s.page(), 1);
            // Back goes with the first page, and hands the keyboard to Next.
            QVERIFY(click(s, "welcomeBack"));
            QCOMPARE(s.page(), 0);
            QTest::keyClick(s.window, Qt::Key_Space);
            QCOMPARE(s.page(), 1);
            QVERIFY(click(s, "welcomeDot2"));
            QCOMPARE(s.page(), 2);
            QVERIFY(click(s, "welcomeDot0"));
            QCOMPARE(s.page(), 0);
            // The window's own keys are off under it.
            const QString page = s.window->property("page").toString();
            for (const char key : {'2', '3', '?'})
                QTest::keyClick(s.window, key);
            QCOMPARE(s.window->property("page").toString(), page);
            QVERIFY(!s.window->findChild<QObject *>("help")->property("visible").toBool());
            QVERIFY(click(s, "welcomeSkip"));
            // It's gone altogether, and has been seen.
            QTRY_VERIFY(!s.welcome());
            QVERIFY(s.backend->settings()->introduced());
            QTest::keyClick(s.window, '2');
            QCOMPARE(s.window->property("page").toString(), QString("photos"));
        }
        {
            const Start s = start();
            QVERIFY(s.window);
            QTest::qWait(300);
            QVERIFY(!s.welcome());

            // Again from the shortcuts, to the end.
            QTest::keyClick(s.window, '?');
            QVERIFY(click(s, "helpWelcome"));
            QTRY_VERIFY(s.shown());
            QCOMPARE(s.page(), 0);
            for (int i = 0; i < 3; ++i)
                QTest::keyClick(s.window, Qt::Key_Space);
            QTRY_VERIFY(!s.welcome());

            // And from the settings, which are closed by then; Escape skips.
            auto *settings = s.window->findChild<QObject *>("settingsDialog");
            QMetaObject::invokeMethod(settings, "open");
            QTRY_VERIFY(settings->property("opened").toBool());
            QMetaObject::invokeMethod(item(s.window->contentItem(), "settingsWelcome"), "clicked");
            QTRY_VERIFY(s.shown());
            QVERIFY(!settings->property("visible").toBool());
            QTest::keyClick(s.window, Qt::Key_Right);
            QCOMPARE(s.page(), 1);
            QTest::keyClick(s.window, Qt::Key_Escape);
            QTRY_VERIFY(!s.welcome());

            // It waits for a dialog that is open.
            QMetaObject::invokeMethod(settings, "open");
            QTRY_VERIFY(settings->property("opened").toBool());
            s.window->setProperty("introduce", true);
            QTest::qWait(300);
            QVERIFY(!s.welcome());
            QMetaObject::invokeMethod(settings, "close");
            QTRY_VERIFY(s.shown());

            // Every page fits the smallest window: the lines and the buttons
            // are inside it, and no line is cut.
            s.window->resize(s.window->minimumWidth(), s.window->minimumHeight());
            QVERIFY(write(dir.filePath("language"), "da"));
            QTRY_COMPARE(translator.language(), QString("da"));
            s.engine->retranslate();
            for (int page = 0; page < 3; ++page) {
                s.welcome()->setProperty("page", page);
                QTest::qWait(100);
                QCOMPARE(s.welcome()->property("page").toInt(), page);
                int lines = 0;
                QList<QQuickItem *> all{s.window->contentItem()};
                while (!all.isEmpty()) {
                    auto *i = all.takeFirst();
                    all << i->childItems();
                    if (!i->isVisible() || i->objectName() != "welcomeLine")
                        continue;
                    ++lines;
                    QVERIFY(i->height() >= i->implicitHeight());
                    const qreal bottom = i->mapToScene({0, i->height()}).y();
                    QVERIFY(bottom < item(s.window->contentItem(), "welcomeNext")->mapToScene({0, 0}).y() - 18);
                }
                QCOMPARE(lines, 3);
            }
            // Right to left, the next page is to the left.
            QVERIFY(write(dir.filePath("language"), "ar"));
            QTRY_COMPARE(QGuiApplication::layoutDirection(), Qt::RightToLeft);
            s.welcome()->setProperty("page", 0);
            QTest::keyClick(s.window, Qt::Key_Left);
            QCOMPARE(s.page(), 1);
            QTest::keyClick(s.window, Qt::Key_Right);
            QCOMPARE(s.page(), 0);
            QVERIFY(write(dir.filePath("language"), "en"));
            QTRY_COMPARE(QGuiApplication::layoutDirection(), Qt::LeftToRight);
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(FilmdialTests)
#include "filmdial_tests.moc"
