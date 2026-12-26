#include "pianokeyboard.h"
#include "fluent/fluent.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace {

bool isBlackKey(int midi)
{
    const int pc = ((midi % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

int rowForMidi(const std::vector<Fingering> &fingerings, int midi)
{
    for (size_t i = 0; i < fingerings.size(); ++i)
        if (fingerings[i].midi == midi) return int(i);
    const int pc = ((midi % 12) + 12) % 12;
    int best = -1;
    int bestDist = 1000;
    for (size_t i = 0; i < fingerings.size(); ++i) {
        if (((fingerings[i].midi % 12) + 12) % 12 != pc) continue;
        const int dist = std::abs(fingerings[i].midi - midi);
        if (dist < bestDist) { bestDist = dist; best = int(i); }
    }
    return best;
}

// Exact match only: keys without a matching fingering get no row, so a
// single key press does not light up several keys at once.
int exactRowForMidi(const std::vector<Fingering> &fingerings, int midi)
{
    for (size_t i = 0; i < fingerings.size(); ++i)
        if (fingerings[i].midi == midi) return int(i);
    return -1;
}

} // namespace

PianoKeyboard::PianoKeyboard(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void PianoKeyboard::setFingerings(const std::vector<Fingering> &fingerings)
{
    m_fingerings = fingerings;
    rebuild();
    update();
}

void PianoKeyboard::setActiveRow(int row)
{
    if (m_activeRow == row) return;
    m_activeRow = row;
    update();
}

void PianoKeyboard::rebuild()
{
    m_keys.clear();
    if (m_fingerings.empty()) return;

    int minMidi = m_fingerings.front().midi;
    int maxMidi = minMidi;
    for (const Fingering &f : m_fingerings) {
        minMidi = std::min(minMidi, f.midi);
        maxMidi = std::max(maxMidi, f.midi);
    }
    // Cover exactly the trumpet range (4 octaves): no extra/blank keys.
    const int start = minMidi;
    const int end = maxMidi;

    int whiteCount = 0;
    for (int m = start; m <= end; ++m)
        if (!isBlackKey(m)) ++whiteCount;
    if (whiteCount <= 0) return;

    const double margin = 0.0;
    const double top = 4.0;
    const double bottom = 4.0;
    const double availW = std::max(40.0, double(width()) - 2.0 * margin);
    const double availH = std::max(40.0, double(height()) - top - bottom);
    const double whiteW = availW / double(whiteCount);
    const double blackW = whiteW * 0.55;
    const double blackH = availH * 0.62;
    const double offsetX = 0.0;

    // White keys first.
    int wi = 0;
    for (int m = start; m <= end; ++m) {
        if (isBlackKey(m)) continue;
        Key k;
        k.midi = m;
        k.row = exactRowForMidi(m_fingerings, m);
        k.black = false;
        if (k.row < 0) {
            static const char *names[12] = {"Do","Do#","Re","Mib","Mi","Fa","Fa#","Sol","Sol#","La","Sib","Si"};
            k.label = QString::fromLatin1(names[((m % 12) + 12) % 12]);
        }
        k.rect = QRectF(margin + offsetX + wi * whiteW, top, whiteW, availH);
        if (k.row >= 0) k.label = m_fingerings[size_t(k.row)].name;
        m_keys.push_back(k);
        ++wi;
    }

    // Black keys sit on the boundaries between the right white keys.
    for (int m = start; m <= end; ++m) {
        if (!isBlackKey(m)) continue;
        // Count white keys strictly below this midi note.
        int whitesBefore = 0;
        for (int w = start; w < m; ++w)
            if (!isBlackKey(w)) ++whitesBefore;
        if (whitesBefore <= 0 || whitesBefore >= whiteCount) continue;
        Key k;
        k.midi = m;
        k.row = exactRowForMidi(m_fingerings, m);
        k.black = true;
        if (k.row < 0) {
            static const char *names[12] = {"Do","Do#","Re","Mib","Mi","Fa","Fa#","Sol","Sol#","La","Sib","Si"};
            k.label = QString::fromLatin1(names[((m % 12) + 12) % 12]);
        }
        const double cx = margin + offsetX + whitesBefore * whiteW;
        k.rect = QRectF(cx - blackW / 2.0, top, blackW, blackH);
        if (k.row >= 0) k.label = m_fingerings[size_t(k.row)].name;
        m_keys.push_back(k);
    }
}

int PianoKeyboard::keyAt(const QPointF &pos) const
{
    // Black keys are drawn on top, so test them first.
    for (int i = int(m_keys.size()) - 1; i >= 0; --i) {
        const Key &k = m_keys[size_t(i)];
        if (k.black && k.rect.contains(pos)) return i;
    }
    for (int i = int(m_keys.size()) - 1; i >= 0; --i) {
        const Key &k = m_keys[size_t(i)];
        if (!k.black && k.rect.contains(pos)) return i;
    }
    return -1;
}

void PianoKeyboard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const Fluent::Palette &pal = Fluent::pal();
    p.fillRect(rect(), pal.card);

    if (m_keys.empty()) {
        p.setPen(pal.textDim);
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No notes"));
        return;
    }

    const QColor accent = Fluent::accent();
    const QColor whiteNormal(0xF2, 0xF2, 0xF2);
    const QColor whiteActive = accent.lighter(130);
    const QColor blackNormal(0x18, 0x18, 0x18);
    const QColor blackActive = accent.darker(130);

    // White keys.
    for (const Key &k : m_keys) {
        if (k.black) continue;
        const bool active = k.row >= 0 && k.row == m_activeRow;
        const bool pressed = k.row >= 0 && k.row == m_activeRow && m_pressedKey >= 0;
        QLinearGradient grad(k.rect.topLeft(), k.rect.bottomLeft());
        const QColor base = active ? whiteActive : whiteNormal;
        grad.setColorAt(0.0, base.darker(pressed ? 112 : 104));
        grad.setColorAt(0.12, base);
        grad.setColorAt(1.0, base.darker(pressed ? 112 : 108));
        p.setBrush(grad);
        p.setPen(QPen(QColor(0x33, 0x33, 0x33), 1.2));
        p.drawRoundedRect(k.rect.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);

        if (!k.label.isEmpty()) {
            QFont f = Fluent::font(13, QFont::DemiBold);
            p.setFont(f);
            p.setPen(active ? QColor(0x10, 0x10, 0x10) : QColor(0x22, 0x22, 0x22));
            const QRectF textRect(k.rect.left(), k.rect.bottom() - 30,
                                  k.rect.width(), 24);
            p.drawText(textRect, Qt::AlignHCenter | Qt::AlignVCenter, k.label);
        }
    }

    // Black keys.
    for (const Key &k : m_keys) {
        if (!k.black) continue;
        const bool active = k.row >= 0 && k.row == m_activeRow;
        const bool pressed = k.row >= 0 && k.row == m_activeRow && m_pressedKey >= 0;
        QLinearGradient grad(k.rect.topLeft(), k.rect.bottomLeft());
        const QColor base = active ? blackActive : blackNormal;
        grad.setColorAt(0.0, base.lighter(pressed ? 130 : 120));
        grad.setColorAt(0.25, base);
        grad.setColorAt(1.0, base.darker(140));
        p.setBrush(grad);
        p.setPen(QPen(QColor(0x08, 0x08, 0x08), 1.0));
        p.drawRoundedRect(k.rect.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);

        if (!k.label.isEmpty()) {
            QFont f = Fluent::font(10, QFont::DemiBold);
            p.setFont(f);
            p.setPen(active ? QColor(0xFF, 0xFF, 0xFF) : QColor(0xD8, 0xD8, 0xD8));
            const QRectF textRect(k.rect.left(), k.rect.bottom() - 22,
                                  k.rect.width(), 18);
            p.drawText(textRect, Qt::AlignHCenter | Qt::AlignVCenter, k.label);
        }
    }
}

void PianoKeyboard::resizeEvent(QResizeEvent *event)
{
    rebuild();
    QWidget::resizeEvent(event);
}

void PianoKeyboard::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const int idx = keyAt(event->position());
    if (idx >= 0) {
        const Key &k = m_keys[size_t(idx)];
        m_pressedKey = idx;
        if (k.row >= 0) m_activeRow = k.row;
        if (k.row >= 0) emit keyPressed(k.row);
        emit notePressed(k.midi);
        update();
    }
    event->accept();
}

void PianoKeyboard::mouseMoveEvent(QMouseEvent *event)
{
    if (m_pressedKey >= 0 && (event->buttons() & Qt::LeftButton)) {
        const int idx = keyAt(event->position());
        if (idx < 0) {
            // Sliding over blank space: stop the sound, do not jump.
            if (m_pressedKey >= 0) {
                m_pressedKey = -1;
                emit keyReleased();
                update();
            }
            return;
        }
        if (idx != m_pressedKey) {
            const Key &k = m_keys[size_t(idx)];
            m_pressedKey = idx;
            if (k.row >= 0) m_activeRow = k.row;
            emit keyReleased();
            if (k.row >= 0) emit keyPressed(k.row);
            emit notePressed(k.midi);
            update();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void PianoKeyboard::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_pressedKey >= 0) {
        m_pressedKey = -1;
        emit keyReleased();
        update();
    }
    QWidget::mouseReleaseEvent(event);
}

void PianoKeyboard::leaveEvent(QEvent *event)
{
    if (m_pressedKey >= 0) {
        m_pressedKey = -1;
        emit keyReleased();
        update();
    }
    QWidget::leaveEvent(event);
}
