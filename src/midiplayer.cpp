#include "midiplayer.h"
#include "audio.h"
#include "trumpetpresets.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QtGlobal>

#include <algorithm>

namespace {

quint32 be32(const char *p)
{
    return (quint32(quint8(p[0])) << 24) | (quint32(quint8(p[1])) << 16)
         | (quint32(quint8(p[2])) << 8) | quint32(quint8(p[3]));
}

quint16 be16(const char *p)
{
    return (quint16(quint8(p[0])) << 8) | quint16(quint8(p[1]));
}

// MIDI variable-length quantity.
qint64 readVar(const QByteArray &data, qint64 &pos)
{
    qint64 value = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= data.size()) return value;
        const quint8 byte = quint8(data.at(pos++));
        value = (value << 7) | (byte & 0x7F);
        if (!(byte & 0x80)) break;
    }
    return value;
}

struct TempoChange {
    qint64 tick;
    qint64 microseconds;
};

struct RawNote {
    qint64 tick;
    int note;
    int velocity;
    bool on;
    int track;
    int channel;
    int program;
};

} // namespace

QString MidiPlayer::TrackInfo::label() const
{
    QString text = name.isEmpty() ? QStringLiteral("Track %1").arg(index + 1) : name;
    if (!channels.isEmpty()) {
        QStringList parts;
        for (int ch : channels) parts << QString::number(ch + 1);
        text += QStringLiteral("  (ch %1)").arg(parts.join(QLatin1Char(',')));
    }
    if (noteCount > 0) text += QStringLiteral("  - %1 notes").arg(noteCount);
    return text;
}

MidiPlayer::MidiPlayer(TrumpetAudio *audio, QObject *parent)
    : QObject(parent), m_audio(audio)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(10);
    connect(m_timer, &QTimer::timeout, this, &MidiPlayer::tick);
}

bool MidiPlayer::load(const QString &path)
{
    m_path = path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = file.readAll();
    if (data.size() < 14 || data.left(4) != "MThd") return false;

    const qint64 headerLength = be32(data.constData() + 4);
    if (headerLength < 6 || data.size() < 8 + headerLength) return false;
    const int division = be16(data.constData() + 12);
    if (division <= 0 || (division & 0x8000)) return false; // only ticks per beat

    std::vector<TempoChange> tempos{{0, 500000}};
    std::vector<RawNote> rawNotes;
    QVector<TrackInfo> tracks;
    // GM program currently selected per channel (program 0 = piano default).
    int programs[16] = {0};

    qint64 pos = 8 + headerLength;
    int trackIndex = 0;
    while (pos + 8 <= data.size()) {
        const QByteArray chunkType = data.mid(pos, 4);
        const qint64 length = be32(data.constData() + pos + 4);
        pos += 8;
        const qint64 end = qMin(pos + length, qint64(data.size()));
        if (chunkType != "MTrk") {
            pos = end;
            continue;
        }

        TrackInfo info;
        info.index = trackIndex;
        QSet<int> channels;
        QSet<int> usedPrograms;

        qint64 tick = 0;
        int status = 0;
        while (pos < end) {
            tick += readVar(data, pos);
            if (pos >= end) break;
            quint8 byte = quint8(data.at(pos++));
            if (byte == 0xFF) {
                if (pos >= end) break;
                const quint8 metaType = quint8(data.at(pos++));
                const qint64 lengthOfMeta = readVar(data, pos);
                if (pos + lengthOfMeta > end) break;
                if (metaType == 0x51 && lengthOfMeta >= 3) {
                    const char *p = data.constData() + pos;
                    const qint64 microseconds = (quint32(quint8(p[0])) << 16)
                                              | (quint32(quint8(p[1])) << 8)
                                              | quint32(quint8(p[2]));
                    tempos.push_back({tick, microseconds});
                } else if (metaType == 0x03 && lengthOfMeta > 0) {
                    info.name = QString::fromUtf8(data.constData() + pos, int(lengthOfMeta)).trimmed();
                }
                pos += lengthOfMeta;
                continue;
            }
            if (byte == 0xF0 || byte == 0xF7) {
                pos += readVar(data, pos);
                continue;
            }
            if (byte & 0x80) status = byte;
            else --pos;
            const int type = status & 0xF0;
            const int channel = status & 0x0F;
            if (type == 0x80 || type == 0x90) {
                if (pos + 2 > end) break;
                const int note = quint8(data.at(pos++));
                const int velocity = quint8(data.at(pos++));
                channels.insert(channel);
                if (type == 0x90 && velocity > 0) ++info.noteCount;
                rawNotes.push_back({tick, note, velocity,
                                    type == 0x90 && velocity > 0,
                                    trackIndex, channel, programs[channel]});
            } else if (type == 0xC0) {
                if (pos + 1 > end) break;
                programs[channel] = quint8(data.at(pos++));
                channels.insert(channel);
                usedPrograms.insert(programs[channel]);
            } else if (type == 0xD0) {
                pos += 1;
            } else if (type >= 0x80 && type <= 0xE0) {
                pos += 2;
            } else {
                break;
            }
        }
        for (int ch : channels) info.channels.push_back(ch);
        for (int pr : usedPrograms) info.programs.push_back(pr);
        tracks.push_back(info);
        ++trackIndex;
        pos = end;
    }
    m_tracks = tracks;

    if (rawNotes.empty()) return false;
    std::sort(tempos.begin(), tempos.end(), [](const TempoChange &a, const TempoChange &b) {
        return a.tick < b.tick;
    });
    std::stable_sort(rawNotes.begin(), rawNotes.end(),
                     [](const RawNote &a, const RawNote &b) { return a.tick < b.tick; });

    auto secondsAt = [&](qint64 tick) {
        double seconds = 0.0;
        qint64 previousTick = 0;
        qint64 microseconds = 500000;
        for (const TempoChange &change : tempos) {
            if (change.tick > tick) break;
            seconds += double(change.tick - previousTick) / division * microseconds / 1e6;
            previousTick = change.tick;
            microseconds = change.microseconds;
        }
        seconds += double(tick - previousTick) / division * microseconds / 1e6;
        return seconds;
    };

    m_events.clear();
    for (size_t i = 0; i < rawNotes.size(); ++i) {
        if (!rawNotes[i].on) continue;
        Event event;
        event.seconds = secondsAt(rawNotes[i].tick);
        event.note = rawNotes[i].note;
        event.velocity = rawNotes[i].velocity;
        event.track = rawNotes[i].track;
        event.channel = rawNotes[i].channel;
        event.program = rawNotes[i].program;
        for (size_t j = i + 1; j < rawNotes.size(); ++j) {
            if (!rawNotes[j].on && rawNotes[j].note == rawNotes[i].note &&
                rawNotes[j].channel == rawNotes[i].channel) {
                event.durationMs = int((secondsAt(rawNotes[j].tick) - event.seconds) * 1000.0);
                break;
            }
        }
        event.durationMs = qBound(30, event.durationMs, 5000);
        m_events.push_back(event);
    }
    std::sort(m_events.begin(), m_events.end(),
              [](const Event &a, const Event &b) { return a.seconds < b.seconds; });
    return !m_events.empty();
}

