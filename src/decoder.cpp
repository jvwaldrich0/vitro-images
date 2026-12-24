// SPDX-License-Identifier: GPL-3.0-or-later
#include "decoder.h"
#include "apng.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QSaveFile>
#include <QUrl>
#include <exiv2/exiv2.hpp>
#include <cmath>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace Decoder
{

static QImage forScreen(QImage image)
{
    // shortcut: every screen is taken for sRGB, until somebody with a calibrated one on X11 asks (on Wayland KWin does the rest)
    const bool see = image.hasAlphaChannel();
    const QImage::Format format = see ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32;
    if (image.colorSpace().isValid() && image.colorSpace() != QColorSpace(QColorSpace::SRgb)) {
        const QImage turned = image.convertedToColorSpace(QColorSpace::SRgb, format);
        if (!turned.isNull())
            return turned;
    }
    image.convertTo(format);
    return image;
}

static QString wrong(const QImageReader &reader)
{
    switch (reader.error()) {
    case QImageReader::FileNotFoundError: return u"missing"_s;
    case QImageReader::DeviceError: return u"unreadable"_s;
    case QImageReader::UnsupportedFormatError: return u"unknown"_s;
    default: return u"broken"_s;
    }
}

static bool isApng(const QString &path)
{
    QFile file(path);
    return file.open(QFile::ReadOnly) && file.peek(8).startsWith("\x89PNG") && Apng::is(file.read(1 << 20));
}

Picture load(const QString &path, QSize box, qint64 most)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (!reader.canRead())
        return {{}, {{u"wrong"_s, QFileInfo::exists(path) && QFileInfo(path).size() == 0 ? u"broken"_s : wrong(reader)}}};
    const QByteArray format = reader.format();
    const bool vector = format.startsWith("svg");
    const bool sideways = reader.transformation() & QImageIOHandler::TransformationRotate90;
    const auto upright = [&](QSize size) { return sideways ? size.transposed() : size; };
    QSize whole = upright(reader.size());
    if (whole.isValid() && !whole.isEmpty()) {
        QSize wanted = vector && box.isValid() ? whole.scaled(box, Qt::KeepAspectRatio) : box.isValid() && (whole.width() > box.width() || whole.height() > box.height()) ? whole.scaled(box, Qt::KeepAspectRatio) : whole;
        const qint64 pixels = qint64(wanted.width()) * wanted.height();
        if (pixels > most)
            wanted *= std::sqrt(double(most) / pixels);
        if (wanted != whole)
            reader.setScaledSize(upright(wanted.expandedTo(QSize(1, 1))));
    }
    const bool moving = (reader.supportsAnimation() && reader.imageCount() != 1) || (format == "png" && isApng(path));
    QImage image = reader.read();
    if (image.isNull())
        return {{}, {{u"wrong"_s, wrong(reader)}}};
    if (!whole.isValid() || whole.isEmpty())
        whole = image.size();
    if (box.isValid() && !vector && (image.width() > box.width() || image.height() > box.height()))
        image = image.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    image = forScreen(std::move(image));
    image.setDevicePixelRatio(1);
    return {image, {{u"width"_s, whole.width()}, {u"height"_s, whole.height()}, {u"scaled"_s, image.width() < whole.width()}, {u"moving"_s, moving}, {u"vector"_s, vector}, {u"alpha"_s, image.hasAlphaChannel()}, {u"format"_s, QString::fromLatin1(format)}}};
}

