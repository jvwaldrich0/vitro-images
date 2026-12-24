// SPDX-License-Identifier: GPL-3.0-or-later
// The decoder in this process, and the window's side of it with real helper processes (this program is its own helper).
#include "apng.h"
#include "canvas.h"
#include "decoder.h"
#include "viewer.h"

#include <QBuffer>
#include <QClipboard>
#include <QColorSpace>
#include <QDBusConnection>
#include <QCryptographicHash>
#include <QImageReader>
#include <QImageWriter>
#include <QMimeData>
#include <QProcess>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <exiv2/exiv2.hpp>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

// Four colours, one for each corner: any turn or mirror shows.
static QImage corners(int w = 60, int h = 40, QImage::Format format = QImage::Format_RGB32)
{
    QImage image(w, h, format);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            image.setPixelColor(x, y, y < h / 2 ? (x < w / 2 ? Qt::red : Qt::green) : (x < w / 2 ? Qt::blue : Qt::yellow));
    return image;
}

static QString letters(const QImage &image) // of the four corners, clockwise from above left
{
    QString all;
    const int w = image.width(), h = image.height();
    for (const QPoint &p : {QPoint(w / 6, h / 6), QPoint(w * 5 / 6, h / 6), QPoint(w * 5 / 6, h * 5 / 6), QPoint(w / 6, h * 5 / 6)}) {
        const QColor c = image.pixelColor(p);
        all += c.red() > 128 ? (c.green() > 128 ? u'y' : u'r') : c.green() > 128 ? u'g' : c.blue() > 128 ? u'b' : u'-';
    }
    return all;
}

// What plasmashell does on the session bus, on a bus of these tests. As the real one, it never tells that something is wrong.
class FakePlasma : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.PlasmaShell")
public:
    QList<QVariantMap> screens; // what is set in each
    int deaf = -1; // this screen takes nothing
    int calls = 0;
    QDBusConnection bus = QDBusConnection::connectToBus(QString::fromLocal8Bit(qgetenv("DBUS_SESSION_BUS_ADDRESS")), u"plasma"_s);
    bool start() { return bus.registerObject(u"/PlasmaShell"_s, this, QDBusConnection::ExportAllSlots) && bus.registerService(u"org.kde.plasmashell"_s); }
    ~FakePlasma() override
    {
        bus.unregisterService(u"org.kde.plasmashell"_s);
        bus.unregisterObject(u"/PlasmaShell"_s);
    }
    QString image(int screen) const { return screens[screen][u"Image"_s].toString(); }
public Q_SLOTS:
    QVariantMap wallpaper(uint screen) { return screens.value(screen); }
    void setWallpaper(const QString &plugin, const QVariantMap &values, uint screen)
    {
        ++calls;
        if (int(screen) == deaf || screen >= screens.size())
            return;
        screens[screen][u"wallpaperPlugin"_s] = plugin;
        screens[screen].insert(values);
    }
};

