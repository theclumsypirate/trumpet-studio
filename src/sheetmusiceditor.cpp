#include "sheetmusiceditor.h"
#include "glview.h"

#include <QCheckBox>
#include <QComboBox>
#include <QIcon>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#ifndef ASSET_DIR
#define ASSET_DIR "."
#endif

namespace {
constexpr double kFrameW = 1600.0;
constexpr double kFrameH = 900.0;
constexpr int kPreviewW = 640;
constexpr int kPreviewH = 360;
} // namespace

SheetPreviewCanvas::SheetPreviewCanvas(const SheetSong &song, QWidget *parent)
    : QWidget(parent), m_song(song)
{
    setMouseTracking(true);
    setMinimumSize(480, 270);
    setCursor(Qt::OpenHandCursor);
    m_renderer.setSong(m_song);
    m_renderer.setTheme(m_theme);
    // Short default pieces (the Do..Do scale) need an earlier preview time
    // so the whole bar is still visible.
    m_time = std::min(3.0, std::max(0.6, m_song.duration * 0.45));
}

void SheetPreviewCanvas::setOffset(float x, float y)
{
    m_offsetX = std::clamp(x, -1.0f, 1.0f);
    m_offsetY = std::clamp(y, -1.0f, 1.0f);
    emit offsetChanged();
    update();
}

void SheetPreviewCanvas::setZoom(float zoom)
{
    m_zoom = std::clamp(zoom, 0.4f, 2.5f);
    emit zoomChanged(int(std::lround(m_zoom * 100.0f)));
    update();
}

void SheetPreviewCanvas::setTheme(const QString &theme)
{
    m_theme = theme;
    m_renderer.setTheme(theme);
    update();
}

void SheetPreviewCanvas::setNoteNotation(bool international)
{
    m_renderer.setNoteNotation(international);
    update();
}

void SheetPreviewCanvas::setNoteNameStyle(int style)
{
    m_renderer.setNoteNameStyle(style);
    update();
}

void SheetPreviewCanvas::setOverlay(SheetOverlay overlay)
{
    m_overlay = overlay;
    m_renderer.setOverlay(overlay);
    update();
}

void SheetPreviewCanvas::reset()
{
    m_offsetX = 0.0f;
    m_offsetY = 0.0f;
    m_zoom = 1.0f;
    emit zoomChanged(100);
    emit offsetChanged();
    update();
}

QRectF SheetPreviewCanvas::frameRect() const
{
    const double scale = std::min(width() / kFrameW, height() / kFrameH);
    const double w = kFrameW * scale;
    const double h = kFrameH * scale;
    return QRectF((width() - w) / 2.0, (height() - h) / 2.0, w, h);
}

void SheetPreviewCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    // The preview uses a plain backdrop that keeps transparent overlays
    // readable (light for black ink, dark for white ink).
    QColor previewBg(18, 18, 20);
    if (m_overlay == SheetOverlay::WhitePaper) previewBg = QColor(245, 245, 245);
    else if (m_overlay == SheetOverlay::BlackNotes) previewBg = QColor(205, 208, 214);
    p.fillRect(rect(), previewBg);

    const QRectF frame = frameRect();
    m_renderer.setGeometry(kPreviewW, kPreviewH, m_zoom);
    m_renderer.setOffset(m_offsetX, m_offsetY);
    const QImage image = m_renderer.render(m_time);
    p.drawImage(frame, image);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 70), 1));
    p.drawRect(frame);
}

void SheetPreviewCanvas::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    m_dragFrom = event->position();
    m_dragOffsetX = m_offsetX;
    m_dragOffsetY = m_offsetY;
    m_dragging = true;
    setCursor(Qt::ClosedHandCursor);
}

void SheetPreviewCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging) return;
    const QRectF frame = frameRect();
    const QPointF delta = event->position() - m_dragFrom;
    setOffset(m_dragOffsetX + float(delta.x() / std::max(1.0, frame.width())),
              m_dragOffsetY + float(delta.y() / std::max(1.0, frame.height())));
}

void SheetPreviewCanvas::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void SheetPreviewCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) reset();
}

void SheetPreviewCanvas::wheelEvent(QWheelEvent *event)
{
    const double step = event->angleDelta().y() > 0 ? 1.1 : 1.0 / 1.1;
    setZoom(float(m_zoom * step));
    event->accept();
}

