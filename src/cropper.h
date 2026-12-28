#pragma once

#include <QObject>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>

class QImage;

// Straightening and cropping. The photo turns around its middle under a frame
// that stays upright. Lengths are in photo widths, measured from the middle,
// so a frame fits every version of a photo, whatever its size.
namespace Crop {

// Whether a photo of width 1 and height 1 / aspect, turned clockwise by
// `angle` degrees, fills the whole frame.
bool holds(double aspect, double angle, const QRectF &frame);
// The largest frame of `ratio` (width / height) around the middle.
QRectF largest(double aspect, double angle, double ratio);
// The photo as the frame shows it, at its own scale: a photo that isn't
// turned keeps its pixels as they are.
QImage cut(const QImage &photo, double angle, const QRectF &frame);
// Whether a file is a copy made here, going by its name.
bool isCrop(const QString &path);

// Writes the cropped copy beside `target`'s name, as <name>_crop.jpg, never
// over another file. The date, the camera's details and the recipe come from
// `tags`. Returns its path, or empty with `error` set. Blocking.
QString save(const QString &picture, const QString &tags, const QString &target, double angle, const QRectF &frame,
             QString *error);

} // namespace Crop

// The frame on screen, and what the mouse and the keys do to it.
class Cropper : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY opened)        // the version it's for
    Q_PROPERTY(QString picture READ pictureUrl NOTIFY opened)  // the pixels it's cut from
    Q_PROPERTY(double aspect READ aspect NOTIFY opened)
    Q_PROPERTY(double angle READ angle WRITE setAngle NOTIFY changed)
    Q_PROPERTY(QRectF frame READ frame NOTIFY changed)
    Q_PROPERTY(QString ratio READ ratio WRITE setRatio NOTIFY changed)
    Q_PROPERTY(QStringList ratios READ ratios CONSTANT)
    // Of a shape of the user's own.
    Q_PROPERTY(bool custom READ custom NOTIFY changed)
    Q_PROPERTY(bool upright READ upright NOTIFY changed)
    Q_PROPERTY(bool cropped READ cropped NOTIFY changed)
    // The size the copy gets, in pixels.
    Q_PROPERTY(QSize size READ size NOTIFY changed)

public:
    static constexpr double kMaxAngle = 15;

    explicit Cropper(QObject *parent = nullptr) : QObject(parent) {}

    void open(const QString &path, const QString &picture, const QSize &size);
    QString path() const { return m_path; }
    QString picture() const { return m_picture; }
    QString pictureUrl() const;
    double aspect() const { return m_aspect; }
    double angle() const { return m_angle; }
    QRectF frame() const { return m_frame; }
    // "shot" for the photo's own, "free", or as in "5:4", the long side first.
    QString ratio() const { return m_ratio; }
    static QStringList ratios() { return {"shot", "free", "1:1", "5:4", "4:3", "3:2", "16:9", "21:9", "65:24"}; }
    bool custom() const { return !ratios().contains(m_ratio); }
    bool upright() const { return m_upright; }
    bool cropped() const;
    QSize size() const;

    void setAngle(double angle);
    void setRatio(const QString &ratio);
    // Any shape, such as 1080 by 1350; upright when it's higher than wide.
    // False for one that makes no sense.
    Q_INVOKABLE bool setCustom(int width, int height);
    // An upright frame lies down, and the other way round.
    Q_INVOKABLE void turn();
    Q_INVOKABLE void reset();
    // The frame to where its middle is at (x, y), as far as the photo goes.
    Q_INVOKABLE void moveTo(double x, double y);
    // The corner or side at (sideX, sideY), each -1, 0 or 1, to (x, y).
    Q_INVOKABLE void drag(int sideX, int sideY, double x, double y);

    // What to bring back the next time, as text, and bringing it back. One
    // for a photo of another shape is left.
    QString kept() const;
    void bringBack(const QString &kept);

signals:
    void opened();
    void changed();

private:
    double wantedRatio() const;  // 0 when free
    void show(const QRectF &frame);
    QRectF towards(const QRectF &frame) const;

    QString m_path;
    QString m_picture;
    QSize m_pixels;
    double m_aspect = 1.5;
    double m_angle = 0;
    QRectF m_frame;
    QRectF m_wanted;  // before straightening made it smaller
    QString m_ratio = "shot";
    bool m_upright = false;
};
