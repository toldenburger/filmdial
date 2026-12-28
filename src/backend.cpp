#include "backend.h"

#include <QMimeData>
#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QSaveFile>
#include <QUrl>
#include <QPointer>
#include <QQmlEngine>

#include <algorithm>

#include "advisor.h"
#include "cardmounter.h"
#include "devicewatcher.h"
#include "labeler.h"
#include "ptpcamera.h"
#include "exporter.h"
#include "filepicker.h"
#include "kept.h"
#include "rawconvert.h"
#include "recipetext.h"
#include "textreader.h"
#include "recipefields.h"
#include "smallpictures.h"
#include "thumbnailer.h"

namespace {

constexpr quint16 kSlotSelect = 0xD18C;

} // namespace

Backend::Backend(QObject *parent)
    : Backend([] {
          Paths paths{Importer::defaultMountRoots(), Importer::defaultLibrary()};
          paths.background = true;
          paths.collection = ":/collection.json";
          return paths;
      }(), parent) {}

Backend::Backend(const Paths &paths, QObject *parent, FilePicker *picker)
    : QObject(parent), m_paths(paths), m_picker(picker) {
    if (m_paths.slotsPath.isEmpty())
        m_paths.slotsPath = Recipes::defaultSlotsPath();
    if (m_paths.backupDir.isEmpty())
        m_paths.backupDir = Recipes::defaultBackupDir();
    if (m_paths.previewCache.isEmpty())
        m_paths.previewCache = Thumbnailer::defaultCache();
    if (m_paths.liveCache.isEmpty())
        m_paths.liveCache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/filmdial/live";
    // Renders from an earlier run mean nothing now.
    QDir(m_paths.liveCache).removeRecursively();
    if (m_paths.foldersPath.isEmpty())
        m_paths.foldersPath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/filmdial/folders.json";
    if (m_paths.recipesPath.isEmpty())
        m_paths.recipesPath = Recipes::defaultRecipesPath();
    if (!m_picker)
        m_picker = FilePicker::create(this);
    connect(m_picker, &FilePicker::failed, this, [this](const QString &error) { setMessage(error); });
    connect(m_picker, &FilePicker::folderChosen, this, [this](const QString &path, FilePicker::Purpose purpose) {
        if (purpose == FilePicker::AddToLibrary) {
            addFolder(path);
        } else if (purpose == FilePicker::ConvertTo) {
            m_settings.setConvertFolder(QDir::cleanPath(path));
        } else if (purpose == FilePicker::ExportAlwaysTo) {
            m_settings.setExportFolder(QDir::cleanPath(path));
        } else if (purpose == FilePicker::CardTo) {
            saveCard(path);
        } else if (purpose == FilePicker::ImportAlwaysTo) {
            setLibrary(path);
        } else {
            m_settings.setLastExport(path);
            const PendingExport pending = std::exchange(m_pendingExport, {});
            exportTo(pending.paths, pending.raw, pending.jxl, path);
        }
    });
    connect(&m_settings, &Settings::failed, this, [this](const QString &error) { setMessage(error); });
    m_settings.load(besideFolders("settings.json"));
    // A library given for this run goes before the one chosen.
    if (!m_settings.library().isEmpty() && !qEnvironmentVariableIsSet("FILMDIAL_LIBRARY"))
        m_paths.library = m_settings.library();
    const auto keptFile = [this](const QString &path) {
        QString aside;
        const QJsonDocument document = Kept::read(path, &aside);
        if (!aside.isEmpty())
            setMessage(tr("%1 couldn't be read, so it starts afresh. The old file is kept as %2.").arg(path, aside));
        return document;
    };
    if (const QJsonObject kept = keptFile(besideFolders("conversions.json")).object(); !kept.isEmpty()) {
        QHash<QString, QString> rafs;
        for (auto it = kept.begin(); it != kept.end(); ++it)
            rafs.insert(it.key(), it.value().toString());
        m_photos.setElsewhere(rafs);
    }
    for (const QJsonValue &path : keptFile(besideFolders("stars.json")).array())
        m_stars << path.toString();
    m_photos.setStars(m_stars);
    m_thumbs = new Thumbnailer(m_paths.previewCache, this);
    connect(m_thumbs, &Thumbnailer::ready, this, [this](const QString &path, const QString &preview) {
        m_photos.setPreview(path, preview);
        m_cardsTimer->start();
        if (path == m_previewRaw)
            emit previewChanged();
        if (path == m_viewing)
            updateVersions();
        if (path == m_four->raf())
            m_four->setShot(QUrl::fromLocalFile(preview).toString());
    });
    m_raws = new RawStrip(m_thumbs, this);
    QFile strip(stripPath());
    if (strip.open(QIODevice::ReadOnly)) {
        const QJsonObject was = QJsonDocument::fromJson(strip.readAll()).object();
        m_rawFolder = was.value("folder").toString();
        m_place = was.value("place").toString();
    }
    connect(&m_photos, &PhotoModel::previewsWanted, m_thumbs, &Thumbnailer::makeFirst);
    // One camera job at a time: the camera answers one session only.
    m_cameraThread.setMaxThreadCount(1);
    m_readThread.setMaxThreadCount(1);

    m_labeler = new Labeler(m_paths.previewCache + "/labels.json", this);
    m_cardsTimer = new QTimer(this);
    m_cardsTimer->setSingleShot(true);
    m_cardsTimer->setInterval(150);
    connect(m_cardsTimer, &QTimer::timeout, this, &Backend::updateSlotCards);
    // A preview waits for the edits to settle: a spin box clicked five
    // times renders once.
    m_previewTimer = new QTimer(this);
    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(700);
    connect(m_previewTimer, &QTimer::timeout, this, &Backend::renderPreview);
    m_four = new FourUp(m_paths.liveCache, [this](const QString &raf, const QMap<quint16, int> &raw, const QString &target, FourUp::Done done) {
        renderInto(raf, raw, target, done);
    }, this);
    m_crop = new Cropper(this);
    connect(this, &Backend::slotsChanged, m_four, [this] { m_four->setRecipes(convertSlots()); });
    connect(this, &Backend::stateChanged, m_four, [this] { m_four->setReady(cameraMode() == 1 && !m_writing); });
    for (RecipeEditor *editor : {&m_editor, &m_savedEditor})
        connect(editor, &RecipeEditor::changed, this, [this] {
            emit previewChanged();  // stale or not
            schedulePreview();
        });
    // The camera arriving in RAW CONV. mode, or a save finishing, may be
    // what a preview was waiting for.
    connect(this, &Backend::stateChanged, this, [this] {
        emit previewChanged();
        schedulePreview();
    });
    connect(m_labeler, &Labeler::labelled, this, [this](const QList<Labeler::Label> &labels) {
        m_photos.setLabels(labels);
        m_cardsTimer->start();
        // The viewer shows labels too, its conversions' included.
        const QString folder = m_viewing.isEmpty() ? QString() : QFileInfo(m_viewing).path() + "/";
        if (!folder.isEmpty() && std::any_of(labels.begin(), labels.end(), [&](const Labeler::Label &l) { return l.path.startsWith(folder); }))
            updateVersions();
    });
    connect(m_labeler, &Labeler::failed, this, [this](const QString &error) { setMessage(error); });
    loadRecipes();
    setSlots(Recipes::loadSlots(m_paths.slotsPath));

    // The added folders, newest first; one gone missing (an unplugged drive)
    // stays listed, empty, until removed.
    const QJsonArray folders = keptFile(m_paths.foldersPath).array();
    for (const QJsonValue &folder : folders)
        if (!folder.toString().isEmpty())
            m_folders << folder.toString();
    reload();

    m_mounter = new CardMounter(this);
    connect(m_mounter, &CardMounter::failed, this, [this](const QString &error) { setMessage(error); });
    connect(this, &Backend::imported, this, [this](const QString &path) {
        // A list being read now may have been made before it came.
        if (m_reading)
            m_arrived << path;
        m_photos.add(path);
        m_rawsDirty = true;
        m_cardsTimer->start();
        m_labeler->label({{path}});
    });
    if (m_paths.watchDevices) {
        m_watcher = new DeviceWatcher(this);
        connect(m_watcher, &DeviceWatcher::changed, this, &Backend::refresh);
    }
    refresh();
}

Backend::~Backend() {
    // Let a running camera job finish before the members it reports to go;
    // of a selection, that's the photo it's at.
    stopConverting();
#ifdef Q_OS_MACOS
    // Waiting runs the event loop there, and nothing may start a new job.
    blockSignals(true);
    m_previewTimer->stop();
#endif
    PtpLink::waitForDone(m_cameraThread);
    m_textThread.waitForDone();
    if (m_stopReading)
        *m_stopReading = true;
    m_readThread.waitForDone();
    m_trashThread.waitForDone();
}

QString Backend::smallPictures(QObject *window) {
    if (QQmlEngine *engine = qmlEngine(window); engine && !engine->imageProvider("small"))
        engine->addImageProvider("small", new SmallPictures(m_paths.previewCache + "/small"));
    return "image://small/";
}

QStringList Backend::slotNames() const {
    QStringList names;
    for (const Slot &slot : m_slots)
        names << QString("C%1 %2").arg(slot.number).arg(slot.name);
    return names;
}

QStringList Backend::convertNames() const {
    QStringList names = slotNames();
    for (const Slot &recipe : m_saved)
        names << recipe.name;
    return names;
}

void Backend::setMessage(const QString &message, bool error) {
    if (m_message == message && m_messageIsError == error)
        return;
    m_message = message;
    m_messageIsError = error;
    emit messageChanged();
}