SheetMusicEditor::SheetMusicEditor(const SheetSong &song, float offsetX,
                                   float offsetY, float zoom,
                                   const QString &theme, bool international,
                                   SheetOverlay overlay, QWidget *parent,
                                   const QImage &backdrop, float backdropZoom,
                                   const QPointF &backdropCenter, int nameStyle,
                                   float modelOffsetX, float modelOffsetY,
                                   bool showNoteNames)
    : QDialog(parent)
{
    m_showNoteNames = showNoteNames;
    setWindowTitle(QStringLiteral("Arrange sheet music"));
    setWindowState(Qt::WindowMaximized);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("Arrange sheet music"), this);
    title->setStyleSheet(QStringLiteral("font-size:20px;font-weight:600;color:#EDEDED;"));
    auto *sub = new QLabel(
        QStringLiteral("Drag the sheet music to move it, scroll to zoom, double-click to reset."),
        this);
    sub->setStyleSheet(QStringLiteral("color:#B4B4B4;"));
    layout->addWidget(title);
    layout->addWidget(sub);

    // Live preview of the actual stage: background photo + sheet music + the
    // 3D trumpet, so the arrangement can be judged in context.
    m_preview = new GlView(this);
    m_preview->setMinimumSize(480, 270);
    m_preview->load(QStringLiteral(ASSET_DIR "/trumpet.glb"));
    if (!backdrop.isNull())
        m_preview->setBackdrop(backdrop, backdropZoom, backdropCenter);
    m_preview->setSheetSong(song);
    m_preview->setSheetTime(std::min(3.0, std::max(0.6, song.duration * 0.45)));
    m_preview->setSheetTheme(theme);
    m_preview->setSheetOffset(offsetX, offsetY);
    m_preview->setSheetZoom(zoom);
    m_preview->setSheetOverlay(overlay);
    m_preview->setNoteNotation(international);
    m_preview->setSheetNameStyle(nameStyle);
    m_preview->setModelOffset(modelOffsetX, modelOffsetY);
    m_preview->setSheetMusicEnabled(true);
    m_preview->setSheetArrangeMode(true);
    layout->addWidget(m_preview, 1);

    auto *controls = new QHBoxLayout;
    controls->setSpacing(10);
    auto *themeLabel = new QLabel(QStringLiteral("Theme"), this);
    themeLabel->setStyleSheet(QStringLiteral("color:#B4B4B4;"));
    auto *themeBox = new QComboBox(this);
    const QStringList themes = SheetMusicRenderer::themeNames();
    for (const QString &id : themes)
        themeBox->addItem(SheetMusicRenderer::themeLabel(id), id);
    const int themeIndex = themeBox->findData(theme);
    if (themeIndex >= 0) themeBox->setCurrentIndex(themeIndex);
    connect(themeBox, &QComboBox::currentIndexChanged, this, [this, themeBox](int index) {
        m_preview->setSheetTheme(themeBox->itemData(index).toString());
    });
    auto *zoomValue = new QLabel(QStringLiteral("%1%").arg(int(std::lround(zoom * 100.0f))), this);
    zoomValue->setFixedWidth(52);
    zoomValue->setStyleSheet(QStringLiteral("color:#EDEDED;"));
    connect(m_preview, &GlView::sheetZoomChangedByUser, this, [zoomValue](float z) {
        zoomValue->setText(QStringLiteral("%1%").arg(int(std::lround(z * 100.0f))));
    });
    auto *showTrumpet = new QPushButton(QStringLiteral("Show trumpet"), this);
    showTrumpet->setCheckable(true);
    showTrumpet->setChecked(true);
    showTrumpet->setToolTip(QStringLiteral(
        "Show the 3D trumpet over the sheet music while arranging"));
    showTrumpet->setStyleSheet(QStringLiteral(
        "QPushButton{background:#3A3A3A;color:#EDEDED;border:1px solid #555555;"
        "padding:6px 14px;border-radius:4px;}"
        "QPushButton:checked{background:#425A46;border-color:#7A9A7E;}"));
    connect(showTrumpet, &QPushButton::toggled, this, [this](bool on) {
        m_preview->setTrumpetVisible(on);
    });
    auto *reset = new QPushButton(QStringLiteral("Reset"), this);
    reset->setStyleSheet(QStringLiteral(
        "QPushButton{background:#3A3A3A;color:#EDEDED;border:1px solid #555555;"
        "padding:6px 14px;border-radius:4px;}"));
    connect(reset, &QPushButton::clicked, m_preview, &GlView::resetSheetArrangement);
    controls->addWidget(themeLabel);
    controls->addWidget(themeBox);
    // Zoom out (-) / zoom in (+) buttons, next to the theme.
    auto *zoomOutButton = new QPushButton();
    auto *zoomInButton = new QPushButton();
    const QIcon zoomOutIcon(QStringLiteral(ASSET_DIR "/zoom_out.svg"));
    const QIcon zoomInIcon(QStringLiteral(ASSET_DIR "/zoom_in.svg"));
    if (!zoomOutIcon.isNull()) {
        zoomOutButton->setIcon(zoomOutIcon);
        zoomOutButton->setIconSize(QSize(22, 22));
    }
    if (!zoomInIcon.isNull()) {
        zoomInButton->setIcon(zoomInIcon);
        zoomInButton->setIconSize(QSize(22, 22));
    }
    connect(zoomOutButton, &QPushButton::clicked, m_preview, &GlView::zoomSheetOut);
    connect(zoomInButton, &QPushButton::clicked, m_preview, &GlView::zoomSheetIn);
    controls->addWidget(zoomOutButton);
    controls->addWidget(zoomInButton);
    controls->addSpacing(16);
    controls->addWidget(new QLabel(QStringLiteral("Zoom"), this));
    controls->addWidget(zoomValue);
    controls->addSpacing(16);
    controls->addWidget(showTrumpet);
    // Move trumpet button: when checked, left-drag moves the trumpet
    // model instead of the sheet music.
    auto *moveTrumpet = new QPushButton();
    moveTrumpet->setChecked(m_preview->modelDragMode());
    moveTrumpet->setToolTip(QStringLiteral(
        "Drag moves the trumpet model instead of the sheet music."));
    const QIcon moveIcon(QStringLiteral(ASSET_DIR "/trumpet_icon.svg"));
    if (!moveIcon.isNull()) {
        moveTrumpet->setIcon(moveIcon);
        moveTrumpet->setIconSize(QSize(22, 22));
    } else {
        moveTrumpet->setText(QStringLiteral("\u25C8"));
    }
    moveTrumpet->setCheckable(true);
    connect(moveTrumpet, &QPushButton::clicked, this, [this](bool on) {
        m_preview->setModelDragMode(on);
    });
    controls->addWidget(moveTrumpet);
    // Toggle: show/hide the solfege note names under the score.
    auto *showNames = new QCheckBox(QStringLiteral("Show solfege notes"), this);
    showNames->setChecked(m_showNoteNames);
    connect(showNames, &QCheckBox::toggled, this, [this](bool on) {
        m_showNoteNames = on;
        m_preview->setSheetNoteNamesVisible(on);
    });
    controls->addWidget(showNames);
    controls->addStretch(1);
    controls->addWidget(reset);
    layout->addLayout(controls);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    buttons->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    auto *save = new QPushButton(QStringLiteral("Save"), this);
    const QString buttonStyle = QStringLiteral(
        "QPushButton{background:%1;color:#EDEDED;border:1px solid #555555;"
        "padding:8px 20px;border-radius:4px;}");
    cancel->setStyleSheet(buttonStyle.arg(QStringLiteral("#3A3A3A")));
    save->setStyleSheet(buttonStyle.arg(QStringLiteral("#5A5A5A")));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    setStyleSheet(QStringLiteral("QDialog,QWidget{background:#242424;color:#EDEDED;}"
                                 "QLabel{color:#B4B4B4;}"
                                 "QComboBox{background:#2E2E2E;color:#EDEDED;"
                                 "border:1px solid #444444;padding:4px 8px;}"));

    new QShortcut(QKeySequence(Qt::Key_Escape), this, SLOT(reject()));
}

float SheetMusicEditor::offsetX() const
{
    return m_preview ? m_preview->sheetOffsetX() : 0.0f;
}

float SheetMusicEditor::offsetY() const
{
    return m_preview ? m_preview->sheetOffsetY() : 0.0f;
}

float SheetMusicEditor::zoom() const
{
    return m_preview ? m_preview->sheetZoom() : 1.0f;
}

QString SheetMusicEditor::theme() const
{
    return m_preview ? m_preview->sheetTheme() : QStringLiteral("royal-purple");
}

float SheetMusicEditor::modelOffsetX() const
{
    return m_preview ? m_preview->modelOffsetX() : 0.0f;
}

float SheetMusicEditor::modelOffsetY() const
{
    return m_preview ? m_preview->modelOffsetY() : 0.0f;
}

bool SheetMusicEditor::showNoteNames() const
{
    return m_showNoteNames;
}
