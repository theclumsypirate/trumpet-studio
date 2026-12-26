#pragma once

#include <QString>
#include <QtGlobal>
#include <vector>

struct Fingering {
    QString name;
    int valves[3];
    int midi;
};

inline QString patternOf(const Fingering &f)
{
    QString text;
    for (int i = 0; i < 3; ++i)
        text += f.valves[i] ? QString::number(f.valves[i]) : QStringLiteral("-");
    return text;
}

// Accepts international names such as C, C#, Db, Bb or C4. Without an octave
// the octave of the previous pitch is kept.
inline int midiFromName(const QString &name, int fallback)
{
    const QString text = name.trimmed().toUpper();
    if (text.isEmpty()) return fallback;
    int base = -1;
    switch (text.at(0).unicode()) {
    case 'C': base = 0; break;
    case 'D': base = 2; break;
    case 'E': base = 4; break;
    case 'F': base = 5; break;
    case 'G': base = 7; break;
    case 'A': base = 9; break;
    case 'B': base = 11; break;
    default: return fallback;
    }
    int index = 1;
    int accidental = 0;
    if (index < text.size() && text.at(index) == QChar('#')) {
        accidental = 1;
        ++index;
    } else if (index < text.size() && text.at(index) == QChar('B')) {
        accidental = -1;
        ++index;
    }
    int octave = fallback / 12 - 1;
    if (index < text.size() && text.at(index).isDigit()) octave = text.mid(index).toInt();
    return qBound(0, (octave + 1) * 12 + base + accidental, 127);
}

// Chart supplied by the user; '-' means the valve is not pressed.
inline std::vector<Fingering> defaultFingerings()
{
    // Base chromatic valve chart (one octave, C4..C5) supplied by the user.
    const std::vector<Fingering> base = {
        {QStringLiteral("Do"),   {1, 0, 3}, 60},
        {QStringLiteral("Re"),   {0, 0, 3}, 62},
        {QStringLiteral("Mi"),   {0, 2, 0}, 64},
        {QStringLiteral("Fa"),   {0, 0, 0}, 65},
        {QStringLiteral("Fa#"),  {0, 2, 3}, 66},
        {QStringLiteral("Sol"),  {0, 0, 3}, 67},
        {QStringLiteral("La"),   {0, 2, 0}, 69},
        {QStringLiteral("Si"),   {1, 2, 0}, 71},
        {QStringLiteral("Do"),   {1, 0, 0}, 72},
        {QStringLiteral("Sib"),  {0, 0, 0}, 70},
        {QStringLiteral("Sol#"), {1, 2, 3}, 68},
        {QStringLiteral("Mib"),  {1, 0, 0}, 63},
        {QStringLiteral("Do#"),  {0, 2, 3}, 61},
    };
    // Valve pattern by pitch class (from the base chart).
    int valvesByPc[12][3];
    for (int i = 0; i < 12; ++i) { valvesByPc[i][0]=0; valvesByPc[i][1]=0; valvesByPc[i][2]=0; }
    const char *names[12] = {"Do","Do#","Re","Mib","Mi","Fa","Fa#","Sol","Sol#","La","Sib","Si"};
    for (const Fingering &f : base) {
        int pc = ((f.midi % 12) + 12) % 12;
        valvesByPc[pc][0] = f.valves[0];
        valvesByPc[pc][1] = f.valves[1];
        valvesByPc[pc][2] = f.valves[2];
    }
    // Generate a complete chromatic chart across the trumpet range (4 octaves).
    std::vector<Fingering> out;
    for (int midi = 48; midi <= 96; ++midi) {
        int pc = ((midi % 12) + 12) % 12;
        Fingering f;
        f.name = QString::fromLatin1(names[pc]);
        f.valves[0] = valvesByPc[pc][0];
        f.valves[1] = valvesByPc[pc][1];
        f.valves[2] = valvesByPc[pc][2];
        f.midi = midi;
        out.push_back(f);
    }
    return out;
}
