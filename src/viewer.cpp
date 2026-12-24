// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer.h"

#include <KApplicationTrader>
#include <KIO/ApplicationLauncherJob>
#include <KIO/OpenFileManagerWindowJob>
#include <KService>
#include <QBuffer>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

using namespace Qt::StringLiterals;

Viewer::Viewer(QObject *parent)
    : QObject(parent)
{
    m_beat.setSingleShot(true);
    m_beat.setTimerType(Qt::PreciseTimer);
    connect(&m_beat, &QTimer::timeout, this, &Viewer::frame);
    connect(&m_folder, &Folder::changed, this, &Viewer::listed);
    connect(&m_folder, &Folder::touched, this, [this](const QString &path) {
        if (const auto it = m_entries.find(path); it != m_entries.end())
            it->stale = true;
        if (path == m_path)
            reload();
    });
}

Viewer::~Viewer()
{
    m_pool.stop();
    m_reel.stop();
}

static qint64 modified(const QString &path)
{
    return QFileInfo(path).lastModified().toMSecsSinceEpoch();
}

static qint64 weight(const QList<QImage> &levels)
{
    return levels.isEmpty() ? 0 : levels.first().sizeInBytes() * 4 / 3;
}

qint64 Viewer::most() const
{
    // its pixels are in the memory twice for a moment, with the smaller sizes
    qint64 free = 4 << 20;
    if (QFile file(u"/proc/meminfo"_s); file.open(QFile::ReadOnly))
        for (const QByteArray &line : file.readAll().split('\n'))
            if (line.startsWith("MemAvailable:"))
                free = line.simplified().split(' ').value(1).toLongLong();
    return qBound(qint64(16'000'000), free * 1024 / 3 / 10, qint64(1'000'000'000));
}

// The image that is open

void Viewer::open(const QUrl &url)
{
    if (url.isLocalFile())
        openPath(url.toLocalFile());
    else
        Q_EMIT failed(u"missing"_s);
}

void Viewer::openPath(const QString &given)
{
    const QFileInfo file(given);
    const QString path = QDir::cleanPath(file.absoluteFilePath());
    if (file.isDir()) {
        m_path.clear();
        m_index = -1;
        m_beat.stop();
        m_folder.open(path);
        Q_EMIT pathChanged();
        Q_EMIT indexChanged();
        Q_EMIT pictureChanged();
        Q_EMIT recipeChanged();
        return;
    }
    const bool other = path != m_path;
    m_path = path;
    load(path, Pool::Now); // before the folder is read
    const QString dir = file.absolutePath();
    m_folder.open(QDir::cleanPath(dir), path);
    m_index = m_folder.find(path);
    if (other) {
        m_frame.clear();
        m_info.clear();
        Q_EMIT pathChanged();
        Q_EMIT recipeChanged();
    }
    Q_EMIT indexChanged();
    Q_EMIT pictureChanged();
    askInfo();
    play();
    around();
}

void Viewer::go(int index)
{
    const QString path = m_folder.at(index);
    if (path.isEmpty() || path == m_path)
        return;
    m_way = index < m_index ? -1 : 1;
    openPath(path);
}

void Viewer::step(int by, bool again)
{
    const int count = m_folder.count(), to = m_index + by;
    if (count < 2 || (!again && (to < 0 || to >= count)))
        return;
    go((to % count + count) % count);
    m_way = by < 0 ? -1 : 1;
}

void Viewer::listed()
{
    const int was = m_index;
    m_index = m_path.isEmpty() ? -1 : m_folder.find(m_path);
    if (m_folder.listed() && m_index < 0 && was >= 0 && !m_path.isEmpty()) {
        // it is gone: the one that took its place
        m_edits.remove(m_path);
        m_entries.remove(m_path);
        const QString next = m_folder.at(qMin(was, m_folder.count() - 1));
        if (next.isEmpty())
            openPath(m_folder.path());
        else
            openPath(next);
        return;
    }
    Q_EMIT indexChanged();
    around();
}

Viewer::Entry &Viewer::load(const QString &path, Pool::Need need)
{
    const auto it = m_entries.find(path);
    if (it != m_entries.end() && !it->stale) {
        if (it->job && need == Pool::Now)
            m_pool.hurry(it->job);
        return *it;
    }
    Entry &entry = it == m_entries.end() ? m_entries[path] : *it;
    if (entry.job)
        m_pool.cancel(entry.job);
    if (entry.fullJob)
        m_pool.cancel(entry.fullJob);
    entry.fullJob = 0;
    entry.asked = 0;
    entry.stale = false;
    entry.modified = modified(path);
    entry.job = m_pool.ask({{u"op"_s, u"load"_s}, {u"path"_s, path}, {u"box"_s, m_box}, {u"most"_s, most()}}, need, [this, path](const QVariantMap &about, const QList<QImage> &levels) {
        const auto it = m_entries.find(path);
        if (it == m_entries.end())
            return;
        it->job = 0;
        it->about = about;
        it->fit = levels;
        it->full = {};
        if (levels.isEmpty() && !about.contains(u"wrong"_s))
            it->about[u"wrong"_s] = u"memory"_s;
        if (path == m_path) {
            Q_EMIT pictureChanged();
            play();
            around();
        }
    });
    return entry;
}

void Viewer::reload()
{
    if (m_path.isEmpty())
        return;
    if (const auto it = m_entries.find(m_path); it != m_entries.end())
        it->stale = true;
    load(m_path, Pool::Now);
    m_frame.clear();
    m_rolling = false;
    askInfo();
    Q_EMIT pictureChanged();
}

void Viewer::around()
{
    if (m_path.isEmpty() || !m_entries.contains(m_path))
        return;
    QStringList near{m_path};
    if (m_index >= 0)
        for (const int by : {m_way, -m_way, 2 * m_way})
            if (const QString path = m_folder.at(m_index + by); !path.isEmpty())
                near.append(path);
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (near.contains(it.key())) {
            if (it.key() != m_path && (it->fullJob || !it->full.isEmpty())) { // all of its pixels only while it is seen
                m_pool.cancel(it->fullJob);
                it->fullJob = 0;
                it->asked = 0;
                it->full.clear();
            }
            ++it;
            continue;
        }
        if (it->job)
            m_pool.cancel(it->job);
        if (it->fullJob)
            m_pool.cancel(it->fullJob);
        it = m_entries.erase(it);
    }
    if (m_entries.value(m_path).job)
        return; // the others wait for the one that is seen
    qint64 held = 0;
    for (const Entry &entry : std::as_const(m_entries))
        held += weight(entry.fit);
    for (const QString &path : std::as_const(near)) {
        if (held > 256 << 20)
            break;
        if (!m_entries.contains(path))
            load(path, Pool::Soon);
    }
}

void Viewer::sharpen(double scale)
{
    const auto it = m_entries.find(m_path);
    if (it == m_entries.end() || it->fit.isEmpty() || moving())
        return;
    const bool vector = it->about[u"vector"_s].toBool();
    const QSize whole(it->about[u"width"_s].toInt(), it->about[u"height"_s].toInt());
    if (!vector)
        scale = 1;
    const QList<QImage> &best = it->full.isEmpty() ? it->fit : it->full;
    const double have = double(best.first().width()) / whole.width();
    if (scale <= have * 1.01 || scale <= it->asked * 1.01)
        return;
    if (it->fullJob)
        m_pool.cancel(it->fullJob);
    it->asked = scale;
    const QSize box = vector ? (QSizeF(whole) * scale).toSize().expandedTo(QSize(1, 1)) : QSize();
    it->fullJob = m_pool.ask({{u"op"_s, u"load"_s}, {u"path"_s, m_path}, {u"box"_s, box}, {u"most"_s, vector ? qMin<qint64>(most(), 64'000'000) : most()}}, Pool::Now, [this, path = m_path](const QVariantMap &about, const QList<QImage> &levels) {
        const auto it = m_entries.find(path);
        if (it == m_entries.end())
            return;
        it->fullJob = 0;
        if (levels.isEmpty() || about.contains(u"wrong"_s))
            return; // the smaller one stays
        it->full = levels;
        if (path == m_path)
            Q_EMIT pictureChanged();
    });
}

Viewer::Shown Viewer::shown() const
{
    const auto it = m_entries.constFind(m_path);
    if (it == m_entries.cend() || it->fit.isEmpty())
        return {};
    return {!m_frame.isEmpty() ? m_frame : it->full.isEmpty() ? it->fit : it->full, QSize(it->about[u"width"_s].toInt(), it->about[u"height"_s].toInt()), recipe(), it->about[u"vector"_s].toBool()};
}

bool Viewer::ready() const
{
    return !shown().levels.isEmpty();
}

bool Viewer::loading() const
{
    return m_entries.value(m_path).job;
}

QString Viewer::wrong() const
{
    return m_entries.value(m_path).about.value(u"wrong"_s).toString();
}

QSize Viewer::size() const
{
    const Shown now = shown();
    if (now.levels.isEmpty())
        return {};
    const QSize part = now.recipe.pixels(now.whole).size();
    return now.recipe.sideways() ? part.transposed() : part;
}

int Viewer::limited() const
{
    const Entry entry = m_entries.value(m_path);
    if (entry.full.isEmpty() || entry.about[u"vector"_s].toBool())
        return 0;
    const int percent = qRound(100.0 * entry.full.first().width() / qMax(1, entry.about[u"width"_s].toInt()));
    return percent < 100 ? qMax(1, percent) : 0;
}

// What moves

bool Viewer::moving() const
{
    return m_entries.value(m_path).about.value(u"moving"_s).toBool();
}

void Viewer::setPlaying(bool on)
{
    if (on == m_playing)
        return;
    m_playing = on;
    Q_EMIT playingChanged();
    play();
}

void Viewer::setSeen(bool on)
{
    if (on == m_seen)
        return;
    m_seen = on;
    Q_EMIT seenChanged();
    play();
}

// Starts it, goes on, or stops. One frame is always made before it is time for it.
void Viewer::play()
{
    if (!moving()) {
        m_beat.stop();
        m_rolling = false;
        m_nextFrame.clear();
        if (m_reel.running())
            m_reel.stop();
        return;
    }
    if (!m_playing || !m_seen) {
        m_beat.stop();
        return;
    }
    if (m_rolling) {
        if (!m_beat.isActive() && !m_nextFrame.isEmpty())
            frame();
        return;
    }
    m_rolling = true;
    m_due = true;
    m_wait = 0;
    m_nextFrame.clear();
    m_reel.stop();
    m_reel.ask({{u"op"_s, u"frame"_s}, {u"path"_s, m_path}, {u"first"_s, true}, {u"box"_s, m_box}}, Pool::Now, [this](const QVariantMap &about, const QList<QImage> &levels) {
        m_nextFrame = levels;
        m_wait = about[u"wait"_s].toInt();
        if (m_due)
            frame();
    });
}

void Viewer::frame()
{
    if (m_nextFrame.isEmpty()) {
        m_due = true;
        return;
    }
    m_due = false;
    m_frame = std::exchange(m_nextFrame, {});
    Q_EMIT pictureChanged();
    m_beat.start(m_wait < 11 ? 100 : m_wait); // as the browsers do
    m_reel.ask({{u"op"_s, u"frame"_s}, {u"path"_s, m_path}, {u"box"_s, m_box}}, Pool::Now, [this](const QVariantMap &about, const QList<QImage> &levels) {
        m_nextFrame = levels;
        m_wait = about[u"wait"_s].toInt();
        if (m_due && !levels.isEmpty() && m_playing && m_seen)
            frame();
    });
}

// Camera data

void Viewer::setAsksInfo(bool on)
{
    m_asksInfo = on;
    askInfo();
}

void Viewer::askInfo()
{
    if (m_infoJob)
        m_pool.cancel(m_infoJob);
    m_infoJob = 0;
    if (m_path.isEmpty())
        m_info.clear();
    if (m_asksInfo && !m_path.isEmpty()) {
        const QFileInfo file(m_path);
        m_infoJob = m_pool.ask({{u"op"_s, u"info"_s}, {u"path"_s, m_path}}, Pool::Soon, [this, bytes = file.size(), modified = file.lastModified()](QVariantMap about, const QList<QImage> &) {
            m_infoJob = 0;
            about[u"bytes"_s] = bytes;
            about[u"modified"_s] = modified;
            m_info = about;
            Q_EMIT infoChanged();
        });
    }
    Q_EMIT infoChanged();
}

// Changes

Recipe Viewer::recipe() const
{
    const auto it = m_edits.constFind(m_path);
    return it == m_edits.cend() ? Recipe() : it->steps.at(it->at);
}

bool Viewer::canRedo() const
{
    const Edits edits = m_edits.value(m_path);
    return edits.at + 1 < edits.steps.size();
}

int Viewer::pending() const
{
    return int(std::ranges::count_if(m_edits, [](const Edits &edits) { return edits.steps.at(edits.at) != Recipe(); }));
}

void Viewer::change(const Recipe &recipe)
{
    Edits &edits = m_edits[m_path];
    edits.steps.resize(edits.at + 1);
    edits.steps.append(recipe);
    ++edits.at;
    Q_EMIT recipeChanged();
}

void Viewer::move(int by)
{
    const auto it = m_edits.find(m_path);
    if (it == m_edits.end() || it->at + by < 0 || it->at + by >= it->steps.size() || m_saving)
        return;
    it->at += by;
    Q_EMIT recipeChanged();
    Q_EMIT pictureChanged();
}

void Viewer::turn(int quarters)
{
    if (!ready() || m_saving)
        return;
    change(recipe().turned(quarters));
    Q_EMIT turned(quarters);
    Q_EMIT pictureChanged();
}

void Viewer::mirror(bool vertical)
{
    if (!ready() || m_saving)
        return;
    change(recipe().mirrored(vertical));
    Q_EMIT mirrored(vertical);
    Q_EMIT pictureChanged();
}

void Viewer::cut(const QRectF &seen)
{
    if (!ready() || m_saving || seen.isEmpty())
        return;
    change(recipe().cut(seen));
    Q_EMIT cutOut(seen);
    Q_EMIT pictureChanged();
}

void Viewer::discard()
{
    m_edits.remove(m_path);
    Q_EMIT recipeChanged();
    Q_EMIT pictureChanged();
}

// Files

QStringList Viewer::kinds() const
{
    const QVariantMap about = m_entries.value(m_path).about;
    const QString was = about.value(u"format"_s).toString();
    QStringList all{u"jpg"_s, u"png"_s, u"webp"_s};
    const QString best = was == "webp"_L1 ? u"webp"_s : was == "png"_L1 || about.value(u"alpha"_s).toBool() || about.value(u"vector"_s).toBool() || was == "gif"_L1 || was == "bmp"_L1 ? u"png"_s : u"jpg"_s;
    all.removeOne(best);
    all.prepend(best);
    return all;
}

bool Viewer::canReplace() const
{
    // only what is written with everything that was in there
    const QString format = m_entries.value(m_path).about.value(u"format"_s).toString();
    return ready() && !moving() && QStringList{u"jpeg"_s, u"png"_s, u"webp"_s, u"tiff"_s, u"bmp"_s}.contains(format) && QFileInfo(m_path).isWritable();
}

bool Viewer::exists(const QString &name) const
{
    return QFileInfo::exists(m_folder.path() + u'/' + name);
}

QString Viewer::freeName(const QString &suffix) const
{
    const QString base = QFileInfo(m_path).completeBaseName() + u'-' + tr("edited", "end of the name of a copy");
    for (int i = 1;; ++i) {
        const QString name = i == 1 ? base : base + u'-' + QString::number(i);
        if (!exists(name + u'.' + suffix))
            return name;
    }
}

void Viewer::save(const QString &name)
{
    const auto it = m_entries.constFind(m_path);
    if (m_saving || it == m_entries.cend() || (name.isEmpty() && !canReplace()) || name.contains(u'/'))
        return;
    const Recipe recipe = this->recipe();
    const QString path = m_path, to = name.isEmpty() ? path : m_folder.path() + u'/' + name;
    m_saving = true;
    Q_EMIT savingChanged();
    m_pool.ask({{u"op"_s, u"save"_s}, {u"path"_s, path}, {u"to"_s, to}, {u"crop"_s, recipe.crop}, {u"flip"_s, recipe.flip}, {u"turn"_s, recipe.turn}, {u"seen"_s, it->modified}}, Pool::Now, [this, path, to](const QVariantMap &about, const QList<QImage> &) {
        m_saving = false;
        Q_EMIT savingChanged();
        if (const QString wrong = about[u"wrong"_s].toString(); !wrong.isEmpty()) {
            Q_EMIT failed(wrong);
            return;
        }
        m_edits.remove(path);
        if (path == to) {
            if (path == m_path)
                reload();
            else
                m_entries.remove(path);
        }
        Q_EMIT recipeChanged();
        Q_EMIT pictureChanged();
        m_folder.refresh();
        Q_EMIT saved(to.section(u'/', -1), path != to);
    });
}

void Viewer::trash(const QString &path)
{
    if (path.isEmpty() || m_saving)
        return;
    QThreadPool::globalInstance()->start([self = QPointer(this), path] {
        QString in;
        const bool done = QFile::moveToTrash(path, &in);
        QMetaObject::invokeMethod(qApp, [self, path, in, done] {
            if (!self)
                return;
            if (!done) {
                Q_EMIT self->failed(u"trash"_s);
                return;
            }
            self->m_trash = {path, in};
            self->m_folder.refresh();
            Q_EMIT self->trashed(path.section(u'/', -1));
        });
    });
}

void Viewer::untrash()
{
    const auto [from, to] = m_trash;
    if (to.isEmpty())
        return;
    if (QFileInfo::exists(from) || !QFile::rename(to, from)) {
        Q_EMIT failed(u"restore"_s);
        return;
    }
    const QFileInfo kept(to); // .../files/name, and what says where it was in .../info/name.trashinfo
    QFile::remove(kept.dir().path().chopped(5) + u"info/"_s + kept.fileName() + u".trashinfo"_s);
    m_trash = {};
    if (m_folder.path() == QFileInfo(from).path()) {
        if (m_path.isEmpty())
            m_folder.refresh();
        else
            openPath(from);
    }
    Q_EMIT restored(from);
}

void Viewer::setWallpaper()
{
    if (m_hanging || !ready())
        return;
    if (!QFileInfo(m_path).isReadable()) {
        Q_EMIT failed(QFileInfo::exists(m_path) ? u"unreadable"_s : u"missing"_s);
        return;
    }
    m_hanging = true;
    const QVariantMap about = m_entries.value(m_path).about;
    // Plasma reads what Qt reads, but takes every color for sRGB, and would read a RAW again at each start
    static const QStringList kinds{u"jpeg"_s, u"png"_s, u"webp"_s, u"gif"_s, u"svg"_s, u"svgz"_s, u"avif"_s, u"heif"_s, u"heic"_s, u"jxl"_s};
    if (!changed() && kinds.contains(about[u"format"_s].toString())) {
        hang(m_path, name());
        return;
    }
    // shortcut: the copies are never deleted, because another activity may show one; when they take too much room, ask Plasma for all of them
    const QString to = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/vitro-images/wallpapers/"_s + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmsszzz"_s) + (about[u"alpha"_s].toBool() ? u".png"_s : u".jpg"_s);
    const Recipe recipe = this->recipe();
    m_pool.ask({{u"op"_s, u"wallpaper"_s}, {u"path"_s, m_path}, {u"to"_s, to}, {u"crop"_s, recipe.crop}, {u"flip"_s, recipe.flip}, {u"turn"_s, recipe.turn}, {u"box"_s, about[u"vector"_s].toBool() ? m_box : QSize()}, {u"most"_s, most()}}, Pool::Now, [this, to, name = name()](const QVariantMap &about, const QList<QImage> &) {
        if (const QString wrong = about[u"wrong"_s].toString(); wrong.isEmpty()) {
            hang(to, name);
        } else {
            m_hanging = false;
            Q_EMIT failed(wrong);
        }
    });
}

