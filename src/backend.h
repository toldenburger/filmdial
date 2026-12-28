#pragma once

#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <QImage>

#include <atomic>
#include <functional>
#include <memory>
#include <QVariantList>

#include "cropper.h"
#include "fourup.h"
#include "importer.h"
#include "keynames.h"
#include "photomodel.h"
#include "rawstrip.h"
#include "recipe.h"
#include "recipecard.h"
#include "recipeeditor.h"
#include "recipefields.h"
#include "settings.h"

class Advisor;
class CardMounter;
class DeviceWatcher;
class FilePicker;
class Labeler;
class Thumbnailer;

// The app's state: where the camera is, what's new on its card, its custom
// slots, and the photo library. Camera work runs on one worker thread, so
// only one job talks to the camera at a time.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int cameraMode READ cameraMode NOTIFY stateChanged)
    Q_PROPERTY(bool cardFound READ cardFound NOTIFY stateChanged)
    Q_PROPERTY(int newCount READ newCount NOTIFY stateChanged)
    Q_PROPERTY(int cardCount READ cardCount NOTIFY stateChanged)
    Q_PROPERTY(bool importing READ importing NOTIFY stateChanged)
    Q_PROPERTY(int importDone READ importDone NOTIFY progressChanged)
    Q_PROPERTY(int importTotal READ importTotal NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(QString library READ library NOTIFY libraryChanged)
    Q_PROPERTY(Settings *settings READ settings CONSTANT)
    Q_PROPERTY(QString home READ home CONSTANT)
    Q_PROPERTY(QStringList slotNames READ slotNames NOTIFY slotsChanged)
    // A card per custom slot, in the editor's order: {number, name, film,
    // filmName, details, picture}, the picture being the newest photo shot
    // with it.
    Q_PROPERTY(QVariantList slotCards READ slotCards NOTIFY slotCardsChanged)
    // The saved recipes: as many as you like, kept on this computer. Cards
    // as for the slots, newest first, in savedEditor's order.
    Q_PROPERTY(QVariantList savedCards READ savedCards NOTIFY slotCardsChanged)
    Q_PROPERTY(RecipeEditor *savedEditor READ savedEditor CONSTANT)
    // What a photo can be converted with: the slots, then the saved recipes.
    Q_PROPERTY(QStringList convertNames READ convertNames NOTIFY slotsChanged)
    // The live recipe preview: the camera renders a test RAF with the slot
    // being edited, unsaved changes included, without writing the slot.
    // The place open on the Photos page: empty for the top, the library, or
    // a folder. trail: {name, path} of each folder on the way to it.
    Q_PROPERTY(QString place READ place NOTIFY placeChanged)
    Q_PROPERTY(bool placeMissing READ placeMissing NOTIFY placeChanged)
    // Folders are being read; what's shown is not all there yet.
    Q_PROPERTY(bool reading READ reading NOTIFY placeChanged)
    Q_PROPERTY(QVariantList trail READ trail NOTIFY placeChanged)
    // raws: the RAFs in rawFolder, the last place opened that has any, to
    // pick the test from; rawIndex is previewRaw's place among them.
    // rawFolders: {name, trail, path} of the folders it can be turned to.
    Q_PROPERTY(RawStrip *raws READ raws CONSTANT)
    Q_PROPERTY(QString rawFolder READ rawFolder NOTIFY placeChanged)
    Q_PROPERTY(QVariantList rawFolders READ rawFolders NOTIFY placeChanged)
    Q_PROPERTY(int rawIndex READ rawIndex NOTIFY previewChanged)
    Q_PROPERTY(QString previewRaw READ previewRaw WRITE setPreviewRaw NOTIFY previewChanged)
    // The test RAF's own preview (as shot), and the last render, as URLs.
    Q_PROPERTY(QString previewShot READ previewShot NOTIFY previewChanged)
    Q_PROPERTY(QString previewPicture READ previewPicture NOTIFY previewChanged)
    Q_PROPERTY(bool previewing READ previewing NOTIFY previewChanged)
    // Save was asked for while the render was out of date: it's saved as
    // soon as one of the recipe on screen is done.
    Q_PROPERTY(bool previewSaving READ previewSaving NOTIFY previewChanged)
    // The render shows something other than the recipe on screen now.
    Q_PROPERTY(bool previewStale READ previewStale NOTIFY previewChanged)
    // What the render couldn't show, when the photo is what limits it.
    Q_PROPERTY(QString previewNote READ previewNote NOTIFY previewChanged)
    // Renders by itself after each change, while the page shows it.
    Q_PROPERTY(bool livePreview READ livePreview WRITE setLivePreview NOTIFY previewChanged)
    Q_PROPERTY(bool previewShown READ previewShown WRITE setPreviewShown NOTIFY previewChanged)
    // The preview is of the saved recipe on screen, not of the slot.
    Q_PROPERTY(bool previewSaved READ previewSaved WRITE setPreviewSaved NOTIFY previewChanged)
    Q_PROPERTY(PhotoModel *photos READ photos CONSTANT)
    Q_PROPERTY(FourUp *four READ four CONSTANT)
    Q_PROPERTY(Cropper *crop READ crop CONSTANT)
    Q_PROPERTY(bool cropping READ cropping NOTIFY stateChanged)
    Q_PROPERTY(bool suggesting READ suggesting NOTIFY suggestingChanged)
    Q_PROPERTY(RecipeEditor *editor READ editor CONSTANT)
    // The pasted picture a recipe is being read from, and whether it still is.
    Q_PROPERTY(QString recipePicture READ recipePicture NOTIFY recipePictureChanged)
    Q_PROPERTY(bool readingPicture READ readingPicture NOTIFY recipePictureChanged)
    // The recipe card last made, as a URL.
    Q_PROPERTY(QString card READ card NOTIFY cardChanged)
    Q_PROPERTY(bool writing READ writing NOTIFY stateChanged)
    Q_PROPERTY(bool converting READ converting NOTIFY stateChanged)
    // How far converting a selection has come; a total of 0 when none is.
    Q_PROPERTY(int convertDone READ convertDone NOTIFY progressChanged)
    Q_PROPERTY(int convertTotal READ convertTotal NOTIFY progressChanged)
    // The photo open in the viewer, and its versions: as shot first, then
    // each conversion of it, each {path, picture, label}.
    Q_PROPERTY(QString viewing READ viewing WRITE setViewing NOTIFY viewingChanged)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY viewingChanged)
    Q_PROPERTY(bool viewingRaw READ viewingRaw NOTIFY viewingChanged)
    Q_PROPERTY(bool viewingStarred READ viewingStarred NOTIFY starsChanged)
    Q_PROPERTY(bool trashing READ trashing NOTIFY stateChanged)
    // Folders added to the library, newest first; their photos stay there.
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY stateChanged)
    Q_PROPERTY(int exportDone READ exportDone NOTIFY progressChanged)
    Q_PROPERTY(int exportTotal READ exportTotal NOTIFY progressChanged)
    // False when the message is news rather than something gone wrong.
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY messageChanged)

    Q_PROPERTY(bool mac READ mac CONSTANT)

