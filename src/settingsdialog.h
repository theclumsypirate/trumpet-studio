#pragma once

#include <QDialog>
#include <QImage>
#include <QMap>
#include <QPointF>
#include <QString>
#include <QVector>
#include <vector>

#include "fingering.h"
#include "midiplayer.h"
#include "sheetmusic.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTableWidget;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const std::vector<Fingering> &current,
                            QWidget *parent = nullptr, float brightness = 1.0f,
                            bool international = false,
                            const QString &backdropPath = QString(),
                            float backdropZoom = 1.0f,
                            const QPointF &backdropCenter = QPointF(0.5, 0.5),
                            const QVector<MidiPlayer::TrackInfo> &tracks = {},
                            int visualTrack = -1,
                            bool multiInstrument = false,
                            int trumpetPreset = 0,
                            const QMap<int, int> &trackInstruments = {},
                            bool sheetMusic = false,
                            float sheetOffsetX = 0.0f,
                            float sheetOffsetY = 0.0f,
                            float sheetZoom = 1.0f,
                            const QString &sheetTheme = QStringLiteral("royal-purple"),
                            const SheetSong &sheetSong = SheetSong(),
                            int sheetOverlay = 0,
                            int buttonMaterial = 1,
                            int sheetNameStyle = 0,
                            float gloss = 0.65f);

    std::vector<Fingering> fingerings() const;
    bool useInternational() const;
    float brightness() const;
    float gloss() const;

    // Backdrop state, applied live as the user edits it.
    QString backdropPath() const { return m_backdropPath; }
    float backdropZoom() const { return m_backdropZoom; }
    QPointF backdropCenter() const { return m_backdropCenter; }
    bool sheetMusic() const;
    float sheetOffsetX() const { return m_sheetOffsetX; }
    float sheetOffsetY() const { return m_sheetOffsetY; }
    float sheetZoom() const { return m_sheetZoom; }
    QString sheetTheme() const { return m_sheetTheme; }
    int sheetOverlay() const;
    // 0 simple regular note names, 1 bold outlined.
    int sheetNameStyle() const;
    // Finger-button top material: 0 gold, 1 emerald, 2 green marble,
    // 3 black marble, 4 white marble, 5 ruby, 6 sapphire.
    int buttonMaterial() const;

    // Instrument / MIDI track choices, applied live as the user edits them.
    int visualTrack() const;
    bool multiInstrument() const;
    int trumpetPreset() const;
    QMap<int, int> trackInstruments() const;

signals:
    // Emitted whenever any setting changes; the main window applies it at once.
    void changed();

private slots:
    void chooseBackdrop();
    void editBackdrop();
    void removeBackdrop();
    void arrangeSheetMusic();

private:
    void updateBackdropUi();
    void updateSheetSummary();
    QString openFileDialog(const QString &title, const QString &start,
                           const QString &filter, const QString &patterns);
    bool useDesktopDialog() const;
    QString desktopDialog(bool save, const QString &title, const QString &start,
                          const QString &patterns, bool *handled);
    QString dialogCommand() const;

    QListWidget *m_sidebar = nullptr;
    QStackedWidget *m_pages = nullptr;
    QTableWidget *m_table = nullptr;
    QCheckBox *m_notation = nullptr;
    QSlider *m_brightness = nullptr;
    QSlider *m_gloss = nullptr;
    QLabel *m_backdropName = nullptr;
    QCheckBox *m_sheetMusic = nullptr;
    QComboBox *m_sheetOverlayBox = nullptr;
    QComboBox *m_sheetNameStyleBox = nullptr;
    QComboBox *m_buttonMaterialBox = nullptr;
    QPushButton *m_arrangeSheet = nullptr;
    QLabel *m_sheetSummary = nullptr;
    QPushButton *m_editBackdrop = nullptr;
    QPushButton *m_removeBackdrop = nullptr;
    QComboBox *m_dialogBox = nullptr;
    QLineEdit *m_dialogCommandEdit = nullptr;
    QCheckBox *m_multiInstrument = nullptr;
    QComboBox *m_trumpetPresetBox = nullptr;
    QComboBox *m_visualTrack = nullptr;
    QVector<QComboBox *> m_trackInstrumentBoxes;

    QString m_backdropPath;
    float m_backdropZoom = 1.0f;
    QPointF m_backdropCenter{0.5, 0.5};
    QVector<MidiPlayer::TrackInfo> m_tracks;
    int m_trumpetPreset = 0;
    QMap<int, int> m_trackInstruments;
    std::vector<Fingering> m_original;

    float m_sheetOffsetX = 0.0f;
    float m_sheetOffsetY = 0.0f;
    float m_sheetZoom = 1.0f;
    QString m_sheetTheme = QStringLiteral("royal-purple");
    int m_sheetOverlay = 0;
    int m_buttonMaterial = 1;
    int m_sheetNameStyle = 0;
    SheetSong m_sheetSong;
};
