#pragma once

#include <QObject>
#include <QString>

#include <portaudio.h>

class QLibrary;
class QTimer;

// FluidSynth is loaded dynamically because only the runtime library is
// installed here; PortAudio carries the rendered samples to the sound card.
class TrumpetAudio : public QObject {
    Q_OBJECT
public:
    explicit TrumpetAudio(QObject *parent = nullptr);
    ~TrumpetAudio() override;

    bool initialize(const QString &soundfont);
    // Load a second GM soundfont for multi-instrument playback. Notes then use
    // their own channel and program; the trumpet is still one of the programs.
    bool loadGeneralSoundFont(const QString &soundfont, QString *error = nullptr);
    void setMultiInstrument(bool on) { m_multiInstrument = on; }
    bool multiInstrument() const { return m_multiInstrument; }
    void setMuted(bool on) { m_muted = on; }
    bool muted() const { return m_muted; }
    bool hasGeneralSoundFont() const { return m_generalFontId >= 0; }
    void play(int midiNote, int durationMs = 700);
    void hold(int midiNote);
    void playMidiNote(int midiNote, int velocity, int durationMs);
    void playMidiNote(int midiNote, int velocity, int durationMs,
                      int channel, int program);
    void stop();
    bool isReady() const { return m_ready; }

private slots:
    void releaseNote();

private:
    static int streamCallback(const void *input, void *output, unsigned long frames,
                              const PaStreamCallbackTimeInfo *timeInfo,
                              PaStreamCallbackFlags flags, void *userData);

    QLibrary *m_library = nullptr;
    QTimer *m_timer = nullptr;
    void *m_settings = nullptr;
    void *m_synth = nullptr;
    PaStream *m_stream = nullptr;
    int m_note = -1;
    int m_generalFontId = -1;
    QString m_generalFontPath;
    bool m_multiInstrument = false;
    bool m_muted = false;
    bool m_ready = false;
    bool m_paInitialized = false;
};
