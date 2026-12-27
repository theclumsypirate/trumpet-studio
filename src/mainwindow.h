#pragma once

#include <QMainWindow>
#include <QMap>
#include <QObject>
#include <QPushButton>
#include <QComboBox>
#include <QTimer>
#include <QElapsedTimer>
#include <vector>

#include "audio.h"
#include "fingering.h"
#include "glview.h"
#include "midiplayer.h"
#include "fluent/fluent.h"

class QEvent;
class QLabel;
class PianoKeyboard;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void selectNote(int row);
    void openMidi();
    void onMidiNote(int midiNote);
    void openSettings();
    void arrangeSheetMusic();
    void exportVideo();
    void midiFinished();
    void updateTime(double seconds);
    void seekMidi(double seconds);
    void togglePlay();
    void toggleFullScreen();
    void toggleRecording();
    void saveRecording();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyValves(const Fingering &fingering);
    void setTrumpetPreset(int preset);
    void refreshChart();
    void applyNotation(bool international);
    void loadBackdrop();
    void applyInstrumentSettings();
    bool loadMidiFile(const QString &file, bool autoplay);
    bool useDesktopDialog() const;
    QString dialogCommand() const;
    QString desktopDialog(bool save, const QString &title, const QString &start,
                          const QString &patterns, bool *handled);
    QString openFileDialog(const QString &title, const QString &start,
                           const QString &filter, const QString &patterns);
    QString saveFileDialog(const QString &title, const QString &start,
                           const QString &filter, const QString &patterns);

    PianoKeyboard *m_piano = nullptr;
    GlView *m_view = nullptr;
    Fluent::PushButton *m_midiButton = nullptr;
    QPushButton *m_playButton = nullptr;
    Fluent::Playhead *m_playhead = nullptr;
    QLabel *m_time = nullptr;
    Fluent::PushButton *m_recordButton = nullptr;
    QWidget *m_transport = nullptr;
    float m_brightness = 1.0f;
    float m_gloss = 0.65f;
    bool m_international = true;
    bool m_multiInstrument = false;
    bool m_sheetMusic = false;
    float m_sheetOffsetX = 0.0f;
    float m_sheetOffsetY = 0.0f;
    float m_sheetZoom = 1.0f;
    float m_modelOffsetX = 0.0f;
    float m_modelOffsetY = 0.0f;
    bool m_showNoteNames = true;
    QString m_sheetTheme = QStringLiteral("royal-purple");
    int m_sheetOverlay = 0;
    int m_sheetNameStyle = 0;
    int m_buttonMaterial = 1;
    SheetSong m_sheetSong;
    int m_visualTrack = -1;
    int m_trumpetPreset = 0;
    QMap<int, int> m_trackInstruments;
    TrumpetAudio m_audio;
    MidiPlayer m_midi;
    std::vector<Fingering> m_fingerings;
    bool m_recording = false;
    std::vector<int> m_recordedNotes;
    struct RecordedEvent { int midi; int timeMs; bool on; };
    QVector<RecordedEvent> m_recordedEvents;
    int m_recordedHeldMidi = -1;
    QElapsedTimer m_recordTimer;
    QVector<QString> m_recordings;
    QComboBox *m_soundCombo = nullptr;
    QComboBox *m_recordingsCombo = nullptr;
    QTimer *m_recordPulseTimer = nullptr;
    QTimer *m_recordElapsedTimer = nullptr;
    bool m_recordPulseState = false;
    QWidget *m_viewerFrame = nullptr;
    QWidget *m_topBar = nullptr;
    QWidget *m_pianoPanel = nullptr;
    bool m_viewerFullscreen = false;
};
