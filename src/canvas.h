// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "viewer.h"

#include <QQuickItem>
#include <QVariantAnimation>

// Draws the image, on the processor and in several threads: Plasma may have no GPU to draw with, and
// this way it is as smooth without one, at any size of the image.
class Canvas : public QQuickItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Easel) // QtQuick has a Canvas
    Q_PROPERTY(Viewer *viewer READ viewer WRITE setViewer NOTIFY viewerChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged) // where it is going to, 1 is a pixel for each pixel
    Q_PROPERTY(bool fitted READ fitted NOTIFY viewChanged)
    Q_PROPERTY(bool roomy READ roomy NOTIFY viewChanged) // there is more of it than is seen
    Q_PROPERTY(double least READ least NOTIFY viewChanged)
    Q_PROPERTY(double most READ most NOTIFY viewChanged)
    Q_PROPERTY(QRectF area READ area NOTIFY moved) // where the image is
    Q_PROPERTY(qreal radius MEMBER m_radius WRITE setRadius NOTIFY viewerChanged) // of the corners
    Q_PROPERTY(qreal margin MEMBER m_margin WRITE setMargin NOTIFY viewerChanged) // around it when it fits
    Q_PROPERTY(int pace MEMBER m_pace NOTIFY viewerChanged) // ms for a movement
    Q_PROPERTY(int fade MEMBER m_fade NOTIFY viewerChanged) // ms from one image to the next
    Q_PROPERTY(QColor board MEMBER m_board NOTIFY viewerChanged) // behind what is transparent

public:
    explicit Canvas(QQuickItem *parent = nullptr);
    Viewer *viewer() const { return m_viewer; }
    void setViewer(Viewer *viewer);
    void setRadius(qreal radius);
    void setMargin(qreal margin);
    double zoom() const { return m_to.zoom; }
    bool fitted() const { return m_fitted; }
    bool roomy() const;
    double least() const;
    double most() const;
    QRectF area() const;

    Q_INVOKABLE void fit();
    Q_INVOKABLE void zoomTo(double zoom, QPointF at = QPointF(-1, -1)); // what is there stays there
    Q_INVOKABLE void zoomNow(double zoom, QPointF at); // without the movement, for fingers
    Q_INVOKABLE void pan(qreal x, qreal y);
    Q_INVOKABLE void glide(qreal x, qreal y); // goes on a bit, at this speed in pixels per second

    // what is on the screen, for the tests
    QImage draw(QRect *where = nullptr) const;

Q_SIGNALS:
    void viewerChanged();
    void viewChanged();
    void moved();

protected:
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &was) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void updatePolish() override;

private:
    struct View {
        double zoom = 1; // pixels of the screen for each one of the image
        QPointF centre; // the point of the image in the middle
    };
    void take(); // other pixels
    void go(View to, int ms);
    View held(View view) const; // inside of the image
    View fitting() const;
    double ratio() const;
    void redraw();
    QTransform place(const View &view) const; // from the image as it is seen to the pixels of the screen

    Viewer *m_viewer = nullptr;
    Viewer::Shown m_shown;
    QString m_path;
    QSizeF m_size; // of the image as it is seen
    View m_from, m_now, m_to;
    bool m_fitted = true;
    qreal m_radius = 0, m_margin = 0;
    int m_pace = 200, m_fade = 0;
    QColor m_board;
    QVariantAnimation m_go, m_spin, m_blend;
    double m_angle = 0;
    QSizeF m_mirror{1, 1};
    QImage m_frame, m_old;
    QRect m_where, m_oldWhere;
};
