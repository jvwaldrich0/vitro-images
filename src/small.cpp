// SPDX-License-Identifier: GPL-3.0-or-later
#include "small.h"

#include <QCache>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

static QCache<QString, QImage> &kept() // the last ones that were seen, by their size in kB
{
    static QCache<QString, QImage> cache(24 << 10);
    return cache;
}

Small::Small(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &Small::changed, this, &Small::ask);
}

Small::~Small()
{
    if (m_viewer && m_job)
        m_viewer->pool()->cancel(m_job);
}

void Small::componentComplete()
{
    QQuickPaintedItem::componentComplete();
    ask();
}

void Small::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickPaintedItem::geometryChange(now, was);
    ask();
    Q_EMIT answered();
}

void Small::ask()
{
    update();
    if (!isComponentComplete() || !m_viewer || m_path.isEmpty() || width() < 1)
        return;
    const int side = qMax(width(), height()) * (window() ? window()->effectiveDevicePixelRatio() : 1) > 256 ? 512 : 256;
    const QString key = m_path + u'?' + QString::number(m_modified) + u'?' + QString::number(side);
    if (key == m_asked)
        return;
    const bool other = !m_asked.startsWith(m_path + u'?');
    m_asked = key;
    if (m_job)
        m_viewer->pool()->cancel(m_job);
    m_job = 0;
    m_broken = false;
    if (other)
        m_image = {};
    if (const QImage *image = kept().object(key)) {
        m_image = *image;
        Q_EMIT answered();
        return;
    }
    Q_EMIT answered();
    static const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u"/thumbnails"_s;
    m_job = m_viewer->pool()->ask({{u"op"_s, u"thumb"_s}, {u"path"_s, m_path}, {u"side"_s, side}, {u"cache"_s, cache}}, Pool::Someday, [this, key](const QVariantMap &, const QList<QImage> &levels) {
        m_job = 0;
        m_image = levels.value(0).copy(); // small: the memory of the other process isn't kept for it
        m_broken = m_image.isNull();
        if (!m_broken)
            kept().insert(key, new QImage(m_image), m_image.sizeInBytes() >> 10);
        update();
        Q_EMIT answered();
    });
}

QRectF Small::area() const
{
    const QRectF all(0, 0, width(), height());
    if (!m_whole || m_image.isNull())
        return all;
    const QSizeF real = QSizeF(m_image.size()) / (window() ? window()->effectiveDevicePixelRatio() : 1);
    const QSizeF size = real.width() <= width() && real.height() <= height() ? real : real.scaled(all.size(), Qt::KeepAspectRatio);
    return QRectF(QPointF(std::round((width() - size.width()) / 2), std::round((height() - size.height()) / 2)), size);
}

void Small::paint(QPainter *painter)
{
    if (m_image.isNull())
        return;
    const QRectF to = area();
    const double scale = m_whole ? to.width() / m_image.width() : qMax(to.width() / m_image.width(), to.height() / m_image.height());
    // the exact size first, then a brush, which has smooth edges
    const double r = window() ? window()->effectiveDevicePixelRatio() : 1;
    const QSize real = (QSizeF(m_image.size()) * scale * r).toSize().expandedTo(QSize(1, 1));
    QImage image = m_image.scaled(real, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QBrush brush(image);
    QTransform place = QTransform::fromScale(1 / r, 1 / r);
    place *= QTransform::fromTranslate(to.center().x() - real.width() / r / 2, to.center().y() - real.height() / r / 2);
    brush.setTransform(place);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(brush);
    painter->drawRoundedRect(to, m_radius, m_radius);
}