static QByteArray bytes(const QString &path)
{
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

static void put(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write(data);
}

static qint64 time(const QString &path)
{
    return QFileInfo(path).lastModified().toMSecsSinceEpoch();
}

static void camera(const QString &path, int orientation)
{
    auto image = Exiv2::ImageFactory::open(path.toStdString());
    image->readMetadata();
    Exiv2::ExifData exif;
    exif["Exif.Image.Make"] = "Vitro";
    exif["Exif.Image.Model"] = "Vitro One";
    exif["Exif.Image.Orientation"] = uint16_t(orientation);
    exif["Exif.Photo.ISOSpeedRatings"] = uint16_t(400);
    exif["Exif.Photo.ExposureTime"] = Exiv2::URational(1, 250);
    exif["Exif.Photo.FNumber"] = Exiv2::URational(28, 10);
    exif["Exif.Photo.DateTimeOriginal"] = "2026:05:04 10:20:30";
    exif["Exif.GPSInfo.GPSLatitude"] = "27/1 35/1 0/1";
    exif["Exif.GPSInfo.GPSLatitudeRef"] = "S";
    exif["Exif.GPSInfo.GPSLongitude"] = "48/1 33/1 0/1";
    exif["Exif.GPSInfo.GPSLongitudeRef"] = "W";
    image->setExifData(exif);
    image->writeMetadata();
}

static int tag(const QString &path)
{
    auto image = Exiv2::ImageFactory::open(path.toStdString());
    image->readMetadata();
    const auto it = Exiv2::orientation(image->exifData());
    return it == image->exifData().end() ? 0 : int(it->toInt64());
}

static QByteArray crc32(const QByteArray &data)
{
    quint32 c = ~0u;
    for (const char byte : data) {
        c ^= uchar(byte);
        for (int k = 0; k < 8; ++k)
            c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
    }
    QByteArray out(4, 0);
    qToBigEndian(~c, out.data());
    return out;
}

static QByteArray big(quint32 n)
{
    QByteArray out(4, 0);
    qToBigEndian(n, out.data());
    return out;
}

static QByteArray small(quint16 n)
{
    QByteArray out(2, 0);
    qToBigEndian(n, out.data());
    return out;
}

static QByteArray chunk(const QByteArray &type, const QByteArray &data)
{
    return big(data.size()) + type + data + crc32(type + data);
}

struct Part {
    QRect rect;
    QColor color;
    int dispose, blend;
};
static QByteArray apng(QSize size, const QList<Part> &parts)
{
    QByteArray out("\x89PNG\r\n\x1a\n", 8);
    int sequence = 0;
    for (int i = 0; i < parts.size(); ++i) {
        const Part &part = parts.at(i);
        QImage image(part.rect.size(), QImage::Format_RGBA8888);
        image.fill(part.color);
        QByteArray png;
        QBuffer buffer(&png);
        image.save(&buffer, "png");
        if (i == 0) {
            out += chunk("IHDR", big(size.width()) + big(size.height()) + png.mid(24, 5));
            out += chunk("acTL", big(parts.size()) + big(0));
        }
        out += chunk("fcTL", big(sequence++) + big(part.rect.width()) + big(part.rect.height()) + big(part.rect.x()) + big(part.rect.y()) + small(5) + small(100) + char(part.dispose) + char(part.blend));
        for (qsizetype at = 8; at + 12 <= png.size();) {
            const quint32 length = qFromBigEndian<quint32>(png.constData() + at);
            if (png.mid(at + 4, 4) == "IDAT")
                out += i == 0 ? chunk("IDAT", png.mid(at + 8, length)) : chunk("fdAT", big(sequence++) + png.mid(at + 8, length));
            at += 12 + length;
        }
    }
    return out + chunk("IEND", {});
}

class TestImages : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString at(const QString &name) const { return m_dir.filePath(name); }

private Q_SLOTS:
    void init()
    {
        QDir dir(m_dir.path());
        for (const QFileInfo &file : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
            file.isDir() ? QDir(file.filePath()).removeRecursively() : QFile::remove(file.filePath());
    }

    void recipe()
    {
        // what is seen after each step is the same as doing it to the pixels
        QRandomGenerator random(7);
        for (int round = 0; round < 60; ++round) {
            Recipe recipe;
            QImage real = corners(64, 48), first = real;
            for (int step = 0; step < 5; ++step) {
                switch (random.bounded(4)) {
                case 0: recipe = recipe.turned(1); real = real.transformed(QTransform().rotate(90)); break;
                case 1: recipe = recipe.turned(-1); real = real.transformed(QTransform().rotate(-90)); break;
                case 2: recipe = recipe.mirrored(false); real.flip(Qt::Horizontal); break;
                case 3: recipe = recipe.mirrored(true); real.flip(Qt::Vertical); break;
                }
                if (step == 2) {
                    recipe = recipe.cut(QRectF(0.25, 0, 0.75, 0.5));
                    real = real.copy(real.width() / 4, 0, real.width() * 3 / 4, real.height() / 2);
                }
            }
            QImage made = first.copy(recipe.pixels(first.size()));
            if (recipe.flip)
                made.flip(Qt::Horizontal);
            made = made.transformed(QTransform().rotate(90 * recipe.turn));
            QCOMPARE(made.size(), real.size());
            QCOMPARE(recipe.seen(first.size()).toSize(), real.size());
            QCOMPARE(made.convertToFormat(QImage::Format_RGB32), real.convertToFormat(QImage::Format_RGB32));
        }
    }

    void orientation_data()
    {
        QTest::addColumn<int>("tag");
        for (int i = 1; i <= 8; ++i)
            QTest::newRow(QByteArray::number(i).constData()) << i;
    }
    void orientation()
    {
        QFETCH(int, tag);
        const QString path = at(u"a.jpg"_s);
        QVERIFY(corners(64, 48).save(path, "jpg", 95));
        camera(path, tag);
        const QImage before = Decoder::load(path, {}, 1 << 24).image;
        QCOMPARE(before.size(), tag > 4 ? QSize(48, 64) : QSize(64, 48));
        // smaller, and still upright
        QCOMPARE(Decoder::load(path, QSize(24, 24), 1 << 24).image.size(), tag > 4 ? QSize(18, 24) : QSize(24, 18));
        // a turn is written in the tag, and the pixels stay as they were
        for (const Recipe &recipe : {Recipe().turned(1), Recipe().mirrored(false), Recipe().turned(1).mirrored(true)}) {
            const QString to = at(u"b.jpg"_s);
            QFile::remove(to);
            QCOMPARE(Decoder::save(path, to, recipe, time(path)), QString());
            QImage wanted = before;
            if (recipe.flip)
                wanted.flip(Qt::Horizontal);
            wanted = wanted.transformed(QTransform().rotate(90 * recipe.turn));
            QCOMPARE(letters(Decoder::load(to, {}, 1 << 24).image), letters(wanted));
            const QByteArray a = bytes(path), b = bytes(to);
            QCOMPARE(b.mid(b.indexOf("\xff\xda")), a.mid(a.indexOf("\xff\xda"))); // the same data of the pixels
        }
    }

    void save_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char *suffix : {"jpg", "png", "webp", "tif"})
            QTest::newRow(suffix) << QString::fromLatin1(suffix);
    }
    void save()
    {
        QFETCH(QString, suffix);
        const QString path = at(u"a."_s + suffix);
        QImage image = corners(80, 60);
        image.setColorSpace(QColorSpace::DisplayP3);
        QVERIFY(image.save(path, nullptr, 95));
        camera(path, 6);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        const QImage before = Decoder::load(path, {}, 1 << 24).image;
        const Recipe recipe = Recipe().turned(1).cut(QRectF(0, 0, 1, 0.5));
        QCOMPARE(Decoder::save(path, path, recipe, time(path)), QString());
        const QImage after = Decoder::load(path, {}, 1 << 24).image;
        QImage wanted = before.transformed(QTransform().rotate(90));
        wanted = wanted.copy(0, 0, wanted.width(), wanted.height() / 2);
        QCOMPARE(after.size(), wanted.size());
        QCOMPARE(letters(after), letters(wanted));
        QVERIFY(tag(path) <= 1);
        // the camera data and the colours are still there
        const QVariantMap info = Decoder::info(path);
        QCOMPARE(info[u"camera"_s].toString(), u"Vitro One"_s);
        QCOMPARE(info[u"iso"_s].toString(), u"400"_s);
        QCOMPARE(info[u"taken"_s].toDateTime(), QDateTime(QDate(2026, 5, 4), QTime(10, 20, 30)));
        QVERIFY(qAbs(info[u"north"_s].toDouble() + 27.5833) < 0.001);
        QVERIFY(qAbs(info[u"east"_s].toDouble() + 48.55) < 0.001);
        QVERIFY2(QImage(path).colorSpace().description().contains("P3"), qPrintable(QImage(path).colorSpace().description()));
        QCOMPARE(QFile::permissions(path) & (QFile::ReadOther | QFile::ReadGroup), QFile::Permissions());
        QCOMPARE(QDir(m_dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1); // nothing is left behind
    }
    void saveFromTiff() // whose way of keeping the pixels is among its camera data
    {
        const QString path = at(u"a.tif"_s), to = at(u"b.jpg"_s);
        QVERIFY(corners(80, 60).save(path));
        camera(path, 1);
        QCOMPARE(Decoder::save(path, to, Recipe().turned(1), time(path)), QString());
        QCOMPARE(QImage(to).size(), QSize(60, 80));
        auto image = Exiv2::ImageFactory::open(to.toStdString());
        image->readMetadata();
        QVERIFY(image->exifData().findKey(Exiv2::ExifKey("Exif.Image.StripOffsets")) == image->exifData().end());
        QCOMPARE(Decoder::info(to)[u"camera"_s].toString(), u"Vitro One"_s);
    }
    void refuses()
    {
        const QString path = at(u"a.png"_s), other = at(u"b.png"_s);
        QVERIFY(corners().save(path));
        QVERIFY(corners(10, 10).save(other));
        const QByteArray was = bytes(path), wasOther = bytes(other);
        QCOMPARE(Decoder::save(path, other, Recipe().turned(1), time(path)), u"exists"_s);
        QCOMPARE(Decoder::save(path, path, Recipe().turned(1), time(path) - 5), u"changed"_s);
        QCOMPARE(Decoder::save(path, at(u"no/c.png"_s), Recipe().turned(1), time(path)), u"unwritable"_s);
        QCOMPARE(bytes(path), was);
        QCOMPARE(bytes(other), wasOther);
        // a folder that can't be written
        QFile::setPermissions(m_dir.path(), QFile::ReadOwner | QFile::ExeOwner);
        const QString answer = Decoder::save(path, path, Recipe().turned(1), time(path));
        QFile::setPermissions(m_dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        if (geteuid() != 0)
            QCOMPARE(answer, u"unwritable"_s);
        if (geteuid() != 0)
            QCOMPARE(bytes(path), was);
    }
    void link() // the file it points to is written, and it stays a link
    {
        const QString path = at(u"a.png"_s), to = at(u"l.png"_s);
        QVERIFY(corners().save(path));
        QVERIFY(QFile::link(path, to));
        QCOMPARE(Decoder::save(to, to, Recipe().turned(1), time(to)), QString());
        QVERIFY(QFileInfo(to).isSymLink());
        QCOMPARE(QImage(path).size(), QSize(40, 60));
    }

    void colours()
    {
        // the same red, written in another space, is shown as the same red
        QImage image(20, 20, QImage::Format_RGB32);
        image.fill(QColor(200, 60, 30));
        image.setColorSpace(QColorSpace::SRgb);
        const QImage wide = image.convertedToColorSpace(QColorSpace::DisplayP3);
        QVERIFY(wide.pixelColor(5, 5) != image.pixelColor(5, 5));
        QVERIFY(wide.save(at(u"p3.png"_s)));
        const QColor c = Decoder::load(at(u"p3.png"_s), {}, 1 << 24).image.pixelColor(5, 5);
        QVERIFY2(qAbs(c.red() - 200) < 4 && qAbs(c.green() - 60) < 4 && qAbs(c.blue() - 30) < 4, qPrintable(c.name()));
    }

    void large() // never more pixels than there may be
    {
        const QString path = at(u"a.jpg"_s);
        QVERIFY(corners(3000, 2000).save(path, "jpg", 80));
        const auto [image, about] = Decoder::load(path, {}, 1'000'000);
        QVERIFY(qint64(image.width()) * image.height() <= 1'010'000);
        QCOMPARE(about[u"width"_s].toInt(), 3000);
        QCOMPARE(about[u"scaled"_s].toBool(), true);
        const auto levels = Decoder::levels(Decoder::load(path, {}, 1 << 24).image);
        QCOMPARE(levels.first().size(), QSize(3000, 2000));
        QVERIFY(levels.last().width() <= 512);
    }

    void apngFrames()
    {
        const QSize size(20, 10);
        const QRect all(QPoint(), size), left(0, 0, 10, 10);
        // red everywhere; blue at the left, taken back; green at the left, cleared; half a white over it
        const QByteArray file = apng(size, {{all, Qt::red, 0, 0}, {left, Qt::blue, 2, 0}, {left, Qt::green, 1, 0}, {QRect(10, 0, 10, 10), QColor(255, 255, 255, 128), 0, 1}});
        QVERIFY(Apng::is(file));
        const auto movie = Apng::parse(file);
        QVERIFY(movie);
        for (int round = 0; round < 2; ++round) {
            auto frame = movie->next();
            QCOMPARE(frame.wait, 50);
            QCOMPARE(frame.image.pixelColor(5, 5), QColor(Qt::red));
            QCOMPARE(movie->next().image.pixelColor(5, 5), QColor(Qt::blue));
            frame = movie->next();
            QCOMPARE(frame.image.pixelColor(5, 5), QColor(Qt::green));
            QCOMPARE(frame.image.pixelColor(15, 5), QColor(Qt::red));
            frame = movie->next();
            QCOMPARE(frame.image.pixelColor(5, 5).alpha(), 0);
            const QColor pink = frame.image.pixelColor(15, 5);
            QVERIFY(pink.red() == 255 && qAbs(pink.green() - 128) < 3);
        }
        QVERIFY(!Apng::parse(file.first(file.size() / 2)));
        QByteArray outside = file; // a frame that isn't inside
        outside.replace(chunk("fcTL", {}).first(0), {});
        const qsizetype second = outside.indexOf("fcTL", outside.indexOf("fcTL") + 4);
        outside.replace(second + 16, 4, big(4000000000u));
        QVERIFY(!Apng::parse(outside));
        QImage still = corners();
        QByteArray png;
        QBuffer buffer(&png);
        still.save(&buffer, "png");
        QVERIFY(!Apng::is(png));
    }

    void folder()
    {
        for (const char *name : {"b10.png", "b2.png", "A1.jpg", "notes.txt", ".hidden.png", "c.svg"})
            put(at(QString::fromLatin1(name)), QByteArray(name));
        Folder folder;
        QSignalSpy changed(&folder, &Folder::changed);
        folder.open(m_dir.path());
        QTRY_VERIFY(folder.listed());
        const auto names = [&] { QStringList all; for (const auto &item : folder.items()) all += item.name; return all.join(u' '); };
        QCOMPARE(names(), u"A1.jpg b2.png b10.png c.svg"_s);
        folder.setBackwards(true);
        QTRY_COMPARE(names(), u"c.svg b10.png b2.png A1.jpg"_s);
        folder.setBackwards(false);
        folder.setOrder(u"size"_s);
        QTRY_COMPARE(names(), u"c.svg A1.jpg b2.png b10.png"_s);
        folder.setOrder(u"name"_s);
        QTRY_COMPARE(names(), u"A1.jpg b2.png b10.png c.svg"_s);
        // the others stay where they are when one comes or goes
        QSignalSpy reset(&folder, &QAbstractItemModel::modelReset);
        put(at(u"b3.gif"_s), "x");
        QTRY_COMPARE(names(), u"A1.jpg b2.png b3.gif b10.png c.svg"_s);
        QFile::remove(at(u"b2.png"_s));
        QTRY_COMPARE(names(), u"A1.jpg b3.gif b10.png c.svg"_s);
        QCOMPARE(reset.count(), 0);
    }

    void numbersInAnyLocale()
    {
        const auto restore = qScopeGuard([] { QLocale::setDefault(QLocale::system()); });
        for (const QLocale &locale : {QLocale::c(), QLocale(u"en_US"_s), QLocale(u"pt_BR"_s)}) {
            QLocale::setDefault(locale);
            QList<Folder::Item> items;
            for (const char *name : {"b10.png", "c.svg", "B2.png", "\u00e1 3.png", "A1.jpg"})
                items.append({{}, QString::fromUtf8(name), 0, 0, {}});
            Folder::sort(items, u"name"_s, false);
            QStringList names;
            for (const auto &item : std::as_const(items))
                names += item.name;
            QCOMPARE(names.join(u'|'), u"\u00e1 3.png|A1.jpg|B2.png|b10.png|c.svg"_s);
        }
    }

    void thumbnail()
    {
        const QString path = at(u"ação 1.jpg"_s), cache = at(u"cache"_s);
        QVERIFY(corners(1200, 800).save(path, "jpg", 90));
        QFile file(path);
        QVERIFY(file.open(QFile::ReadWrite));
        file.setFileTime(QDateTime::currentDateTime().addDays(-1), QFile::FileModificationTime);
        file.close();
        QCOMPARE(Decoder::thumbnail(path, 256, cache).image.size(), QSize(256, 170));
        // where the other programs look for it
        const QByteArray uri = QUrl::fromLocalFile(path).toEncoded();
        const QString name = cache + u"/large/"_s + QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex()) + u".png"_s;
        QImage kept(name);
        QCOMPARE(kept.text(u"Thumb::URI"_s), QString::fromLatin1(uri));
        // the kept one is used, and an old one isn't
        QImage fake(100, 100, QImage::Format_RGB32);
        fake.fill(Qt::black);
        fake.setText(u"Thumb::URI"_s, QString::fromLatin1(uri));
        fake.setText(u"Thumb::MTime"_s, kept.text(u"Thumb::MTime"_s));
        QVERIFY(fake.save(name));
        QCOMPARE(Decoder::thumbnail(path, 256, cache).image.size(), QSize(100, 100));
        fake.setText(u"Thumb::MTime"_s, u"5"_s);
        QVERIFY(fake.save(name));
        QCOMPARE(Decoder::thumbnail(path, 256, cache).image.size(), QSize(256, 170));
    }

    // With the helper processes

    void viewer()
    {
        for (int i = 1; i <= 6; ++i)
            QVERIFY(corners(3000 + i, 2000).save(at(QString::number(i) + u".jpg"_s), "jpg", 80));
        Viewer viewer;
        viewer.setBox(QSize(800, 600));
        viewer.openPath(at(u"2.jpg"_s));
        QTRY_VERIFY(viewer.ready());
        QTRY_COMPARE(viewer.index(), 1);
        QCOMPARE(viewer.size(), QSize(3002, 2000));
        QCOMPARE(viewer.shown().levels.first().size(), QSize(800, 532));
        // the ones beside it are there before they are asked for
        QTest::qWait(1200);
        viewer.step(1);
        QVERIFY(viewer.ready());
        QCOMPARE(viewer.size(), QSize(3003, 2000));
        viewer.sharpen(0.9);
        QTRY_COMPARE(viewer.shown().levels.first().size(), QSize(3003, 2000));
        viewer.step(1);
        viewer.step(-1);
        QCOMPARE(viewer.shown().levels.first().width(), 800); // all of its pixels only while it is seen
        // changes, back and forth
        viewer.turn(1);
        QCOMPARE(viewer.size(), QSize(2000, 3003));
        viewer.cut(QRectF(0, 0, 0.5, 0.5));
        QVERIFY(qAbs(viewer.size().width() - 1000) < 2);
        viewer.undo();
        QCOMPARE(viewer.size(), QSize(2000, 3003));
        QVERIFY(viewer.canRedo() && viewer.pending() == 1);
        viewer.undo();
        QVERIFY(!viewer.changed() && viewer.pending() == 0);
        viewer.redo();
        const QByteArray was = bytes(at(u"3.jpg"_s));
        QSignalSpy saved(&viewer, &Viewer::saved);
        viewer.save(viewer.freeName(u"jpg"_s) + u".jpg"_s);
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(bytes(at(u"3.jpg"_s)), was);
        QVERIFY(QFile::exists(at(u"3-edited.jpg"_s)));
        QTRY_COMPARE(viewer.folder()->count(), 7);
        // over the original: it is shown as it is now, without changes
        viewer.turn(1);
        viewer.save();
        QTRY_COMPARE(saved.count(), 2);
        QVERIFY(!viewer.changed());
        QTRY_COMPARE(viewer.size(), QSize(2000, 3003));
        QTRY_VERIFY(!viewer.loading());
    }

    void written() // by another program, while it is open
    {
        const QString path = at(u"a.png"_s);
        QVERIFY(corners(50, 50).save(path));
        Viewer viewer;
        viewer.openPath(path);
        QTRY_COMPARE(viewer.size(), QSize(50, 50));
        QTRY_VERIFY(viewer.index() == 0);
        QTest::qWait(300);
        QVERIFY(corners(70, 30).save(at(u"tmp.part"_s), "png"));
        QCOMPARE(rename(qPrintable(at(u"tmp.part"_s)), qPrintable(path)), 0);
        QTRY_COMPARE(viewer.size(), QSize(70, 30));
    }

    void trash()
    {
        qputenv("XDG_DATA_HOME", at(u"data"_s).toUtf8());
        QVERIFY(QDir().mkpath(at(u"data"_s)));
        for (const char *name : {"a.png", "b.png", "c.png"})
            QVERIFY(corners().save(at(QString::fromLatin1(name))));
        const QByteArray was = bytes(at(u"b.png"_s));
        Viewer viewer;
        viewer.openPath(at(u"b.png"_s));
        QTRY_VERIFY(viewer.ready() && viewer.folder()->count() == 3);
        QSignalSpy trashed(&viewer, &Viewer::trashed), restored(&viewer, &Viewer::restored);
        viewer.trash(viewer.path());
        QTRY_COMPARE(trashed.count(), 1);
        QTRY_COMPARE(viewer.name(), u"c.png"_s);
        QVERIFY(!QFile::exists(at(u"b.png"_s)));
        viewer.untrash();
        QCOMPARE(restored.count(), 1);
        QCOMPARE(bytes(at(u"b.png"_s)), was);
        QCOMPARE(viewer.name(), u"b.png"_s);
        QTRY_COMPARE(viewer.folder()->count(), 3);
        for (const QString &dir : {at(u"data/Trash/info"_s), at(u"data/Trash/files"_s)})
            QCOMPARE(QDir(dir).entryList(QDir::Files).size(), 0);
    }

    void wallpaper()
    {
        qputenv("XDG_DATA_HOME", at(u"data"_s).toUtf8());
        const QString path = at(u"it's \"é\" #1 100%25 ?.png"_s), copies = at(u"data/vitro-images/wallpapers"_s);
        QVERIFY(corners().save(path));
        Viewer viewer;
        viewer.openPath(path);
        QTRY_VERIFY(viewer.ready());
        QSignalSpy set(&viewer, &Viewer::wallpaperSet), unset(&viewer, &Viewer::wallpaperUnset), failed(&viewer, &Viewer::failed);
        viewer.setWallpaper(); // there is no Plasma
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.last().first(), u"wallpaper"_s);

        FakePlasma plasma;
        QVERIFY(plasma.start());
        const QList<QVariantMap> before{{{u"wallpaperPlugin"_s, u"org.kde.image"_s}, {u"Image"_s, u"file:///old%20one.jpg"_s}, {u"FillMode"_s, 1}}, {{u"wallpaperPlugin"_s, u"org.kde.color"_s}, {u"Color"_s, 7u}}};
        plasma.screens = before;
        viewer.setWallpaper();
        viewer.setWallpaper(); // twice in a row is once
        QTRY_COMPARE(set.count(), 1);
        QCOMPARE(set.last().first(), viewer.name());
        QCOMPARE(plasma.calls, 2);
        for (int screen : {0, 1}) {
            QCOMPARE(QUrl(plasma.image(screen), QUrl::StrictMode).toLocalFile(), path); // the file itself
            QCOMPARE(plasma.screens[screen][u"wallpaperPlugin"_s], u"org.kde.image"_s);
        }
        QCOMPARE(plasma.screens[0][u"FillMode"_s], 1);
        viewer.unsetWallpaper();
        QTRY_COMPARE(unset.count(), 1);
        QCOMPARE(plasma.screens[0], before[0]);
        QCOMPARE(plasma.screens[1][u"wallpaperPlugin"_s], u"org.kde.color"_s);
        QCOMPARE(plasma.screens[1][u"Color"_s], 7u);
        QVERIFY(!QFile::exists(copies));

        // turned and not saved: a copy as it is seen, and another one each time
        viewer.turn(1);
        const QString seen = letters(Decoder::load(path, {}, 1 << 20).image.transformed(QTransform().rotate(90)));
        viewer.setWallpaper();
        QTRY_COMPARE(set.count(), 2);
        const QString first = QUrl(plasma.image(1)).toLocalFile();
        QCOMPARE(QFileInfo(first).path(), copies);
        QCOMPARE(QImage(first).size(), QSize(40, 60));
        QCOMPARE(letters(QImage(first)), seen);
        viewer.setWallpaper();
        QTRY_COMPARE(set.count(), 3);
        QVERIFY(plasma.image(1) != QUrl::fromLocalFile(first).toString());
        QVERIFY(viewer.changed());

        // one screen doesn't take it: the other one goes back, and it isn't called done
        const QString now = plasma.image(0);
        plasma.deaf = 1;
        viewer.setWallpaper();
        QTRY_COMPARE(failed.count(), 2);
        QCOMPARE(failed.last().first(), u"wallpaper"_s);
        QCOMPARE(plasma.image(0), now);
        plasma.deaf = -1;

        // no room for the copy, and then no file
        const int calls = plasma.calls;
        QVERIFY(QDir(copies).removeRecursively());
        put(copies, "in the way");
        viewer.setWallpaper();
        QTRY_COMPARE(failed.count(), 3);
        QCOMPARE(failed.last().first(), u"copy"_s);
        QVERIFY(QFile::remove(path));
        viewer.setWallpaper();
        QTRY_COMPARE(failed.count(), 4);
        QCOMPARE(failed.last().first(), u"missing"_s);
        QCOMPARE(plasma.calls, calls);
        QCOMPARE(set.count(), 3);
    }

    void wallpaperKinds() // colors that Plasma would show wrong, and what is seen through
    {
        QImage linear = corners(40, 20, QImage::Format_ARGB32);
        linear.fill(QColor(128, 128, 128, 255));
        linear.setColorSpace(QColorSpace::SRgbLinear);
        QVERIFY(linear.save(at(u"a.tiff"_s)));
        const QString to = at(u"new/a.png"_s);
        QCOMPARE(Decoder::wallpaper(at(u"a.tiff"_s), to, {}, {}, 1 << 20), QString());
        QVERIFY(qAbs(QImage(to).pixelColor(5, 5).red() - 188) < 3);
        put(at(u"b.png"_s), "no image");
        QVERIFY(!Decoder::wallpaper(at(u"b.png"_s), at(u"new/b.png"_s), {}, {}, 1 << 20).isEmpty());
        QVERIFY(!QFile::exists(at(u"new/b.png"_s)));
    }

    void moving()
    {
        put(at(u"a.png"_s), apng(QSize(20, 10), {{QRect(0, 0, 20, 10), Qt::red, 0, 0}, {QRect(0, 0, 20, 10), Qt::blue, 0, 0}}));
        Viewer viewer;
        viewer.openPath(at(u"a.png"_s));
        QTRY_VERIFY(viewer.ready());
        QVERIFY(viewer.moving());
        QVERIFY(!viewer.canReplace()); // it would lose its frames
        const auto color = [&] { return viewer.shown().levels.first().pixelColor(5, 5); };
        QTRY_COMPARE(color(), QColor(Qt::blue));
        QTRY_COMPARE(color(), QColor(Qt::red));
        QTRY_COMPARE(color(), QColor(Qt::blue));
        viewer.setPlaying(false);
        QTest::qWait(150);
        QSignalSpy frames(&viewer, &Viewer::pictureChanged);
        QTest::qWait(300);
        QCOMPARE(frames.count(), 0);
        viewer.setPlaying(true);
        QTRY_VERIFY(frames.count() > 2);
    }

    void vector()
    {
        put(at(u"a.svg"_s), "<svg xmlns='http://www.w3.org/2000/svg' width='100' height='50'><rect width='50' height='50' fill='#f00'/><text x='60' y='30'>a</text></svg>");
        Viewer viewer;
        viewer.setBox(QSize(400, 400));
        viewer.openPath(at(u"a.svg"_s));
        QTRY_VERIFY(viewer.ready());
        QCOMPARE(viewer.size(), QSize(100, 50));
        QCOMPARE(viewer.shown().levels.first().size(), QSize(400, 200));
        viewer.sharpen(10); // drawn again, not made larger
        QTRY_COMPARE(viewer.shown().levels.first().size(), QSize(1000, 500));
        QCOMPARE(viewer.shown().levels.first().pixelColor(499, 100), QColor(Qt::red));
    }

    void broken_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("empty") << u"a.png"_s << QByteArray();
        QTest::newRow("text") << u"a.jpg"_s << QByteArray("this isn't an image, at all");
        QTest::newRow("start of a PNG") << u"a.png"_s << QByteArray("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16);
        QTest::newRow("bomb") << u"a.png"_s << QByteArray("\x89PNG\r\n\x1a\n", 8) + chunk("IHDR", big(2000000000) + big(2000000000) + QByteArray("\x08\x06\0\0\0", 5)) + chunk("IDAT", "xx") + chunk("IEND", {});
        QTest::newRow("huge BMP") << u"a.bmp"_s << QByteArray::fromHex("424d00000000000000003600000028000000ffffff7fffffff7f01001800000000000000000000000000000000000000000000000000");
        QTest::newRow("SVG in itself") << u"a.svg"_s << QByteArray("<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='10' height='10'><g id='a'><use xlink:href='#a'/></g></svg>");
    }
    void broken()
    {
        QFETCH(QString, name);
        QFETCH(QByteArray, data);
        put(at(name), data);
        QVERIFY(corners().save(at(u"z.png"_s)));
        Viewer viewer;
        viewer.setAsksInfo(true);
        viewer.openPath(at(name));
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.loading(), 20000);
        QVERIFY(viewer.ready() || !viewer.wrong().isEmpty());
        QTRY_COMPARE(viewer.folder()->count(), 2);
        viewer.step(1);
        QTRY_VERIFY(viewer.ready() && viewer.name() == "z.png"_L1);
    }

    // Bytes changed at random in files of every kind that can be made here: the window always gets an answer.
    void fuzz()
    {
        QRandomGenerator random(20261223);
        QList<std::pair<QByteArray, QByteArray>> seeds;
        for (const QByteArray &format : QImageWriter::supportedImageFormats()) {
            QByteArray data;
            QBuffer buffer(&data);
            buffer.open(QBuffer::WriteOnly);
            QImageWriter writer(&buffer, format);
            if (writer.write(corners(64, 48)))
                seeds.append({format, data});
        }
        seeds.append({"apng", apng(QSize(20, 10), {{QRect(0, 0, 20, 10), Qt::red, 0, 0}, {QRect(0, 0, 10, 10), Qt::blue, 2, 1}})});
        qInfo() << "kinds:" << seeds.size();
        Pool pool(4);
        pool.limit = 10000;
        int asked = 0, answered = 0, shown = 0;
        for (const auto &[format, data] : std::as_const(seeds)) {
            for (int i = 0; i < 25; ++i) {
                QByteArray bad = data;
                for (int k = random.bounded(1, 8); k > 0; --k)
                    bad[random.bounded(qsizetype(qMin<qsizetype>(bad.size(), i % 2 ? 200 : bad.size())))] = char(random.bounded(256));
                if (i % 5 == 0)
                    bad.truncate(random.bounded(bad.size()));
                const QString path = at(u"f%1-%2.%3"_s.arg(asked).arg(i).arg(QString::fromLatin1(format)));
                put(path, bad);
                for (const char *op : {"load", "info", "frame", "thumb"}) {
                    ++asked;
                    pool.ask({{u"op"_s, QString::fromLatin1(op)}, {u"path"_s, path}, {u"box"_s, QSize(100, 100)}, {u"most"_s, 100000000}, {u"side"_s, 256}, {u"cache"_s, at(u"cache"_s)}, {u"first"_s, true}}, Pool::Now, [&](const QVariantMap &, const QList<QImage> &levels) {
                        ++answered;
                        shown += !levels.isEmpty();
                    });
                }
            }
        }
        QTRY_COMPARE_WITH_TIMEOUT(answered, asked, 150000);
        qInfo() << asked << "jobs," << shown << "still gave an image";
        QVERIFY(shown > 0);
    }

    void killed() // a helper that dies takes nothing with it
    {
        QVERIFY(corners(4000, 3000).save(at(u"a.png"_s)));
        Pool pool(2);
        QVariantMap got;
        const auto ask = [&](const QString &path) {
            got.clear();
            pool.ask({{u"op"_s, u"load"_s}, {u"path"_s, path}, {u"most"_s, 100000000}}, Pool::Now, [&](const QVariantMap &about, const QList<QImage> &) { got = about; });
        };
        QVERIFY(mkfifo(qPrintable(at(u"pipe.png"_s)), 0600) == 0); // reading it never ends
        pool.limit = 1500;
        ask(at(u"pipe.png"_s));
        QTRY_COMPARE_WITH_TIMEOUT(got.value(u"wrong"_s).toString(), u"slow"_s, 8000);
        ask(at(u"a.png"_s));
        QTRY_COMPARE(got.value(u"width"_s).toInt(), 4000);
    }

    // What is on the screen

    void canvas()
    {
        QVERIFY(corners(400, 200).save(at(u"a.png"_s)));
        QQuickWindow window;
        window.resize(200, 200);
        Viewer viewer;
        Canvas canvas(window.contentItem());
        canvas.setProperty("pace", 0);
        canvas.setSize(QSizeF(200, 200));
        canvas.setViewer(&viewer);
        viewer.openPath(at(u"a.png"_s));
        QTRY_VERIFY(viewer.ready());
        QCOMPARE(canvas.zoom(), 0.5);
        QCOMPARE(canvas.area(), QRectF(0, 50, 200, 100));
        QRect where;
        QImage drawn = canvas.draw(&where);
        QCOMPARE(where, QRect(0, 50, 200, 100));
        QCOMPARE(letters(drawn), u"rgyb"_s);
        // the point under the mouse stays there
        canvas.zoomTo(2, QPointF(50, 75));
        QCOMPARE(canvas.area(), QRectF(-150, -25, 800, 400));
        QCOMPARE(canvas.draw(&where).size(), QSize(200, 200));
        canvas.pan(-10000, -10000); // to the edge, not over it
        QCOMPARE(canvas.area().bottomRight(), QPointF(200, 200));
        QCOMPARE(canvas.draw().pixelColor(100, 100), QColor(Qt::yellow));
        canvas.fit();
        viewer.turn(1);
        QTRY_COMPARE(canvas.area(), QRectF(50, 0, 100, 200));
        QTRY_COMPARE(letters(canvas.draw()), u"brgy"_s);
        viewer.cut(QRectF(0, 0, 1, 0.5)); // blue and red
        QTRY_COMPARE(canvas.area(), QRectF(0, 0, 200, 200));
        QTRY_COMPARE(letters(canvas.draw()), u"brrb"_s);
    }

    void copy()
    {
        QVERIFY(corners(40, 20).save(at(u"a.png"_s)));
        Viewer viewer;
        viewer.openPath(at(u"a.png"_s));
        QTRY_VERIFY(viewer.ready());
        QSignalSpy copied(&viewer, &Viewer::copied);
        viewer.copy();
        QTRY_COMPARE(copied.count(), 1);
        QCOMPARE(QGuiApplication::clipboard()->mimeData()->urls(), QList<QUrl>{viewer.url()});
        viewer.turn(1);
        viewer.copy();
        QTRY_COMPARE(copied.count(), 2);
        QVERIFY(!QGuiApplication::clipboard()->mimeData()->hasUrls()); // the file isn't what is seen
        QCOMPARE(QImage::fromData(QGuiApplication::clipboard()->mimeData()->data(u"image/png"_s)).size(), QSize(20, 40));
    }
};

int main(int argc, char *argv[])
{
    if (argc == 2 && !qstrcmp(argv[1], "--decoder"))
        return Decoder::run(argc, argv);
    // a bus of its own, that starts nothing: no test can reach the desktop of who runs them
    QTemporaryDir dir;
    put(dir.filePath(u"bus.conf"_s), "<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen><policy context='default'><allow send_destination='*' eavesdrop='true'/><allow eavesdrop='true'/><allow own='*'/></policy></busconfig>");
    QProcess bus;
    bus.start(u"dbus-daemon"_s, {u"--config-file="_s + dir.filePath(u"bus.conf"_s), u"--nofork"_s, u"--print-address"_s});
    qputenv("DBUS_SESSION_BUS_ADDRESS", bus.waitForReadyRead(5000) ? bus.readLine().trimmed() : "unix:path=/nowhere"_ba);
    const auto stop = qScopeGuard([&] { bus.kill(); bus.waitForFinished(); });
    QGuiApplication app(argc, argv);
    TestImages tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "tst_images.moc"