QList<QImage> levels(const QImage &image)
{
    QList<QImage> all{image};
    while (qMax(all.last().width(), all.last().height()) > 512 && qMin(all.last().width(), all.last().height()) > 1)
        all.append(all.last().scaled((all.last().size() / 2).expandedTo(QSize(1, 1)), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(image.format()));
    return all;
}

// Camera data

static std::unique_ptr<Exiv2::Image> metadata(const QString &path)
{
    auto image = Exiv2::ImageFactory::open(QFile::encodeName(path).toStdString());
    image->readMetadata();
    return image;
}

static QString text(const Exiv2::ExifData &data, Exiv2::ExifData::const_iterator (*find)(const Exiv2::ExifData &))
{
    const auto it = find(data);
    return it == data.end() ? QString() : QString::fromStdString(it->print(&data)).trimmed().left(200);
}

static double degrees(const Exiv2::ExifData &data, const char *key, const char *side)
{
    const auto it = data.findKey(Exiv2::ExifKey(key));
    if (it == data.end() || it->count() != 3)
        return qQNaN();
    double sum = 0;
    for (int i = 0; i < 3; ++i) {
        const auto part = it->toRational(i);
        if (!part.second)
            return qQNaN();
        sum += double(part.first) / part.second / (i == 0 ? 1 : i == 1 ? 60 : 3600);
    }
    const auto ref = data.findKey(Exiv2::ExifKey(side));
    const std::string letter = ref == data.end() ? "" : ref->toString();
    return letter.starts_with('S') || letter.starts_with('W') ? -sum : sum;
}

QVariantMap info(const QString &path)
{
    QVariantMap all;
    {
        QImageReader reader(path);
        all[u"format"_s] = QString::fromLatin1(reader.format());
        all[u"depth"_s] = QImage::toPixelFormat(reader.imageFormat()).bitsPerPixel();
    }
    try {
        const auto image = metadata(path);
        const Exiv2::ExifData &exif = image->exifData();
        const auto put = [&](const QString &key, const QString &value) {
            if (!value.isEmpty())
                all[key] = value;
        };
        QString maker = text(exif, Exiv2::make), model = text(exif, Exiv2::model);
        put(u"camera"_s, model.startsWith(maker.section(u' ', 0, 0), Qt::CaseInsensitive) ? model : maker + u' ' + model);
        put(u"lens"_s, text(exif, Exiv2::lensName));
        put(u"exposure"_s, text(exif, Exiv2::exposureTime));
        put(u"aperture"_s, text(exif, Exiv2::fNumber));
        put(u"iso"_s, text(exif, Exiv2::isoSpeed));
        put(u"focal"_s, text(exif, Exiv2::focalLength));
        QString taken = text(exif, Exiv2::dateTimeOriginal);
        if (const QDateTime time = QDateTime::fromString(taken.left(19), u"yyyy:MM:dd HH:mm:ss"_s); time.isValid())
            all[u"taken"_s] = time;
        for (const char *key : {"Exif.Image.Artist", "Exif.Image.Copyright", "Exif.Image.ImageDescription", "Exif.Image.Software"})
            if (const auto it = exif.findKey(Exiv2::ExifKey(key)); it != exif.end())
                put(QString::fromLatin1(key).section(u'.', 2).toLower(), QString::fromStdString(it->toString()).trimmed().left(400));
        const double north = degrees(exif, "Exif.GPSInfo.GPSLatitude", "Exif.GPSInfo.GPSLatitudeRef"), east = degrees(exif, "Exif.GPSInfo.GPSLongitude", "Exif.GPSInfo.GPSLongitudeRef");
        if (qAbs(north) <= 90 && qAbs(east) <= 180 && (north != 0 || east != 0)) {
            all[u"north"_s] = north;
            all[u"east"_s] = east;
        }
    } catch (const std::exception &) { // what has no camera data, or a broken one
    }
    // the name of the colour profile, from the smallest that can be read
    QImageReader reader(path);
    if (!reader.format().startsWith("svg")) {
        const QSize size = reader.size();
        if (size.isValid() && qint64(size.width()) * size.height() > 65536)
            reader.setScaledSize(size.scaled(64, 64, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
        if (!size.isValid() || reader.supportsOption(QImageIOHandler::ScaledSize) || qint64(size.width()) * size.height() < 16000000)
            if (const QImage small = reader.read(); small.colorSpace().isValid())
            {
                // "c2" is the name that the small sRGB profile of the web gives to itself
                const QString name = small.colorSpace().description().left(100);
                all[u"profile"_s] = name == "c2"_L1 ? u"sRGB"_s : name;
            }
    }
    return all;
}

// Thumbnails, shared with the other programs: specifications.freedesktop.org/thumbnail-spec

Picture thumbnail(const QString &path, int side, const QString &cache)
{
    const QFileInfo file(path);
    const QString uri = QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded()), time = QString::number(file.lastModified().toSecsSinceEpoch());
    const QString dir = cache + (side > 256 ? u"/x-large"_s : u"/large"_s), name = dir + u'/' + QString::fromLatin1(QCryptographicHash::hash(uri.toLatin1(), QCryptographicHash::Md5).toHex()) + u".png"_s;
    side = side > 256 ? 512 : 256;
    const bool inside = path.startsWith(cache + u'/');
    if (!inside) {
        const QImage kept(name, "png");
        if (!kept.isNull() && kept.text(u"Thumb::URI"_s) == uri && kept.text(u"Thumb::MTime"_s) == time && qMax(kept.width(), kept.height()) <= side)
            return {kept.convertToFormat(kept.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32), {}};
    }
    Picture picture;
    if (QImageReader reader(path); !reader.supportsOption(QImageIOHandler::ScaledSize) && reader.canRead()) {
        try { // what the camera made for its own screen is much faster than a RAW
            const auto image = metadata(path);
            const Exiv2::PreviewManager manager(*image);
            for (const auto &properties : manager.getPreviewProperties())
                if (qMax(properties.width_, properties.height_) >= size_t(side)) {
                    const auto preview = manager.getPreviewImage(properties);
                    QImage small = QImage::fromData(preview.pData(), preview.size());
                    const auto tag = Exiv2::orientation(image->exifData());
                    if (tag != image->exifData().end())
                        small = small.transformed([&] { Recipe r; for (int t = 0; t < 8; ++t) { const Recipe one{{0, 0, 1, 1}, t > 3, t % 4}; if (one.orientation(1) == tag->toInt64()) r = one; } return QTransform().rotate(90 * r.turn).scale(r.flip ? -1 : 1, 1); }());
                    if (!small.isNull())
                        picture.image = forScreen(small.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    break;
                }
        } catch (const std::exception &) {
        }
    }
    if (picture.image.isNull())
        picture = load(path, QSize(side, side), 1 << 28);
    if (picture.image.isNull() || inside)
        return picture;
    if (qMax(picture.image.width(), picture.image.height()) > side)
        picture.image = picture.image.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (file.lastModified().secsTo(QDateTime::currentDateTime()) > 3) { // it may still be growing
        QDir().mkpath(dir);
        QFile::setPermissions(cache, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QImage kept = picture.image;
        kept.setText(u"Thumb::URI"_s, uri);
        kept.setText(u"Thumb::MTime"_s, time);
        kept.setText(u"Thumb::Size"_s, QString::number(file.size()));
        kept.setText(u"Software"_s, u"Vitro Images"_s);
        QSaveFile out(name);
        if (out.open(QFile::WriteOnly)) {
            out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            if (kept.save(&out, "png", 80))
                out.commit();
        }
    }
    return picture;
}

// Saving

// The camera data of one image, for the bytes of another one, that is upright.
static QByteArray withMetadata(const QByteArray &bytes, const Exiv2::Image &from, const QSize &size, int orientation)
{
    auto image = Exiv2::ImageFactory::open(reinterpret_cast<const Exiv2::byte *>(bytes.constData()), bytes.size());
    image->readMetadata();
    Exiv2::ExifData exif = from.exifData();
    if (size.isValid()) { // not the same pixels any more
        Exiv2::ExifThumb(exif).erase();
        // what says how the pixels of the old file are kept: a TIFF or RAW has them among the camera data
        static constexpr std::string_view Layout[] = {"ImageWidth", "ImageLength", "BitsPerSample", "Compression", "PhotometricInterpretation", "StripOffsets", "SamplesPerPixel", "RowsPerStrip", "StripByteCounts", "PlanarConfiguration", "TileWidth", "TileLength", "TileOffsets", "TileByteCounts", "SubIFDs", "NewSubfileType", "FillOrder", "Predictor", "ColorMap", "ExtraSamples", "SampleFormat", "JPEGTables", "YCbCrSubSampling", "YCbCrPositioning", "YCbCrCoefficients", "ReferenceBlackWhite", "InterColorProfile", "XMLPacket", "IPTCNAA", "ImageResources"};
        for (auto it = exif.begin(); it != exif.end();) {
            const std::string group = it->groupName();
            const bool layout = group.starts_with("SubImage") || group.starts_with("Image2") || group.starts_with("Image3") || (group == "Image" && (it->tag() >= 0xc600 || std::ranges::find(Layout, it->tagName()) != std::end(Layout)));
            it = layout ? exif.erase(it) : std::next(it);
        }
        if (exif.findKey(Exiv2::ExifKey("Exif.Photo.PixelXDimension")) != exif.end()) {
            exif["Exif.Photo.PixelXDimension"] = uint32_t(size.width());
            exif["Exif.Photo.PixelYDimension"] = uint32_t(size.height());
        }
    }
    if (orientation != 1 || exif.findKey(Exiv2::ExifKey("Exif.Image.Orientation")) != exif.end())
        exif["Exif.Image.Orientation"] = uint16_t(orientation);
    // a TIFF keeps how its own pixels are stored in there
    if (image->mimeType() == "image/tiff") {
        for (const auto &datum : exif)
            image->exifData()[datum.key()] = datum.value();
    } else {
        image->setExifData(exif);
    }
    image->setIptcData(from.iptcData());
    Exiv2::XmpData xmp = from.xmpData();
    if (const auto it = xmp.findKey(Exiv2::XmpKey("Xmp.tiff.Orientation")); it != xmp.end())
        it->setValue(std::to_string(orientation));
    image->setXmpData(xmp);
    image->writeMetadata();
    Exiv2::BasicIo &io = image->io();
    io.open();
    QByteArray out(io.size(), Qt::Uninitialized);
    if (io.read(reinterpret_cast<Exiv2::byte *>(out.data()), out.size()) != size_t(out.size()))
        throw std::runtime_error("short read");
    return out;
}

QString save(const QString &from, const QString &to, const Recipe &recipe, qint64 seen)
{
    if (QFileInfo(from).lastModified().toMSecsSinceEpoch() != seen)
        return u"changed"_s;
    const bool over = QFileInfo(to).canonicalFilePath() == QFileInfo(from).canonicalFilePath();
    if (!over && QFileInfo::exists(to))
        return u"exists"_s;
    QImageReader reader(from);
    reader.setAutoTransform(true);
    const QByteArray was = reader.format();
    QByteArray format = QFileInfo(to).suffix().toLower().toLatin1();
    if (over)
        format = was;
    if (format == "jpg" || format == "jpe" || format == "jfif")
        format = "jpeg";
    if (format == "tif")
        format = "tiff";

    std::unique_ptr<Exiv2::Image> camera;
    try {
        camera = metadata(from);
    } catch (const std::exception &) {
        if (over && was == "jpeg") // it has data that can't be understood, so it can't be kept
            return u"metadata"_s;
    }
    QByteArray bytes;
    try {
        if (was == "jpeg" && format == "jpeg" && !recipe.cropped() && camera) {
            // only the orientation changes, and not one pixel is lost
            QFile file(from);
            if (!file.open(QFile::ReadOnly))
                return u"unreadable"_s;
            const auto tag = Exiv2::orientation(camera->exifData());
            bytes = withMetadata(file.readAll(), *camera, {}, recipe.orientation(tag == camera->exifData().end() ? 1 : int(tag->toInt64())));
        } else {
            QImage image = reader.read();
            if (image.isNull())
                return wrong(reader);
            image = recipe.done(image);
            if (format == "jpeg" && image.hasAlphaChannel()) {
                QImage paper(image.size(), QImage::Format_RGB32);
                paper.fill(Qt::white);
                paper.setColorSpace(image.colorSpace());
                QPainter(&paper).drawImage(0, 0, image);
                image = paper;
            }
            QBuffer buffer(&bytes);
            buffer.open(QBuffer::WriteOnly);
            QImageWriter writer(&buffer, format);
            const bool exact = was != "jpeg" && format == "webp";
            writer.setQuality(format == "jpeg" ? 95 : exact ? 100 : format == "webp" ? 92 : -1);
            if (format == "tiff")
                writer.setCompression(1);
            if (!writer.write(image))
                return u"unwritable"_s;
            if (camera && (format == "jpeg" || format == "png" || format == "webp" || format == "tiff"))
                bytes = withMetadata(bytes, *camera, image.size(), 1);
        }
    } catch (const std::exception &) {
        return u"metadata"_s;
    }
    // the new file is complete on the disk before it takes the place of the old one
    QSaveFile file(to);
    if (!file.open(QFile::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return u"unwritable"_s;
    return {};
}

QString wallpaper(const QString &from, const QString &to, const Recipe &recipe, QSize box, qint64 most)
{
    const Picture picture = load(from, box, most);
    if (picture.image.isNull())
        return picture.about[u"wrong"_s].toString();
    QSaveFile file(to);
    if (!QDir().mkpath(QFileInfo(to).path()) || !file.open(QFile::WriteOnly))
        return u"copy"_s;
    QImageWriter writer(&file, QFileInfo(to).suffix() == "jpg"_L1 ? "jpeg" : "png");
    writer.setQuality(writer.format() == "jpeg" ? 95 : -1);
    return writer.write(recipe.done(picture.image)) && file.commit() ? QString() : u"copy"_s;
}

// Movies

class Reel : public Movie
{
public:
    explicit Reel(const QString &path)
        : m_path(path)
    {
        rewind();
    }
    Frame next() override
    {
        QImage image = m_reader->read();
        if (image.isNull() && m_read) { // the end
            rewind();
            image = m_reader->read();
        }
        m_read = !image.isNull();
        return {image, m_reader->nextImageDelay()};
    }

private:
    void rewind()
    {
        m_reader = std::make_unique<QImageReader>(m_path);
        m_reader->setAutoTransform(true);
        m_read = false;
    }
    QString m_path;
    std::unique_ptr<QImageReader> m_reader;
    bool m_read = false;
};

std::unique_ptr<Movie> Movie::open(const QString &path)
{
    if (!isApng(path))
        return std::make_unique<Reel>(path);
    QFile file(path);
    if (!file.open(QFile::ReadOnly) || file.size() > (1 << 28))
        return nullptr;
    return Apng::parse(file.readAll());
}

// The process

static QVariantMap answer(const QVariantMap &job, QList<QImage> &images)
{
    static std::unique_ptr<Movie> movie;
    static QString playing;
    const QString op = job[u"op"_s].toString(), path = job[u"path"_s].toString();
    const auto keep = [&](const Picture &picture) {
        if (!picture.image.isNull())
            images = levels(picture.image);
        return picture.about;
    };
    if (op == "load"_L1)
        return keep(load(path, job[u"box"_s].toSize(), job[u"most"_s].toLongLong()));
    if (op == "thumb"_L1) {
        const Picture picture = thumbnail(path, job[u"side"_s].toInt(), job[u"cache"_s].toString());
        if (!picture.image.isNull())
            images = {picture.image};
        return picture.about;
    }
    if (op == "info"_L1)
        return info(path);
    if (op == "save"_L1)
        return {{u"wrong"_s, save(path, job[u"to"_s].toString(), {job[u"crop"_s].toRectF(), job[u"flip"_s].toBool(), job[u"turn"_s].toInt()}, job[u"seen"_s].toLongLong())}};
    if (op == "wallpaper"_L1)
        return {{u"wrong"_s, wallpaper(path, job[u"to"_s].toString(), {job[u"crop"_s].toRectF(), job[u"flip"_s].toBool(), job[u"turn"_s].toInt()}, job[u"box"_s].toSize(), job[u"most"_s].toLongLong())}};
    if (op == "frame"_L1) {
        if (path != playing || job[u"first"_s].toBool()) {
            movie = Movie::open(path);
            playing = path;
        }
        Movie::Frame frame = movie ? movie->next() : Movie::Frame{};
        if (frame.image.isNull())
            return {{u"wrong"_s, u"broken"_s}};
        const QSize box = job[u"box"_s].toSize();
        if (box.isValid() && (frame.image.width() > box.width() || frame.image.height() > box.height()))
            frame.image = frame.image.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        images = {forScreen(frame.image)};
        return {{u"wait"_s, frame.wait}};
    }
    return {{u"wrong"_s, u"unknown"_s}};
}

// Puts the images in memory that both processes see.
static int share(const QList<QImage> &images, QVariantMap &about)
{
    QVariantList sheets;
    qint64 size = 0;
    for (const QImage &image : images) {
        sheets.append(QVariantMap{{u"at"_s, size}, {u"width"_s, image.width()}, {u"height"_s, image.height()}, {u"line"_s, image.bytesPerLine()}, {u"alpha"_s, image.format() != QImage::Format_RGB32}});
        size += (image.sizeInBytes() + 63) / 64 * 64;
    }
    const int fd = memfd_create("vitro-images", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0)
        return -1;
    void *memory = ftruncate(fd, size) ? MAP_FAILED : mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (memory == MAP_FAILED) {
        close(fd);
        return -1;
    }
    for (int i = 0; i < images.size(); ++i)
        memcpy(static_cast<char *>(memory) + sheets.at(i).toMap()[u"at"_s].toLongLong(), images.at(i).constBits(), images.at(i).sizeInBytes());
    munmap(memory, size);
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    about[u"sheets"_s] = sheets;
    about[u"bytes"_s] = size;
    return fd;
}

int run(int argc, char *argv[])
{
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    // a broken file isn't a crash to report, and none may eat all of the memory
    prctl(PR_SET_DUMPABLE, 0); // the limit of 1 can't be set where the session allows 0, and 0 still reports
    const rlimit none{1, 1};
    setrlimit(RLIMIT_CORE, &none);
    const qint64 memory = qint64(sysconf(_SC_PHYS_PAGES)) * sysconf(_SC_PAGESIZE);
    const rlimit half{rlim_t(memory / 2), rlim_t(memory / 2)};
    setrlimit(RLIMIT_AS, &half);
    // what the libraries say about a broken file helps nobody
    if (const int nowhere = open("/dev/null", O_WRONLY | O_CLOEXEC); nowhere >= 0)
        dup2(nowhere, STDERR_FILENO);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QImageReader::setAllocationLimit(int(qMin<qint64>(memory / 4 >> 20, 1 << 20)));
    Exiv2::LogMsg::setLevel(Exiv2::LogMsg::mute);
    Exiv2::XmpParser::initialize();

    QByteArray in(1 << 16, Qt::Uninitialized);
    for (;;) {
        const ssize_t got = recv(Socket, in.data(), in.size(), 0);
        if (got <= 0)
            return 0; // the window is gone
        QVariantMap job;
        QDataStream asked(QByteArray::fromRawData(in.constData(), got));
        asked >> job;
        QList<QImage> images;
        QVariantMap about;
        try {
            about = answer(job, images);
        } catch (const std::exception &) {
            about = {{u"wrong"_s, u"broken"_s}};
        }
        const int fd = images.isEmpty() ? -1 : share(images, about);
        images.clear();
        about[u"id"_s] = job[u"id"_s];
        QByteArray out;
        QDataStream answered(&out, QIODevice::WriteOnly);
        answered << about;
        iovec bytes{out.data(), size_t(out.size())};
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
        msghdr message{};
        message.msg_iov = &bytes;
        message.msg_iovlen = 1;
        if (fd >= 0) {
            message.msg_control = control;
            message.msg_controllen = sizeof control;
            cmsghdr *header = CMSG_FIRSTHDR(&message);
            header->cmsg_level = SOL_SOCKET;
            header->cmsg_type = SCM_RIGHTS;
            header->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(header), &fd, sizeof fd);
        }
        if (sendmsg(Socket, &message, MSG_NOSIGNAL) < 0)
            return 1;
        if (fd >= 0)
            close(fd);
    }
}
}
