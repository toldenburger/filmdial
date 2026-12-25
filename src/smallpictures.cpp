#include "smallpictures.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QRunnable>
#include <QSaveFile>
#include <QUrl>

#include <algorithm>
#include <atomic>

namespace {

QImage decode(const QString &path, int width, QString *error) {
    QImageReader reader(path);
    // A camera held upright saves the photo lying down, with a note to turn it.
    // The width asked for is the turned photo's; the reader scales before that.
    reader.setAutoTransform(true);
    const bool onItsSide = reader.transformation() & QImageIOHandler::TransformationRotate90;
    const QSize size = onItsSide ? reader.size().transposed() : reader.size();
    if (width > 0 && size.width() > width) {
        const QSize scaled(width, std::max(1, qRound(double(size.height()) * width / size.width())));
        reader.setScaledSize(onItsSide ? scaled.transposed() : scaled);
    }
    const QImage image = reader.read();
    if (image.isNull() && error)
        *error = reader.errorString();
    return image;
}

class Response : public QQuickImageResponse, public QRunnable {
public:
    Response(const QString &cache, const QString &path, int width) : m_cache(cache), m_path(path), m_width(width) {
        // Qt Quick deletes it, once finished() has been emitted.
        setAutoDelete(false);
    }
    void run() override {
        // Scrolled past before its turn came.
        if (!m_cancelled)
            m_image = SmallPictures::read(m_cache, m_path, m_width, &m_error);
        emit finished();
    }
    void cancel() override { m_cancelled = true; }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }

private:
    QString m_cache, m_path, m_error;
    int m_width;
    std::atomic_bool m_cancelled = false;
    QImage m_image;
};

} // namespace

SmallPictures::SmallPictures(const QString &cacheDir) : m_cache(cacheDir) {
    // Leaves cores for the window itself, and for the rest of the computer.
    m_threads.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 4));
}

SmallPictures::~SmallPictures() {
    m_threads.waitForDone();
}

QQuickImageResponse *SmallPictures::requestImageResponse(const QString &id, const QSize &size) {
    const QUrl url(QUrl::fromPercentEncoding(id.toUtf8()));
    auto *response = new Response(m_cache, url.toLocalFile(), size.width());
    m_threads.start(response);
    return response;
}

QString SmallPictures::copyFor(const QString &cacheDir, const QString &path) {
    // "_up": the first copies weren't turned upright, and mustn't be used.
    return cacheDir + "/" + QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex().left(32) + "_up.jpg";
}

QImage SmallPictures::read(const QString &cacheDir, const QString &path, int width, QString *error) {
    if (width <= 0 || width > kWidth)
        return decode(path, width, error);
    const QDateTime changed = QFileInfo(path).lastModified();
    const QString copy = copyFor(cacheDir, path);
    // The copy carries its photo's time, so another time means another photo.
    if (const QFileInfo info(copy); changed.isValid() && info.exists() && info.lastModified() == changed)
        if (const QImage image = decode(copy, width, nullptr); !image.isNull())
            return image;
    const QImage image = decode(path, kWidth, error);
    if (image.isNull())
        return image;
    // One that can't be kept is only slower next time.
    QDir().mkpath(cacheDir);
    QSaveFile save(copy);
    save.setDirectWriteFallback(false);
    if (changed.isValid() && save.open(QIODevice::WriteOnly) && image.save(&save, "JPG", 92) && save.flush()
        && save.setFileTime(changed, QFileDevice::FileModificationTime))
        save.commit();
    return image.width() > width ? image.scaledToWidth(width, Qt::SmoothTransformation) : image;
}