void Viewer::hang(const QString &file, const QString &name)
{
    QThreadPool::globalInstance()->start([self = QPointer(this), file, name] {
        QList<Plasma::Wallpaper> before;
        const bool done = Plasma::setWallpaper(QUrl::fromLocalFile(file), before);
        QMetaObject::invokeMethod(qApp, [self, name, before, done] {
            if (!self)
                return;
            self->m_hanging = false;
            if (done)
                self->m_wallpapers = before;
            done ? Q_EMIT self->wallpaperSet(name) : Q_EMIT self->failed(u"wallpaper"_s);
        });
    });
}

void Viewer::unsetWallpaper()
{
    if (m_hanging || m_wallpapers.isEmpty())
        return;
    m_hanging = true;
    QThreadPool::globalInstance()->start([self = QPointer(this), before = std::exchange(m_wallpapers, {})] {
        const bool done = Plasma::restore(before);
        QMetaObject::invokeMethod(qApp, [self, done] {
            if (!self)
                return;
            self->m_hanging = false;
            done ? Q_EMIT self->wallpaperUnset() : Q_EMIT self->failed(u"wallpaper"_s);
        });
    });
}

void Viewer::whenFull(std::function<void(const QList<QImage> &)> then)
{
    const Shown now = shown();
    if (now.levels.isEmpty())
        return;
    if (now.levels.first().width() >= now.whole.width() || moving()) {
        then(now.levels);
        return;
    }
    m_pool.ask({{u"op"_s, u"load"_s}, {u"path"_s, m_path}, {u"box"_s, QSize()}, {u"most"_s, most()}}, Pool::Now, [this, then](const QVariantMap &, const QList<QImage> &levels) {
        if (levels.isEmpty())
            Q_EMIT failed(u"broken"_s);
        else
            then(levels);
    });
}

