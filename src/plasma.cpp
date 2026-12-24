// SPDX-License-Identifier: GPL-3.0-or-later
#include "plasma.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QVariantMap>

using namespace Qt::StringLiterals;

namespace Plasma
{
static const QString Images = u"org.kde.image"_s; // the kind of wallpaper that is one image

static QDBusMessage call(const QString &method, const QVariantList &values)
{
    QDBusMessage message = QDBusMessage::createMethodCall(u"org.kde.plasmashell"_s, u"/PlasmaShell"_s, u"org.kde.PlasmaShell"_s, method);
    message.setArguments(values);
    message.setAutoStartService(false); // another desktop stays as it is
    return QDBusConnection::sessionBus().call(message, QDBus::Block, 5000);
}

static QVariantMap read(uint screen) // nothing when there is no such screen, or no Plasma
{
    return QDBusReply<QVariantMap>(call(u"wallpaper"_s, {screen})).value();
}

// Plasma never says that something went wrong, so what it has is read again.
static bool write(uint screen, const Wallpaper &wanted)
{
    // only what is given changes. Another kind of wallpaper kept its own settings, and needs none of them
    const QVariantMap values = wanted.plugin == Images ? QVariantMap{{u"Image"_s, wanted.image}} : QVariantMap();
    call(u"setWallpaper"_s, {wanted.plugin, values, screen});
    const QVariantMap now = read(screen);
    return now[u"wallpaperPlugin"_s] == wanted.plugin && (values.isEmpty() || QUrl(now[u"Image"_s].toString()) == QUrl(wanted.image));
}

bool setWallpaper(const QUrl &image, QList<Wallpaper> &before)
{
    before.clear();
    for (uint screen = 0; screen < 32; ++screen) {
        const QVariantMap was = read(screen);
        if (was.isEmpty())
            break;
        before.append({was[u"wallpaperPlugin"_s].toString(), was[u"Image"_s].toString()});
    }
    for (int screen = 0; screen < before.size(); ++screen)
        if (!write(screen, {Images, image.toString(QUrl::FullyEncoded)})) {
            restore(before);
            return false;
        }
    return !before.isEmpty();
}

bool restore(const QList<Wallpaper> &before)
{
    bool all = true;
    for (int screen = 0; screen < before.size(); ++screen)
        all &= write(screen, before.at(screen));
    return all;
}
}
