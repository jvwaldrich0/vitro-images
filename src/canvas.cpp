// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas.h"

#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QThread>
#include <QThreadPool>
#include <cmath>
#include <latch>

Canvas::Canvas(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    for (QVariantAnimation *animation : {&m_go, &m_spin, &m_blend}) {
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation, &QVariantAnimation::valueChanged, this, &Canvas::redraw);
    }
    connect(&m_go, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const double k = value.toDouble();
        if (k >= 1) {
            m_now = m_to;
        } else {
            m_now.zoom = std::exp(std::lerp(std::log(m_from.zoom), std::log(m_to.zoom), k));
            // one point of the image stays where it is while the zoom changes
            const double a = 1 / m_from.zoom, b = 1 / m_to.zoom, part = qFuzzyCompare(a, b) ? k : (1 / m_now.zoom - a) / (b - a);
            m_now.centre = m_from.centre + (m_to.centre - m_from.centre) * part;
        }
        Q_EMIT moved();
    });
    connect(&m_blend, &QVariantAnimation::finished, this, [this] { m_old = {}; });
}

void Canvas::setViewer(Viewer *viewer)
{
    if (viewer == m_viewer)
        return;
    m_viewer = viewer;
    if (viewer) {
        connect(viewer, &Viewer::pictureChanged, this, &Canvas::take);
        connect(viewer, &Viewer::turned, this, [this](int quarters) {
            m_angle = -90 * quarters;
            m_mirror = {1, 1};
            m_spin.setDuration(m_pace * 5 / 4);
            m_spin.start();
        });
        connect(viewer, &Viewer::mirrored, this, [this](bool vertical) {
            m_angle = 0;
            m_mirror = vertical ? QSizeF(1, -1) : QSizeF(-1, 1);
            m_spin.setDuration(m_pace * 5 / 4);
            m_spin.start();
        });
        connect(viewer, &Viewer::cutOut, this, [this](const QRectF &seen) { // it stays where it was, and then grows
            m_go.stop();
            m_now.centre -= QPointF(seen.x() * m_size.width(), seen.y() * m_size.height());
        });
        take();
    }
    Q_EMIT viewerChanged();
}

void Canvas::setRadius(qreal radius)
{
    m_radius = radius;
    Q_EMIT viewerChanged();
    redraw();
}

void Canvas::setMargin(qreal margin)
{
    if (margin == m_margin)
        return;
    m_margin = margin;
    Q_EMIT viewerChanged();
    if (m_fitted)
        go(fitting(), m_pace);
}

double Canvas::ratio() const
{
    return window() ? window()->effectiveDevicePixelRatio() : 1;
}

void Canvas::take()
{
    const bool other = m_viewer->path() != m_path;
    if (other && !m_viewer->ready() && m_viewer->loading())
        return; // the last one stays until this one is here
    if (other && m_fade > 0 && !m_frame.isNull() && m_viewer->ready()) {
        m_old = m_frame;
        m_oldWhere = m_where;
        m_blend.setDuration(m_fade);
        m_blend.start();
    }
    m_path = m_viewer->path();
    m_shown = m_viewer->shown();
    const QSizeF was = m_size;
    m_size = m_shown.levels.isEmpty() ? QSizeF() : m_shown.recipe.seen(m_shown.whole);
    if (other) {
        m_fitted = true;
        m_spin.stop();
        m_angle = 0;
        m_mirror = {1, 1};
        go(fitting(), 0);
    } else if (m_size != was) {
        m_fitted = true;
        go(fitting(), was.isEmpty() ? 0 : m_pace);
    }
    if (m_viewer->ready())
        m_viewer->sharpen(m_to.zoom);
    redraw();
}

Canvas::View Canvas::fitting() const
{
    if (m_size.isEmpty() || width() <= 0)
        return {};
    const double r = ratio(), all = qMin(qMax(1.0, width() - 2 * m_margin) * r / m_size.width(), qMax(1.0, height() - 2 * m_margin) * r / m_size.height());
    return {m_shown.vector ? all : qMin(1.0, all), QPointF(m_size.width() / 2, m_size.height() / 2)};
}

Canvas::View Canvas::held(View view) const
{
    const auto hold = [&](double at, double size, double room) {
        const double half = room * ratio() / view.zoom / 2;
        return half * 2 >= size ? size / 2 : qBound(half, at, size - half);
    };
    view.centre = {hold(view.centre.x(), m_size.width(), width()), hold(view.centre.y(), m_size.height(), height())};
    return view;
}

double Canvas::least() const
{
    return qMin(1.0, fitting().zoom);
}

double Canvas::most() const
{
    return qMax(32.0, least());
}

bool Canvas::roomy() const
{
    const double r = ratio();
    return m_size.width() * m_to.zoom > width() * r + 1 || m_size.height() * m_to.zoom > height() * r + 1;
}