std::vector<MidiPlayer::ExportNote> MidiPlayer::exportNotes() const
{
    std::vector<ExportNote> result;
    result.reserve(m_events.size());
    for (const Event &event : m_events) {
        ExportNote note;
        note.seconds = event.seconds;
        note.note = event.note;
        note.velocity = event.velocity;
        note.durationMs = event.durationMs;
        note.track = event.track;
        note.channel = event.channel;
        note.program = event.program;
        result.push_back(note);
    }
    return result;
}

void MidiPlayer::start()
{
    stop();
    if (m_events.empty()) return;
    m_index = 0;
    m_offset = 0.0;
    m_playing = true;
    m_clock.restart();
    m_timer->start();
    emit positionChanged(0.0);
}

void MidiPlayer::stop()
{
    m_timer->stop();
    if (!m_playing) return;
    m_playing = false;
    if (m_audio) m_audio->stop();
    emit finished();
}

double MidiPlayer::duration() const
{
    if (m_events.empty()) return 0.0;
    // Cover held / sustained notes: use the latest note end, not the last
    // note start, so long notes are not cut off in playback or export.
    double lastEnd = 0.0;
    for (const Event &event : m_events)
        lastEnd = qMax(lastEnd, event.seconds + event.durationMs / 1000.0);
    return lastEnd + 1.0;
}

double MidiPlayer::position() const
{
    if (!m_playing) return m_offset;
    return m_offset + m_clock.elapsed() / 1000.0;
}

void MidiPlayer::seek(double seconds)
{
    if (m_events.empty()) return;
    const double target = qBound(0.0, seconds, duration());
    m_offset = target;
    m_clock.restart();
    m_index = 0;
    while (m_index < m_events.size() && m_events[m_index].seconds < target) ++m_index;
    emit positionChanged(target);
}

void MidiPlayer::tick()
{
    const double elapsed = m_offset + m_clock.elapsed() / 1000.0;
    emit positionChanged(qMin(elapsed, duration()));
    // Which track is the trumpet: an explicit choice, or auto = the track with
    // the most notes (the melody). Never leave it at -1 with no trumpet at all.
    int trumpetTrack = m_visualTrack;
    if (trumpetTrack < 0) {
        int best = -1, bestCount = 0;
        for (const TrackInfo &track : m_tracks) {
            if (track.noteCount > bestCount) { bestCount = track.noteCount; best = track.index; }
        }
        trumpetTrack = best;
    }

    while (m_index < m_events.size() && m_events[m_index].seconds <= elapsed) {
        const Event event = m_events[m_index++];
        if (m_audio) {
            if (m_multiInstrument) {
                // Every track plays one of the bundled trumpet presets on its
                // own melodic channel so different presets can sound together.
                const int fallback = TrumpetPresets::normalize(m_trumpetPreset);
                const auto chosen = m_trackInstruments.constFind(event.track);
                const int preset = (chosen != m_trackInstruments.constEnd()
                                    && TrumpetPresets::contains(chosen.value()))
                    ? chosen.value() : fallback;
                m_audio->playTrumpetNote(event.note, event.velocity, event.durationMs,
                                         TrumpetPresets::channelForTrack(event.track),
                                         preset);
            } else {
                m_audio->playMidiNote(event.note, event.velocity, event.durationMs);
            }
        }
        // Only the trumpet track drives the 3D valve visual.
        if (trumpetTrack < 0 || event.track == trumpetTrack)
            emit notePlayed(event.note);
    }
    if (m_index >= m_events.size() && elapsed >= duration()) {
        m_offset = duration();
        stop();
    }
}
