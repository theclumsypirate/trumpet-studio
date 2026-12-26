#pragma once

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QWidget>

class QMouseEvent;
class QPaintEvent;
class QWheelEvent;

// Preview of the photo cropped to a fixed 16:9 frame. Drag to place the
// picture, scroll or use the slider to zoom. The centre is the point of the
// image (0..1) that sits in the middle of the frame, so it maps straight to
// the shader that draws the backdrop behind the trumpet.
class CropCanvas : public QWidget {
    Q_OBJECT
public:
    explicit CropCanvas(const QImage &photo, QWidget *parent = nullptr);

    float zoom() const { return m_zoom; }
    QPointF center() const { return m_center; }
    void setZoom(float zoom);
    void setCenter(const QPointF &center);
    void reset();

signals:
    void zoomChanged(int percent);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void clampCenter();
    QRectF frameRect() const;
    QRectF imageRect() const;

    QImage m_photo;
    float m_zoom = 1.0f;
    QPointF m_center{0.5, 0.5};
    QPointF m_dragFrom;
    QPointF m_dragCenter;
    bool m_dragging = false;
};

// Dialog for choosing how the background photo is framed behind the trumpet.
class BackgroundEditor : public QDialog {
    Q_OBJECT
public:
    BackgroundEditor(const QImage &photo, float zoom, const QPointF &center,
                     QWidget *parent = nullptr);

    float zoom() const;
    QPointF center() const;

private:
    CropCanvas *m_canvas = nullptr;
};