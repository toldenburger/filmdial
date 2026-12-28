#include "cropper.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

#include "labeler.h"

namespace Crop {

namespace {

struct Text {
    Q_DECLARE_TR_FUNCTIONS(Crop)
};

// Rounding may leave a corner a hair outside.
constexpr double kSlack = 1e-9;

// Catmull-Rom: as sharp as the photo, where averaging neighbours blurs it.
void weigh(double t, float *w) {
    w[0] = float(t * (-0.5 + t * (1 - 0.5 * t)));
    w[1] = float(1 + t * t * (-2.5 + 1.5 * t));
    w[2] = float(t * (0.5 + t * (2 - 1.5 * t)));
    w[3] = float(t * t * (-0.5 + 0.5 * t));
}

} // namespace

bool holds(double aspect, double angle, const QRectF &frame) {
    const double a = qDegreesToRadians(angle), c = std::cos(a), s = std::sin(a);
    for (const QPointF &p : {frame.topLeft(), frame.topRight(), frame.bottomLeft(), frame.bottomRight()})
        if (std::abs(p.x() * c + p.y() * s) > 0.5 + kSlack || std::abs(-p.x() * s + p.y() * c) > 0.5 / aspect + kSlack)
            return false;
    return true;
}

QRectF largest(double aspect, double angle, double ratio) {
    const double a = qDegreesToRadians(std::abs(angle)), c = std::cos(a), s = std::sin(a);
    const double width = std::min(1 / (c + s / ratio), 1 / aspect / (s + c / ratio)), height = width / ratio;
    return {-width / 2, -height / 2, width, height};
}

QImage cut(const QImage &photo, double angle, const QRectF &frame) {
    const int width = photo.width(), height = photo.height();
    const QSize size(std::clamp(qRound(frame.width() * width), 1, width * 2), std::clamp(qRound(frame.height() * width), 1, height * 2));
    if (angle == 0) {
        const int x = std::clamp(qRound(frame.x() * width + width / 2.0), 0, std::max(0, width - size.width()));
        const int y = std::clamp(qRound(frame.y() * width + height / 2.0), 0, std::max(0, height - size.height()));
        return photo.copy(QRect(QPoint(x, y), size).intersected(photo.rect()));
    }
    const QImage from = photo.convertToFormat(QImage::Format_RGB32);
    QImage result(size, QImage::Format_RGB32);
    if (from.isNull() || result.isNull())
        return {};
    result.setColorSpace(photo.colorSpace());
    const double a = qDegreesToRadians(angle), c = std::cos(a), s = std::sin(a);
    const double left = frame.x() * width + 0.5, top = frame.y() * width + 0.5;
    const auto *pixels = reinterpret_cast<const QRgb *>(from.constBits());
    auto *out = reinterpret_cast<QRgb *>(result.bits());
    const qsizetype fromStride = from.bytesPerLine() / 4, outStride = result.bytesPerLine() / 4;
    const auto rows = [&](int first, int last) {
        for (int row = first; row < last; ++row) {
            QRgb *line = out + row * outStride;
            for (int column = 0; column < size.width(); ++column) {
                const double vx = left + column, vy = top + row;
                const double x = vx * c + vy * s + width / 2.0 - 0.5, y = -vx * s + vy * c + height / 2.0 - 0.5;
                const int ix = int(std::floor(x)), iy = int(std::floor(y));
                float wx[4], wy[4], red = 0, green = 0, blue = 0;
                weigh(x - ix, wx);
                weigh(y - iy, wy);
                for (int j = 0; j < 4; ++j) {
                    const QRgb *source = pixels + std::clamp(iy - 1 + j, 0, height - 1) * fromStride;
                    for (int i = 0; i < 4; ++i) {
                        const QRgb p = source[std::clamp(ix - 1 + i, 0, width - 1)];
                        const float w = wx[i] * wy[j];
                        red += w * float(qRed(p));
                        green += w * float(qGreen(p));
                        blue += w * float(qBlue(p));
                    }
                }
                const auto whole = [](float v) { return std::clamp(int(v + 0.5f), 0, 255); };
                line[column] = qRgb(whole(red), whole(green), whole(blue));
            }
        }
    };
    const int parts = std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<std::thread> threads;
    for (int part = 0; part < parts; ++part)
        threads.emplace_back(rows, size.height() * part / parts, size.height() * (part + 1) / parts);
    for (std::thread &thread : threads)
        thread.join();
    return result;
}

bool isCrop(const QString &path) {
    static const QRegularExpression name("_crop(_\\d+)?$");
    return name.match(QFileInfo(path).completeBaseName()).hasMatch();
}

QString save(const QString &picture, const QString &tags, const QString &target, double angle, const QRectF &frame,
             QString *error) {
    // exiftool takes one name per line.
    if (!Labeler::canRead(picture) || !Labeler::canRead(tags)) {
        *error = Text::tr("%1 can't be cropped: its name has a line break in it").arg(QFileInfo(tags).fileName());
        return {};
    }
    QImageReader reader(picture);
    reader.setAutoTransform(true);
    const QImage photo = reader.read();
    if (photo.isNull()) {
        *error = Text::tr("Couldn't read %1").arg(QFileInfo(picture).fileName());
        return {};
    }
    const QImage result = cut(photo, angle, frame);
    QTemporaryDir work;
    const QString made = work.filePath("crop.jpg");
    QImageWriter writer(made, "jpg");
    writer.setQuality(97);
    if (result.isNull() || !work.isValid() || !writer.write(result)) {
        *error = Text::tr("Couldn't make the cropped photo");
        return {};
    }
    // Everything but what was about the old picture: it's upright now, has
    // another size, and the small copy inside showed all of it.
    QProcess exiftool;
    exiftool.start(Labeler::exiftool(), {"-q", "-q", "-m", "-overwrite_original", "-TagsFromFile", tags, "-all:all",
                                         "--IFD1:all", "--Orientation", "--PreviewImage", "-Orientation#=1",
                                         QString("-ExifImageWidth=%1").arg(result.width()),
                                         QString("-ExifImageHeight=%1").arg(result.height()), made});
    if (!exiftool.waitForFinished(60000) || exiftool.exitCode() != 0) {
        *error = Text::tr("Couldn't copy the date and the recipe to the cropped photo");
        return {};
    }
    QFile file(made);
    const QByteArray jpeg = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    static const QRegularExpression before("_crop(_\\d+)?$");
    const QString stem = QFileInfo(target).path() + "/" + QFileInfo(target).completeBaseName().remove(before) + "_crop";
    QString path = stem + ".jpg";
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = stem + QString("_%1.jpg").arg(n);
    QSaveFile save(path);
    save.setDirectWriteFallback(false);
    if (jpeg.isEmpty() || !save.open(QIODevice::WriteOnly) || save.write(jpeg) != jpeg.size() || !save.commit()) {
        *error = Text::tr("Couldn't save the cropped photo in %1").arg(QFileInfo(path).path());
        return {};
    }
    return path;
}

} // namespace Crop

