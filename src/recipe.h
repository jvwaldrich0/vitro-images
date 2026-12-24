// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QMetaType>
#include <QRectF>
#include <QSizeF>
#include <QTransform>

// What is done to an image: a part of it is cut out, then it is mirrored, then turned.
struct Recipe {
    QRectF crop{0, 0, 1, 1}; // parts of the upright original
    bool flip = false; // left and right change places
    int turn = 0; // quarters, clockwise

    bool operator==(const Recipe &) const = default;
    bool cropped() const { return crop != QRectF(0, 0, 1, 1); }
    bool sideways() const { return turn & 1; }

    // Each acts on what is seen now, not on the original.
    Recipe turned(int quarters) const { return {crop, flip, ((turn + quarters) % 4 + 4) % 4}; }
    Recipe mirrored(bool vertical) const { return {crop, !flip, ((vertical ? 2 : 0) - turn + 4) % 4}; }
    Recipe cut(const QRectF &seen) const
    {
        const QRectF part = seen.normalized() & QRectF(0, 0, 1, 1);
        const QRectF inside = unit().inverted().mapRect(part);
        return {QRectF(crop.x() + inside.x() * crop.width(), crop.y() + inside.y() * crop.height(), inside.width() * crop.width(), inside.height() * crop.height()), flip, turn};
    }

    // The unit square of what was cut out, to the unit square of what is seen.
    QTransform unit() const
    {
        QTransform t;
        for (int i = 0; i < turn; ++i)
            t = QTransform(0, 1, -1, 0, 1, 0) * t; // (x, y) to (1 - y, x)
        if (flip)
            t = QTransform(-1, 0, 0, 1, 1, 0) * t;
        return t;
    }
    QSizeF seen(const QSizeF &upright) const
    {
        const QSizeF part(upright.width() * crop.width(), upright.height() * crop.height());
        return sideways() ? part.transposed() : part;
    }
    // The pixels of the original that are kept.
    QRect pixels(const QSize &upright) const
    {
        const QRect all(QPoint(), upright);
        const int left = qRound(crop.left() * upright.width()), top = qRound(crop.top() * upright.height());
        return QRect(left, top, qMax(1, qRound(crop.right() * upright.width()) - left), qMax(1, qRound(crop.bottom() * upright.height()) - top)) & all;
    }

    QImage done(QImage image) const
    {
        if (cropped())
            image = image.copy(pixels(image.size()));
        if (flip)
            image.flip(Qt::Horizontal);
        return turn ? image.transformed(QTransform().rotate(90 * turn)) : image;
    }

    // The orientation tag of the camera data, 1 to 8, that shows the same as "tag" and then this.
    int orientation(int tag) const
    {
        static constexpr struct { bool flip; int turn; } Tags[] = {{false, 0}, {true, 0}, {false, 2}, {true, 2}, {true, 3}, {false, 1}, {true, 1}, {false, 3}};
        const auto was = Tags[tag >= 1 && tag <= 8 ? tag - 1 : 0];
        const bool f = flip != was.flip;
        const int t = (turn + (flip ? 4 - was.turn : was.turn)) % 4;
        for (int i = 0; i < 8; ++i)
            if (Tags[i].flip == f && Tags[i].turn == t)
                return i + 1;
        return 1;
    }
};
Q_DECLARE_METATYPE(Recipe)
