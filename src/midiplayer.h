#pragma once

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QString>
#include <QVector>
#include <vector>

class QTimer;
class TrumpetAudio;

// Minimal type-0/type-1 MIDI file player: enough to schedule notes through
// TrumpetAudio and report each note so the 3D valves can follow along.
class MidiPlayer : public QObject {
    Q_OBJECT
public:
    explicit MidiPlayer(TrumpetAudio *audio, QObject *parent = nullptr);

    bool load(const QString &path);
    QString path() const { return m_path; }
    void start();
    void stop();
    void seek(double seconds);
    double duration() const;
    double position() const;
    bool isPlaying() const { return m_playing; }

    // One track/channel from the file, as offered in Settings for the visual
    // trumpet. `program` is the GM preset number seen on that channel.
    struct TrackInfo {
        int index = 0;
        QString name;
        QVector<int> channels;
        QVector<int> programs;
        int noteCount = 0;
        QString label() const;
    };
    QVector<TrackInfo> tracks() const { return m_tracks; }

    // -1 follows every track; otherwise only the chosen track drives visuals.
    void setVisualTrack(int index) { m_visualTrack = index; }
    int visualTrack() const { return m_visualTrack; }

    // When true, each track plays its own bundled trumpet preset.
    void setMultiInstrument(bool on) { m_multiInstrument = on; }
    bool multiInstrument() const { return m_multiInstrument; }
    // Global sound chosen from the top-left picker; used for any track without
    // a valid per-track override.
    void setTrumpetPreset(int preset) { m_trumpetPreset = preset; }

    // Per-track choice: one of the bundled trumpet soundfont presets (see
    // trumpetpresets.h); invalid/old values fall back to the default preset.
    void setTrackInstruments(const QMap<int, int> &instruments) { m_trackInstruments = instruments; }
    QMap<int, int> trackInstruments() const { return m_trackInstruments; }
    int trackInstrument(int track) const { return m_trackInstruments.value(track, -1); }

    // Note events used by the video exporter to animate the valves.
    struct ExportNote {
        double seconds = 0.0;
        int note = 0;
        int velocity = 90;
        int durationMs = 300;
        int track = 0;
        int channel = 0;
        int program = 0;
    };
    std::vector<ExportNote> exportNotes() const;

signals:
    void notePlayed(int midiNote);
    void positionChanged(double seconds);
    void finished();

private slots:
    void tick();

private:
    struct Event {
        double seconds = 0.0;
        int note = 0;
        int velocity = 90;
        int durationMs = 300;
        int track = 0;
        int channel = 0;
        int program = 0;
    };

    TrumpetAudio *m_audio = nullptr;
    QString m_path;
    std::vector<Event> m_events;
    QVector<TrackInfo> m_tracks;
    QMap<int, int> m_trackInstruments;
    int m_visualTrack = -1;
    int m_trumpetPreset = 0;
    bool m_multiInstrument = false;
    size_t m_index = 0;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;
    double m_offset = 0.0;
    bool m_playing = false;
};