namespace {

// An added folder can be a whole disk, so looking for the folders with RAFs
// in it stops at a depth and a number of them.
constexpr int kDepth = 5, kFolders = 1000;

struct Request {
    QString library, place, rawFolder;
    QStringList folders;
    bool all = false;  // the library and the added folders, not just `place`
};

// Every list the GUI thread will want for a request.
FolderLists readAll(const Request &request, const std::atomic_bool *stop) {
    FolderLists lists;
    const auto read = [&](const QString &folder, bool dated) {
        const auto known = lists.constFind(folder);
        if (!folder.isEmpty() && !*stop && (known == lists.constEnd() || (dated && !known->dated)))
            lists.insert(folder, FolderList::read(folder, dated, stop));
        return lists.value(folder);
    };
    const bool inLibrary = request.place == request.library;
    // What's on screen first, then the rest.
    if (!inLibrary)
        for (const QString &folder : read(request.place, true).folders)
            read(folder, false);
    if (request.rawFolder != request.library)
        read(request.rawFolder, true);
    if (!request.all)
        return lists;
    for (const QString &day : read(request.library, false).folders)
        if (QDate::fromString(QFileInfo(day).fileName(), "yyyy-MM-dd").isValid())
            read(day, true);
    QList<std::pair<QString, int>> todo;
    for (const QString &folder : request.folders) {
        read(folder, true);
        todo << std::pair{folder, 0};
    }
    QSet<QString> seen;
    while (!todo.isEmpty() && seen.size() < kFolders && !*stop) {
        const auto [path, depth] = todo.takeFirst();
        if (seen.contains(path))
            continue;
        seen.insert(path);
        const QStringList inside = read(path, false).realFolders;
        if (depth < kDepth)
            for (const QString &folder : inside)
                todo << std::pair{folder, depth + 1};
    }
    return lists;
}

} // namespace

void Backend::reload() {
    m_wanted.reload = true;
    gather();
}

void Backend::gather() {
    if (!m_paths.background) {
        gathered();
        return;
    }
    if (m_stopReading)
        *m_stopReading = true;
    const auto stop = m_stopReading = std::make_shared<std::atomic_bool>(false);
    m_reading = true;
    emit placeChanged();
    const Request request{m_paths.library, m_place, m_rawFolder, m_folders, m_wanted.reload};
    QPointer<Backend> self(this);
    m_readThread.start([self, request, stop] {
        const FolderLists lists = readAll(request, stop.get());
        if (*stop)
            return;
        QMetaObject::invokeMethod(self, [self, lists, stop] {
            if (!self || self->m_stopReading != stop)
                return;
            self->m_photos.setLists(lists);
            self->gathered();
            self->m_photos.setLists({});
        }, Qt::QueuedConnection);
    });
}

void Backend::gathered() {
    m_reading = false;
    const Wanted wanted = std::exchange(m_wanted, {});
    if (wanted.reload)
        reloadNow();
    for (const QString &path : std::exchange(m_arrived, {})) {
        m_photos.add(path);
        m_labeler->label({{path}});
    }
    if (wanted.open)
        openNow();
    if (wanted.strip) {
        m_photos.read(m_rawFolder);
        fillStrip();
    }
    emit placeChanged();
}

void Backend::reloadNow() {
    if (!holds(m_place) || (!m_place.isEmpty() && m_place != m_paths.library && !m_photos.listing(m_place, false).exists))
        m_place.clear();
    m_placeMissing = false;
    m_photos.load(m_paths.library, m_folders);
    m_photos.open(m_place);
    if (holds(m_rawFolder) && !m_rawFolder.isEmpty() && m_rawFolder != m_paths.library)
        m_photos.read(m_rawFolder);
    m_rawsDirty = true;
    m_cardsTimer->start();
    m_labeler->label(m_photos.toLabel());
    findRawFolders();
    // With every label in already there's nothing to let settle.
    if (!m_labeler->working())
        updateSlotCards();
}

// The top, the library, or a folder inside an added one.
bool Backend::holds(const QString &place) const {
    return place.isEmpty() || place == m_paths.library
           || std::any_of(m_folders.begin(), m_folders.end(),
                          [&](const QString &folder) { return place == folder || place.startsWith(folder + "/"); });
}

QVariantList Backend::trail() const {
    if (m_place.isEmpty())
        return {};
    if (m_place == m_paths.library)
        return {QVariantMap{{"name", tr("Imported photos")}, {"path", m_place}}};
    // From the outermost added folder that holds it.
    QString root = m_place;
    for (const QString &folder : m_folders)
        if (folder.size() < root.size() && m_place.startsWith(folder + "/"))
            root = folder;
    QVariantList trail;
    for (QString path = m_place; path.size() >= root.size(); path = QFileInfo(path).path())
        trail.prepend(QVariantMap{{"name", QFileInfo(path).fileName()}, {"path", path}});
    return trail;
}

bool Backend::openPlace(const QString &place) {
    if (!holds(place))
        return false;
    m_place = place;
    m_placeMissing = false;
    m_photos.setRecipe({});
    if (m_paths.background)
        m_photos.expect(place);
    m_wanted.open = true;
    gather();
    return true;
}

void Backend::openNow() {
    m_photos.open(m_place);
    // The default library is only made by the first import.
    m_placeMissing = !m_place.isEmpty() && (m_place != m_paths.library || !m_settings.library().isEmpty()) && !m_photos.listing(m_place, false).exists;
    m_labeler->label(m_photos.toLabel(true));
    if (!m_photos.rawsIn(m_place).isEmpty())
        m_rawFolder = m_place;
    QDir().mkpath(QFileInfo(stripPath()).path());
    QSaveFile save(stripPath());
    save.setDirectWriteFallback(false);
    // Forgetting where it was costs a click, so it isn't reported.
    if (save.open(QIODevice::WriteOnly)
        && save.write(QJsonDocument(QJsonObject{{"folder", m_rawFolder}, {"place", m_place}}).toJson()) > 0)
        save.commit();
    m_rawsDirty = false;
    fillStrip();
}

QVariantMap Backend::rawFolderAt(const QString &path) const {
    if (path == m_paths.library)
        return {{"name", tr("Imported photos")}, {"trail", tr("Imported photos")}, {"path", path}};
    QString root = path;
    for (const QString &folder : m_folders)
        if (folder.size() < root.size() && path.startsWith(folder + "/"))
            root = folder;
    return {{"name", QFileInfo(path).fileName()},
            {"trail", path.mid(QFileInfo(root).path().size()).split('/', Qt::SkipEmptyParts).join(" \u203a ")},
            {"path", path}};
}

// The folders with RAFs, for the menu above the strip. The Photos page
// reaches the ones too deep to be looked for.
void Backend::findRawFolders() {
    QStringList found;
    QSet<QString> seen;
    QList<std::pair<QString, int>> todo;
    for (const QString &folder : std::as_const(m_folders))
        todo << std::pair{folder, 0};
    while (!todo.isEmpty() && seen.size() < kFolders) {
        const auto [path, depth] = todo.takeFirst();
        if (seen.contains(path))
            continue;
        seen.insert(path);
        const FolderList list = m_photos.listing(path, false);
        if (list.raws > 0)
            found << path;
        if (depth < kDepth)
            for (const QString &folder : list.realFolders)
                todo << std::pair{folder, depth + 1};
    }
    found.sort(Qt::CaseInsensitive);
    m_rawFolders.clear();
    if (!m_photos.rawsIn(m_paths.library).isEmpty())
        m_rawFolders << rawFolderAt(m_paths.library);
    for (const QString &path : std::as_const(found))
        m_rawFolders << rawFolderAt(path);
}

void Backend::chooseFolder() {
    m_picker->chooseFolder(tr("Add a folder of photos"), tr("Add"), QDir::homePath(), FilePicker::AddToLibrary);
}

bool Backend::addFolder(const QString &path) {
    const QFileInfo info(path);
    const QString folder = info.canonicalFilePath();
    const QString library = QFileInfo(m_paths.library).canonicalFilePath();
    if (!info.isDir() || folder.isEmpty()) {
        setMessage(tr("%1 isn't a folder").arg(path));
        return false;
    }
    // The library shows its own days already; a folder holding it would
    // show them twice.
    if (!library.isEmpty() && (folder == library || folder.startsWith(library + "/") || library.startsWith(folder + "/"))) {
        setMessage(tr("%1 is part of the library already").arg(folder));
        return false;
    }
    m_folders.removeAll(folder);
    m_folders.prepend(folder);
    if (storeFolders())
        setMessage({});
    // Straight into it.
    m_place = folder;
    emit foldersChanged();
    reload();
    return openPlace(folder);
}

void Backend::removeFolder(const QString &path) {
    if (!m_folders.removeAll(path))
        return;
    storeFolders();
    emit foldersChanged();
    reload();
}

namespace {

// The first few of a long list: a folder of someone else's RAFs shouldn't
// fill the window.
QString firstFew(const QStringList &lines) {
    constexpr int kShown = 3;
    QString text = lines.mid(0, kShown).join("; ");
    if (lines.size() > kShown)
        text += "; " + Backend::tr("and %Ln more", "", int(lines.size()) - kShown);
    return text;
}

} // namespace

void Backend::exportPhotos(const QStringList &paths, bool raw, bool jxl) {
    if (m_exporting || paths.isEmpty() || (!raw && !jxl))
        return;
    if (!m_settings.exportFolder().isEmpty()) {
        exportTo(paths, raw, jxl, m_settings.exportFolder());
        return;
    }
    m_pendingExport = {paths, raw, jxl};
    const QString last = m_settings.lastExport();
    m_picker->chooseFolder(tr("Export to"), tr("Export"),
                           QFileInfo(last).isDir() ? last : QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                           FilePicker::ExportTo);
}

