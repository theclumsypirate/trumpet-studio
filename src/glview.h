#pragma once

#include <QImage>
#include <QMatrix4x4>
#include <QPointF>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLWidget>
#include <QPoint>
#include <QString>
#include <QVector3D>
#include <QVector4D>
#include <QVector>

#include <memory>
#include <vector>

#include "sheetmusic.h"

class QMouseEvent;
class QPushButton;
class QResizeEvent;
class QTimer;
class QWheelEvent;

// Small GLB viewer. The trumpet export bakes every node transform, so the
// loader only has to read mesh primitives and their material colours.
class GlView : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    explicit GlView(QWidget *parent = nullptr);
    ~GlView() override;

    bool load(const QString &path);
    void setValves(const int pressed[3]);
    void setBrightness(float brightness);
    // 0 matte .. 1 mirror-like; adds reflections to the GLB trumpet body.
    void setGloss(float gloss);
    float gloss() const { return m_gloss; }
    // Material on the top face of the piston finger buttons:
    // 0 gold (original), 1 emerald, 2 green marble, 3 black marble,
    // 4 white marble, 5 ruby, 6 sapphire.
    void setButtonMaterial(int material);
    int buttonMaterial() const { return m_buttonMaterial; }
    // Photo drawn behind the trumpet. Empty image disables the backdrop.
    void setBackdrop(const QImage &image, float zoom = 1.0f,
                     const QPointF &center = QPointF(0.5, 0.5));

    // Scrolling sheet-music background (ported from piano-viz). When enabled
    // it replaces the chosen photo backdrop until switched off again.
    void setSheetMusicEnabled(bool on);
    bool sheetMusicEnabled() const { return m_sheetMusic; }
    void setSheetSong(const SheetSong &song);
    void setSheetTime(double seconds);
    void setSheetTheme(const QString &theme);
    QString sheetTheme() const { return m_sheetTheme; }
    void setSheetOffset(float xFraction, float yFraction);
    float sheetOffsetX() const { return m_sheetOffsetX; }
    float sheetOffsetY() const { return m_sheetOffsetY; }
    void setSheetZoom(float zoom);
    float sheetZoom() const { return m_sheetZoom; }
    void zoomSheetIn();
    void zoomSheetOut();
    void setSheetOverlay(SheetOverlay mode);
    SheetOverlay sheetOverlay() const { return m_sheetOverlay; }
    void setNoteNotation(bool international);
    void setSheetNameStyle(int style);
    void setSheetNoteNamesVisible(bool on);
    int sheetNameStyle() const { return m_sheetNameStyle; }
    void setTrumpetVisible(bool visible);
    bool trumpetVisible() const { return m_trumpetVisible; }
    void setModelOffset(float x, float y);
    float modelOffsetX() const { return m_modelOffsetX; }
    float modelOffsetY() const { return m_modelOffsetY; }
    void setModelDragMode(bool on);
    bool modelDragMode() const { return m_modelDragMode; }
    bool sheetNoteNamesVisible() const { return m_sheetRenderer.showNoteNames(); }
    void resetModelOffset();
    // Arrange mode: drag moves the sheet music, wheel zooms the sheet,
    // double-click resets it, while the trumpet stays fixed in place.
    void setSheetArrangeMode(bool on);
    bool sheetArrangeMode() const { return m_sheetArrangeMode; }
    void resetSheetArrangement();

    // Current camera and stage, so the video export can reuse the exact view
    // (angle, zoom, brightness, background and crop) that is on screen.
    float yaw() const { return m_yaw; }
    float pitch() const { return m_pitch; }
    float distance() const { return m_distance; }
    float radius() const { return m_radius; }
    float brightness() const { return m_brightness; }
    QImage backdropImage() const { return m_backdropImage; }
    float backdropZoom() const { return m_backdropZoom; }
    QPointF backdropCenter() const { return m_backdropCenter; }