namespace {

constexpr double kSmallest = 0.05;

// One of the list, or two numbers no further than 10 to 1 apart.
bool isRatio(const QString &ratio) {
    if (Cropper::ratios().contains(ratio))
        return true;
    static const QRegularExpression form("^([1-9]\\d{0,4}):([1-9]\\d{0,4})$");
    const auto match = form.match(ratio);
    const int longer = match.captured(1).toInt(), shorter = match.captured(2).toInt();
    return match.hasMatch() && longer >= shorter && longer <= 10 * shorter;
}

QRectF between(const QRectF &a, const QRectF &b, double t) {
    const auto mix = [t](double from, double to) { return from + (to - from) * t; };
    return {mix(a.x(), b.x()), mix(a.y(), b.y()), mix(a.width(), b.width()), mix(a.height(), b.height())};
}

} // namespace

void Cropper::open(const QString &path, const QString &picture, const QSize &size) {
    m_path = path;
    m_picture = picture;
    m_pixels = size;
    m_aspect = size.isEmpty() ? 1.5 : double(size.width()) / size.height();
    emit opened();
    reset();
}

QString Cropper::pictureUrl() const {
    return QUrl::fromLocalFile(m_picture).toString();
}

void Cropper::reset() {
    m_angle = 0;
    m_ratio = "shot";
    m_upright = m_aspect < 1;
    m_wanted = Crop::largest(m_aspect, 0, m_aspect);
    show(m_wanted);
}

double Cropper::wantedRatio() const {
    if (m_ratio == "free")
        return 0;
    double ratio = std::max(m_aspect, 1 / m_aspect);
    if (m_ratio != "shot")
        ratio = m_ratio.section(':', 0, 0).toDouble() / m_ratio.section(':', 1).toDouble();
    return m_upright ? 1 / ratio : ratio;
}

bool Cropper::cropped() const {
    const QRectF whole = Crop::largest(m_aspect, 0, m_aspect);
    return m_angle != 0 || std::abs(m_frame.width() - whole.width()) > 1e-4 || std::abs(m_frame.height() - whole.height()) > 1e-4;
}

QSize Cropper::size() const {
    return {qRound(m_frame.width() * m_pixels.width()), qRound(m_frame.height() * m_pixels.width())};
}

void Cropper::show(const QRectF &frame) {
    m_frame = frame;
    emit changed();
}