void Canvas::go(View to, int ms)
{
    m_to = to;
    if (m_viewer && !m_size.isEmpty())
        m_viewer->sharpen(to.zoom);
    m_go.stop();
    if (ms > 0 && isVisible()) {
        m_from = m_now;
        m_go.setDuration(ms);
        m_go.start();
    } else {
        m_now = to;
        Q_EMIT moved();
        redraw();
    }
    Q_EMIT viewChanged();
}

void Canvas::fit()
{
    m_fitted = true;
    go(fitting(), m_pace);
}

void Canvas::zoomTo(double zoom, QPointF at)
{
    if (m_size.isEmpty())
        return;
    const View all = fitting();
    zoom = qBound(least(), zoom, most());
    if (zoom <= all.zoom * 1.001 && zoom >= all.zoom * 0.999) {
        fit();
        return;
    }
    if (std::abs(zoom - 1) < 0.02)
        zoom = 1;
    const QPointF off = (at.x() < 0 ? QPointF() : at - QPointF(width() / 2, height() / 2)) * ratio();
    const QPointF point = m_to.centre + off / m_to.zoom;
    m_fitted = false;
    go(held({zoom, point - off / zoom}), m_pace);
}

void Canvas::zoomNow(double zoom, QPointF at)
{
    if (m_size.isEmpty())
        return;
    zoom = qBound(least(), zoom, most());
    const QPointF off = (at - QPointF(width() / 2, height() / 2)) * ratio();
    const QPointF point = m_now.centre + off / m_now.zoom;
    m_fitted = zoom <= fitting().zoom;
    go(m_fitted ? fitting() : held({zoom, point - off / zoom}), 0);
}

void Canvas::pan(qreal x, qreal y)
{
    if (m_size.isEmpty() || m_fitted)
        return;
    View to = m_go.state() == QVariantAnimation::Running ? m_to : m_now;
    to.centre -= QPointF(x, y) * ratio() / to.zoom;
    go(held(to), 0);
}

void Canvas::glide(qreal x, qreal y)
{
    if (m_size.isEmpty() || m_fitted || std::hypot(x, y) < 60)
        return;
    View to = m_now;
    to.centre -= QPointF(x, y) * 0.14 * ratio() / to.zoom;
    go(held(to), m_pace * 2);
}

QTransform Canvas::place(const View &view) const
{
    const double r = ratio();
    QPointF corner = QPointF(width() * r / 2, height() * r / 2) - view.centre * view.zoom;
    if (m_go.state() != QVariantAnimation::Running)
        corner = QPointF(std::round(corner.x()), std::round(corner.y())); // pixels on pixels
    return QTransform(view.zoom, 0, 0, view.zoom, corner.x(), corner.y());
}

QRectF Canvas::area() const
{
    if (m_size.isEmpty())
        return {};
    const double r = ratio();
    const QRectF box = place(m_now).mapRect(QRectF(QPointF(), m_size));
    return QRectF(box.topLeft() / r, box.size() / r);
}

void Canvas::redraw()
{
    polish();
    update();
}

void Canvas::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickItem::geometryChange(now, was);
    if (now.size() == was.size() || m_size.isEmpty())
        return;
    m_fitted = m_fitted || m_to.zoom < least();
    go(m_fitted ? fitting() : held(m_to), 0);
}

void Canvas::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if ((change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) && m_viewer && window()) {
        if (m_fitted)
            go(fitting(), 0);
        redraw();
    }
}

