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
    void setMultiInstrument(bool on) { m_multiInstrument = on; }
    bool multiInstrument() const { return m_multiInstrument; }
    void setMuted(bool on) { m_muted = on; }
    bool muted() const { return m_muted; }
    void play(int midiNote, int durationMs = 700);
    void hold(int midiNote);
    void playMidiNote(int midiNote, int velocity, int durationMs);
    // Sound selected in the top-left picker / Settings (channel 0 default).
    void setTrumpetPreset(int preset);
    int trumpetPreset() const { return m_trumpetPreset; }
    // Play a note with one of the bundled trumpet presets on a track channel.
    void playTrumpetNote(int midiNote, int velocity, int durationMs,
                         int channel, int preset);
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
    int m_trumpetFontId = -1;
    int m_trumpetPreset = 0;
    bool m_multiInstrument = false;
    bool m_muted = false;
    bool m_ready = false;
    bool m_paInitialized = false;
};