// As far from the frame shown to `frame` as the photo goes. The frames that
// fit have no holes between them, so halving finds the edge.
QRectF Cropper::towards(const QRectF &frame) const {
    if (Crop::holds(m_aspect, m_angle, frame))
        return frame;
    double fits = 0, over = 1;
    for (int i = 0; i < 40; ++i) {
        const double t = (fits + over) / 2;
        (Crop::holds(m_aspect, m_angle, between(m_frame, frame, t)) ? fits : over) = t;
    }
    return between(m_frame, frame, fits);
}

void Cropper::setAngle(double angle) {
    angle = std::clamp(std::round(angle * 10) / 10, -kMaxAngle, kMaxAngle);
    if (angle == m_angle)
        return;
    m_angle = angle;
    // Smaller towards the middle until it fits, from the frame as it was
    // chosen: turning back brings that back.
    m_frame = QRectF(0, 0, 0, 0);
    show(towards(m_wanted));
}

void Cropper::setRatio(const QString &ratio) {
    if (ratio == m_ratio || !isRatio(ratio))
        return;
    m_ratio = ratio;
    if (const double wanted = wantedRatio(); wanted > 0) {
        m_wanted = Crop::largest(m_aspect, 0, wanted);
        show(Crop::largest(m_aspect, m_angle, wanted));
    } else {
        emit changed();
    }
}

bool Cropper::setCustom(int width, int height) {
    const QString ratio = QString("%1:%2").arg(std::max(width, height)).arg(std::min(width, height));
    if (!isRatio(ratio))
        return false;
    m_upright = height > width;
    m_ratio.clear();  // the same numbers may stand the other way round
    setRatio(ratio);
    return true;
}

void Cropper::turn() {
    m_upright = !m_upright;
    const double wanted = m_ratio == "free" ? m_frame.height() / m_frame.width() : wantedRatio();
    m_wanted = Crop::largest(m_aspect, 0, wanted);
    show(Crop::largest(m_aspect, m_angle, wanted));
}

void Cropper::moveTo(double x, double y) {
    // One way at a time, so it slides along an edge it's at.
    QRectF next = m_frame;
    next.moveCenter({x, m_frame.center().y()});
    m_frame = towards(next);
    next = m_frame;
    next.moveCenter({m_frame.center().x(), y});
    m_wanted = towards(next);
    show(m_wanted);
}

void Cropper::drag(int sideX, int sideY, double x, double y) {
    const double ratio = wantedRatio();
    const auto pull = [this](int sideX, int sideY, double width, double height) {
        QRectF next(0, 0, width, height);
        // The corner or side across from it stays where it is.
        next.moveLeft(sideX < 0 ? m_frame.right() - width : m_frame.left());
        next.moveTop(sideY < 0 ? m_frame.bottom() - height : m_frame.top());
        m_frame = towards(next);
    };
    const double width = std::max(kSmallest, sideX < 0 ? m_frame.right() - x : x - m_frame.left());
    const double height = std::max(kSmallest, sideY < 0 ? m_frame.bottom() - y : y - m_frame.top());
    if (ratio > 0) {
        if (sideX != 0 && sideY != 0) {
            const double across = std::max({width, height * ratio, kSmallest * std::max(1.0, ratio)});
            pull(sideX, sideY, across, across / ratio);
        }
    } else {
        if (sideX != 0)
            pull(sideX, 1, width, m_frame.height());
        if (sideY != 0)
            pull(1, sideY, m_frame.width(), height);
    }
    m_wanted = m_frame;
    show(m_frame);
}

QString Cropper::kept() const {
    return QStringList{QString::number(m_aspect), QString::number(m_angle), m_ratio, m_upright ? "upright" : "lying",
                       QString::number(m_frame.x(), 'g', 9), QString::number(m_frame.y(), 'g', 9),
                       QString::number(m_frame.width(), 'g', 9), QString::number(m_frame.height(), 'g', 9)}.join(' ');
}

void Cropper::bringBack(const QString &kept) {
    const QStringList parts = kept.split(' ');
    if (parts.size() != 8 || std::abs(parts[0].toDouble() / m_aspect - 1) > 0.01 || !isRatio(parts[2]))
        return;
    const double angle = parts[1].toDouble();
    QRectF frame(parts[4].toDouble(), parts[5].toDouble(), parts[6].toDouble(), parts[7].toDouble());
    // Another version's sides may differ by a pixel.
    for (int i = 0; i < 20 && !Crop::holds(m_aspect, angle, frame); ++i)
        frame = QRectF(frame.x() * 0.999, frame.y() * 0.999, frame.width() * 0.999, frame.height() * 0.999);
    if (std::abs(angle) > kMaxAngle || frame.width() < kSmallest / 2 || frame.height() < kSmallest / 2
        || !Crop::holds(m_aspect, angle, frame))
        return;
    m_angle = angle;
    m_ratio = parts[2];
    m_upright = parts[3] == "upright";
    m_wanted = frame;
    show(frame);
}