signals:
    void arrangeSheetRequested();
    void fullScreenRequested();
    void sheetOffsetChangedByUser(float x, float y);
    void sheetZoomChangedByUser(float zoom);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct Part {
        QVector<float> cpuVertices;
        QVector<quint32> cpuIndices;
        QOpenGLBuffer vertices{QOpenGLBuffer::VertexBuffer};
        QOpenGLBuffer indices{QOpenGLBuffer::IndexBuffer};
        int indexCount = 0;
        QVector4D color{0.72f, 0.75f, 0.80f, 1.0f};
        int valve = 0; // 1..3 for moving stems/buttons, 0 for fixed tubing
        // Which texture this part uses: 0 = gold body, 1 = finger button,
        // 2 = piston stem (silver-plated).
        int textureIndex = 0;
        // Top face of a piston finger button (gets the gemstone material).
        bool topFace = false;
    };

    void frameModel();
    void animate();
    void zoomBy(float factor);
    void placeOverlayButtons();

    std::vector<std::unique_ptr<Part>> m_parts;
    QOpenGLShaderProgram m_program;
    QOpenGLShaderProgram m_backdropProgram;
    QOpenGLBuffer m_backdropQuad{QOpenGLBuffer::VertexBuffer};
    QOpenGLTexture *m_backdropTexture = nullptr;
    QImage m_backdropImage;
    float m_backdropZoom = 1.0f;
    QPointF m_backdropCenter{0.5, 0.5};
    SheetMusicRenderer m_sheetRenderer;
    bool m_sheetMusic = false;
    QString m_sheetTheme = QStringLiteral("royal-purple");
    double m_sheetTime = 0.0;
    float m_sheetOffsetX = 0.0f;
    float m_sheetOffsetY = 0.0f;
    float m_sheetZoom = 1.0f;
    SheetOverlay m_sheetOverlay = SheetOverlay::None;
    int m_sheetNameStyle = 0;
    QOpenGLTexture *m_sheetTexture = nullptr;
    int m_sheetW = 0;
    int m_sheetH = 0;
    QOpenGLTexture *m_texture = nullptr;
    QOpenGLTexture *m_valveTexture = nullptr;
    QOpenGLTexture *m_buttonTexture = nullptr;
    QOpenGLTexture *m_pistonTexture = nullptr;
    QOpenGLTexture *m_mouthpieceTexture = nullptr;
    QOpenGLTexture *m_gemAlbedo = nullptr;
    QOpenGLTexture *m_gemRough = nullptr;
    QOpenGLTexture *m_envTexture = nullptr;
    QTimer *m_timer = nullptr;
    int m_posLoc = -1;
    int m_normalLoc = -1;
    int m_projectionLoc = -1;
    int m_modelViewLoc = -1;
    int m_textureLoc = -1;
    int m_brightnessLoc = -1;
    int m_glossLoc = -1;
    int m_gemLoc = -1;
    int m_gemTexLoc = -1;
    int m_gemRoughLoc = -1;
    int m_envMapLoc = -1;
    int m_hasEnvLoc = -1;
    int m_bdPosLoc = -1;
    int m_bdImageLoc = -1;
    int m_bdCenterLoc = -1;
    int m_bdZoomLoc = -1;
    int m_bdImageAspectLoc = -1;
    int m_bdViewAspectLoc = -1;
    QVector3D m_center;
    float m_scale = 1.0f;
    float m_radius = 2.5f;
    float m_brightness = 1.0f;
    float m_gloss = 0.65f;
    int m_buttonMaterial = 1;
    int m_pressed[3] = {0, 0, 0};
    float m_travel[3] = {0.0f, 0.0f, 0.0f};
    QPoint m_lastMouse;
    float m_yaw = 22.0f;
    float m_pitch = 18.0f;
    float m_distance = 8.0f;
    QPushButton *m_zoomInButton = nullptr;
    QPushButton *m_zoomOutButton = nullptr;
    QPushButton *m_sheetButton = nullptr;
    QPushButton *m_fullscreenButton = nullptr;
    bool m_trumpetVisible = true;
    bool m_sheetArrangeMode = false;
    float m_modelOffsetX = 0.0f;
    float m_modelOffsetY = 0.0f;
    bool m_modelDragging = false;
    QPointF m_modelDragFrom;
    float m_modelDragOffsetX = 0.0f;
    float m_modelDragOffsetY = 0.0f;
    bool m_modelDragMode = false;
    bool m_sheetDragging = false;
    QPointF m_sheetDragFrom;
    float m_sheetDragOffsetX = 0.0f;
    float m_sheetDragOffsetY = 0.0f;
};