QImage Canvas::draw(QRect *where) const
{
    if (m_shown.levels.isEmpty() || width() < 1 || height() < 1)
        return {};
    const double r = ratio();
    const QSize room((QSizeF(width(), height()) * r).toSize());
    QTransform view = place(m_now);
    const double still = m_spin.state() == QVariantAnimation::Running ? 1 - m_spin.currentValue().toDouble() : 0;
    if (still > 0) {
        const QPointF middle(m_size.width() / 2, m_size.height() / 2);
        QTransform spin;
        spin.translate(middle.x(), middle.y());
        spin.rotate(m_angle * still);
        spin.scale(std::lerp(1, m_mirror.width(), still), std::lerp(1, m_mirror.height(), still));
        spin.translate(-middle.x(), -middle.y());
        view = spin * view;
    }
    const QRect all = view.mapRect(QRectF(QPointF(), m_size)).toRect() & QRect(QPoint(), room);
    if (all.isEmpty())
        return {};
    // the smallest that has enough pixels
    const double scale = m_now.zoom;
    const QImage *level = &m_shown.levels.first();
    for (const QImage &one : m_shown.levels)
        if (one.width() >= m_shown.whole.width() * scale * 0.999)
            level = &one;
    const Recipe &recipe = m_shown.recipe;
    const QRect kept = recipe.pixels(m_shown.whole);
    const double sx = double(level->width()) / m_shown.whole.width(), sy = double(level->height()) / m_shown.whole.height();
    const QRectF source(kept.x() * sx, kept.y() * sy, kept.width() * sx, kept.height() * sy);
    const QTransform full = QTransform::fromScale(1 / source.width(), 1 / source.height()) * recipe.unit() * QTransform::fromScale(m_size.width(), m_size.height()) * view;
    const bool smooth = scale / sx < 3 || still > 0;

    const QRect corners(QPoint(), room);
    const qreal radius = m_radius * r;
    const bool round = radius > 0 && (all.contains(corners.topLeft()) || all.contains(corners.topRight()) || all.contains(corners.bottomLeft()) || all.contains(corners.bottomRight()));
    const bool see = level->hasAlphaChannel(), blend = still > 0 || round || (see && !m_board.isValid());
    QImage image(all.size(), blend || see ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    if (image.isNull())
        return {};

    const int threads = qBound(1, qMin(QThread::idealThreadCount(), all.height() / 64), 8);
    std::latch done(threads);
    uchar *bits = image.bits();
    const auto band = [&](int i) {
        const int top = all.height() * i / threads, bottom = all.height() * (i + 1) / threads;
        QImage part(bits + top * image.bytesPerLine(), all.width(), bottom - top, image.bytesPerLine(), image.format());
        part.fill(blend || see ? Qt::transparent : Qt::black);
        QPainter painter(&part);
        painter.translate(-all.x(), -all.y() - top);
        if (see && m_board.isValid()) {
            const int side = qRound(10 * r);
            painter.save();
            painter.setTransform(view * painter.transform());
            painter.setClipRect(QRectF(QPointF(), m_size));
            painter.resetTransform();
            painter.translate(-all.x(), -all.y() - top);
            for (int y = (all.y() + top) / side; y * side < all.y() + bottom; ++y)
                for (int x = all.x() / side; x * side < all.right() + 1; ++x)
                    painter.fillRect(x * side, y * side, side, side, (x + y) & 1 ? m_board : m_board.darker(112));
            painter.restore();
        }
        painter.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
        painter.setRenderHint(QPainter::Antialiasing, still > 0);
        painter.setTransform(full * painter.transform());
        painter.drawImage(QRectF(QPointF(), source.size()), *level, source);
        painter.end();
        done.count_down();
    };
    // a pool of its own: the common one may be busy with files
    static QThreadPool pool;
    for (int i = 1; i < threads; ++i)
        pool.start([&band, i] { band(i); });
    band(0);
    done.wait();
    if (round) {
        QPainterPath path;
        path.addRoundedRect(QRectF(corners), radius, radius);
        const int side = std::ceil(radius);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        painter.translate(-all.topLeft());
        QPainterPath square;
        square.addRect(corners);
        const QPainterPath out = square.subtracted(path);
        for (const QPoint &corner : {QPoint(0, 0), QPoint(room.width() - side, 0), QPoint(0, room.height() - side), QPoint(room.width() - side, room.height() - side)}) {
            painter.setClipRect(QRect(corner, QSize(side, side)));
            painter.fillPath(out, Qt::black);
        }
    }
    if (where)
        *where = all;
    return image;
}

void Canvas::updatePolish()
{
    m_where = {};
    m_frame = draw(&m_where);
}

QSGNode *Canvas::updatePaintNode(QSGNode *root, UpdatePaintNodeData *)
{
    // the last image goes away over the new one
    const double left = m_old.isNull() || m_blend.state() != QVariantAnimation::Running ? 0 : 1 - m_blend.currentValue().toDouble();
    if (!root) {
        root = new QSGNode;
        for (int i = 0; i < 2; ++i) {
            auto fade = new QSGOpacityNode;
            root->appendChildNode(fade);
        }
    }
    const double r = ratio();
    const auto set = [&](QSGNode *holder, const QImage &image, const QRect &where, double opacity) {
        auto fade = static_cast<QSGOpacityNode *>(holder);
        auto node = static_cast<QSGImageNode *>(fade->firstChild());
        if (image.isNull() || opacity <= 0) {
            delete node;
            return;
        }
        const bool fresh = !node;
        if (fresh) {
            node = window()->createImageNode();
            node->setOwnsTexture(true);
        }
        node->setTexture(window()->createTextureFromImage(image, image.hasAlphaChannel() ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::TextureIsOpaque));
        node->setFiltering(QSGTexture::Nearest);
        node->setRect(QRectF(QPointF(where.topLeft()) / r, QSizeF(where.size()) / r));
        node->setSourceRect(QRectF(QPointF(), QSizeF(image.size())));
        if (fresh) // only with a texture: without a GPU, Qt draws it as soon as it is there
            fade->appendChildNode(node);
        fade->setOpacity(opacity);
    };
    set(root->firstChild(), m_frame, m_where, 1);
    set(root->lastChild(), m_old, m_oldWhere, left);
    return root;
}
