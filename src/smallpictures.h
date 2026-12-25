#pragma once

#include <QQuickAsyncImageProvider>
#include <QThreadPool>

// Small copies of photos, for grids, strips and cards: image://small/<file
// URL, percent-encoded>. A camera JPEG takes a whole core some 65 ms to
// decode even when it's shown small, so a copy is kept in the cache and read
// from then on. A photo that changed gets a new one.
class SmallPictures : public QQuickAsyncImageProvider {
public:
    // Wide enough for the largest use of it in the window.
    static constexpr int kWidth = 520;

    explicit SmallPictures(const QString &cacheDir);
    ~SmallPictures() override;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &size) override;

    // The picture in `path`, `width` wide or its own size when 0. From the
    // copy when there is a good one; else it's made. Any thread.
    static QImage read(const QString &cacheDir, const QString &path, int width, QString *error = nullptr);
    static QString copyFor(const QString &cacheDir, const QString &path);

private:
    QString m_cache;
    QThreadPool m_threads;
};
