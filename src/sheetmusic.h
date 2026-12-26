#pragma once

#include <QIcon>
#include <QImage>
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

// Song model for the scrolling sheet-music background, ported from the
// piano-viz visualizer (web/engine.js + web/midi.js).
struct SheetNote {
    double start = 0.0;
    double end = 0.0;
    int pitch = 60;
    int velocity = 90;
};

struct SheetPedal {
    double start = 0.0;
    double end = 0.0;
};

struct SheetSong {
    struct Tempo {
        double tick = 0.0;
        double sec = 0.0;
        double tempo = 500000.0; // microseconds per quarter note
    };

    std::vector<SheetNote> notes;
    std::vector<SheetPedal> pedals;
    std::vector<Tempo> tempoMap;
    double duration = 0.0;
    double bpm = 120.0;
    double ticksPerBeat = 480.0;
    int beatsPerMeasure = 4;
    int beatUnit = 4;
    int keyTonic = 0;
    bool minor = false;
    // Automatic key detection (Krumhansl-Schmuckler, duration weighted with a
    // finalis bonus). keyConfidence is the correlation gap to the runner-up.
    bool keyDetected = false;
    double keyConfidence = 0.0;
    QString keyName() const;
    QString title;
    QString composer;
    QString subtitle;

    double secToBeat(double seconds) const;
    double beatToSec(double beat) const;

    // Parses a Standard MIDI File. trackFilter < 0 keeps every track; otherwise
    // only notes/pedals from that track are kept (tempo/key/time signatures
    // still come from the whole file, like the live trumpet view).
    static SheetSong fromMidiFile(const QString &path, int trackFilter = -1);
    // Simple default shown before a MIDI file is loaded: one 4/4 bar with
    // Do Re Mi Fa Sol La Si Do (C major scale, eighth notes).
    static SheetSong defaultScale();
};

// How the sheet music sits on the stage. None = normal mode (the sheet
// replaces the chosen photo while enabled). The overlay modes keep the photo
// visible underneath with a transparent sheet drawn on top.
enum class SheetOverlay {
    None = 0,
    BlackNotes = 1, // black ink, transparent background
    WhiteNotes = 2, // white ink, transparent background
    WhitePaper = 3, // black ink on a semi-transparent white sheet
};

class SheetMusicRenderer {
public:
    SheetMusicRenderer();
    ~SheetMusicRenderer();

    void setSong(const SheetSong &song);
    void setGeometry(int width, int height, double zoom = 1.0);
    void setTheme(const QString &theme);
    void setZoom(double zoom);
    // Shifts the score/title by a fraction of the frame size (e.g. 0, 0.1).
    void setOffset(double xFraction, double yFraction);
    // Note-name labels under the noteheads: Italian (Do, Re...) or
    // international (C, D...).
    void setNoteNotation(bool international);
    // Show/hide the note-name syllables under the score.
    void setShowNoteNames(bool on);
    // Note-name style under the score: 0 simple/regular, 1 bold/outlined.
    void setNoteNameStyle(int style);
    int noteNameStyle() const;
    bool showNoteNames() const;
    // Transparent/overlay mode on top of the chosen stage photo.
    void setOverlay(SheetOverlay mode);
    SheetOverlay overlay() const;

    // Renders one frame at the current geometry for song time `seconds`.
    QImage render(double seconds);

    bool hasSong() const;

    static QStringList themeNames();
    static QString themeLabel(const QString &name);

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
