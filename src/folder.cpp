// SPDX-License-Identifier: GPL-3.0-or-later
#include "folder.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonObject>
#include <QPluginLoader>
#include <QPointer>
#include <QThreadPool>
#include <algorithm>

using namespace Qt::StringLiterals;

Folder::Folder(QObject *parent)
    : QAbstractListModel(parent)
{
    m_wait.setSingleShot(true);
    m_wait.setInterval(150);
    connect(&m_wait, &QTimer::timeout, this, &Folder::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_wait, qOverload<>(&QTimer::start));
}

QSet<QString> Folder::suffixes()
{
    // QImageReader::supportedImageFormats() would load every plugin with its libraries, only to say the same
    static const QSet<QString> all = [] {
        QSet<QString> names{u"png"_s, u"apng"_s, u"bmp"_s, u"ppm"_s, u"pgm"_s, u"pbm"_s, u"xpm"_s, u"xbm"_s};
        for (const QString &dir : QCoreApplication::libraryPaths()) {
            for (QDirIterator it(dir + u"/imageformats"_s, {u"*.so"_s}, QDir::Files); it.hasNext();) {
                const QJsonArray keys = QPluginLoader(it.next()).metaData()[u"MetaData"_s][u"Keys"_s].toArray();
                for (const QJsonValue &key : keys)
                    names.insert(key.toString().toLower());
            }
        }
        if (names.contains(u"jpeg"_s))
            names += {u"jpg"_s, u"jpe"_s, u"jfif"_s};
        names -= {u"pdf"_s, u"svgz"_s}; // a document
        if (names.contains(u"svg"_s))
            names.insert(u"svgz"_s);
        return names;
    }();
    return all;
}

QString Folder::name() const
{
    return m_path == QDir::homePath() ? tr("Home") : m_path == "/"_L1 ? m_path : m_path.section(u'/', -1);
}

void Folder::sort(QList<Item> &items, const QString &order, bool backwards)
{
    QCollator collator;
    if (collator.locale().language() == QLocale::C) // there it compares bytes, and 10 comes before 2
        collator.setLocale(QLocale(QLocale::English));
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::ranges::stable_sort(items, [&](const Item &a, const Item &b) {
        const Item &x = backwards ? b : a, &y = backwards ? a : b;
        if (order == "date"_L1 && x.modified != y.modified)
            return x.modified < y.modified;
        if (order == "size"_L1 && x.bytes != y.bytes)
            return x.bytes < y.bytes;
        if (order == "kind"_L1 && x.kind != y.kind)
            return x.kind < y.kind;
        const int c = collator.compare(x.name, y.name);
        return c ? c < 0 : x.name < y.name;
    });
}

void Folder::open(const QString &dir, const QString &keep)
{
    m_keep = keep;
    if (dir != m_path) {
        if (!m_watcher.directories().isEmpty())
            m_watcher.removePaths(m_watcher.directories());
        beginResetModel();
        m_items.clear();
        m_path = dir;
        m_listed = false;
        endResetModel();
        Q_EMIT pathChanged();
        Q_EMIT changed();
        m_watcher.addPath(dir);
    }
    refresh();
}

void Folder::refresh()
{
    if (m_path.isEmpty())
        return;
    const int turn = ++m_turn;
    QThreadPool::globalInstance()->start([self = QPointer(this), turn, dir = m_path, keep = m_keep, order = m_order, backwards = m_backwards] {
        const QSet<QString> known = suffixes();
        QList<Item> items;
        for (QDirIterator it(dir, QDir::Files | QDir::Hidden); it.hasNext();) {
            const QFileInfo file = it.nextFileInfo();
            const QString path = file.filePath(), kind = file.suffix().toLower();
            if (path == keep || (known.contains(kind) && !file.fileName().startsWith(u'.')))
                items.append({path, file.fileName(), file.lastModified().toMSecsSinceEpoch(), file.size(), kind});
        }
        sort(items, order, backwards);
        QMetaObject::invokeMethod(qApp, [self, turn, items] {
            if (self && turn == self->m_turn)
                self->merge(items);
        });
    });
}

void Folder::merge(QList<Item> items)
{
    const bool first = !m_listed;
    m_listed = true;
    if (items == m_items) {
        if (first)
            Q_EMIT changed();
        return;
    }
    QStringList touched;
    if (m_items.isEmpty() || items.isEmpty()) {
        beginResetModel();
        m_items = std::move(items);
        endResetModel();
    } else {
        QHash<QString, int> places;
        for (int i = 0; i < items.size(); ++i)
            places[items.at(i).path] = i;
        // what is gone, or has to go to another place, is taken out, so the rest is in the new order
        int lowest = int(items.size());
        for (int i = count() - 1; i >= 0; --i) {
            const int place = places.value(m_items.at(i).path, -1);
            if (place >= 0 && items.at(place).modified != m_items.at(i).modified)
                touched.append(m_items.at(i).path);
            if (place >= 0 && place < lowest) {
                lowest = place;
                continue;
            }
            beginRemoveRows({}, i, i);
            m_items.removeAt(i);
            endRemoveRows();
        }
        for (int i = 0; i < items.size(); ++i) {
            if (i < count() && m_items.at(i).path == items.at(i).path) {
                if (m_items.at(i) != items.at(i)) {
                    m_items[i] = items.at(i);
                    Q_EMIT dataChanged(index(i), index(i));
                }
                continue;
            }
            beginInsertRows({}, i, i);
            m_items.insert(i, items.at(i));
            endInsertRows();
        }
    }
    Q_EMIT changed();
    for (const QString &path : std::as_const(touched))
        Q_EMIT this->touched(path);
}

void Folder::setOrder(const QString &order)
{
    if (order == m_order)
        return;
    m_order = order;
    Q_EMIT orderChanged();
    refresh();
}

void Folder::setBackwards(bool on)
{
    if (on == m_backwards)
        return;
    m_backwards = on;
    Q_EMIT orderChanged();
    refresh();
}

int Folder::find(const QString &path) const
{
    const auto it = std::ranges::find(m_items, path, &Item::path);
    return it == m_items.end() ? -1 : int(it - m_items.begin());
}

QVariant Folder::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Item &item = m_items.at(index.row());
    switch (role) {
    case PathRole: return item.path;
    case NameRole: return item.name;
    case ModifiedRole: return item.modified;
    case BytesRole: return item.bytes;
    default: return {};
    }
}

QHash<int, QByteArray> Folder::roleNames() const
{
    return {{PathRole, "path"}, {NameRole, "name"}, {ModifiedRole, "modified"}, {BytesRole, "bytes"}};
}
