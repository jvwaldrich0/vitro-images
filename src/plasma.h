// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QString>
#include <QUrl>

// The wallpaper of the desktop, asked of Plasma itself. It waits for the answers: not for the window's thread.
namespace Plasma
{
struct Wallpaper { // of one screen
    QString plugin, image;
};
// On every screen. "before" is what was there. False when Plasma isn't there, or didn't take it: then all is as it was.
bool setWallpaper(const QUrl &image, QList<Wallpaper> &before);
bool restore(const QList<Wallpaper> &before);
}
