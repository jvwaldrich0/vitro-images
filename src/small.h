// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "viewer.h"

#include <QPointer>
#include <QQuickPaintedItem>

// The small picture of a file, with round corners.
class Small : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Viewer *viewer MEMBER m_viewer NOTIFY changed REQUIRED)
    Q_PROPERTY(QString path MEMBER m_path NOTIFY changed)
    Q_PROPERTY(qint64 modified MEMBER m_modified NOTIFY changed)
    Q_PROPERTY(qreal radius MEMBER m_radius NOTIFY changed)
    Q_PROPERTY(bool whole MEMBER m_whole NOTIFY changed) // all of it, else it fills the item
    Q_PROPERTY(bool there READ there NOTIFY answered)
    Q_PROPERTY(bool broken READ broken NOTIFY answered)
    Q_PROPERTY(QRectF area READ area NOTIFY answered) // of the picture in the item

public:
    explicit Small(QQuickItem *parent = nullptr);
    ~Small() override;
    void paint(QPainter *painter) override;
    bool there() const { return !m_image.isNull(); }
    bool broken() const { return m_broken; }
    QRectF area() const;

Q_SIGNALS:
    void changed();
    void answered();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF &now, const QRectF &was) override;

private:
    void ask();

    QPointer<Viewer> m_viewer;
    QString m_path, m_asked;
    qint64 m_modified = 0;
    qreal m_radius = 8;
    bool m_whole = false, m_broken = false;
    quint64 m_job = 0;
    QImage m_image;
};
