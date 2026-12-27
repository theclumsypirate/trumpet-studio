#include "audio.h"
#include "trumpetpresets.h"

#include <QLibrary>
#include <QTimer>

#include <cstring>

namespace {

using NewSettings = void *(*)();
using DeleteSettings = void (*)(void *);
using NewSynth = void *(*)(void *);
using DeleteSynth = void (*)(void *);
using SfLoad = int (*)(void *, const char *, int);
using ProgramSelect = int (*)(void *, int, unsigned int, unsigned int, unsigned int);
using NoteOn = int (*)(void *, int, int, int);
using NoteOff = int (*)(void *, int, int);
using WriteFloat = int (*)(void *, int, void *, int, int, void *, int, int);

template <typename T>
T symbol(QLibrary *library, const char *name)
{
    return reinterpret_cast<T>(library->resolve(name));
}

// ponytail: one audio object per process; replace with per-instance pointers
// if a second synth is ever needed.
NewSettings g_newSettings = nullptr;
DeleteSettings g_deleteSettings = nullptr;
NewSynth g_newSynth = nullptr;
DeleteSynth g_deleteSynth = nullptr;
SfLoad g_sfLoad = nullptr;
ProgramSelect g_programSelect = nullptr;
NoteOn g_noteOn = nullptr;
NoteOff g_noteOff = nullptr;
WriteFloat g_writeFloat = nullptr;

} // namespace

TrumpetAudio::TrumpetAudio(QObject *parent) : QObject(parent) {}

TrumpetAudio::~TrumpetAudio()
{
    stop();
    if (m_stream) {
        Pa_StopStream(m_stream);
        Pa_CloseStream(m_stream);
        m_stream = nullptr;
    }
    if (m_paInitialized) Pa_Terminate();
    if (m_synth && g_deleteSynth) g_deleteSynth(m_synth);
    if (m_settings && g_deleteSettings) g_deleteSettings(m_settings);
}

bool TrumpetAudio::initialize(const QString &soundfont)
{
    m_library = new QLibrary(QStringLiteral("libfluidsynth.so.3"), this);
    if (!m_library->load()) return false;

    g_newSettings = symbol<NewSettings>(m_library, "new_fluid_settings");
    g_deleteSettings = symbol<DeleteSettings>(m_library, "delete_fluid_settings");
    g_newSynth = symbol<NewSynth>(m_library, "new_fluid_synth");
    g_deleteSynth = symbol<DeleteSynth>(m_library, "delete_fluid_synth");
    g_sfLoad = symbol<SfLoad>(m_library, "fluid_synth_sfload");
    g_programSelect = symbol<ProgramSelect>(m_library, "fluid_synth_program_select");
    g_noteOn = symbol<NoteOn>(m_library, "fluid_synth_noteon");
    g_noteOff = symbol<NoteOff>(m_library, "fluid_synth_noteoff");
    g_writeFloat = symbol<WriteFloat>(m_library, "fluid_synth_write_float");
    if (!g_newSettings || !g_deleteSettings || !g_newSynth || !g_deleteSynth ||
        !g_sfLoad || !g_programSelect || !g_noteOn || !g_noteOff || !g_writeFloat) {
        return false;
    }

    m_settings = g_newSettings();
    m_synth = g_newSynth(m_settings);
    if (!m_synth) return false;

    m_trumpetFontId = g_sfLoad(m_synth, soundfont.toUtf8().constData(), 1);
    if (m_trumpetFontId < 0) return false;
    // The supplied soundfont's first preset is "Trumpet (Shupacabra)".
    if (g_programSelect(m_synth, 0, unsigned(m_trumpetFontId), 0,
                        unsigned(m_trumpetPreset)) < 0) return false;

    if (Pa_Initialize() != paNoError) return false;
    m_paInitialized = true;
    if (Pa_OpenDefaultStream(&m_stream, 0, 2, paFloat32, 44100, 256,
                             &TrumpetAudio::streamCallback, this) != paNoError) {
        return false;
    }
    if (Pa_StartStream(m_stream) != paNoError) return false;

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &TrumpetAudio::releaseNote);
    m_ready = true;
    return true;
}

void TrumpetAudio::hold(int midiNote)
{
    if (m_muted) return;
    if (!m_ready || midiNote < 0) return;
    releaseNote();
    if (g_programSelect && m_trumpetFontId >= 0)
        g_programSelect(m_synth, 0, unsigned(m_trumpetFontId), 0,
                        unsigned(m_trumpetPreset));
    g_noteOn(m_synth, 0, midiNote, 100);
    m_note = midiNote;
}

void TrumpetAudio::play(int midiNote, int durationMs)
{
    hold(midiNote);
    if (m_note >= 0 && m_timer) m_timer->start(durationMs);
}

void TrumpetAudio::playMidiNote(int midiNote, int velocity, int durationMs)
{
    if (m_muted) return;
    if (!m_ready || midiNote < 0) return;
    if (g_programSelect && m_trumpetFontId >= 0)
        g_programSelect(m_synth, 0, unsigned(m_trumpetFontId), 0,
                        unsigned(m_trumpetPreset));
    g_noteOn(m_synth, 0, midiNote, qBound(1, velocity, 127));
    QTimer::singleShot(qBound(30, durationMs, 5000), this, [this, midiNote]() {
        if (g_noteOff) g_noteOff(m_synth, 0, midiNote);
    });
}

void TrumpetAudio::setTrumpetPreset(int preset)
{
    m_trumpetPreset = TrumpetPresets::normalize(preset);
    if (m_ready && g_programSelect && m_trumpetFontId >= 0) {
        g_programSelect(m_synth, 0, unsigned(m_trumpetFontId), 0,
                        unsigned(m_trumpetPreset));
    }
}

void TrumpetAudio::playTrumpetNote(int midiNote, int velocity, int durationMs,
                                   int channel, int preset)
{
    if (!m_ready || midiNote < 0) return;
    const int ch = qBound(0, channel, 15);
    if (g_programSelect && m_trumpetFontId >= 0) {
        g_programSelect(m_synth, ch, unsigned(m_trumpetFontId), 0,
                        unsigned(TrumpetPresets::normalize(preset)));
    }
    g_noteOn(m_synth, ch, midiNote, qBound(1, velocity, 127));
    QTimer::singleShot(qBound(30, durationMs, 5000), this,
                       [this, midiNote, ch]() {
        if (g_noteOff) g_noteOff(m_synth, ch, midiNote);
    });
}

void TrumpetAudio::stop()
{
    releaseNote();
}

void TrumpetAudio::releaseNote()
{
    if (m_timer) m_timer->stop();
    if (m_note >= 0 && g_noteOff) {
        g_noteOff(m_synth, 0, m_note);
        m_note = -1;
    }
}

int TrumpetAudio::streamCallback(const void *, void *output, unsigned long frames,
                                 const PaStreamCallbackTimeInfo *,
                                 PaStreamCallbackFlags, void *userData)
{
    auto *self = static_cast<TrumpetAudio *>(userData);
    auto *out = static_cast<float *>(output);
    if (!self || !g_writeFloat || !self->m_synth) {
        std::memset(out, 0, frames * 2 * sizeof(float));
        return paContinue;
    }
    g_writeFloat(self->m_synth, int(frames), out, 0, 2, out, 1, 2);
    return paContinue;
}
