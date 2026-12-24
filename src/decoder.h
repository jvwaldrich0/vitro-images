// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "recipe.h"

#include <QImage>
#include <QVariantMap>

// Everything that opens a file. It runs in helper processes (see pool.h), so a file that breaks a
// library, never ends or asks for too much memory only takes one of them with it.
namespace Decoder
{
struct Picture {
    QImage image; // upright and in sRGB
    QVariantMap about; // width, height (of the whole, upright), scaled, moving, vector, alpha, or wrong
};
// "box" is the size to fit in, or nothing for all of it. "most" is how many pixels there may be.
Picture load(const QString &path, QSize box, qint64 most);
// Half the size, and half of that, until it is small: the view draws from the nearest one.
QList<QImage> levels(const QImage &image);
QVariantMap info(const QString &path);
Picture thumbnail(const QString &path, int side, const QString &cache);
// What went wrong, or nothing. "seen" is the time of the original when it was opened.
QString save(const QString &from, const QString &to, const Recipe &recipe, qint64 seen);
// A copy for the desktop: as it is seen in the window, in a new file "to" (.jpg or .png). What went wrong, or nothing.
QString wallpaper(const QString &from, const QString &to, const Recipe &recipe, QSize box, qint64 most);

// The frames of an image that moves, one after the other, without an end.
class Movie
{
public:
    virtual ~Movie() = default;
    struct Frame {
        QImage image;
        int wait = 0; // in ms
    };
    virtual Frame next() = 0;
    static std::unique_ptr<Movie> open(const QString &path);
};

int run(int argc, char *argv[]); // the helper process
constexpr int Socket = 3; // where it listens
}