public:
    struct Paths {
        QStringList mountRoots;
        QString library;
        QString sysfs{};         // a stand-in for /sys/bus/usb/devices; empty for the real devices
        bool watchDevices = true;
        QString slotsPath{};     // the slot cache; empty for the default
        QString previewCache{};  // RAF previews; empty for the default
        QString backupDir{};     // settings backups before writes; empty for the default
        QString foldersPath{};   // the added folders; empty for the default
        QString liveCache{};     // live recipe previews; empty for the default
        QString recipesPath{};   // the saved recipes; empty for the default
        QString collection{};    // the recipes to start with, where none were ever saved; empty for none
        // Read folders off the GUI thread. Tests that don't wait for it don't.
        bool background = false;
    };

    explicit Backend(QObject *parent = nullptr);
    // `picker` asks for folders; null for the desktop's own file chooser.
    Backend(const Paths &paths, QObject *parent = nullptr, FilePicker *picker = nullptr);
    ~Backend() override;

    // 0 no camera, 1 in USB RAW CONV./BACKUP RESTORE mode, 2 a card to import from.
    // The tests' stand-in renderer counts as a camera that can convert.
    // Texts made in C++, in the language chosen now.
    void retranslate();

    int cameraMode() const { return m_renderer ? 1 : m_cameraMode; }
    bool cardFound() const { return m_ptpCard || !m_card.isEmpty(); }
    int newCount() const { return m_newCount; }
    int cardCount() const { return m_cardCount; }
    bool importing() const { return m_importing; }
    int importDone() const { return m_importDone; }
    int importTotal() const { return m_importTotal; }
    QString message() const { return m_message; }
    QString library() const { return m_paths.library; }
    Settings *settings() { return &m_settings; }
    static QString home() { return QDir::homePath(); }
