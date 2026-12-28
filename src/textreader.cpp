#include "textreader.h"

#include <QBuffer>
#include <QObject>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>
#include <memory>
#include <vector>

#include "programs.h"
#include "recipe.h"

namespace TextReader {

namespace {

constexpr int kLongest = 4000;     // more costs time and reads no better
constexpr int kTimeoutMs = 30000;

QByteArray png(const QImage &image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG", 90);  // little compression: it's only piped
    return bytes;
}

QImage scaled(const QImage &image, double factor) {
    const int longest = qMax(image.width(), image.height());
    factor = qMin(factor, double(kLongest) / longest);
    return image.scaled(qMax(1, qRound(image.width() * factor)), qMax(1, qRound(image.height() * factor)),
                        Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// One colour channel as grey, stretched from black to white. A title often
// has a glow behind it that is bright in one channel and dark in another.
QImage channel(const QImage &image, int shift) {
    QImage grey(image.size(), QImage::Format_Grayscale8);
    int low = 255, high = 0;
    const auto value = [&](const QRgb *line, int x) { return int(line[x] >> shift) & 0xFF; };
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *from = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            low = qMin(low, value(from, x));
            high = qMax(high, value(from, x));
        }
    }
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *from = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        uchar *to = grey.scanLine(y);
        for (int x = 0; x < image.width(); ++x)
            to[x] = uchar((value(from, x) - low) * 255 / qMax(1, high - low));
    }
    return grey;
}

// Where the title is, from tesseract's table of words: a band across the
// picture for each line that stands well above the usual size.
QList<QRect> titleBands(const QByteArray &table, const QSize &picture) {
    QList<int> heights;
    QList<QRect> found;
    for (const QByteArray &row : table.split('\n')) {
        // level page block par line word left top width height conf text
        const QList<QByteArray> cell = row.split('\t');
        if (cell.size() < 12 || cell[0] != "5" || cell[10].toDouble() < 30)
            continue;
        int letters = 0;
        for (QChar c : QString::fromUtf8(cell[11]))
            letters += c.isLetter();
        if (letters < 3)
            continue;
        const QRect word(cell[6].toInt(), cell[7].toInt(), cell[8].toInt(), cell[9].toInt());
        heights << word.height();
        found << word;
    }
    if (heights.size() < 4)
        return {};
    std::sort(heights.begin(), heights.end());
    const int usual = heights[heights.size() / 2], tallest = heights.last();
    // The smaller line of a title is still a good part of the larger.
    std::sort(found.begin(), found.end(), [](const QRect &a, const QRect &b) { return a.height() > b.height(); });
    QList<QRect> bands;
    for (const QRect &word : std::as_const(found)) {
        if (word.height() < usual * 2.2 || word.height() < tallest * 0.35 || bands.size() == 3)
            break;
        const int margin = word.height() / 10;
        const QRect band = QRect(0, word.top() - margin, picture.width(), word.height() + 2 * margin)
                               .intersected(QRect(QPoint(), picture));
        if (std::none_of(bands.begin(), bands.end(), [&](const QRect &other) {
                return other.intersected(band).height() * 3 > band.height(); }))
            bands << band;
    }
    std::sort(bands.begin(), bands.end(), [](const QRect &a, const QRect &b) { return a.top() < b.top(); });
    return bands;
}

std::unique_ptr<QProcess> start(const QImage &image, const char *layout, bool table) {
    auto process = std::make_unique<QProcess>();
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("OMP_THREAD_LIMIT", "1");  // several run side by side
    process->setProcessEnvironment(environment);
    QStringList arguments{"stdin", "stdout", "--psm", layout, "-l", "eng"};
    if (table)
        arguments << "tsv";
    process->start(Programs::path("tesseract"), arguments);
    process->write(png(image));
    process->closeWriteChannel();
    return process;
}

// What it printed; nothing, and an error, when it failed.
QByteArray finish(QProcess &process, QString *error) {
    if (!process.waitForFinished(kTimeoutMs)) {
        process.kill();
        process.waitForFinished();
        *error = QObject::tr("Reading the picture took too long");
        return {};
    }
    if (process.exitCode() != 0) {
        *error = QObject::tr("tesseract couldn't read the picture: %1")
                     .arg(QString::fromUtf8(process.readAllStandardError()).simplified().right(200));
        return {};
    }
    return process.readAllStandardOutput();
}

} // namespace

Reading read(const QImage &picture, QString *error) {
    if (picture.isNull()) {
        *error = QObject::tr("That isn't a picture Filmdial can read");
        return {};
    }
    if (!Programs::has("tesseract")) {
#ifdef Q_OS_MACOS
        *error = QObject::tr("Reading a picture needs tesseract. Install it with Homebrew: brew install tesseract");
#else
        *error = QObject::tr("Reading a picture needs tesseract. Install the packages tesseract and tesseract-data-eng.");
#endif
        return {};
    }
    // A see-through picture has its text on white.
    QImage flat(picture.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    QPainter(&flat).drawImage(QRect(QPoint(), picture.size()), picture);

    // Layout 6 is one block of text, 4 a column of varying sizes, 11 words
    // anywhere, 7 a single line.
    const QImage whole = scaled(flat, 1).convertToFormat(QImage::Format_RGB32);
    const auto first = start(whole, "6", false);
    const auto second = start(scaled(flat, 2.5).convertToFormat(QImage::Format_Grayscale8), "4", false);
    const auto third = start(channel(scaled(whole, 1.6).convertToFormat(QImage::Format_RGB32), 8), "6", false);
    const auto words = start(whole, "11", true);
    Reading reading;
    QString failure;
    for (QProcess *process : {first.get(), second.get(), third.get()})
        if (const QByteArray text = finish(*process, &failure); !text.trimmed().isEmpty())
            reading.texts << QString::fromUtf8(text).trimmed();

    // Letters as large as a title's aren't recognised until they're made
    // the size of text, and each size and colour channel slips differently.
    QString ignored;
    for (const QRect &band : titleBands(finish(*words, &ignored), whole.size())) {
        std::vector<std::unique_ptr<QProcess>> tries;
        for (int height : {40, 60, 130}) {
            const QImage strip = whole.copy(band).scaledToHeight(height, Qt::SmoothTransformation)
                                     .convertToFormat(QImage::Format_RGB32);
            for (int shift : {16, 8, 0})
                tries.push_back(start(channel(strip, shift), "7", false));
        }
        static const QRegularExpression edges("^[^\\w]+|[^\\w!?.)]+$");
        QStringList spellings;
        for (const auto &attempt : tries) {
            const QString title = Recipes::cleanName(QString::fromUtf8(finish(*attempt, &ignored))).remove(edges);
            if (title.size() >= 3)
                spellings << title;
        }
        // Read by few of them, it's part of the picture and not words.
        if (spellings.size() * 2 > qsizetype(tries.size()))
            reading.titles << spellings;
    }
    if (reading.texts.isEmpty())
        *error = failure;
    return reading;
}

} // namespace TextReader
