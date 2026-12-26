#include "backgroundeditor.h"
#include "fluent/fluent.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QMouseEvent>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {
constexpr double kFrameW = 1600.0;
constexpr double kFrameH = 900.0;

// Fraction of the image visible when zoom = 1 (cover fit) for the 16:9 frame.
QPointF coverFraction(const QImage &photo)
{
    if (photo.isNull()) return QPointF(1.0, 1.0);
    const double ia = double(photo.width()) / double(photo.height());
    const double fa = kFrameW / kFrameH;
    if (ia > fa) return QPointF(fa / ia, 1.0);
    return QPointF(1.0, ia / fa);
}
} // namespace

CropCanvas::CropCanvas(const QImage &photo, QWidget *parent)
    : QWidget(parent), m_photo(photo)
{
    setMouseTracking(true);
    setMinimumSize(380, 214);
    setCursor(Qt::OpenHandCursor);
    if (m_photo.isNull()) {
        m_photo = QImage(1600, 900, QImage::Format_RGB32);
        m_photo.fill(QColor(28, 30, 34));
    }
    clampCenter();
}

void CropCanvas::setZoom(float zoom)
{
    m_zoom = std::clamp(zoom, 1.0f, 8.0f);
    clampCenter();
    emit zoomChanged(int(std::lround(m_zoom * 100.0f)));
    update();
}

void CropCanvas::setCenter(const QPointF &center)
{
    m_center = center;
    clampCenter();
    update();
}

void CropCanvas::reset()
{
    m_zoom = 1.0f;
    m_center = QPointF(0.5, 0.5);
    emit zoomChanged(100);
    update();
}

void CropCanvas::clampCenter()
{
    const QPointF vis = coverFraction(m_photo);
    const double halfX = vis.x() / (2.0 * m_zoom);
    const double halfY = vis.y() / (2.0 * m_zoom);
    m_center.setX(std::clamp(m_center.x(), halfX, 1.0 - halfX));
    m_center.setY(std::clamp(m_center.y(), halfY, 1.0 - halfY));
}

QRectF CropCanvas::frameRect() const
{
    const double scale = std::min(width() / kFrameW, height() / kFrameH);
    const double w = kFrameW * scale;
    const double h = kFrameH * scale;
    return QRectF((width() - w) / 2.0, (height() - h) / 2.0, w, h);
}

QRectF CropCanvas::imageRect() const
{
    const QRectF frame = frameRect();
    const QPointF vis = coverFraction(m_photo);
    const double visW = vis.x() / m_zoom;
    const double visH = vis.y() / m_zoom;
    const double w = frame.width() / visW;
    const double h = frame.height() / visH;
    const double x = frame.center().x() - m_center.x() * w;
    const double y = frame.center().y() - m_center.y() * h;
    return QRectF(x, y, w, h);
}

void CropCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF frame = frameRect();

    p.save();
    p.setClipRect(frame);
    const QRectF target = imageRect();
    p.drawImage(target, m_photo);
    p.restore();

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 70), 1));
    p.drawRect(frame);
}

void CropCanvas::mousePressEvent(QMouseEvent *event)
{
    m_dragFrom = event->position();
    m_dragCenter = m_center;
    m_dragging = true;
    setCursor(Qt::ClosedHandCursor);
}

void CropCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging) return;
    const QRectF frame = frameRect();
    const QPointF delta = event->position() - m_dragFrom;
    const QPointF moved(m_dragCenter.x() - delta.x() / frame.width(),
                        m_dragCenter.y() - delta.y() / frame.height());
    setCenter(moved);
}

void CropCanvas::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void CropCanvas::wheelEvent(QWheelEvent *event)
{
    const double step = event->angleDelta().y() > 0 ? 1.12 : 1.0 / 1.12;
    setZoom(float(m_zoom * step));
    event->accept();
}

BackgroundEditor::BackgroundEditor(const QImage &photo, float zoom,
                                   const QPointF &center, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Background picture"));
    setWindowState(Qt::WindowMaximized);

    auto *sheet = new QVBoxLayout(this);
    sheet->setContentsMargins(22, 18, 22, 18);
    sheet->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("Background picture"), this);
    title->setStyleSheet(QStringLiteral("font-size:20px;font-weight:600;color:#EDEDED;"));
    auto *sub = new QLabel(QStringLiteral("Drag the photo to place it, scroll or use the slider to zoom."), this);
    sub->setStyleSheet(QStringLiteral("color:#B4B4B4;"));
    sheet->addWidget(title);
    sheet->addWidget(sub);

    m_canvas = new CropCanvas(photo, this);
    m_canvas->setMinimumSize(480, 270);
    m_canvas->setZoom(zoom);
    m_canvas->setCenter(center);
    sheet->addWidget(m_canvas, 1);

    auto *controls = new QHBoxLayout;
    controls->setSpacing(10);
    auto *zoomLabel = new QLabel(QStringLiteral("Zoom"), this);
    zoomLabel->setStyleSheet(QStringLiteral("color:#B4B4B4;"));
    auto *slider = new QSlider(Qt::Horizontal, this);
    slider->setRange(100, 800);
    slider->setValue(int(std::lround(zoom * 100.0f)));
    slider->setFixedWidth(300);
    auto *percent = new QLabel(QStringLiteral("%1%").arg(slider->value()), this);
    percent->setFixedWidth(52);
    percent->setStyleSheet(QStringLiteral("color:#EDEDED;"));
    connect(slider, &QSlider::valueChanged, this, [this, percent](int value) {
        percent->setText(QStringLiteral("%1%").arg(value));
        m_canvas->setZoom(float(value) / 100.0f);
    });
    connect(m_canvas, &CropCanvas::zoomChanged, this, [slider, percent](int pct) {
        QSignalBlocker block(slider);
        slider->setValue(pct);
        percent->setText(QStringLiteral("%1%").arg(pct));
    });
    auto *fit = new QPushButton(QStringLiteral("Fit"), this);
    fit->setStyleSheet(QStringLiteral(
        "QPushButton{background:#3A3A3A;color:#EDEDED;border:1px solid #555555;"
        "padding:6px 14px;border-radius:4px;}"));
    connect(fit, &QPushButton::clicked, this, [this]() { m_canvas->reset(); });
    controls->addWidget(zoomLabel);
    controls->addWidget(slider);
    controls->addWidget(percent);
    controls->addWidget(fit);
    controls->addStretch(1);
    sheet->addLayout(controls);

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
    sheet->addLayout(buttons);

    setStyleSheet(QStringLiteral("QDialog,QWidget{background:#242424;color:#EDEDED;}"));

    new QShortcut(QKeySequence(Qt::Key_Escape), this, SLOT(reject()));
}

float BackgroundEditor::zoom() const
{
    return m_canvas ? m_canvas->zoom() : 1.0f;
}

QPointF BackgroundEditor::center() const
{
    return m_canvas ? m_canvas->center() : QPointF(0.5, 0.5);
}
