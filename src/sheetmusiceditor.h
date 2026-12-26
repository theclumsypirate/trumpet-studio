#pragma once

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QString>
#include <QWidget>

#include "sheetmusic.h"

class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;
class GlView;

// Interactive preview of the scrolling sheet music. Drag to move it, scroll
// to zoom, double-click to reset. The offsets are fractions of the frame size,
// matching SheetMusicRenderer::setOffset.
class SheetPreviewCanvas : public QWidget {
    Q_OBJECT
public:
    explicit SheetPreviewCanvas(const SheetSong &song, QWidget *parent = nullptr);

    float offsetX() const { return m_offsetX; }
    float offsetY() const { return m_offsetY; }
    float zoom() const { return m_zoom; }
    QString theme() const { return m_theme; }

    void setOffset(float x, float y);
    void setZoom(float zoom);
    void setTheme(const QString &theme);
    void setNoteNotation(bool international);
    void setNoteNameStyle(int style);
    void setOverlay(SheetOverlay overlay);
    void reset();

signals:
    void zoomChanged(int percent);
    void offsetChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    QRectF frameRect() const;

    SheetSong m_song;
    SheetMusicRenderer m_renderer;
    float m_offsetX = 0.0f;
    float m_offsetY = 0.0f;
    float m_zoom = 1.0f;
    QString m_theme = QStringLiteral("royal-purple");
    double m_time = 3.0;
    SheetOverlay m_overlay = SheetOverlay::None;
    QPointF m_dragFrom;
    float m_dragOffsetX = 0.0f;
    float m_dragOffsetY = 0.0f;
    bool m_dragging = false;
};

// Dialog for arranging the sheet-music background (position, zoom, theme).
class SheetMusicEditor : public QDialog {
    Q_OBJECT
public:
    SheetMusicEditor(const SheetSong &song, float offsetX, float offsetY,
                     float zoom, const QString &theme, bool international = false,
                     SheetOverlay overlay = SheetOverlay::None,
                     QWidget *parent = nullptr,
                     const QImage &backdrop = QImage(),
                     float backdropZoom = 1.0f,
                     const QPointF &backdropCenter = QPointF(0.5, 0.5),
                     int nameStyle = 0,
                     float modelOffsetX = 0.0f, float modelOffsetY = 0.0f,
                     bool showNoteNames = true);

    float offsetX() const;
    float offsetY() const;
    float zoom() const;
    QString theme() const;
    float modelOffsetX() const;
    float modelOffsetY() const;
    bool showNoteNames() const;

private:
    GlView *m_preview = nullptr;
    bool m_showNoteNames = true;
};