void Backend::exportTo(const QStringList &paths, bool raw, bool jxl, const QString &folder) {
    if (m_exporting)
        return;
    if (!QFileInfo(folder).isDir()) {
        setMessage(tr("The folder %1 wasn't found").arg(folder));
        return;
    }
    const Exporter::Plan plan = Exporter::plan(paths, raw, jxl, [this](const QString &raf) {
        return (m_photos.hasRead(QFileInfo(raf).path()) ? m_photos.beside(raf) : Exporter::jpegsOf(raf)) + m_photos.elsewhere(raf);
    });
    if (plan.jobs.isEmpty()) {
        setMessage(tr("Nothing to export. %1").arg(firstFew(plan.skipped)));
        return;
    }
    m_exporting = true;
    m_exportDone = 0;
    m_exportTotal = int(plan.jobs.size());
    setMessage({});
    emit stateChanged();
    emit progressChanged();

    QPointer<Backend> self(this);
    QThreadPool::globalInstance()->start([self, plan, folder, quality = m_settings.jxlQuality()] {
        QEventLoopLocker keepRunning;
        QStringList errors;
        int written = 0;
        for (const Exporter::Job &job : plan.jobs) {
            QString error;
            if (Exporter::run(job, folder, &error, quality).isEmpty())
                errors << error;
            else
                ++written;
            QMetaObject::invokeMethod(self, [self] {
                if (self) {
                    ++self->m_exportDone;
                    emit self->progressChanged();
                }
            }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(self, [self, written, errors, skipped = plan.skipped, folder] {
            if (!self)
                return;
            self->m_exporting = false;
            QString message = tr("Exported %Ln files to %1.", "", written).arg(folder);
            if (!skipped.isEmpty())
                message += " " + tr("Skipped: %1.").arg(firstFew(skipped));
            if (!errors.isEmpty())
                message += " " + firstFew(errors) + ".";
            self->setMessage(message, !errors.isEmpty() || written == 0);
            if (self->m_windowClosed && self->m_notify)
                self->m_notify(tr("Export finished"), message);
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    });
}

void Backend::setSlots(const QList<Slot> &slotList) {
    m_slots = slotList;
    m_labeler->setSlots(convertSlots());
    m_editor.setSlots(slotList);
    emit slotsChanged();
    updateSlotCards();
}

QVariantList Backend::cardsOf(const QList<Slot> &slotList) const {
    QVariantList cards;
    for (const Slot &slot : slotList) {
        // A RAF's preview may still have to come out of it; it's back here
        // when it has.
        const bool chosen = !slot.example.isEmpty() && QFileInfo::exists(slot.example);
        QString picture = chosen ? slot.example : m_photos.newestWith(slot.name);
        if (picture.endsWith(".RAF", Qt::CaseInsensitive)) {
            const QString raf = picture;
            picture = m_thumbs->previewFor(raf);
            if (!m_thumbs->has(raf)) {
                m_thumbs->make({raf});
                picture.clear();
            }
        }
        cards << QVariantMap{{"number", slot.number},
                             {"name", slot.name},
                             {"favorite", slot.favorite},
                             {"maker", slot.maker},
                             {"link", slot.link},
                             {"film", slot.recipe.values.value(0xD192)},
                             {"filmName", slot.recipe.filmName()},
                             {"details", RecipeFields::describe(slot.recipe.values)},
                             // It overrides highlight and shadow, and stays
                             // as it is when a recipe is written.
                             {"rangePriority", slot.raw.value(0xD191) != 0},
                             {"picture", picture.isEmpty() ? QString() : QUrl::fromLocalFile(picture).toString()}};
    }
    return cards;
}

void Backend::retranslate() {
    m_editor.retranslate();
    m_savedEditor.retranslate();
    findRawFolders();
    updateSlotCards();
    emit placeChanged();
}

void Backend::updateSlotCards() {
    m_photos.settle();
    const QVariantList cards = cardsOf(m_slots), saved = cardsOf(m_saved);
    if (!m_reading && std::exchange(m_rawsDirty, false))
        fillStrip();
    if (cards == m_slotCards && saved == m_savedCards)
        return;
    m_slotCards = cards;
    m_savedCards = saved;
    emit slotCardsChanged();
}

void Backend::fillStrip() {
    // Never opened, removed from the library, or empty (an unplugged disk):
    // the first folder that has something.
    if (m_reading)
        return;  // it's filled when they're in
    if (m_rawFolder.isEmpty() || !holds(m_rawFolder) || m_photos.rawsIn(m_rawFolder).isEmpty()) {
        m_rawFolder = m_rawFolders.value(0).toMap().value("path").toString();
        if (!m_rawFolder.isEmpty() && m_rawFolder != m_paths.library && !m_photos.hasRead(m_rawFolder)) {
            if (m_paths.background) {
                m_wanted.strip = true;
                gather();
                return;
            }
            m_photos.read(m_rawFolder);
        }
        emit placeChanged();
    }
    if (!m_rawFolder.isEmpty()
        && std::none_of(m_rawFolders.begin(), m_rawFolders.end(),
                        [this](const QVariant &f) { return f.toMap().value("path").toString() == m_rawFolder; }))
        m_rawFolders << rawFolderAt(m_rawFolder);
    m_raws->setRaws(m_photos.rawsIn(m_rawFolder));
    if (rawIndex() < 0 && m_raws->count() > 0)
        setPreviewRaw(m_raws->at(0));
    else
        emit previewChanged();  // its place in the strip
}

QString Backend::besideFolders(const QString &name) const {
    return QFileInfo(m_paths.foldersPath).path() + "/" + name;
}

QString Backend::stripPath() const {
    return besideFolders("strip.json");
}

QString Backend::rafOf(const QString &path) const {
    if (m_photos.isRaw(path))
        return path;
    const QString raf = m_photos.rafOf(path);
    return raf.isEmpty() ? Exporter::rawFor(path) : Exporter::rawFor(raf);
}

void Backend::converted(const QString &target, const QString &raf) {
    if (QFileInfo(target).path() != QFileInfo(raf).path()) {
        m_photos.addElsewhere(target, raf);
        // Cameras use a file name again after 9999 photos, so the name alone
        // doesn't tell which RAF it was.
        QFile kept(besideFolders("conversions.json"));
        QJsonObject rafs;
        if (kept.open(QIODevice::ReadOnly))
            rafs = QJsonDocument::fromJson(kept.readAll()).object();
        kept.close();
        rafs[target] = raf;
        QSaveFile save(kept.fileName());
        save.setDirectWriteFallback(false);
        if (!save.open(QIODevice::WriteOnly) || save.write(QJsonDocument(rafs).toJson()) < 0 || !save.commit())
            setMessage(tr("Couldn't note which photo %1 was made from").arg(QFileInfo(target).fileName()));
    }
    emit imported(target);
}

void Backend::chooseFolderFor(const QString &what) {
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const auto from = [&](const QString &folder) { return folder.isEmpty() ? pictures : folder; };
    if (what == "convert")
        m_picker->chooseFolder(tr("Save converted photos in"), tr("Choose"), from(m_settings.convertFolder()), FilePicker::ConvertTo);
    else if (what == "export")
        m_picker->chooseFolder(tr("Export to"), tr("Choose"), from(m_settings.exportFolder()), FilePicker::ExportAlwaysTo);
    else if (what == "import")
        m_picker->chooseFolder(tr("Import photos to"), tr("Choose"), from(m_paths.library), FilePicker::ImportAlwaysTo);
}

bool Backend::setLibrary(const QString &path) {
    const QString folder = QFileInfo(path).canonicalFilePath(), before = m_paths.library;
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        setMessage(tr("%1 isn't a folder").arg(path));
        return false;
    }
    if (m_importing) {
        setMessage(tr("Photos are being imported. Change the folder when that's done."));
        return false;
    }
    if (folder == QFileInfo(before).canonicalFilePath())
        return true;
    QStringList earlier = m_settings.earlierLibraries();
    earlier.removeAll(folder);
    earlier.removeAll(before);
    earlier.prepend(before);
    // What was imported before stays in view, as a folder of its own.
    m_folders.removeAll(folder);
    if (!m_photos.rawsIn(before).isEmpty() && !holds(QFileInfo(before).path()) && !m_folders.contains(before))
        m_folders.prepend(before);
    storeFolders();
    m_paths.library = folder;
    m_settings.setLibrary(folder, earlier);
    emit libraryChanged();
    emit foldersChanged();
    reload();
    return true;
}

bool Backend::storeFolders() {
    QDir().mkpath(QFileInfo(m_paths.foldersPath).path());
    QSaveFile save(m_paths.foldersPath);
    save.setDirectWriteFallback(false);
    if (save.open(QIODevice::WriteOnly) && save.write(QJsonDocument(QJsonArray::fromStringList(m_folders)).toJson()) >= 0
        && save.commit())
        return true;
    setMessage(tr("Couldn't save the list of folders in %1").arg(QFileInfo(m_paths.foldersPath).path()));
    return false;
}

void Backend::toggleStars(const QStringList &paths) {
    const QStringList raws = rawsOf(paths);
    if (raws.isEmpty())
        return;
    QSet<QString> stars = m_stars;
    const bool all = std::all_of(raws.begin(), raws.end(), [&](const QString &raf) { return stars.contains(raf); });
    for (const QString &raf : raws) {
        if (all)
            stars.remove(raf);
        else
            stars.insert(raf);
    }
    QStringList list(stars.begin(), stars.end());
    list.sort();
    const QString file = besideFolders("stars.json");
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile save(file);
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly) || save.write(QJsonDocument(QJsonArray::fromStringList(list)).toJson()) < 0 || !save.commit()) {
        setMessage(tr("Couldn't save the stars in %1").arg(QFileInfo(file).path()));
        return;
    }
    m_stars = stars;
    m_photos.setStars(stars);
    emit starsChanged();
}

QStringList Backend::trashFiles(const QStringList &paths) const {
    QStringList files;
    for (const QString &path : paths) {
        files << path;
        // Asked of the disk, not of what was read a while ago.
        if (path.endsWith(".RAF", Qt::CaseInsensitive))
            files << Exporter::jpegsOf(path) << m_photos.elsewhere(path);
    }
    files.removeDuplicates();
    files.removeIf([](const QString &file) { return !QFileInfo::exists(file); });
    return files;
}

void Backend::moveToTrash(const QStringList &paths) {
    if (m_trashing || paths.isEmpty())
        return;
    // A photo's files together, the RAF first: when that can't go, the
    // pictures made from it stay with it.
    QList<QStringList> photos;
    for (const QString &path : paths)
        photos << trashFiles({path});
    m_trashing = true;
    emit stateChanged();
    const auto trash = m_trash ? m_trash : [](const QString &file) { return QFile::moveToTrash(file); };
    QPointer<Backend> self(this);
    m_trashThread.start([self, photos, trash] {
        QEventLoopLocker keepRunning;
        QStringList gone, kept;
        for (const QStringList &files : photos)
            for (const QString &file : files) {
                if (gone.contains(file))
                    continue;
                if (trash(file)) {
                    gone << file;
                    continue;
                }
                kept << file;
                if (file == files.first())
                    break;
            }
        QMetaObject::invokeMethod(self, [self, gone, kept] {
            if (!self)
                return;
            self->m_trashing = false;
            self->m_photos.remove(gone);
            self->m_rawsDirty = true;
            self->m_cardsTimer->start();
            if (gone.contains(self->m_viewing))
                emit self->viewingTrashed();
            self->updateVersions();
            if (!kept.isEmpty())
                self->setMessage(tr("Couldn't move %1 to the trash. It is still where it was.").arg(kept.size() == 1 ? kept.first() : tr("%Ln files", "", int(kept.size()))));
            else
                self->setMessage(tr("Moved to the trash. You can restore it from there."), false);
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    });
}

void Backend::stepRaw(int by) {
    const int to = rawIndex() + by;
    if (to >= 0 && to < m_raws->count())
        setPreviewRaw(m_raws->at(to));
}

bool Backend::tryOn(const QString &path) {
    const QString raf = rafOf(path);
    if (raf.isEmpty())
        return false;
    // Set first: turning to its folder keeps a test photo that is there.
    setPreviewRaw(raf);
    const QString folder = QFileInfo(raf).absolutePath();
    const QString place = m_photos.rawsIn(m_paths.library).contains(raf) ? m_paths.library : folder;
    if (!holds(place) || !m_photos.paths().contains(raf)) {
        openPlace(place);
        return true;
    }
    // It's among the photos on the Photos page, which stays as it is, scrolled
    // and filtered, to come back to. Only the strip turns to its folder.
    m_rawFolder = place;
    fillStrip();
    emit placeChanged();
    return true;
}

void Backend::setPreviewSaved(bool saved) {
    if (saved == m_previewSaved)
        return;
    m_previewSaved = saved;
    emit previewChanged();
    schedulePreview();
}

void Backend::setPreviewRaw(const QString &path) {
    if (path == m_previewRaw)
        return;
    m_previewRaw = path;
    if (!path.isEmpty() && !m_thumbs->has(path))
        m_thumbs->makeFirst({path});
    emit previewChanged();
    schedulePreview();
}

QString Backend::previewShot() const {
    if (m_previewRaw.isEmpty())
        return {};
    // Only a preview that has been pulled out of the RAF already.
    return m_thumbs->has(m_previewRaw) ? QUrl::fromLocalFile(m_thumbs->previewFor(m_previewRaw)).toString() : QString();
}

QString Backend::previewPicture() const {
    return m_previewFile.isEmpty() ? QString() : QUrl::fromLocalFile(m_previewFile).toString();
}

bool Backend::previewStale() const {
    return m_previewFile.isEmpty() || m_renderedRaf != m_previewRaw || m_renderedRecipe != previewed().currentRaw();
}

QString Backend::previewNote() const {
    if (m_previewFile.isEmpty() || !RawConvert::rangeCapped(m_renderedRecipe, m_renderedShot))
        return {};
    return tr("Shown at DR%1, which this photo was shot with. DR%2 only works on photos taken with it.")
        .arg(m_renderedShot).arg(m_renderedRecipe.value(0xD190));
}

void Backend::setLivePreview(bool live) {
    if (live == livePreview())
        return;
    m_settings.setLivePreview(live);
    emit previewChanged();
    schedulePreview();
}

void Backend::setPreviewShown(bool shown) {
    if (shown == m_previewShown)
        return;
    m_previewShown = shown;
    emit previewChanged();
    schedulePreview();
}

bool Backend::canRender() const {
    // A test's renderer needs no camera.
    return !m_previewRaw.isEmpty() && previewed().hasSlot() && (m_renderer || m_cameraMode == 1);
}

void Backend::schedulePreview() {
    if (livePreview() && m_previewShown && canRender() && previewStale())
        m_previewTimer->start();
}

void Backend::renderPreview() {
    if (m_previewSaving ? !m_renderer && m_cameraMode != 1 : !canRender()) {
        // The camera went while a save waited for its render.
        if (std::exchange(m_previewSaving, false)) {
            setMessage(tr("The photo wasn't saved: the camera is gone"));
            emit previewChanged();
        }
        return;
    }
    // One render at a time; when it's done, the newest edits get theirs.
    if (m_previewing || m_writing || m_converting) {
        m_previewTimer->start();
        return;
    }
    m_previewing = true;
    m_previewTimer->stop();
    emit previewChanged();

    if (m_previewSaving)
        takeKeep();
    const QString raf = m_previewSaving ? m_keep.raf : m_previewRaw;
    const QMap<quint16, int> recipe = m_previewSaving ? m_keep.recipe : previewed().currentRaw();
    const QString target = QDir(m_paths.liveCache).filePath(QString("live_%1.jpg").arg(++m_previewCount));
    renderInto(raf, recipe, target, [this, target, raf, recipe](const QString &error, int shot) {
        m_previewing = false;
        if (error.isEmpty()) {
            // The one before goes: only the newest render is kept.
            if (!m_previewFile.isEmpty())
                QFile::remove(m_previewFile);
            m_previewFile = target;
            m_renderedRaf = raf;
            m_renderedRecipe = recipe;
            m_renderedShot = shot;
            // Its own error is over; any other message stays.
            if (m_message == m_previewError)
                setMessage({});
            m_previewError.clear();
        } else {
            m_previewError = tr("The preview didn't render: %1").arg(error);
            setMessage(m_previewError);
        }
        // A save waiting for this render gets it, or, when the recipe has
        // changed again, the next one.
        if (m_previewSaving)
            takeKeep();
        if (m_previewSaving && (!error.isEmpty() || (raf == m_keep.raf && recipe == m_keep.recipe))) {
            m_previewSaving = false;
            if (error.isEmpty())
                keepPreview();
        }
        emit previewChanged();
        // Edits made meanwhile get their own render (not after a failure,
        // which would only fail again).
        if (m_previewSaving)
            m_previewTimer->start();
        else if (error.isEmpty())
            schedulePreview();
    });
}

void Backend::renderInto(const QString &raf, const QMap<quint16, int> &recipe, const QString &target,
                         std::function<void(const QString &error, int shot)> done) {
    const Renderer renderer = m_renderer;
    QPointer<Backend> self(this);
    m_cameraThread.start([self, raf, recipe, target, renderer, done = std::move(done)] {
        QEventLoopLocker keepRunning;
        QString error;
        QByteArray jpeg;
        int shot = 0;
        QFile file(raf);
        if (!file.open(QIODevice::ReadOnly)) {
            error = tr("Couldn't read %1").arg(raf);
        } else if (renderer) {
            renderer(file.readAll(), recipe, &jpeg, &error);
        } else {
            PtpCamera camera;
            if (camera.open(&error))
                RawConvert::convert(camera, file.readAll(), recipe, &jpeg, &error, &shot);
            camera.close();
        }
        if (error.isEmpty()) {
            QDir().mkpath(QFileInfo(target).path());
            QSaveFile save(target);
            save.setDirectWriteFallback(false);
            if (!save.open(QIODevice::WriteOnly) || save.write(jpeg) != jpeg.size() || !save.commit())
                error = tr("Couldn't save the preview in %1").arg(QFileInfo(target).path());
        }
        QMetaObject::invokeMethod(self, [self, error, shot, done] {
            if (self)
                done(error, shot);
        }, Qt::QueuedConnection);
    });
}

void Backend::setViewing(const QString &path) {
    if (path == m_viewing)
        return;
    m_viewing = path;
    emit starsChanged();
    if (viewingRaw() && !m_thumbs->has(path))
        m_thumbs->makeFirst({path});
    updateVersions();
}

void Backend::updateVersions() {
    m_versions.clear();
    if (!m_viewing.isEmpty()) {
        const QFileInfo shot(m_viewing);
        auto url = [](const QString &file) {
            return QFileInfo::exists(file) ? QUrl::fromLocalFile(file).toString() : QString();
        };
        // A RAF shows the camera's own preview from inside it.
        const QString picture = !viewingRaw() ? m_viewing
                              : m_thumbs->has(m_viewing) ? m_thumbs->previewFor(m_viewing) : QString();
        // Its pixel size, for zooming to 100%; read from the header only.
        auto withSize = [](QVariantMap version, const QString &file) {
            QSize size;
            if (!file.isEmpty()) {
                const QImageReader reader(file);
                size = reader.size();
                // As it's shown: a photo held upright is saved lying down.
                if (reader.transformation() & QImageIOHandler::TransformationRotate90)
                    size.transpose();
            }
            version["width"] = size.width();
            version["height"] = size.height();
            return version;
        };
        QVariantMap first = m_photos.recipeOf(m_viewing);
        first.insert({{"path", m_viewing}, {"picture", url(picture)}, {"shot", true}});
        m_versions << withSize(first, picture);
        // Conversions sit beside it as <name>_<recipe>.jpg, oldest first.
        QFileInfoList conversions;
        if (m_photos.hasRead(shot.path())) {
            for (const QString &path : m_photos.beside(m_viewing))
                if (QFileInfo(path).completeBaseName() != shot.completeBaseName())
                    conversions << QFileInfo(path);
        } else {
            conversions = shot.dir().entryInfoList({shot.completeBaseName() + "_*.jpg", shot.completeBaseName() + "_*.JPG"},
                                                   QDir::Files, QDir::Time | QDir::Reversed);
        }
        // Then the ones kept in another folder.
        for (const QString &path : m_photos.elsewhere(m_viewing))
            conversions << QFileInfo(path);
        for (const QFileInfo &c : conversions) {
            QVariantMap version = m_photos.recipeOf(c.absoluteFilePath());
            const bool cropped = Crop::isCrop(c.filePath());
            version["cropped"] = cropped;
            if (version.value("label").toString().isEmpty() && !cropped)
                version["label"] = c.completeBaseName().mid(shot.completeBaseName().size() + 1).replace('_', ' ');
            version.insert({{"path", c.absoluteFilePath()}, {"picture", url(c.absoluteFilePath())}, {"shot", false}});
            m_versions << withSize(version, c.absoluteFilePath());
        }
    }
    emit viewingChanged();
}

bool Backend::openCrop(int index) {
    const QVariantMap version = m_versions.value(index).toMap();
    const QString path = version.value("path").toString();
    QString picture = path;
    if (m_photos.isRaw(path)) {
        // The camera's own JPEG is full size, the preview in the RAF is half.
        picture = m_thumbs->has(path) ? m_thumbs->previewFor(path) : QString();
        for (const QString &jpeg : Exporter::jpegsOf(path))
            if (QFileInfo(jpeg).completeBaseName() == QFileInfo(path).completeBaseName())
                picture = jpeg;
    }
    QImageReader reader(picture);
    QSize size = reader.size();
    if (picture.isEmpty() || size.isEmpty() || m_cropping)
        return false;
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose();
    m_crop->open(path, picture, size);
    QString aside;
    m_crop->bringBack(Kept::read(besideFolders("crops.json"), &aside).object().value(cropKey(path)).toString());
    return true;
}

// Every version of a photo shares one frame.
QString Backend::cropKey(const QString &path) const {
    const QString raf = rafOf(path);
    return raf.isEmpty() ? path : raf;
}

void Backend::saveCrop() {
    if (m_cropping || !m_crop->cropped())
        return;
    m_cropping = true;
    setMessage({});
    emit stateChanged();
    const QString path = m_crop->path(), key = cropKey(path);
    if (!Crop::isCrop(path)) {
        QString aside;
        QJsonObject crops = Kept::read(besideFolders("crops.json"), &aside).object();
        crops[key] = m_crop->kept();
        QSaveFile save(besideFolders("crops.json"));
        save.setDirectWriteFallback(false);
        // Only the next frame starts afresh without it.
        if (save.open(QIODevice::WriteOnly)) {
            save.write(QJsonDocument(crops).toJson());
            save.commit();
        }
    }
    QPointer<Backend> self(this);
    QThreadPool::globalInstance()->start([self, path, raf = rafOf(path), picture = m_crop->picture(), angle = m_crop->angle(), frame = m_crop->frame()] {
        QEventLoopLocker keepRunning;
        QString error;
        const QString made = Crop::save(picture, path, path, angle, frame, &error);
        QMetaObject::invokeMethod(self, [self, made, error, raf] {
            if (!self)
                return;
            self->m_cropping = false;
            if (made.isEmpty()) {
                self->setMessage(error);
            } else {
                if (raf.isEmpty())
                    emit self->imported(made);
                else
                    self->converted(made, raf);
                self->updateVersions();
                self->setMessage(tr("Saved %1 in %2").arg(QFileInfo(made).fileName(), QFileInfo(made).path()), false);
                emit self->cropSaved(made);
            }
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    });
}

namespace {

struct Conversion {
    QString target;  // the JPEG saved, empty when it failed
    QString error;
    int cappedAt = 0;  // the photo's dynamic range, when the recipe wants more
    bool noCamera = false;  // it couldn't be opened, so no other photo will do
    bool noSave = false;    // nor will another when the folder takes none
};

QString fileNameOf(const Slot &slot) {
    return slot.name.isEmpty() ? QString("C%1").arg(slot.number) : slot.name;
}

// Has the camera render one RAF and saves it in `folder`, or beside it.
// Blocking.
Conversion convertOne(const QString &raf, const Slot &slot, const Backend::Renderer &renderer, const QString &folder) {
    Conversion result;
    QFile file(raf);
    QByteArray jpeg;
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = Backend::tr("Couldn't read %1").arg(raf);
        return result;
    }
    bool rendered = false;
    int shot = 0;
    if (renderer) {
        rendered = renderer(file.readAll(), slot.raw, &jpeg, &result.error);
    } else {
        PtpCamera camera;
        result.noCamera = !camera.open(&result.error);
        rendered = !result.noCamera && RawConvert::convert(camera, file.readAll(), slot.raw, &jpeg, &result.error, &shot);
        camera.close();
        result.cappedAt = RawConvert::rangeCapped(slot.raw, shot) ? shot : 0;
    }
    if (!rendered)
        return result;
    result.error.clear();
    const QString target = RawConvert::outputPath(raf, fileNameOf(slot), folder);
    QSaveFile save(target);
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly) || save.write(jpeg) != jpeg.size() || !save.commit()) {
        result.noSave = true;
        result.error = Backend::tr("Couldn't save the converted photo in %1").arg(QFileInfo(target).path());
    }
    else
        result.target = target;
    return result;
}

} // namespace

bool Backend::canConvertWith(int index) const {
    // A preview rendering now goes first: camera jobs wait for each other.
    return !m_converting && !m_writing && (m_renderer || m_cameraMode == 1) && index >= 0
           && index < convertSlots().size();
}

void Backend::convertViewing(int index, const QString &folder) {
    if (!viewingRaw() || !canConvertWith(index))
        return;
    m_converting = true;
    setMessage({});
    emit stateChanged();

    QPointer<Backend> self(this);
    m_cameraThread.start([self, slot = convertSlots().value(index), raf = m_viewing, renderer = m_renderer,
                          folder = folderFor(folder, fileNameOf(convertSlots().value(index)))] {
        QEventLoopLocker keepRunning;
        const Conversion result = convertOne(raf, slot, renderer, folder);
        QMetaObject::invokeMethod(self, [self, result, raf, range = slot.raw.value(0xD190)] {
            if (!self)
                return;
            self->m_converting = false;
            if (!result.target.isEmpty()) {
                self->converted(result.target, raf);
                self->updateVersions();
            }
            if (result.error.isEmpty() && result.cappedAt)
                self->setMessage(tr("Converted at DR%1, which the photo was shot with: the recipe's DR%2 only works on photos taken with it.")
                                     .arg(result.cappedAt).arg(range), false);
            else
                self->setMessage(result.error);
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    });
}

QStringList Backend::rawsOf(const QStringList &paths) const {
    QStringList raws;
    for (const QString &path : paths)
        if (const QString raf = rafOf(path); !raf.isEmpty() && !raws.contains(raf))
            raws << raf;
    return raws;
}

void Backend::stopConverting() {
    if (m_stopConverting)
        *m_stopConverting = true;
}

void Backend::convertPhotos(const QStringList &paths, int index, const QString &folder) {
    if (!canConvertWith(index))
        return;
    QStringList skipped;
    for (const QString &path : paths)
        if (rafOf(path).isEmpty())
            skipped << tr("%1: no RAF beside it").arg(QFileInfo(path).fileName());
    const QStringList raws = rawsOf(paths);
    if (raws.isEmpty()) {
        setMessage(tr("Nothing to convert. %1").arg(firstFew(skipped)));
        return;
    }
    m_converting = true;
    m_convertDone = 0;
    m_convertTotal = int(raws.size());
    m_stopConverting = std::make_shared<std::atomic_bool>(false);
    setMessage({});
    emit stateChanged();
    emit progressChanged();

    QPointer<Backend> self(this);
    m_cameraThread.start([self, slot = convertSlots().value(index), raws, skipped, renderer = m_renderer, stop = m_stopConverting,
                          folder = folderFor(folder, fileNameOf(convertSlots().value(index)))] {
        QEventLoopLocker keepRunning;
        QStringList errors;
        int converted = 0, capped = 0;
        for (const QString &raf : raws) {
            if (*stop)
                break;
            // One the camera refuses (another camera's RAF) doesn't hold up
            // the rest; a camera that's gone ends it.
            const Conversion result = convertOne(raf, slot, renderer, folder);
            if (result.noCamera || result.noSave) {
                errors << result.error;
                break;
            }
            if (result.target.isEmpty())
                errors << QFileInfo(raf).fileName() + ": " + result.error;
            else
                ++converted;
            capped += !result.target.isEmpty() && result.cappedAt ? 1 : 0;
            QMetaObject::invokeMethod(self, [self, raf, target = result.target] {
                if (!self)
                    return;
                ++self->m_convertDone;
                emit self->progressChanged();
                if (target.isEmpty())
                    return;
                self->converted(target, raf);
                if (raf == self->m_viewing)
                    self->updateVersions();
            }, Qt::QueuedConnection);
        }
        const bool stopped = *stop;
        QMetaObject::invokeMethod(self, [self, converted, capped, errors, skipped, stopped, name = slot.name] {
            if (!self)
                return;
            self->m_converting = false;
            const int total = std::exchange(self->m_convertTotal, 0);
            QString message = stopped || converted < total
                                  ? tr("Converted %1 of %2 photos with %3.").arg(converted).arg(total).arg(name)
                                  : tr("Converted %Ln photos with %1.", "", converted).arg(name);
            if (capped > 0)
                message += " " + tr("%Ln kept the lower dynamic range they were shot with.", "", capped);
            if (!skipped.isEmpty())
                message += " " + tr("Skipped: %1.").arg(firstFew(skipped));
            if (!errors.isEmpty())
                message += " " + firstFew(errors);
            self->setMessage(message, !errors.isEmpty());
            emit self->progressChanged();
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    });
}

void Backend::loadRecipes() {
    QFile file(m_paths.recipesPath);
    // The first start begins with the collection. From then on the list is the
    // user's: emptied, it stays empty.
    if (!m_paths.collection.isEmpty() && !file.exists()) {
        const QList<Slot> collection = Recipes::loadSlots(m_paths.collection);
        if (!Recipes::saveSlots(m_paths.recipesPath, collection)) {
            setMessage(tr("Couldn't save the recipes in %1").arg(m_paths.recipesPath));
            arrangeRecipes(collection);
            m_savedEditor.setSlots(m_saved);
            return;
        }
    }
    if (file.open(QIODevice::ReadOnly)) {
        // Unreadable, it's put aside: the next save would replace it.
        if (!QJsonDocument::fromJson(file.readAll()).isArray()) {
            file.close();
            QString aside = m_paths.recipesPath + ".unreadable";
            for (int n = 2; QFile::exists(aside); ++n)
                aside = m_paths.recipesPath + QString(".unreadable_%1").arg(n);
            QFile::rename(m_paths.recipesPath, aside);
            setMessage(tr("The saved recipes couldn't be read. The file is kept as %1.").arg(aside));
            return;
        }
        arrangeRecipes(Recipes::loadSlots(m_paths.recipesPath));
        m_savedEditor.setSlots(m_saved);
    }
}

// Takes recipes in the file's order, and shows the favorites among them first.
void Backend::arrangeRecipes(QList<Slot> recipes) {
    m_recipeOrder.clear();
    for (const Slot &s : std::as_const(recipes))
        m_recipeOrder << s.number;
    std::stable_partition(recipes.begin(), recipes.end(), [](const Slot &s) { return s.favorite; });
    m_saved = recipes;
}

void Backend::showRecipe(int number) {
    m_savedEditor.setSlots(m_saved);
    for (int i = 0; i < m_saved.size(); ++i)
        if (m_saved[i].number == number)
            m_savedEditor.setCurrent(i);
}

void Backend::toggleFavorite(int index) {
    if (index < 0 || index >= m_saved.size())
        return;
    QList<Slot> recipes = m_saved;
    recipes[index].favorite = !recipes[index].favorite;
    if (storeRecipes(recipes))
        m_savedEditor.setSlots(m_saved);
}

QString Backend::webAddress(const QString &text) {
    const QString typed = text.trimmed();
    if (typed.isEmpty() || typed.contains(' '))
        return QString();
    const QUrl url(typed.contains("://") ? typed : "https://" + typed);
    const bool web = url.scheme() == "https" || url.scheme() == "http";
    return url.isValid() && web && url.host().contains('.') ? url.toString() : QString();
}

void Backend::setCredit(int index, const QString &maker, const QString &link) {
    if (index < 0 || index >= m_saved.size())
        return;
    QList<Slot> recipes = m_saved;
    recipes[index].maker = maker.simplified();
    recipes[index].link = webAddress(link);
    if (storeRecipes(recipes))
        m_savedEditor.setSlots(m_saved);
}

int Backend::recipeOf(const QString &path) const {
    const QVariantMap photo = m_photos.recipeOf(path);
    const QStringList names = photo.value("label").toString().split(" / "), look = photo.value("details").toStringList();
    // Of the ones with its name, the one with its look: a slot or another
    // recipe may be called the same. A lower dynamic range is a line apart, on both sides.
    int best = -1, fewest = 3;
    for (int i = 0; i < m_saved.size(); ++i) {
        if (m_saved[i].name.isEmpty() || !names.contains(m_saved[i].name))
            continue;
        const QStringList lines = RecipeFields::describe(m_saved[i].recipe.values);
        const int apart = look.isEmpty() ? 0 : int(std::count_if(look.begin(), look.end(), [&](const QString &l) { return !lines.contains(l); })
                                                    + std::count_if(lines.begin(), lines.end(), [&](const QString &l) { return !look.contains(l); }));
        if (apart < fewest) {
            best = i;
            fewest = apart;
        }
    }
    return best;
}

bool Backend::isExample(const QString &path) const {
    return !path.isEmpty()
           && std::any_of(m_saved.begin(), m_saved.end(), [&](const Slot &s) { return s.example == path; });
}

void Backend::setExample(const QString &path, bool on) {
    // Taken off the one that has it, whatever either looks like by now.
    const auto has = std::find_if(m_saved.cbegin(), m_saved.cend(), [&](const Slot &s) { return s.example == path; });
    const int index = on ? recipeOf(path) : has == m_saved.cend() ? -1 : int(has - m_saved.cbegin());
    if (index < 0)
        return;
    QList<Slot> recipes = m_saved;
    for (Slot &s : recipes)
        if (s.example == path)
            s.example.clear();
    if (on)
        recipes[index].example = path;
    if (!storeRecipes(recipes))
        return;
    m_savedEditor.setSlots(m_saved);
    setMessage(on ? tr("%1 is now shown with this photo").arg(recipes[index].name)
                  : tr("%1 is now shown with its newest photo").arg(recipes[index].name), false);
}

// On disk first, so what's shown is always what is kept.
bool Backend::storeRecipes(const QList<Slot> &shown) {
    // Back in the file's own order, a new one ahead of the rest, so a
    // favorite returns to its place when its star goes.
    QList<Slot> recipes = shown;
    std::stable_sort(recipes.begin(), recipes.end(), [this](const Slot &a, const Slot &b) {
        return m_recipeOrder.indexOf(a.number) < m_recipeOrder.indexOf(b.number);
    });
    if (!Recipes::saveSlots(m_paths.recipesPath, recipes)) {
        setMessage(tr("Couldn't save the recipes in %1").arg(m_paths.recipesPath));
        return false;
    }
    arrangeRecipes(recipes);
    // Photos made with a recipe carry its name.
    m_labeler->setSlots(convertSlots());
    m_labeler->label(m_photos.toLabel());
    emit slotsChanged();
    updateSlotCards();
    return true;
}

void Backend::tellSaved(const QString &name) {
    const bool shared = std::count_if(m_saved.begin(), m_saved.end(), [&](const Slot &s) { return s.name == name; }) > 1;
    setMessage(shared ? tr("Saved %1 in your recipes. Another one has the same name.").arg(name)
                      : tr("Saved %1 in your recipes").arg(name), false);
}

bool Backend::addRecipe(const QString &name, const QMap<quint16, int> &raw) {
    Slot recipe;
    for (const Slot &s : std::as_const(m_saved))
        recipe.number = qMax(recipe.number, s.number);
    ++recipe.number;
    // The look alone: image size and quality stay each slot's own.
    for (quint16 code : RecipeFields::writeOrder() + QList<quint16>{0xD191})
        if (raw.contains(code))
            recipe.raw[code] = raw[code];
    recipe.recipe = Recipe::fromSlot(recipe.raw);
    recipe.name = Recipes::recipeName(name);
    if (recipe.name.isEmpty())
        recipe.name = recipe.recipe.filmName();
    for (const Slot &s : std::as_const(m_saved)) {
        if (s.name == recipe.name && s.recipe.sameLook(recipe.recipe)) {
            showRecipe(s.number);
            setMessage(tr("%1 is already among your recipes").arg(recipe.name), false);
            return true;
        }
    }
    if (!storeRecipes(QList<Slot>{recipe} + m_saved))
        return false;
    showRecipe(recipe.number);
    tellSaved(recipe.name);
    return true;
}

bool Backend::saveRecipe(const QString &text, const QString &name) {
    const RecipeText::Parsed parsed = RecipeText::parse(text);
    if (!parsed.whole())
        return false;
    QMap<quint16, int> values = RecipeText::neutral(parsed.values);
    values.insert(parsed.values);
    QMap<quint16, int> raw;
    // Every setting has a value, used or not, as in a camera slot.
    for (const RecipeFields::Field &f : RecipeFields::all())
        raw[f.code] = RecipeFields::toRaw(f.code, values.value(f.code, f.code == 0xD19C ? 5500 : 0));
    return addRecipe(name, raw);
}

bool Backend::saveSlotAsRecipe() {
    return m_editor.hasSlot() && addRecipe(m_editor.name(), m_editor.currentRaw());
}

bool Backend::slotIsSaved(int index) const {
    if (index < 0 || index >= m_slots.size())
        return false;
    return std::any_of(m_saved.begin(), m_saved.end(), [&](const Slot &s) {
        return s.recipe.sameLook(m_slots[index].recipe);
    });
}

bool Backend::updateRecipe() {
    if (!m_savedEditor.dirty())
        return false;
    Slot after = m_savedEditor.currentSlot();
    after.raw = m_savedEditor.currentRaw();
    after.recipe = Recipe::fromSlot(after.raw);
    after.name = Recipes::recipeName(m_savedEditor.name());
    if (after.name.isEmpty())
        after.name = after.recipe.filmName();
    QList<Slot> recipes = m_saved;
    for (Slot &s : recipes)
        if (s.number == after.number)
            s = after;
    if (!storeRecipes(recipes))
        return false;
    m_savedEditor.saved(after);
    tellSaved(after.name);
    return true;
}

bool Backend::deleteRecipe() {
    if (!m_savedEditor.hasSlot())
        return false;
    const int number = m_savedEditor.currentSlot().number;
    QList<Slot> recipes = m_saved;
    recipes.removeIf([number](const Slot &s) { return s.number == number; });
    if (!storeRecipes(recipes))
        return false;
    m_savedEditor.setSlots(m_saved);
    return true;
}

void Backend::sendRecipe(int index, bool keep) {
    if (m_writing || m_converting || m_cameraMode != 1 || !m_savedEditor.hasSlot() || index < 0 || index >= m_slots.size())
        return;
    const Slot expected = m_slots[index];
    // Taken before keeping the old one, which comes on screen.
    QString name = m_savedEditor.name();
    // Nothing of it may be left in the camera's letters.
    if (Recipes::cleanName(name).isEmpty())
        name = Recipe::fromSlot(m_savedEditor.currentRaw()).filmName();
    const QMap<quint16, int> recipe = m_savedEditor.currentRaw();
    const int number = m_savedEditor.currentSlot().number;
    if (keep && !slotIsSaved(index)) {
        if (!addRecipe(expected.name, expected.raw))
            return;  // not kept, so not replaced either
        for (int i = 0; i < m_saved.size(); ++i)
            if (m_saved[i].number == number)
                m_savedEditor.setCurrent(i);
    }
    writeSlot(expected, name, Recipes::withLook(expected.raw, recipe));
}

// The slot on screen in field units, D-Range priority included.
QMap<quint16, int> Backend::slotValues() const {
    QMap<quint16, int> values = m_editor.currentRaw();
    for (auto it = values.begin(); it != values.end(); ++it)
        it.value() = RecipeFields::fromRaw(it.key(), it.value());
    return values;
}

QVariantMap Backend::readRecipe(const QString &text, bool forSlot) const {
    const RecipeText::Parsed parsed = RecipeText::parse(text);
    const QMap<quint16, int> neutral = parsed.whole() ? RecipeText::neutral(parsed.values) : QMap<quint16, int>{};
    QMap<quint16, int> whole = slotValues();
    if (!forSlot)
        whole[0xD191] = 0;
    whole.insert(neutral);
    whole.insert(parsed.values);
    QStringList problems = parsed.problems;
    // D-Range priority isn't something the editor changes.
    if (whole.value(0xD191) != 0 && (parsed.values.contains(0xD19D) || parsed.values.contains(0xD19E)))
        problems << tr("Highlight and shadow: this slot's D-Range priority sets them");
    return {{"count", int(parsed.values.size())},
            {"whole", parsed.whole()},
            {"name", parsed.name},
            {"settings", RecipeFields::describe(parsed.values, whole)},
            {"neutral", RecipeFields::describe(neutral, whole)},
            {"problems", problems},
            {"shooting", parsed.whileShooting}};
}

void Backend::useRecipe(const QString &text, const QString &name) {
    const RecipeText::Parsed parsed = RecipeText::parse(text);
    if (parsed.values.isEmpty())
        return;
    QMap<quint16, int> values = parsed.whole() ? RecipeText::neutral(parsed.values) : QMap<quint16, int>{};
    values.insert(parsed.values);
    m_editor.apply(values, Recipes::cleanName(name));
}

QString Backend::recipePicture() const {
    return m_pictureFile.isEmpty() ? QString() : QUrl::fromLocalFile(m_pictureFile).toString();
}

void Backend::dropPicture() {
    ++m_pictureCount;
    if (!m_pictureFile.isEmpty())
        QFile::remove(m_pictureFile);
    m_pictureFile.clear();
    m_readingPicture = false;
    emit recipePictureChanged();
}

void Backend::makeCard() {
    if (!m_savedEditor.hasSlot())
        return;
    const Slot slot = m_savedEditor.currentSlot();
    RecipeCard::Card card{m_savedEditor.name(), {}, slot.maker, slot.link, {}};
    const QMap<quint16, int> raw = m_savedEditor.currentRaw();
    for (auto it = raw.begin(); it != raw.end(); ++it)
        card.values[it.key()] = RecipeFields::fromRaw(it.key(), it.value());
    const QString picture = QUrl(m_savedCards.value(m_savedEditor.current()).toMap().value("picture").toString()).toLocalFile();
    if (!picture.isEmpty()) {
        QImageReader reader(picture);
        reader.setAutoTransform(true);
        // A 26 megapixel photo, no larger than the card needs.
        if (const QSize size = reader.size(); size.isValid() && qMin(size.width(), size.height()) > 1600)
            reader.setScaledSize(size.scaled(1600, 1600, Qt::KeepAspectRatioByExpanding));
        card.photo = reader.read();
    }
    m_cardImage = RecipeCard::draw(card);
    m_cardName = card.name;
    // Another name each time, or the window would show the one before.
    if (!m_cardFile.isEmpty())
        QFile::remove(m_cardFile);
    m_cardFile = QDir(m_paths.liveCache).filePath(QString("card_%1.png").arg(++m_cardsMade));
    QDir().mkpath(m_paths.liveCache);
    if (!m_cardImage.save(m_cardFile, "PNG", 90))
        setMessage(tr("Couldn't save the recipe card in %1").arg(m_paths.liveCache));
    emit cardChanged();
}

void Backend::copyCard() {
    if (m_cardImage.isNull())
        return;
    QGuiApplication::clipboard()->setImage(m_cardImage);
    setMessage(tr("The recipe card is copied. Paste it in a message or a post."), false);
}

void Backend::chooseCardFolder() {
    m_picker->chooseFolder(tr("Save the recipe card in"), tr("Save"),
                           QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), FilePicker::CardTo);
}

void Backend::saveCard(const QString &folder) {
    if (m_cardImage.isNull())
        return;
    QString name = m_cardName;
    static const QRegularExpression unsafe("[^\\p{L}\\p{N}._-]+");
    name = name.replace(unsafe, "_");
    // Never over a card that's there already.
    QString target = QDir(folder).filePath(name + "_card.png");
    for (int n = 2; QFileInfo::exists(target); ++n)
        target = QDir(folder).filePath(QString("%1_card_%2.png").arg(name).arg(n));
    QSaveFile save(target);
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly) || !m_cardImage.save(&save, "PNG", 50) || !save.commit()) {
        setMessage(tr("Couldn't save the recipe card in %1").arg(folder));
        return;
    }
    setMessage(tr("Saved %1 in %2").arg(QFileInfo(target).fileName(), folder), false);
}

bool Backend::readClipboardPicture() {
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data)
        return false;
    QImage picture;
    if (data->hasImage())
        picture = qvariant_cast<QImage>(data->imageData());
    for (const QUrl &url : data->urls()) {
        if (!picture.isNull())
            break;
        if (url.isLocalFile()) {
            QImageReader reader(url.toLocalFile());
            reader.setAutoTransform(true);
            picture = reader.read();
        }
    }
    if (picture.isNull())
        return false;
    readPicture(picture);
    return true;
}

void Backend::readPicture(const QImage &picture) {
    dropPicture();
    const int count = m_pictureCount;
    m_readingPicture = true;
    // Shown beside the text, to check it against.
    const QString file = QDir(m_paths.liveCache).filePath(QString("pasted_%1.png").arg(count));
    QDir().mkpath(m_paths.liveCache);
    if (picture.save(file, "PNG", 90))
        m_pictureFile = file;
    emit recipePictureChanged();

    QPointer<Backend> self(this);
    m_textThread.start([self, picture, count] {
        QString error;
        QList<quint16> doubtful;
        // Filmdial's own card says what's on it, unless it was made anew on
        // the way here; then it's read like any other picture.
        QString text = RecipeCard::textIn(picture);
        if (text.isEmpty()) {
            const QImage card = RecipeCard::column(picture);
            TextReader::Reading reading = TextReader::read(card.isNull() ? picture : card, &error);
            if (!card.isNull())
                for (QString &one : reading.texts)
                    one = RecipeCard::longLabels(one);
            QStringList title;
            for (const QStringList &line : reading.titles)
                title << RecipeText::consensus(line);
            const QString name = card.isNull() ? title.join(' ') : RecipeCard::nameIn(reading.texts);
            text = RecipeText::merge(reading.texts, name, &doubtful);
        }
        QMetaObject::invokeMethod(self, [self, text, doubtful, error, count] {
            if (!self || count != self->m_pictureCount)
                return;
            self->m_readingPicture = false;
            emit self->recipePictureChanged();
            QStringList names;
            for (quint16 code : doubtful)
                names << RecipeFields::label(code);
            emit self->recipeTextRead(text, names, error);
        }, Qt::QueuedConnection);
    });
}

// The folder for photos made with a recipe: its own one inside `folder`, if
// that's what the user wants. A folder that has gone (an unplugged disk) isn't
// made anew, so saving fails and says where.
QString Backend::folderFor(const QString &folder, const QString &recipe) const {
    if (folder.isEmpty() || !m_settings.recipeFolders())
        return folder;
    const QString tag = RawConvert::tagFor(recipe);
    QDir(folder).mkdir(tag);
    return QDir(folder).filePath(tag);
}

void Backend::savePreview(const QString &folder) {
    if (m_previewSaving)
        return;
    const RecipeEditor &editor = previewed();
    m_keep = {folder, m_previewRaw, {}, {}, editor.currentSlot().number, m_previewSaved};
    takeKeep();
    if (!previewStale()) {
        keepPreview();
        return;
    }
    if (!canRender())
        return;
    m_previewSaving = true;
    emit previewChanged();
    if (!m_previewing)
        renderPreview();
}

// Edits made to the same recipe while it renders are saved with it.
void Backend::takeKeep() {
    const RecipeEditor &editor = previewed();
    if (m_keep.saved != m_previewSaved || m_keep.raf != m_previewRaw || !editor.hasSlot()
        || editor.currentSlot().number != m_keep.number)
        return;
    m_keep.recipe = editor.currentRaw();
    m_keep.name = editor.name().isEmpty() ? QString("C%1").arg(m_keep.number) : editor.name();
}

// The newest render is the one asked for: saves it as a photo.
void Backend::keepPreview() {
    keepRender(m_previewFile, m_renderedRaf, m_keep.name, m_keep.folder);
}

bool Backend::keepRender(const QString &file, const QString &raf, const QString &name, const QString &folder) {
    QFile render(file);
    const QString target = RawConvert::outputPath(raf, name, folderFor(folder, name));
    QSaveFile save(target);
    save.setDirectWriteFallback(false);
    const QByteArray jpeg = render.open(QIODevice::ReadOnly) ? render.readAll() : QByteArray();
    if (jpeg.isEmpty() || !save.open(QIODevice::WriteOnly) || save.write(jpeg) != jpeg.size() || !save.commit()) {
        setMessage(tr("Couldn't save the converted photo in %1").arg(QFileInfo(target).path()));
        return false;
    }
    converted(target, raf);
    if (raf == m_viewing)
        updateVersions();
    setMessage(tr("Saved %1 in %2").arg(QFileInfo(target).fileName(), QFileInfo(target).path()), false);
    return true;
}

bool Backend::openFour(const QString &path) {
    const QString raf = rafOf(path);
    if (raf.isEmpty() || convertSlots().isEmpty())
        return false;
    if (!m_thumbs->has(raf))
        m_thumbs->makeFirst({raf});
    m_four->setRecipes(convertSlots());
    m_four->setReady(cameraMode() == 1 && !m_writing);
    m_four->setShot(m_thumbs->has(raf) ? QUrl::fromLocalFile(m_thumbs->previewFor(raf)).toString() : QString());
    m_four->open(raf);
    return true;
}

bool Backend::isLocalServer(const QString &address) {
    return !Advisor::localServer(address).isEmpty();
}

void Backend::suggestFour() {
    const QUrl server = Advisor::localServer(m_settings.tipsServer());
    if (m_suggesting || !m_settings.tips() || m_four->raf().isEmpty())
        return;
    if (server.isEmpty()) {
        setMessage(tr("Tips only come from a model on this computer. Check the address in Settings."));
        return;
    }
    const QString picture = QUrl(m_four->shot()).toLocalFile();
    QImageReader reader(picture);
    reader.setAutoTransform(true);
    const QImage photo = picture.isEmpty() ? QImage() : reader.read();
    if (photo.isNull()) {
        setMessage(tr("There is no picture of this photo to look at yet. Try again in a moment."));
        return;
    }
    if (!m_advisor) {
        m_advisor = new Advisor(this);
        const auto over = [this] {
            m_suggesting = false;
            emit suggestingChanged();
        };
        connect(m_advisor, &Advisor::picked, this, [this, over](const QList<Advisor::Pick> &picks) {
            // The recipes may have changed places meanwhile.
            const QStringList names = convertNames();
            QList<QPair<int, QString>> found;
            for (const Advisor::Pick &pick : picks)
                if (const int at = m_asked.value(pick.index, -1); at >= 0 && names.value(at) == m_askedNames.value(pick.index))
                    found << QPair<int, QString>(at, pick.why);
            m_four->suggest(found);
            over();
        });
        connect(m_advisor, &Advisor::failed, this, [this, over](const QString &error) {
            setMessage(error);
            over();
        });
    }
    // A slot and a saved recipe with the same settings are one look.
    QList<Slot> recipes;
    m_asked.clear();
    m_askedNames.clear();
    const QList<Slot> all = convertSlots();
    const QStringList names = convertNames();
    for (int i = 0; i < all.size(); ++i) {
        if (std::any_of(recipes.cbegin(), recipes.cend(), [&](const Slot &s) { return s.raw == all[i].raw; }))
            continue;
        recipes << all[i];
        m_asked << i;
        m_askedNames << names.value(i);
    }
    m_suggesting = true;
    emit suggestingChanged();
    m_advisor->ask(server, photo, recipes, QLocale::languageToString(QLocale().language()));
}

void Backend::stopSuggesting() {
    if (!m_suggesting)
        return;
    m_advisor->stop();
    m_suggesting = false;
    emit suggestingChanged();
}

void Backend::saveFour(int cell, const QString &folder) {
    const Slot recipe = m_four->recipe(cell);
    if (!m_four->file(cell).isEmpty())
        keepRender(m_four->file(cell), m_four->raf(), recipe.name.isEmpty() ? QString("C%1").arg(recipe.number) : recipe.name, folder);
}

void Backend::saveSlot() {
    if (m_writing || m_converting || m_cameraMode != 1 || !m_editor.dirty())
        return;
    writeSlot(m_editor.currentSlot(), m_editor.name(), m_editor.currentRaw());
}

void Backend::writeSlot(const Slot &expected, const QString &name, const QMap<quint16, int> &raw) {
    m_writing = true;
    setMessage({});
    emit stateChanged();

    const QString backupDir = m_paths.backupDir;
    QPointer<Backend> self(this);
    m_cameraThread.start([self, expected, name, raw, backupDir] {
        // A write in progress finishes even if the window is closed.
        QEventLoopLocker keepRunning;
        PtpCamera camera;
        QString error;
        Recipes::WriteReport report;
        bool ok = false;
        if (camera.open(&error))
            ok = Recipes::writeSlot(camera, expected, name, raw, backupDir, &report, &error);
        camera.close();
        QMetaObject::invokeMethod(self, [self, expected, ok, report, error] {
            if (!self)
                return;
            self->m_writing = false;
            QList<Slot> slotList = self->m_slots;
            // What the camera read back is the truth now, saved or not.
            if (report.after.number != 0) {
                for (Slot &s : slotList)
                    if (s.number == report.after.number)
                        s = report.after;
                if (ok)
                    self->m_editor.saved(report.after);
                Recipes::saveSlots(self->m_paths.slotsPath, slotList);
                self->setSlots(slotList);
                self->m_labeler->label(self->m_photos.toLabel());
            }
            if (ok)
                self->setMessage(tr("C%1 saved on the camera and checked").arg(expected.number), false);
            else if (!error.isEmpty())
                self->setMessage(error);
            else
                self->setMessage(tr("C%1 was saved, but not all of it: %2")
                                     .arg(expected.number)
                                     .arg(report.problems.join("; ")));
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    });
}

void Backend::refresh() {
    const auto mode = DeviceWatcher::fujiCameraMode(m_paths.sysfs);
    const QString device = DeviceWatcher::fujiDevice(m_paths.sysfs);
    const QString card = Importer::findCards(m_paths.mountRoots).value(0);

    // A camera that is a mass-storage card reader (older bodies): mount its
    // card if needed; the mount table change brings us back here.
    if (mode == DeviceWatcher::CameraMode::CardReader && card.isEmpty())
        m_mounter->mountCards();

    // A PTP camera (the X-S10 in either USB mode): ask it which mode it's in,
    // once per connection. Changing the mode reconnects it.
    if (mode == DeviceWatcher::CameraMode::Ptp && device != m_probedDevice) {
        m_probedDevice = device;
        probeCamera();
    }
    if (mode != DeviceWatcher::CameraMode::Ptp) {
        m_probedDevice.clear();
        m_ptpCard = false;
    }

    const int cameraMode = !card.isEmpty() ? 2
                         : mode == DeviceWatcher::CameraMode::CardReader ? 2
                         : mode == DeviceWatcher::CameraMode::Ptp ? m_cameraMode
                         : 0;
    const bool changed = cameraMode != m_cameraMode || card != m_card;
    m_cameraMode = cameraMode;
    m_card = card;
    if (!cardFound()) {
        m_newCount = m_cardCount = 0;
        m_autoImport = true;  // the next card imports by itself
    }
    if (changed) {
        if (m_cameraMode != 0)
            setMessage({});
        emit stateChanged();
        if (!m_card.isEmpty())
            countNew();
    }
}

namespace {

// Imported already, maybe to a folder used before this one.
bool isInAny(const Importer::CardFile &file, const QStringList &libraries) {
    return std::any_of(libraries.begin(), libraries.end(),
                       [&](const QString &library) { return Importer::isImported(file, library); });
}

int countFresh(const QList<Importer::CardFile> &files, const QStringList &libraries) {
    return int(std::count_if(files.begin(), files.end(), [&](const auto &file) { return !isInAny(file, libraries); }));
}

} // namespace

void Backend::probeCamera() {
    const int generation = ++m_generation;
    QPointer<Backend> self(this);
    m_cameraThread.start([self, generation, libraries = QStringList{m_paths.library} + m_settings.earlierLibraries()] {
        PtpCamera camera;
        PtpCamera::DeviceInfo info;
        QString error;
        QList<Slot> slotList;
        QList<Importer::CardFile> files;
        bool rawConv = false;
        if (camera.open(&error) && camera.deviceInfo(&info, &error)) {
            // Only RAW CONV./BACKUP RESTORE mode offers the slot properties.
            rawConv = info.properties.contains(kSlotSelect);
            if (rawConv)
                Recipes::readSlots(camera, &slotList, &error);
            else
                Importer::listCamera(camera, &files, &error);
        }
        camera.close();
        const int fresh = countFresh(files, libraries), total = int(files.size());
        QMetaObject::invokeMethod(self, [self, generation, rawConv, slotList, fresh, total, error] {
            if (!self || generation != self->m_generation)
                return;
            self->setMessage(error);
            if (rawConv) {
                self->m_cameraMode = 1;
                self->m_ptpCard = false;
                if (!slotList.isEmpty()) {
                    // Keep the slots for labelling photos later, and label
                    // what's already in the library with them.
                    Recipes::saveSlots(self->m_paths.slotsPath, slotList);
                    self->setSlots(slotList);
                    self->m_labeler->label(self->m_photos.toLabel());
                }
                emit self->stateChanged();
            } else if (error.isEmpty()) {
                self->m_cameraMode = 2;
                self->m_ptpCard = true;
                self->cardListed(fresh, total);
            } else {
                // Not remembered as asked, so the next look tries again.
                self->m_probedDevice.clear();
                emit self->stateChanged();
            }
        }, Qt::QueuedConnection);
    });
}

void Backend::cardListed(int fresh, int total) {
    m_newCount = fresh;
    m_cardCount = total;
    emit stateChanged();
    // Plugging the camera in imports what's new, once per card.
    // Not after losing the settings: they said where to.
    if (fresh > 0 && m_autoImport && m_settings.autoImport() && !m_settings.lost()) {
        m_autoImport = false;
        importNew();
    }
}

// Lists a mounted card off the GUI thread: a full card is thousands of
// files over USB.
void Backend::countNew() {
    const int generation = ++m_generation;
    QPointer<Backend> self(this);
    const QString card = m_card;
    m_cameraThread.start([self, generation, card, libraries = QStringList{m_paths.library} + m_settings.earlierLibraries()] {
        const auto files = Importer::listCard(card);
        const int fresh = countFresh(files, libraries), total = int(files.size());
        QMetaObject::invokeMethod(self, [self, generation, fresh, total] {
            if (self && generation == self->m_generation)
                self->cardListed(fresh, total);
        }, Qt::QueuedConnection);
    });
}

void Backend::windowClosed() {
    m_windowClosed = true;
    if (!m_notify || (!m_importing && !m_exporting))
        return;
    m_notify(m_importing ? tr("Still importing photos") : tr("Still exporting photos"),
             tr("Filmdial goes on until that's done. Open it again to see how far it is."));
}

void Backend::importNew() {
    if (m_importing || !cardFound())
        return;
    // A folder the user chose isn't made anew: its disk may be unplugged.
    if (m_paths.library == m_settings.library() && !QFileInfo(m_paths.library).isDir()) {
        setMessage(tr("The folder for imported photos, %1, wasn't found. Connect its disk, or choose another in Settings.").arg(m_paths.library));
        return;
    }
    m_importing = true;
    m_importDone = 0;
    m_importTotal = m_newCount;
    setMessage({});
    emit stateChanged();
    emit progressChanged();

    QPointer<Backend> self(this);
    const QString card = m_card, library = m_paths.library;
    const bool overPtp = m_ptpCard;
    m_cameraThread.start([self, card, library, overPtp, libraries = QStringList{library} + m_settings.earlierLibraries()] {
        // The app stays running until the copy is done, even if the window
        // is closed meanwhile.
        QEventLoopLocker keepRunning;
        QStringList errors;
        QList<Importer::CardFile> files;
        PtpCamera camera;
        QString error;
        if (overPtp) {
            if (!camera.open(&error) || !Importer::listCamera(camera, &files, &error))
                errors << error;
        } else {
            files = Importer::listCard(card);
        }
        int done = 0, copied = 0;
        for (const auto &file : std::as_const(files)) {
            if (isInAny(file, libraries))
                continue;
            QString destination;
            error.clear();
            const auto outcome = overPtp ? Importer::importFromCamera(camera, file, library, &destination, &error)
                                         : Importer::importFile(file, library, &destination, &error);
            if (outcome == Importer::Outcome::Failed)
                errors << error;
            else if (outcome == Importer::Outcome::Copied)
                ++copied;
            ++done;
            QMetaObject::invokeMethod(self, [self, done, destination, outcome] {
                if (!self)
                    return;
                self->m_importDone = done;
                emit self->progressChanged();
                if (outcome == Importer::Outcome::Copied)
                    emit self->imported(destination);
            }, Qt::QueuedConnection);
        }
        camera.close();
        const int fresh = countFresh(files, libraries), total = int(files.size());
        QMetaObject::invokeMethod(self, [self, errors, fresh, total, copied] {
            if (!self)
                return;
            self->m_importing = false;
            self->setMessage(errors.isEmpty() ? QString() : errors.first());
            if (self->m_windowClosed && self->m_notify) {
                const QString count = tr("%Ln photos were copied.", "", copied);
                if (errors.isEmpty())
                    self->m_notify(tr("Import finished"), count);
                else
                    self->m_notify(tr("Not all photos were imported"), count + " " + errors.first());
            }
            self->cardListed(fresh, total);
        }, Qt::QueuedConnection);
    });
}