void Viewer::copy()
{
    whenFull([this, recipe = recipe(), url = url()](const QList<QImage> &levels) {
        // made beforehand and in another thread: the clipboard history asks for it at once
        QThreadPool::globalInstance()->start([self = QPointer(this), recipe, url, image = levels.first()]() mutable {
            image = recipe.done(image);
            QByteArray png;
            QBuffer buffer(&png);
            image.save(&buffer, "png", 90); // little compression, it is quick
            QMetaObject::invokeMethod(qApp, [self, recipe, url, png] {
                if (!self)
                    return;
                auto data = new QMimeData;
                data->setData(u"image/png"_s, png);
                if (recipe == Recipe())
                    data->setUrls({url});
                QGuiApplication::clipboard()->setMimeData(data);
                Q_EMIT self->copied();
            });
        });
    });
}

void Viewer::copyPath()
{
    QGuiApplication::clipboard()->setText(m_path);
}

QVariantList Viewer::programs()
{
    QVariantList all;
    const QString type = QMimeDatabase().mimeTypeForFile(m_path).name();
    for (const KService::Ptr &service : KApplicationTrader::queryByMimeType(type))
        if (service->desktopEntryName() != QGuiApplication::desktopFileName() && !service->noDisplay())
            all.append(QVariantMap{{u"id"_s, service->storageId()}, {u"name"_s, service->name()}, {u"icon"_s, service->icon()}});
    return all;
}

void Viewer::openWith(const QString &id)
{
    const KService::Ptr service = KService::serviceByStorageId(id);
    if (!service || m_path.isEmpty())
        return;
    auto job = new KIO::ApplicationLauncherJob(service, this);
    job->setUrls({url()});
    connect(job, &KJob::result, this, [this](KJob *job) {
        if (job->error())
            Q_EMIT failed(u"program"_s);
    });
    job->start();
}

void Viewer::reveal()
{
    if (!m_path.isEmpty())
        KIO::highlightInFileManager({url()});
}