#ifdef Q_OS_MACOS
    static constexpr bool kMac = true;
#else
    static constexpr bool kMac = false;
#endif
    bool mac() const { return kMac; }
    // A shortcut's keys as this computer's keyboard names them.
    Q_INVOKABLE QString keys(const QString &keys) const { return keyNames(keys, kMac); }
    QStringList slotNames() const;
    QVariantList slotCards() const { return m_slotCards; }
    QVariantList savedCards() const { return m_savedCards; }
    RecipeEditor *savedEditor() { return &m_savedEditor; }
    QStringList convertNames() const;
    bool previewSaved() const { return m_previewSaved; }
    void setPreviewSaved(bool saved);
    RawStrip *raws() const { return m_raws; }
    QString rawFolder() const { return m_rawFolder; }
    QVariantList rawFolders() const { return m_rawFolders; }
    QString place() const { return m_place; }
    bool placeMissing() const { return m_placeMissing; }
    bool reading() const { return m_reading; }
    QVariantList trail() const;
    // Opens a place on the Photos page, and turns the strip to it if it has
    // RAFs. False when it isn't in the library.
    Q_INVOKABLE bool openPlace(const QString &place);
    int rawIndex() const { return m_raws->indexOf(m_previewRaw); }
    QString previewRaw() const { return m_previewRaw; }
    void setPreviewRaw(const QString &path);
    QString previewShot() const;
    QString previewPicture() const;
    bool previewing() const { return m_previewing; }
    bool previewSaving() const { return m_previewSaving; }
    bool previewStale() const;
    QString previewNote() const;
    bool livePreview() const { return m_settings.livePreview(); }
    void setLivePreview(bool live);
    bool previewShown() const { return m_previewShown; }
    void setPreviewShown(bool shown);

    // How a preview is rendered: the camera, unless a test hands in its own.
    using Renderer = std::function<bool(const QByteArray &raf, const QMap<quint16, int> &raw, QByteArray *jpeg,
                                        QString *error)>;
    void setRenderer(Renderer renderer) {
        m_renderer = std::move(renderer);
        emit stateChanged();
    }
    PhotoModel *photos() { return &m_photos; }
    FourUp *four() const { return m_four; }
    Cropper *crop() const { return m_crop; }
    bool cropping() const { return m_cropping; }
    // Starts cropping version `index` of the photo being viewed, with the
    // frame the photo had before.
    Q_INVOKABLE bool openCrop(int index);
    // Saves it as a copy beside that version.
    Q_INVOKABLE void saveCrop();
    // Shows the RAF behind a photo in four recipes; false without one.
    Q_INVOKABLE bool openFour(const QString &path);
    // Has the model on this computer pick the four for the photo.
    Q_INVOKABLE void suggestFour();
    Q_INVOKABLE void stopSuggesting();
    bool suggesting() const { return m_suggesting; }
    // Whether tips can come from here: an address on this computer.
    Q_INVOKABLE static bool isLocalServer(const QString &address);
    // Keeps one of the four as a photo, as savePreview does.
    Q_INVOKABLE void saveFour(int cell, const QString &folder = {});
    RecipeEditor *editor() { return &m_editor; }
    QString recipePicture() const;
    bool readingPicture() const { return m_readingPicture; }
    bool writing() const { return m_writing; }
    bool converting() const { return m_converting; }
    int convertDone() const { return m_convertDone; }
    int convertTotal() const { return m_convertTotal; }
    QString viewing() const { return m_viewing; }
    void setViewing(const QString &path);
    QVariantList versions() const { return m_versions; }
    bool viewingRaw() const { return m_viewing.endsWith(".RAF", Qt::CaseInsensitive); }
    QStringList folders() const { return m_folders; }
    bool exporting() const { return m_exporting; }
    bool trashing() const { return m_trashing; }
    int exportDone() const { return m_exportDone; }
    int exportTotal() const { return m_exportTotal; }
    bool messageIsError() const { return m_messageIsError; }

    // Where the window gets small copies of photos: this, then the photo's
    // URL percent-encoded (SmallPictures). Its engine is told of them here.
    Q_INVOKABLE QString smallPictures(QObject *window);
    // Copies what's new on the card into the library.
    Q_INVOKABLE void importNew();
    // Looks for the camera and its card again.
    Q_INVOKABLE void refresh();
    // Writes the editor's current slot to the camera: a settings backup
    // first, then the changes, then everything read back.
    Q_INVOKABLE void saveSlot();
    // Has the camera render the RAF being viewed with slot `index`'s recipe,
    // saved as <name>_<recipe>.jpg in `folder`, or beside the RAF when
    // that's empty. The same goes for the two below.
    Q_INVOKABLE void convertViewing(int index, const QString &folder = {});
    // Renders the preview now, with the slot as it is on screen.
    Q_INVOKABLE void renderPreview();
    // The test photo before or after this one in the strip.
    Q_INVOKABLE void stepRaw(int by);
    // Makes a photo's RAF the test photo, turning to a folder that has it.
    Q_INVOKABLE bool tryOn(const QString &path);
    Q_INVOKABLE void dismissMessage() { setMessage({}); }
    // What a recipe's text says, for showing before it's used: {count,
    // whole, name, settings, neutral, problems, shooting}.
    Q_INVOKABLE QVariantMap readRecipe(const QString &text, bool forSlot = true) const;
    // Puts it in the editor's current slot, as unsaved edits.
    Q_INVOKABLE void useRecipe(const QString &text, const QString &name);
    // Keeps it among the saved recipes instead, whole recipes only. False,
    // and a message, when it couldn't be.
    Q_INVOKABLE bool saveRecipe(const QString &text, const QString &name);
    // Keeps the slot on screen, edits included, as a saved recipe.
    Q_INVOKABLE bool saveSlotAsRecipe();
    // Whether slot `index` as the camera has it is among the saved recipes.
    Q_INVOKABLE bool slotIsSaved(int index) const;
    // Saves the edits to the saved recipe on screen, or deletes it.
    Q_INVOKABLE bool updateRecipe();
    // Stars saved recipe `index`, or takes its star away. Favorites come
    // first wherever recipes are listed; the rest keep their order.
    Q_INVOKABLE void toggleFavorite(int index);
    Q_INVOKABLE bool deleteRecipe();
    // The saved recipe a photo was made with, by its label; -1 for none.
    // Who made a recipe and the page it's from; only web addresses are kept.
    Q_INVOKABLE void setCredit(int index, const QString &maker, const QString &link);
    Q_INVOKABLE static QString webAddress(const QString &text);
    Q_INVOKABLE int recipeOf(const QString &path) const;
    // Whether the photo is the one chosen to show its recipe, and choosing
    // it, or not any more: then the newest photo made with it is shown.
    Q_INVOKABLE bool isExample(const QString &path) const;
    // A photo's settings under the recipe editor's headings.
    Q_INVOKABLE QVariantList grouped(const QStringList &details) const { return RecipeFields::grouped(details); }
    Q_INVOKABLE void setExample(const QString &path, bool on);
    // Writes the saved recipe on screen to slot `index` on the camera,
    // first keeping what the slot had as a saved recipe if `keep`.
    Q_INVOKABLE void sendRecipe(int index, bool keep);
    // Starts reading the picture on the clipboard, or the picture file
    // copied there; false when there is none. recipeTextRead has the text.
    Q_INVOKABLE bool readClipboardPicture();
    void readPicture(const QImage &picture);
    QString card() const { return m_cardFile.isEmpty() ? QString() : QUrl::fromLocalFile(m_cardFile).toString(); }
    // Draws the card of the saved recipe on screen, edits included, with the
    // picture it's shown with.
    Q_INVOKABLE void makeCard();
    // Puts the card on the clipboard, or saves it where the user says.
    Q_INVOKABLE void copyCard();
    Q_INVOKABLE void chooseCardFolder();
    Q_INVOKABLE void saveCard(const QString &folder);
    // Forgets the picture, and any reading of it still running.
    Q_INVOKABLE void dropPicture();
    // Keeps the preview: saves it beside its RAF as <name>_<recipe>.jpg,
    // rendering first when the recipe or the photo changed since.
    Q_INVOKABLE void savePreview(const QString &folder = {});
    Q_INVOKABLE static bool isFolder(const QString &path) { return !path.isEmpty() && QFileInfo(path).isDir(); }
    // Converts the RAF behind each of `paths` with slot `index`'s recipe,
    // one after another, each saved beside its RAF.
    Q_INVOKABLE void convertPhotos(const QStringList &paths, int index, const QString &folder = {});
    // Stops converting after the photo the camera is on now.
    Q_INVOKABLE void stopConverting();
    // The RAFs behind `paths`, each once.
    Q_INVOKABLE QStringList rawsOf(const QStringList &paths) const;
    // Asks for the folder conversions ("convert"), exports ("export") or new
    // imports ("import") go to.
    Q_INVOKABLE void chooseFolderFor(const QString &what);
    // Imports go to `folder` from now on. The photos imported before stay
    // where they are, and stay in the library.
    Q_INVOKABLE bool setLibrary(const QString &folder);
    // Asks for a folder of photos to show in the library, where they are.
    Q_INVOKABLE void chooseFolder();
    // Shows `path` in the library; false (and a message) when it can't.
    Q_INVOKABLE bool addFolder(const QString &path);
    // Takes a folder out of the library. Its files stay.
    Q_INVOKABLE void removeFolder(const QString &path);
    // Asks where to, then exports `paths`: the RAF each came from (`raw`)
    // and/or its JPEG as JPEG XL (`jxl`).
    Q_INVOKABLE void exportPhotos(const QStringList &paths, bool raw, bool jxl);
    // The same, to a folder already chosen.
    Q_INVOKABLE void exportTo(const QStringList &paths, bool raw, bool jxl, const QString &folder);
    // Stars the RAFs behind `paths`, or takes the stars away when all have one.
    Q_INVOKABLE void toggleStars(const QStringList &paths);
    bool viewingStarred() const { return m_stars.contains(rafOf(m_viewing)); }
    // What goes to the trash with `paths`: a RAF takes the JPEGs made from it
    // along, a JPEG goes alone.
    Q_INVOKABLE QStringList trashFiles(const QStringList &paths) const;
    // Moves them to the desktop's trash, where they can be restored from.
    Q_INVOKABLE void moveToTrash(const QStringList &paths);
    // The desktop's trash, unless a test hands in its own.
    // The window was closed. What still runs goes on without it, and says so
    // in a notification, as it does when it's done.
    Q_INVOKABLE void windowClosed();
    Q_INVOKABLE void windowShown() { m_windowClosed = false; }
    void setNotifier(std::function<void(const QString &title, const QString &body)> notify) { m_notify = std::move(notify); }
    void setTrash(std::function<bool(const QString &file)> trash) { m_trash = std::move(trash); }

