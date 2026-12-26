#pragma once

#include <QWidget>
#include <vector>

#include "fingering.h"

class QMouseEvent;
class QPaintEvent;
class QResizeEvent;

// On-screen piano keyboard showing the notes from the fingering chart. Click
// or hold a key to hear it and drive the 3D trumpet valves.
class PianoKeyboard : public QWidget {
    Q_OBJECT
public:
    explicit PianoKeyboard(QWidget *parent = nullptr);

    void setFingerings(const std::vector<Fingering> &fingerings);
    void setActiveRow(int row);
    int activeRow() const { return m_activeRow; }
    QSize sizeHint() const override { return QSize(720, 150); }
    QSize minimumSizeHint() const override { return QSize(360, 110); }

signals:
    void keyPressed(int row);
    void notePressed(int midi);
    void keyReleased();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct Key {
        int midi = 60;
        int row = -1;
        bool black = false;
        QRectF rect;
        QString label;
    };

    void rebuild();
    int keyAt(const QPointF &pos) const;

    std::vector<Fingering> m_fingerings;
    std::vector<Key> m_keys;
    int m_activeRow = -1;
    int m_pressedKey = -1;
};
