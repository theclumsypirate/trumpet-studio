#pragma once

#include <QString>
#include <QVector>

// The bundled trumpet_collection.sf2 only contains these trumpet presets.
// Track instrument choices are limited to this list so every track (and the
// exported video) can only sound like one of the bundled trumpets.
namespace TrumpetPresets {

struct Preset {
    int program = 0;
    QString name;
};

inline const QVector<Preset> &all()
{
    static const QVector<Preset> presets = {
        {0, QStringLiteral("Trumpet (Shupacabra)")},
        {1, QStringLiteral("Trumpet (Adrian Rio)")},
        {2, QStringLiteral("Trumpet (Tyrone)")},
        {3, QStringLiteral("Trumpet (MX SquiRod)")},
        {6, QStringLiteral("Trumpet (Bright Jazz)")},
    };
    return presets;
}

inline bool contains(int program)
{
    for (const Preset &preset : all()) {
        if (preset.program == program) return true;
    }
    return false;
}

// Saved settings may still hold an old General MIDI program or the old
// "original"/"trumpet" sentinels; fall back to the default preset (0).
inline int normalize(int program)
{
    return contains(program) ? program : 0;
}

inline QString name(int program)
{
    const int normalized = normalize(program);
    for (const Preset &preset : all()) {
        if (preset.program == normalized) return preset.name;
    }
    return all().first().name;
}

// Give each track a melodic MIDI channel (Channel 9 is GM percussion) so
// different trumpet presets can sound at the same time.
inline int channelForTrack(int track)
{
    static const int channels[15] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15};
    const int index = (track < 0 ? -track : track) % 15;
    return channels[index];
}

} // namespace TrumpetPresets