signals:
    void placeChanged();
    void libraryChanged();
    void stateChanged();
    void progressChanged();
    void messageChanged();
    void slotsChanged();
    void viewingChanged();
    void foldersChanged();
    void starsChanged();
    void suggestingChanged();
    // The photo being viewed went to the trash.
    void viewingTrashed();
    void slotCardsChanged();
    void previewChanged();
    void recipePictureChanged();
    void cardChanged();
    // `doubtful`: names of the settings the picture didn't show clearly.
    void recipeTextRead(const QString &text, const QStringList &doubtful, const QString &error);
    // Emitted on the GUI thread as each file lands in the library.
    void imported(const QString &path);
    void cropSaved(const QString &path);

private:
    void setMessage(const QString &message, bool error = true);
    // Reads folders again, in the background: one on another computer can
    // take a while, and the window has to stay alive meanwhile. What was
    // asked for is done when they're in; asking again starts over.
    void reload();
    void gather();
    void gathered();
    void reloadNow();
    void openNow();
    struct Wanted {
        bool reload = false, open = false, strip = false;
    } m_wanted;
    std::shared_ptr<std::atomic_bool> m_stopReading;
    bool m_reading = false;
    bool m_placeMissing = false;
    void setSlots(const QList<Slot> &slotList);
    void probeCamera();
    void countNew();
    void cardListed(int fresh, int total);

    Paths m_paths;
    PhotoModel m_photos;
    QList<Slot> m_slots;
    QThreadPool m_cameraThread;
    QThreadPool m_textThread;
    QThreadPool m_readThread;
    DeviceWatcher *m_watcher = nullptr;
    CardMounter *m_mounter = nullptr;
    Labeler *m_labeler = nullptr;
    Thumbnailer *m_thumbs = nullptr;
    int m_cameraMode = 0;
    QString m_probedDevice;
    bool m_ptpCard = false;
    QString m_card;  // a mounted card's DCIM folder
    int m_newCount = 0;
    int m_cardCount = 0;
    bool m_importing = false;
    bool m_autoImport = true;
    int m_importDone = 0;
    int m_importTotal = 0;
    QString m_message;
    int m_generation = 0;
    RecipeEditor m_editor;
    QMap<quint16, int> slotValues() const;
    QList<Slot> m_saved;        // favorites first
    QList<int> m_recipeOrder;   // their numbers in the file's own order
    void arrangeRecipes(QList<Slot> recipes);
    void showRecipe(int number);
    void tellSaved(const QString &name);
    RecipeEditor m_savedEditor;
    QVariantList m_savedCards;
    bool m_previewSaved = false;
    const RecipeEditor &previewed() const { return m_previewSaved ? m_savedEditor : m_editor; }
    void loadRecipes();
    bool storeRecipes(const QList<Slot> &recipes);
    bool addRecipe(const QString &name, const QMap<quint16, int> &raw);
    QList<Slot> convertSlots() const { return m_slots + m_saved; }
    QVariantList cardsOf(const QList<Slot> &slotList) const;
    void writeSlot(const Slot &expected, const QString &name, const QMap<quint16, int> &raw);
    QString m_pictureFile;
    QString m_cardFile;
    QString m_cardName;
    int m_cardsMade = 0;
    QImage m_cardImage;
    bool m_readingPicture = false;
    int m_pictureCount = 0;
    bool m_writing = false;
    bool m_converting = false;
    int m_convertDone = 0;
    int m_convertTotal = 0;
    // Read by the camera's thread between photos.
    std::shared_ptr<std::atomic_bool> m_stopConverting;
    bool canConvertWith(int index) const;
    QString m_viewing;
    QVariantList m_versions;
    QVariantList m_slotCards;
    RawStrip *m_raws = nullptr;
    QString m_place;
    QString m_rawFolder;
    QVariantList m_rawFolders;
    bool m_rawsDirty = false;  // photos came or went since the strip was filled
    QString m_previewRaw;
    QString m_previewFile;            // the last render, in the cache
    QString m_renderedRaf;            // what it was rendered from
    QMap<quint16, int> m_renderedRecipe;
    int m_renderedShot = 0;           // the dynamic range that RAF was shot with
    bool m_previewing = false;
    bool m_previewSaving = false;
    QString m_previewError;
    // What Save photo was pressed on: going on to another recipe or photo
    // while it renders doesn't change what is saved.
    struct Keep {
        QString folder, raf, name;
        QMap<quint16, int> recipe;
        int number = 0;
        bool saved = false;  // one of the saved recipes, not a slot
    } m_keep;
    void takeKeep();
    // Renders on the camera's thread into a file; `done` runs back here with
    // what went wrong, if anything, and the range the photo was shot with.
    void renderInto(const QString &raf, const QMap<quint16, int> &recipe, const QString &target,
                    std::function<void(const QString &error, int shot)> done);
    bool keepRender(const QString &render, const QString &raf, const QString &name, const QString &folder);
    FourUp *m_four = nullptr;
    Cropper *m_crop = nullptr;
    bool m_cropping = false;
    Advisor *m_advisor = nullptr;
    bool m_suggesting = false;
    QList<int> m_asked;  // the recipes asked about, as places in convertSlots()
    QStringList m_askedNames;
    void keepPreview();
    QStringList m_arrived;  // photos that came while the folders are being read
    QString folderFor(const QString &folder, const QString &recipe) const;
    bool m_previewShown = false;
    int m_previewCount = 0;
    QTimer *m_previewTimer = nullptr;  // waits for edits to settle
    Renderer m_renderer;
    bool canRender() const;
    void schedulePreview();
    // Labels arrive a few hundred at a time; the cards follow once they settle.
    QTimer *m_cardsTimer = nullptr;
    void updateSlotCards();
    void fillStrip();
    bool holds(const QString &place) const;
    QVariantMap rawFolderAt(const QString &path) const;
    void findRawFolders();
    QString stripPath() const;
    Settings m_settings;
    QString cropKey(const QString &path) const;
    QString besideFolders(const QString &name) const;
    QString rafOf(const QString &path) const;
    // Announces a conversion, noting its RAF when that's in another folder.
    void converted(const QString &target, const QString &raf);
    bool storeFolders();
    FilePicker *m_picker = nullptr;
    QStringList m_folders;
    bool m_exporting = false;
    QSet<QString> m_stars;
    bool m_trashing = false;
    QThreadPool m_trashThread;
    std::function<bool(const QString &)> m_trash;
    std::function<void(const QString &, const QString &)> m_notify;
    bool m_windowClosed = false;
    int m_exportDone = 0;
    int m_exportTotal = 0;
    bool m_messageIsError = true;
    struct PendingExport {
        QStringList paths;
        bool raw = false;
        bool jxl = false;
    } m_pendingExport;
    void updateVersions();
};
