#pragma once

#include <QJsonObject>
#include <QObject>
#include <QStringList>

// What the user chose, kept in one JSON file and saved as it's changed.
// Anything not in the file has its default, which is how the app behaves
// without any settings.
class Settings : public QObject {
    Q_OBJECT
    // Where converted photos go: "ask" each time, "beside" the RAF, or in
    // the "folder" convertFolder. lastPlace is the last answer when asked.
    Q_PROPERTY(QString convertPlace READ convertPlace WRITE setConvertPlace NOTIFY changed)
    Q_PROPERTY(QString lastPlace READ lastPlace WRITE setLastPlace NOTIFY changed)
    // In that folder, one for each recipe.
    Q_PROPERTY(bool recipeFolders READ recipeFolders WRITE setRecipeFolders NOTIFY changed)
    Q_PROPERTY(QString convertFolder READ convertFolder WRITE setConvertFolder NOTIFY changed)
    // Where exports go; empty to ask each time.
    Q_PROPERTY(QString exportFolder READ exportFolder WRITE setExportFolder NOTIFY changed)
    Q_PROPERTY(int jxlQuality READ jxlQuality WRITE setJxlQuality NOTIFY changed)
    // Copy what's new as soon as a card is there.
    Q_PROPERTY(bool autoImport READ autoImport WRITE setAutoImport NOTIFY changed)
    // "camera", "photos", "recipes", or "last" for the one last open.
    Q_PROPERTY(QString startPage READ startPage WRITE setStartPage NOTIFY changed)
    Q_PROPERTY(QString lastPage READ lastPage WRITE setLastPage NOTIFY changed)
    // The window's colors, as Theme::look has them.
    Q_PROPERTY(QString look READ look WRITE setLook NOTIFY changed)
    // About how wide a photo is on the Photos page.
    Q_PROPERTY(int tileSize READ tileSize WRITE setTileSize NOTIFY changed)
    // Recipe tips from a model on this computer: off until switched on.
    Q_PROPERTY(bool tips READ tips WRITE setTips NOTIFY changed)
    Q_PROPERTY(QString tipsServer READ tipsServer WRITE setTipsServer NOTIFY changed)
    // The introduction has been seen, or skipped.
    Q_PROPERTY(bool introduced READ introduced WRITE setIntroduced NOTIFY changed)

public:
    explicit Settings(QObject *parent = nullptr) : QObject(parent) {}
    void load(const QString &path);

    QString convertPlace() const;
    void setConvertPlace(const QString &place) { set("convert_place", place); }
    QString lastPlace() const { return text("last_place") == "beside" ? "beside" : "folder"; }
    void setLastPlace(const QString &place) { set("last_place", place); }
    bool recipeFolders() const { return m_values.value("recipe_folders").toBool(false); }
    void setRecipeFolders(bool on) { set("recipe_folders", on); }
    // The Pictures folder until another is chosen.
    QString convertFolder() const;
    void setConvertFolder(const QString &folder) { set("convert_folder", folder); }
    QString exportFolder() const { return text("export_folder"); }
    void setExportFolder(const QString &folder) { set("export_folder", folder); }
    // Where the last export went, for asking from there.
    QString lastExport() const { return text("last_export"); }
    void setLastExport(const QString &folder) { set("last_export", folder); }
    int jxlQuality() const;
    void setJxlQuality(int quality) { set("jxl_quality", quality); }
    bool autoImport() const { return m_values.value("auto_import").toBool(true); }
    void setAutoImport(bool on) { set("auto_import", on); }
    bool livePreview() const { return m_values.value("live_preview").toBool(true); }
    void setLivePreview(bool on) { set("live_preview", on); }
    QString startPage() const { return page("start_page", true); }
    void setStartPage(const QString &page) { set("start_page", page); }
    QString lastPage() const { return page("last_page", false); }
    void setLastPage(const QString &page) { set("last_page", page); }
    QString look() const;
    void setLook(const QString &look) { set("look", look); }
    int tileSize() const;
    void setTileSize(int size) { set("tile_size", size); }
    bool introduced() const { return m_values.value("introduced").toBool(false); }
    void setIntroduced(bool seen) { set("introduced", seen); }
    bool tips() const { return m_values.value("tips").toBool(false); }
    void setTips(bool on) { set("tips", on); }
    // llama.cpp's own address until another is given.
    QString tipsServer() const { return text("tips_server").isEmpty() ? QString("http://127.0.0.1:8080") : text("tips_server"); }
    void setTipsServer(const QString &address) { set("tips_server", address); }
    // The folder imports go to, empty for the default, and the ones they
    // went to before: a photo in any of them isn't new.
    QString library() const { return text("library"); }
    QStringList earlierLibraries() const;
    void setLibrary(const QString &folder, const QStringList &earlier);

    // Its file couldn't be read, so where photos go isn't known.
    bool lost() const { return m_lost; }

signals:
    void changed();
    void failed(const QString &message);

private:
    QString text(const QString &key) const { return m_values.value(key).toString(); }
    QString page(const QString &key, bool last) const;
    void set(const QString &key, const QJsonValue &value);
    void save();

    QString m_path;
    bool m_lost = false;
    QJsonObject m_values;
};
