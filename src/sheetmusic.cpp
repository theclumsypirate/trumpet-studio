#include "sheetmusic.h"
#include "apppaths.h"

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QHash>
#include <QLinearGradient>
#include <QMap>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRandomGenerator>
#include <QRectF>
#include <QVector>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

int be16(const QByteArray &d, int p)
{
    return (int(quint8(d.at(p))) << 8) | int(quint8(d.at(p + 1)));
}

quint32 be32(const QByteArray &d, int p)
{
    return (quint32(quint8(d.at(p))) << 24) | (quint32(quint8(d.at(p + 1))) << 16)
         | (quint32(quint8(d.at(p + 2))) << 8) | quint32(quint8(d.at(p + 3)));
}

qint64 readVar(const QByteArray &d, int &p)
{
    qint64 v = 0;
    for (int i = 0; i < 4 && p < d.size(); ++i) {
        const quint8 b = quint8(d.at(p++));
        v = (v << 7) | (b & 0x7F);
        if (!(b & 0x80)) break;
    }
    return v;
}

// ---------------- themes ----------------
struct Theme {
    QString id;
    QString label;
    QColor bgDark, bgCloud, bgBright, ink, glow, halo, star;
    bool plain = false; // minimalist white paper, no nebula/glow/particles
};

QColor rgb(int r, int g, int b) { return QColor(r, g, b); }

Theme makeTheme(const char *id, const char *label, int dr, int dg, int db,
                int cr, int cg, int cb, int br, int bg, int bb,
                int ir, int ig, int ib, int gr, int gg, int gb,
                int hr, int hg, int hb, int sr, int sg, int sb,
                bool plain = false)
{
    Theme t;
    t.id = QString::fromLatin1(id);
    t.label = QString::fromLatin1(label);
    t.bgDark = rgb(dr, dg, db);
    t.bgCloud = rgb(cr, cg, cb);
    t.bgBright = rgb(br, bg, bb);
    t.ink = rgb(ir, ig, ib);
    t.glow = rgb(gr, gg, gb);
    t.halo = rgb(hr, hg, hb);
    t.star = rgb(sr, sg, sb);
    t.plain = plain;
    return t;
}

const std::vector<Theme> &themes()
{
    static const std::vector<Theme> list = {
        makeTheme("royal-purple", "Royal Purple", 8,2,14, 92,28,118, 196,120,214,
                  255,246,255, 255,235,255, 214,130,235, 230,210,255),
        makeTheme("golden-hour", "Golden Hour", 12,7,2, 150,96,22, 232,176,84,
                  255,250,235, 255,244,214, 238,178,92, 255,232,190),
        makeTheme("smoke", "Smoke", 5,5,6, 52,58,52, 120,128,116,
                  246,246,240, 255,255,250, 176,186,172, 225,230,225),
        makeTheme("crimson", "Crimson", 12,1,6, 128,14,44, 222,84,116,
                  255,236,240, 255,224,232, 240,110,150, 255,205,220),
        makeTheme("rose-nebula", "Rose Nebula", 10,1,6, 108,12,38, 232,120,150,
                  255,232,238, 255,216,228, 252,138,172, 255,210,225),
        makeTheme("ocean", "Deep Ocean", 2,8,16, 16,84,118, 96,190,214,
                  238,250,255, 230,248,255, 110,200,235, 210,238,255),
        makeTheme("emerald", "Emerald", 2,10,7, 16,96,66, 110,210,150,
                  240,255,246, 235,255,244, 120,220,165, 215,248,228),
        makeTheme("ice", "Ice", 4,8,16, 52,96,150, 150,195,235,
                  244,250,255, 240,248,255, 160,205,250, 228,240,255),
        makeTheme("midnight", "Midnight", 3,3,10, 46,40,110, 130,118,220,
                  244,244,255, 242,242,255, 148,138,235, 218,214,255),
        makeTheme("ember", "Ember", 12,5,2, 138,56,14, 235,130,52,
                  255,244,232, 255,238,218, 240,140,70, 255,216,175),
        makeTheme("aurora", "Aurora", 2,10,14, 22,104,104, 120,226,196,
                  240,255,252, 236,255,250, 130,232,202, 222,252,242),
        makeTheme("plain-white", "Plain White", 255,255,255, 255,255,255, 255,255,255,
                  0,0,0, 0,0,0, 0,0,0, 0,0,0, true),
    };
    return list;
}

const Theme &themeByName(const QString &name)
{
    for (const Theme &t : themes())
        if (t.id == name) return t;
    return themes().front();
}

// ---------------- spelling helpers ----------------
int letterOfPc(int pc)
{
    static const int map[12] = {0,-1,1,-1,2,3,-1,4,-1,5,-1,6};
    return map[((pc % 12) + 12) % 12];
}

QMap<int, int> keyLetterAlters(const std::vector<int> &flats, const std::vector<int> &sharps)
{
    QMap<int, int> m;
    for (int l = 0; l < 7; ++l) m[l] = 0;
    static const int FL[7] = {6,2,5,1,4,0,3}; // B E A D G C F
    static const int SH[7] = {3,0,4,1,5,2,6}; // F C G D A E B
    for (size_t i = 0; i < flats.size() && i < 7; ++i) m[FL[i]] = -1;
    for (size_t i = 0; i < sharps.size() && i < 7; ++i) m[SH[i]] = 1;
    return m;
}

void keySignatureAccidentals(int tonic, bool minor, std::vector<int> &flats,
                             std::vector<int> &sharps)
{
    static const int base[12] = {0, -1, 2, -3, 4, -5, 6, 1, -2, 3, -4, 5};
    int fifths = base[((tonic % 12) + 12) % 12] + (minor ? -3 : 0);
    static const int ORDER_SHARP[7] = {6,1,8,3,10,5,0};
    static const int ORDER_FLAT[5] = {10,3,8,1,6};
    if (fifths > 0) {
        for (int i = 0; i < fifths && i < 7; ++i) sharps.push_back(ORDER_SHARP[i]);
    } else {
        for (int i = 0; i < -fifths && i < 5; ++i) flats.push_back(ORDER_FLAT[i]);
    }
}

struct Spelling {
    int letter = 0; // 0=C .. 6=B
    int alter = 0;
    bool show = false;
    int step = 0;
};

Spelling spellPitch(int pitch, const QMap<int, int> &kmap, QMap<int, int> &mstate)
{
    const int pc = ((pitch % 12) + 12) % 12;
    const int octave = int(std::floor(pitch / 12.0)) - 1;
    int letter = 0;
    int alter = 0;
    const int nat = letterOfPc(pc);
    if (nat >= 0) {
        letter = nat;
        alter = 0;
    } else {
        static const int naturals[7] = {0,2,4,5,7,9,11};
        int lower = 0, upper = 11;
        for (int n : naturals) {
            if (n < pc) lower = n;
            if (n > pc && n < upper) upper = n;
        }
        const int lowerLetter = letterOfPc(lower);
        const int upperLetter = letterOfPc(upper);
        if (kmap.value(upperLetter, 0) == -1 && kmap.value(lowerLetter, 0) != 1) {
            letter = upperLetter; alter = -1;
        } else {
            letter = lowerLetter; alter = 1;
        }
    }
    const int keyAlter = kmap.value(letter, 0);
    const int inMeas = mstate.contains(letter) ? mstate.value(letter) : keyAlter;
    bool show;
    if (alter == keyAlter && inMeas == keyAlter) show = false;
    else show = (inMeas != alter);
    mstate[letter] = alter;
    Spelling s;
    s.letter = letter;
    s.alter = alter;
    s.show = show;
    s.step = octave * 7 + letter;
    return s;
}

// Standard note values (in quarter-note beats) including a single
// augmentation dot, ordered from longest to shortest. The sheet splits
// held MIDI notes into these values (with ties) instead of rounding the
// whole duration to one plain notehead.
struct DurValue {
    double beats;
    const char *kind;
    int dots;
};
const DurValue kDurValues[] = {
    {6.0, "whole", 1},   {4.0, "whole", 0},
    {3.0, "half", 1},    {2.0, "half", 0},
    {1.5, "quarter", 1}, {1.0, "quarter", 0},
    {0.75, "eighth", 1}, {0.5, "eighth", 0},
    {0.375, "s16", 1},   {0.25, "s16", 0},
    {0.1875, "s32", 1},  {0.125, "s32", 0},
};

DurValue durValueOf(double beats)
{
    for (const DurValue &v : kDurValues)
        if (beats + 1e-6 >= v.beats) return v;
    return kDurValues[sizeof(kDurValues) / sizeof(kDurValues[0]) - 1];
}

double largestDurValueLE(double beats)
{
    for (const DurValue &v : kDurValues)
        if (v.beats <= beats + 1e-6) return v.beats;
    return 0.125;
}

// ---------------- fonts ----------------
struct FontSet {
    QString bravura;
    QString serif;
    bool loaded = false;
};

FontSet &fonts()
{
    static FontSet f;
    if (!f.loaded) {
        f.loaded = true;
        const QString dir = AppPaths::assetDir();
        auto add = [&](const QString &file, const QString &fallback) -> QString {
            const int id = QFontDatabase::addApplicationFont(dir + QLatin1Char('/') + file);
            if (id >= 0) {
                const QStringList fam = QFontDatabase::applicationFontFamilies(id);
                if (!fam.isEmpty()) return fam.first();
            }
            return fallback;
        };
        f.bravura = add(QStringLiteral("Bravura.otf"), QStringLiteral("Bravura"));
        f.serif = add(QStringLiteral("PlayfairDisplay.ttf"), QStringLiteral("Playfair Display"));
    }
    return f;
}

QChar glyphChar(const QString &name)
{
    static const QHash<QString, ushort> glyphs = {
        {QStringLiteral("treble"), 0xE050}, {QStringLiteral("bass"), 0xE062},
        {QStringLiteral("flat"), 0xE260}, {QStringLiteral("sharp"), 0xE262},
        {QStringLiteral("natural"), 0xE261},
        {QStringLiteral("flag8u"), 0xE240}, {QStringLiteral("flag8d"), 0xE241},
        {QStringLiteral("flag16u"), 0xE242}, {QStringLiteral("flag16d"), 0xE243},
        {QStringLiteral("flag32u"), 0xE244}, {QStringLiteral("flag32d"), 0xE245},
        {QStringLiteral("ped"), 0xE650},
        {QStringLiteral("rest_breve"), 0xE4E2}, {QStringLiteral("rest_whole"), 0xE4E3},
        {QStringLiteral("rest_half"), 0xE4E4}, {QStringLiteral("rest_quarter"), 0xE4E5},
        {QStringLiteral("rest_eighth"), 0xE4E6}, {QStringLiteral("rest_s16"), 0xE4E7},
        {QStringLiteral("rest_s32"), 0xE4E8}, {QStringLiteral("rest_s64"), 0xE4E9},
    };
    if (name.startsWith(QLatin1String("ts_"))) {
        bool ok = false;
        const int d = name.mid(3).toInt(&ok);
        if (ok && d >= 0 && d <= 9) return QChar(ushort(0xE080 + d));
        return QChar();
    }
    const auto it = glyphs.constFind(name);
    return it == glyphs.constEnd() ? QChar() : QChar(it.value());
}

} // namespace

// ---------------- SheetSong ----------------
double SheetSong::secToBeat(double s) const
{
    if (tempoMap.empty()) return s * (bpm / 60.0);
    double beats = 0.0;
    double lastT = tempoMap[0].sec;
    double lastB = 60e6 / tempoMap[0].tempo;
    for (size_t i = 1; i < tempoMap.size(); ++i) {
        if (s <= tempoMap[i].sec) break;
        beats += (tempoMap[i].sec - lastT) * lastB / 60.0;
        lastT = tempoMap[i].sec;
        lastB = 60e6 / tempoMap[i].tempo;
    }
    beats += (s - lastT) * lastB / 60.0;
    return beats;
}

QString SheetSong::keyName() const
{
    static const char *MAJOR[12] = {"C","Db","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
    static const char *MINOR[12] = {"C","C#","D","Eb","E","F","F#","G","G#","A","Bb","B"};
    const int pc = ((keyTonic % 12) + 12) % 12;
    return QString::fromLatin1(minor ? MINOR[pc] : MAJOR[pc])
         + (minor ? QStringLiteral(" minor") : QStringLiteral(" major"));
}

double SheetSong::beatToSec(double b) const
{
    double lo = 0.0, hi = duration + 2.0;
    if (hi < 2.0) hi = 2.0;
    for (int i = 0; i < 26; ++i) {
        const double m = (lo + hi) * 0.5;
        if (secToBeat(m) < b) lo = m; else hi = m;
    }
    return hi;
}

SheetSong SheetSong::fromMidiFile(const QString &path, int trackFilter)
{
    SheetSong song;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return song;
    const QByteArray data = file.readAll();
    if (data.size() < 14 || data.left(4) != "MThd") return song;

    const int hlen = int(be32(data, 4));
    const int ntrks = be16(data, 10);
    const int tpq = be16(data, 12);
    if (tpq <= 0 || (tpq & 0x8000)) return song;
    song.ticksPerBeat = tpq;

    enum Kind { On, Off, Cc64, TempoE, TimeSigE, KeySigE, NameE };
    struct Ev {
        qint64 tick = 0;
        Kind kind = On;
        int note = 0, vel = 0, ch = 0, val = 0;
        int track = 0;
        int num = 4, den = 4;
        int sf = 0, mi = 0;
        QString text;
    };
    std::vector<Ev> evs;
    int p = 8 + hlen;
    for (int tr = 0; tr < ntrks && p + 8 <= data.size(); ++tr) {
        const QByteArray tag = data.mid(p, 4);
        const int len = int(be32(data, p + 4));
        p += 8;
        const int end = qMin(p + len, int(data.size()));
        if (tag != "MTrk") { p = end; continue; }
        qint64 tick = 0;
        int status = 0;
        while (p < end) {
            const qint64 dt = readVar(data, p);
            tick += dt;
            if (p >= end) break;
            int s = quint8(data.at(p));
            if (s & 0x80) { status = s; ++p; }
            else s = status;
            const int hi = s & 0xF0;
            const int ch = s & 0x0F;
            if (hi == 0x90 || hi == 0x80) {
                if (p + 2 > end) break;
                const int note = quint8(data.at(p++));
                const int vel = quint8(data.at(p++));
                Ev e; e.tick = tick; e.kind = (hi == 0x90 && vel > 0) ? On : Off;
                e.note = note; e.vel = vel; e.ch = ch; e.track = tr;
                evs.push_back(e);
            } else if (hi == 0xB0) {
                if (p + 2 > end) break;
                const int ctrl = quint8(data.at(p++));
                const int val = quint8(data.at(p++));
                if (ctrl == 64) {
                    Ev e; e.tick = tick; e.kind = Cc64; e.val = val;
                    e.track = tr; e.ch = ch;
                    evs.push_back(e);
                }
            } else if (hi == 0xA0 || hi == 0xE0) {
                p += 2;
            } else if (hi == 0xC0 || hi == 0xD0) {
                p += 1;
            } else if (s == 0xFF) {
                if (p >= end) break;
                const int mtype = quint8(data.at(p++));
                const int mlen = int(readVar(data, p));
                if (p + mlen > end) break;
                if (mtype == 0x51 && mlen >= 3) {
                    Ev e; e.tick = tick; e.kind = TempoE;
                    e.num = (quint8(data.at(p)) << 16) | (quint8(data.at(p + 1)) << 8)
                          | quint8(data.at(p + 2));
                    e.track = tr;
                    evs.push_back(e);
                } else if (mtype == 0x58 && mlen >= 2) {
                    Ev e; e.tick = tick; e.kind = TimeSigE;
                    e.num = quint8(data.at(p));
                    e.den = 1 << quint8(data.at(p + 1));
                    e.track = tr;
                    evs.push_back(e);
                } else if (mtype == 0x59 && mlen >= 2) {
                    Ev e; e.tick = tick; e.kind = KeySigE;
                    e.sf = qint8(data.at(p));
                    e.mi = quint8(data.at(p + 1));
                    e.track = tr;
                    evs.push_back(e);
                } else if (mtype == 0x03) {
                    Ev e; e.tick = tick; e.kind = NameE;
                    e.text = QString::fromUtf8(data.constData() + p, mlen);
                    e.track = tr;
                    evs.push_back(e);
                }
                p += mlen;
            } else if (s == 0xF0 || s == 0xF7) {
                const int mlen = int(readVar(data, p));
                p += mlen;
            } else {
                break;
            }
        }
        p = end;
    }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev &a, const Ev &b) {
        return a.tick < b.tick;
    });

    // Tempo map -> seconds.
    std::vector<Tempo> tempos;
    for (const Ev &e : evs) if (e.kind == TempoE) tempos.push_back({double(e.tick), 0.0, double(e.num)});
    if (tempos.empty() || tempos.front().tick > 0)
        tempos.insert(tempos.begin(), {0.0, 0.0, 500000.0});
    double acc = 0.0;
    double lastTick = 0.0;
    double lastTempo = tempos.front().tempo;
    std::vector<Tempo> tmap;
    for (const Tempo &t : tempos) {
        acc += (t.tick - lastTick) * lastTempo / 1e6 / tpq;
        tmap.push_back({t.tick, acc, t.tempo});
        lastTick = t.tick;
        lastTempo = t.tempo;
    }
    song.tempoMap = tmap;
    auto tickToSec = [&](double tick) {
        int lo = 0, hi = int(tmap.size()) - 1;
        while (lo < hi) {
            const int m = (lo + hi + 1) >> 1;
            if (tmap[m].tick <= tick) lo = m; else hi = m - 1;
        }
        return tmap[lo].sec + (tick - tmap[lo].tick) * tmap[lo].tempo / 1e6 / tpq;
    };

    // Notes: pair note-on / note-off per (track, channel, pitch).
    std::map<int, std::deque<std::pair<qint64, int>>> open;
    std::vector<SheetNote> allNotes;
    for (const Ev &e : evs) {
        if (e.kind != On && e.kind != Off) continue;
        const int key = (e.track * 16 + e.ch) * 128 + e.note;
        if (e.kind == On) {
            open[key].push_back({e.tick, e.vel});
        } else {
            auto it = open.find(key);
            if (it != open.end() && !it->second.empty()) {
                const auto st = it->second.front();
                it->second.pop_front();
                const double s = tickToSec(double(st.first));
                const double en = std::max(s + 0.01, tickToSec(double(e.tick)));
                if (trackFilter < 0 || e.track == trackFilter)
                    allNotes.push_back({s, en, e.note, st.second});
            }
        }
    }
    std::sort(allNotes.begin(), allNotes.end(), [](const SheetNote &a, const SheetNote &b) {
        if (a.start != b.start) return a.start < b.start;
        return a.pitch < b.pitch;
    });
    song.notes = allNotes;
    double maxEnd = 0.0;
    for (const SheetNote &n : song.notes) maxEnd = std::max(maxEnd, n.end);

    // Pedals (CC64).
    std::map<int, double> pedalStart;
    std::vector<SheetPedal> pedals;
    for (const Ev &e : evs) {
        if (e.kind != Cc64) continue;
        if (trackFilter >= 0 && e.track != trackFilter) continue;
        const double t = tickToSec(double(e.tick));
        if (e.val >= 64) {
            if (!pedalStart.count(e.track)) pedalStart[e.track] = t;
        } else if (pedalStart.count(e.track)) {
            const double s = pedalStart[e.track];
            pedalStart.erase(e.track);
            if (t - s > 0.05) pedals.push_back({s, t});
        }
    }
    for (const auto &kv : pedalStart)
        if (maxEnd > kv.second) pedals.push_back({kv.second, maxEnd});
    song.pedals = pedals;

    // Time signature / key signature / name.
    bool haveTs = false, haveKs = false;
    for (const Ev &e : evs) {
        if (e.kind == TimeSigE && !haveTs) {
            song.beatsPerMeasure = std::max(1, e.num);
            song.beatUnit = std::max(1, e.den);
            haveTs = true;
        } else if (e.kind == KeySigE && !haveKs) {
            static const int majorSharp[8] = {0,7,2,9,4,11,6,1};
            static const int majorFlat[8] = {0,5,10,3,8,1,6,11};
            const int sf = qBound(-7, e.sf, 7);
            if (e.mi == 1) {
                const int majTonic = sf >= 0 ? majorSharp[sf] : majorFlat[-sf];
                song.keyTonic = (majTonic + 9) % 12;
                song.minor = true;
            } else {
                song.keyTonic = sf >= 0 ? majorSharp[sf] : majorFlat[-sf];
                song.minor = false;
            }
            haveKs = true;
        } else if (e.kind == NameE && song.title.isEmpty() && e.text.size() > 1) {
            song.title = e.text;
        }
    }
    if (!song.notes.empty()) {
        // Krumhansl-Schmuckler key detection, following solfege-site's
        // detectKey: duration-weighted pitch-class histogram, a x2 bonus for
        // the finalis (last sounding note), Pearson correlation against the
        // major/minor profiles, and the gap to the runner-up as confidence.
        static const double PROF_MAJ[12] = {6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88};
        static const double PROF_MIN[12] = {6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
        double hist[12] = {0};
        double totalWeight = 0.0;
        const SheetNote *finalis = nullptr;
        for (const SheetNote &n : song.notes) {
            const double w = std::max(n.end - n.start, 0.05)
                           * (0.4 + n.velocity / 127.0);
            hist[((n.pitch % 12) + 12) % 12] += w;
            totalWeight += w;
            if (!finalis || n.end > finalis->end) finalis = &n;
        }
        if (finalis && !song.notes.empty()) {
            const double meanWeight = totalWeight / double(song.notes.size());
            hist[((finalis->pitch % 12) + 12) % 12] += 2.0 * meanWeight;
        }
        auto corr = [](const double *a, const double *b) {
            double ma = 0, mb = 0;
            for (int i = 0; i < 12; ++i) { ma += a[i]; mb += b[i]; }
            ma /= 12.0; mb /= 12.0;
            double num = 0, da = 0, db = 0;
            for (int i = 0; i < 12; ++i) {
                num += (a[i] - ma) * (b[i] - mb);
                da += (a[i] - ma) * (a[i] - ma);
                db += (b[i] - mb) * (b[i] - mb);
            }
            return num / (std::sqrt(da * db) + 1e-9);
        };
        double best = -2.0, second = -2.0;
        int bestTonic = 0;
        bool bestMinor = false;
        for (int mode = 0; mode < 2; ++mode) {
            const double *prof = mode == 0 ? PROF_MAJ : PROF_MIN;
            for (int t = 0; t < 12; ++t) {
                double rot[12];
                for (int i = 0; i < 12; ++i) rot[i] = hist[(t + i) % 12];
                const double c = corr(rot, prof);
                if (c > best) {
                    second = best;
                    best = c;
                    bestTonic = t;
                    bestMinor = (mode == 1);
                } else if (c > second) {
                    second = c;
                }
            }
        }
        song.keyDetected = true;
        song.keyConfidence = best - second;
        if (!haveKs) {
            song.keyTonic = bestTonic;
            song.minor = bestMinor;
        }
    }

    song.bpm = 60e6 / tmap[0].tempo;
    song.duration = maxEnd + 1.0;

    // The sheet shows only the notation; no title/instrument name text.
    song.title.clear();
    song.composer.clear();
    song.subtitle.clear();
    return song;
}

SheetSong SheetSong::defaultScale()
{
    SheetSong song;
    song.ticksPerBeat = 480.0;
    song.tempoMap.push_back({0.0, 0.0, 500000.0});
    song.bpm = 120.0;
    song.beatsPerMeasure = 4;
    song.beatUnit = 4;
    song.keyTonic = 0; // C major
    song.minor = false;
    song.keyDetected = true;
    song.keyConfidence = 1.0;
    song.title.clear();
    song.composer.clear();
    song.subtitle.clear();
    // One 4/4 bar of eighth notes: C4 D4 E4 F4 G4 A4 B4 C5 (Do..Do).
    static const int pitches[8] = {60, 62, 64, 65, 67, 69, 71, 72};
    for (int i = 0; i < 8; ++i) {
        SheetNote n;
        n.start = i * 0.25;
        n.end = n.start + 0.24;
        n.pitch = pitches[i];
        n.velocity = 96;
        song.notes.push_back(n);
    }
    song.duration = 2.0;
    return song;
}

// ---------------- renderer implementation ----------------
struct SheetMusicRenderer::Impl {
    struct Geo {
        double W = 1080, H = 1920, ls = 29.376;
        double playheadX = 453.6, pxPerSec = 300.0;
        double trebleBottom = 0, bassTop = 0, trebleTop = 0, bassBottom = 0, sysCenterY = 0;
    };
    struct Head {
        const SheetNote *note = nullptr;
        int staff = 0;
        double x = 0, y = 0, steps = 0, beat = 0, durBeats = 0;
        double anchorSec = 0;  // actual time used for this head's x slot / spacing
        double drawOffset = 0; // notehead x offset for chords containing seconds
        double dotX = 0;       // absolute x of the first augmentation dot
        QString durType;
        int dots = 0;          // augmentation dots after the notehead
        bool tieIn = false;    // continuation of a tied long note
        int letter = 0, alter = 0;
        bool show = false;
        QVector<double> ledger;
        int stemDir = 0;
        double stemX = 0, stemTipY = 0;
        int beam = -1;
        bool hasAcc = false, accShow = false;
        QString accKind;
        double accX = 0, accY = 0; // absolute position of the accidental glyph
        bool staccato = false;
    };
    struct Beam {
        int staff = 0, count = 1, stemDir = 1;
        double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    };
    struct Rest {
        double x = 0, y = 0;
        QString kind;
        int staff = 0;
        double beat = 0, dur = 0; // start beat and duration in beats
    };
    struct LBox {
        double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        bool overlaps(const LBox &o, double mx, double my) const
        {
            return x0 < o.x1 + mx && x1 > o.x0 - mx
                && y0 < o.y1 + my && y1 > o.y0 - my;
        }
    };
    struct AnchorExt { double left = 0, right = 0; };
    struct Barline { double x = 0, t = 0; bool isSystem = false; };
    struct Clef { double x = 0, tsX = 0; int staff = 0; bool showTs = false; };
    struct KeyAcc { double x = 0, y = 0; int staff = 0; QString kind; };
    struct Dynamic { double x = 0, y = 0; int staff = 0; QString text; };
    struct Hairpin { double x0 = 0, x1 = 0, y = 0; QString kind; int staff = 0; };
    struct PedalMark { double x0 = 0, x1 = 0, y = 0; };
    struct Tie { double x0 = 0, y0 = 0, x1 = 0, y1 = 0; int dir = -1; };
    struct Score {
        std::vector<Head> notes;
        std::vector<Rest> rests;
        std::vector<Beam> beams;
        std::vector<Tie> ties;
        std::vector<Barline> barlines;
        std::vector<Clef> clefs;
        std::vector<KeyAcc> keyaccs;
        std::vector<Dynamic> dynamics;
        std::vector<Hairpin> hairpins;
        std::vector<PedalMark> pedals;
    };
    struct Particle {
        double x = 0, y = 0, vx = 0, vy = 0, age = 0, life = 1, size = 2.2, bright = 1;
    };
    struct Star { double x = 0, y = 0, sz = 0, ph = 0, sp = 1, br = 0.5; };
    struct Glint { double x = 0, y = 0, ph = 0; };

    SheetSong song;
    bool hasSong = false;
    Theme theme = themeByName(QStringLiteral("royal-purple"));
    int W = 1080, H = 1920;
    double zoom = 1.0;
    double offsetX = 0.0, offsetY = 0.0;
    bool international = false;
    int noteNameStyle = 0; // 0 simple regular, 1 bold/outlined
    bool showNoteNames = true;
    SheetOverlay overlay = SheetOverlay::None;
    Geo geo;
    // Linear time -> horizontal score position: scrolling speed stays
    // constant so the notes always match the trumpet audio. Very close
    // onsets (chords / humanised jitter) are snapped to one shared slot
    // instead of distorting the timeline.
    std::vector<double> mapT, mapX;
    std::unordered_map<const SheetNote *, double> snappedStart;
    std::map<double, AnchorExt> anchorExt; // horizontal extents per onset slot
    std::vector<double> measureTimes;     // internal barline times
    Score score;
    bool scoreReady = false;
    bool showBass = false; // false when the song has no notes below middle C

    // nebula
    bool nebReady = false;
    int nebTW = 0, nebTH = 0;
    QImage nebField;
    std::vector<Star> stars;
    std::vector<Glint> glints;
    QHash<QString, QImage> nebCache;

    // particles / timing
    std::vector<Particle> particles;
    std::vector<const SheetNote *> sortedNotes;
    size_t onsetCursor = 0;
    double lastT = -1e9;
    QRandomGenerator rng{1234567};

    bool darkInk() const
    {
        return theme.plain || overlay == SheetOverlay::BlackNotes
            || overlay == SheetOverlay::WhitePaper;
    }

    double yOnStaff(int steps, int staff) const
    {
        return staff == 0 ? geo.trebleBottom - steps * (geo.ls / 2.0)
                          : geo.bassTop + 4.0 * geo.ls - steps * (geo.ls / 2.0);
    }

    void updateGeometry()
    {
        // Portrait (piano-viz) uses W; landscape windows use the shorter side
        // so the staves and title still fit without overlapping.
        const double base = std::min(double(W), double(H));
        const double ls = 0.0272 * base * zoom;
        const double sysCenter = 0.545 * H;
        const double gap = 4.6 * ls;
        showBass = false;
        for (const SheetNote &n : song.notes) {
            if (n.pitch < 60) { showBass = true; break; }
        }
        geo.W = W; geo.H = H; geo.ls = ls;
        geo.playheadX = 0.42 * W;
        geo.pxPerSec = 300.0 * (base / 1080.0) * zoom;
        // Without any low notes the bass staff would be empty, so show only
        // the treble staff centred in the available space.
        geo.trebleBottom = showBass ? sysCenter - gap / 2.0 : sysCenter;
        geo.trebleTop = geo.trebleBottom - 4.0 * ls;
        geo.bassTop = sysCenter + gap / 2.0;
        geo.bassBottom = geo.bassTop + 4.0 * ls;
        geo.sysCenterY = showBass ? sysCenter : sysCenter - 2.0 * ls;
    }

    struct Dyn { double t; QString value; };
    static std::vector<Dyn> extractDynamics(const std::vector<SheetNote> &notes)
    {
        static const int BANDS[7] = {25, 40, 55, 72, 88, 103, 999};
        static const char *LABELS[7] = {"pp", "p", "mp", "mf", "f", "ff", "fff"};
        std::vector<const SheetNote *> seq;
        seq.reserve(notes.size());
        for (const SheetNote &n : notes) seq.push_back(&n);
        std::stable_sort(seq.begin(), seq.end(), [](const SheetNote *a, const SheetNote *b) {
            return a->start < b->start;
        });
        std::vector<Dyn> marks;
        int lastBand = -1;
        double lastT = -99.0;
        auto bandOf = [&](int v) { for (int i = 0; i < 7; ++i) if (v < BANDS[i]) return i; return 6; };
        for (size_t i = 0; i < seq.size(); ++i) {
            const SheetNote &n = *seq[i];
            std::vector<int> win;
            const size_t j0 = i > 3 ? i - 3 : 0;
            const size_t j1 = std::min(seq.size(), i + 4);
            for (size_t j = j0; j < j1; ++j)
                if (std::abs(seq[j]->start - n.start) < 1.2) win.push_back(seq[j]->velocity);
            if (win.empty()) continue;
            std::sort(win.begin(), win.end());
            const int b = bandOf(win[win.size() / 2]);
            if (b != lastBand) {
                if (lastBand < 0 || (n.start - lastT > 1.1 && std::abs(b - lastBand) >= 1)) {
                    marks.push_back({n.start, QString::fromLatin1(LABELS[b])});
                    lastT = n.start;
                }
                lastBand = b;
            }
        }
        return marks;
    }

    // ---- glyph metrics (Bravura: 1 staff space = 250 font units) ----
    static double accWidthLs(const QString &k)
    {
        if (k == QLatin1String("flat")) return 0.904;
        if (k == QLatin1String("natural")) return 0.672;
        return 0.996; // sharp
    }
    static double accBaseShiftLs(const QString &k)
    {
        if (k == QLatin1String("flat")) return 0.528;
        if (k == QLatin1String("natural")) return 0.012;
        return 0.004;
    }
    static double accHalfHeightLs(const QString &k)
    {
        if (k == QLatin1String("flat")) return 1.228;
        if (k == QLatin1String("natural")) return 1.352;
        return 1.396;
    }
    double accBaselineY(const QString &k, double y) const
    {
        return y + accBaseShiftLs(k) * geo.ls;
    }
    LBox accBoxAt(const QString &k, double originX, double baselineY) const
    {
        const double ls = geo.ls;
        const double half = accHalfHeightLs(k) * ls;
        LBox b;
        b.x0 = originX;
        b.x1 = originX + accWidthLs(k) * ls;
        b.y0 = baselineY - half;
        b.y1 = baselineY + half;
        return b;
    }
    static double restWidthLs(const QString &kind)
    {
        if (kind == QLatin1String("breve")) return 0.50;
        if (kind == QLatin1String("whole") || kind == QLatin1String("half")) return 1.128;
        if (kind == QLatin1String("quarter")) return 1.08;
        if (kind == QLatin1String("eighth")) return 0.988;
        if (kind == QLatin1String("s16")) return 1.28;
        if (kind == QLatin1String("s32")) return 1.452;
        return 1.692; // s64
    }
    static void restVerticalLs(const QString &kind, double &top, double &bottom)
    {
        // Ink extents relative to the text baseline, screen coordinates (y down).
        if (kind == QLatin1String("breve")) { top = -1.0; bottom = 0.0; }
        else if (kind == QLatin1String("whole")) { top = -0.036; bottom = 0.54; }
        else if (kind == QLatin1String("half")) { top = -0.568; bottom = 0.008; }
        else if (kind == QLatin1String("quarter")) { top = -1.492; bottom = 1.5; }
        else if (kind == QLatin1String("eighth")) { top = -0.696; bottom = 1.004; }
        else if (kind == QLatin1String("s16")) { top = -0.716; bottom = 2.0; }
        else if (kind == QLatin1String("s32")) { top = -1.704; bottom = 2.0; }
        else { top = -1.72; bottom = 3.012; }
    }
    LBox restInkBoxAt(const Rest &r, double originX) const
    {
        const double ls = geo.ls;
        double top = 0, bottom = 0;
        restVerticalLs(r.kind, top, bottom);
        LBox b;
        b.x0 = originX;
        b.x1 = originX + restWidthLs(r.kind) * ls;
        b.y0 = r.y + top * ls;
        b.y1 = r.y + bottom * ls;
        return b;
    }

    void buildSnapMap()
    {
        snappedStart.clear();
        std::vector<const SheetNote *> seq;
        seq.reserve(song.notes.size());
        for (const SheetNote &n : song.notes) seq.push_back(&n);
        std::stable_sort(seq.begin(), seq.end(), [](const SheetNote *a, const SheetNote *b) {
            return a->start < b->start;
        });
        // Only notes that are practically simultaneous belong to the same
        // chord. Measuring the window in beats (just under a 64th note)
        // keeps fast runs of 16ths/32nds as separate, properly stemmed notes
        // at any tempo instead of collapsing them into one blob.
        const double clusterBeats = 0.06;
        double clusterT = -1e9;
        double clusterB = 0.0;
        for (const SheetNote *n : seq) {
            const double b = song.secToBeat(n->start);
            if (clusterT < -1e8 || b - clusterB > clusterBeats) {
                clusterT = n->start;
                clusterB = b;
            }
            snappedStart[n] = clusterT;
        }
    }

    // Piecewise-linear time -> x map. Anchor points keep every onset aligned
    // with the playhead; gaps between anchors are widened when the engraving
    // (accidentals, flags, rests, barlines) needs more room, so nothing ever
    // overlaps horizontally.
    void buildTimeMap(const std::vector<double> &times, const std::vector<double> &gaps)
    {
        mapT.clear();
        mapX.clear();
        const double base = std::max(1.0, geo.pxPerSec);
        const double lastT = times.empty() ? 0.0 : times.back();
        const double endT = std::max({song.duration + 2.0, 2.0, lastT + 2.0});
        mapT.push_back(0.0);
        mapX.push_back(0.0);
        for (size_t i = 1; i < times.size(); ++i) {
            const double dt = std::max(0.0, times[i] - times[i - 1]);
            double dx = dt * base;
            if (i - 1 < gaps.size()) dx = std::max(dx, gaps[i - 1]);
            mapT.push_back(times[i]);
            mapX.push_back(mapX.back() + dx);
        }
        const double tail = std::max(0.0, endT - mapT.back());
        mapT.push_back(mapT.back() + tail);
        mapX.push_back(mapX.back() + tail * base);
    }

    double mapXAt(double t) const
    {
        if (mapT.empty()) return t * geo.pxPerSec;
        if (t <= mapT.front())
            return mapX.front() + (t - mapT.front()) * geo.pxPerSec;
        if (t >= mapT.back())
            return mapX.back() + (t - mapT.back()) * geo.pxPerSec;
        const auto it = std::upper_bound(mapT.begin(), mapT.end(), t);
        const size_t i = size_t(it - mapT.begin());
        if (i == 0) return mapX.front();
        const double t0 = mapT[i - 1], t1 = mapT[i];
        const double x0 = mapX[i - 1], x1 = mapX[i];
        const double f = (t - t0) / std::max(1e-9, t1 - t0);
        return x0 + (x1 - x0) * f;
    }

    std::vector<LBox> collectObstacleBoxes() const
    {
        const double ls = geo.ls;
        std::vector<LBox> boxes;
        const double staffBottom = showBass ? geo.bassBottom : geo.trebleBottom;
        for (const Head &h : score.notes) {
            const double noteX = h.x + h.drawOffset;
            // Notehead (rotated ellipse).
            boxes.push_back({noteX - 0.60 * ls, noteX + 0.60 * ls, h.y - 0.50 * ls, h.y + 0.50 * ls});
            for (double ly : h.ledger)
                boxes.push_back({noteX - 0.74 * ls, noteX + 0.74 * ls, ly - 0.08 * ls, ly + 0.08 * ls});
            if (h.durType != QLatin1String("whole") && h.stemDir != 0) {
                const double sx = h.stemX;
                const double y0 = h.beam >= 0 ? h.y : h.y - h.stemDir * 0.168 * ls;
                const double y1 = h.stemTipY;
                boxes.push_back({sx - 0.06 * ls, sx + 0.06 * ls,
                                 std::min(y0, y1), std::max(y0, y1)});
            }
            if (h.beam < 0 &&
                (h.durType == QLatin1String("eighth") || h.durType == QLatin1String("s16")
                 || h.durType == QLatin1String("s32"))) {
                const bool up = h.stemDir > 0;
                double wls = 1.22, ymaxUp = 3.24, yminDown = 3.23;
                if (h.durType == QLatin1String("s16")) { wls = up ? 1.116 : 1.164; ymaxUp = 3.25; yminDown = 3.25; }
                else if (h.durType == QLatin1String("s32")) { wls = up ? 1.044 : 1.092; ymaxUp = 3.25; yminDown = 3.25; }
                const double fx = h.stemX;
                if (up)
                    boxes.push_back({fx, fx + wls * ls, h.stemTipY - 0.04 * ls, h.stemTipY + ymaxUp * ls});
                else
                    boxes.push_back({fx, fx + wls * ls, h.stemTipY - yminDown * ls, h.stemTipY + 0.06 * ls});
            }
            if (h.dots > 0) {
                const int st = int(std::llround(h.steps));
                const double dy = (st % 2 == 0) ? -0.5 * ls : 0.0;
                const double baseDotX = h.dotX > 0 ? h.dotX : noteX + 0.94 * ls;
                for (int d = 0; d < h.dots; ++d) {
                    const double dx = baseDotX + d * 0.34 * ls;
                    boxes.push_back({dx - 0.18 * ls, dx + 0.18 * ls,
                                     h.y + dy - 0.18 * ls, h.y + dy + 0.18 * ls});
                }
            }
            if (h.hasAcc && h.accShow) {
                boxes.push_back(accBoxAt(h.accKind, h.accX, h.accY));
            }
            if (h.staccato) {
                const double yy = h.stemDir ? h.y - h.stemDir * 1.25 * ls : h.y - 1.25 * ls;
                boxes.push_back({noteX - 0.14 * ls, noteX + 0.14 * ls, yy - 0.14 * ls, yy + 0.14 * ls});
            }
        }
        for (const Beam &bg : score.beams) {
            const double thick = 0.5 * ls, gapb = 0.75 * ls;
            for (int k = 0; k < bg.count; ++k) {
                const double off = -bg.stemDir * k * gapb;
                const double ya = bg.y0 + off, yb = bg.y1 + off;
                boxes.push_back({std::min(bg.x0, bg.x1), std::max(bg.x0, bg.x1),
                                 std::min(ya, yb) - thick / 2, std::max(ya, yb) + thick / 2});
            }
        }
        for (const Clef &cm : score.clefs) {
            const double base = cm.staff == 0 ? geo.trebleBottom : geo.bassTop + 4.0 * ls;
            if (cm.staff == 0)
                boxes.push_back({cm.x, cm.x + 2.684 * ls, base - 4.392 * ls, base + 2.632 * ls});
            else
                boxes.push_back({cm.x - 0.02 * ls, cm.x + 2.756 * ls, base - 1.048 * ls, base + 2.54 * ls});
            if (cm.showTs) {
                for (int k = 0; k < 2; ++k) {
                    const double by = base - (k == 0 ? 2.5 : 0.5) * ls;
                    boxes.push_back({cm.tsX + 0.08 * ls, cm.tsX + 1.72 * ls, by - 1.0 * ls, by + 1.0 * ls});
                }
            }
        }
        for (const KeyAcc &ka : score.keyaccs) {
            const double by = accBaselineY(ka.kind, ka.y);
            boxes.push_back(accBoxAt(ka.kind, ka.x, by));
        }
        for (const Barline &bl : score.barlines) {
            const double w = 0.13 * ls * (bl.isSystem ? 1.5 : 1.0);
            boxes.push_back({bl.x - w * 0.5, bl.x + w * 0.5,
                             geo.trebleTop - 1.0 * ls, staffBottom + 1.4 * ls});
        }
        return boxes;
    }

    void layoutScore()
    {
        score = Score();
        scoreReady = true;
        measureTimes.clear();
        anchorExt.clear();
        updateGeometry();
        const double ls = geo.ls;
        const double bpm = song.bpm > 1.0 ? song.bpm : 120.0;
        const double bpmM = std::max(1, song.beatsPerMeasure);
        std::vector<int> flats, sharps;
        keySignatureAccidentals(song.keyTonic, song.minor, flats, sharps);
        const QMap<int, int> kmap = keyLetterAlters(flats, sharps);
        auto xAt = [&](double t) { return geo.playheadX + mapXAt(t); };

        // Split every MIDI note into engraved values matching its real held
        // length: quantise to a 32nd-note beat grid, break at barlines and
        // decompose into plain/dotted note values tied together.
        struct Span {
            const SheetNote *note = nullptr;
            double anchorSec = 0;
            double beat = 0;
            double durBeats = 0;
            bool tieIn = false;
        };
        std::vector<Span> spans;
        spans.reserve(song.notes.size());
        const double kGrid = 0.125; // 32nd note in quarter-note beats
        for (const SheetNote &n : song.notes) {
            const auto snapIt = snappedStart.find(&n);
            const double st = snapIt != snappedStart.end() ? snapIt->second : n.start;
            const double held = std::max(0.0, n.end - n.start);
            const double en = st + held;
            const double sb = song.secToBeat(st);
            const double eb = song.secToBeat(en);
            const double qs = std::round(sb / kGrid) * kGrid;
            const double qd = std::max(kGrid,
                std::round(std::max(0.0, eb - sb) / kGrid) * kGrid);
            const double qe = qs + qd;
            std::vector<std::pair<double, double>> pieces;
            double cur = qs;
            while (cur < qe - 1e-6) {
                const double nextBar =
                    (std::floor(cur / bpmM + 1e-9) + 1.0) * bpmM;
                const double chunkEnd = std::min(qe, nextBar);
                double c = cur;
                while (c < chunkEnd - 1e-6) {
                    const double rem = chunkEnd - c;
                    const double dur = std::min(largestDurValueLE(rem), rem);
                    pieces.push_back({c, dur});
                    c += dur;
                    if (dur <= 1e-9) break;
                }
                cur = chunkEnd;
            }
            if (pieces.empty()) pieces.push_back({qs, kGrid});
            for (size_t k = 0; k < pieces.size(); ++k) {
                Span sp;
                sp.note = &n;
                sp.beat = pieces[k].first;
                sp.durBeats = pieces[k].second;
                // First head stays at the exact onset; continuations sit at
                // the rhythmic boundary (so ties line up with barlines).
                sp.anchorSec = k == 0 ? st : song.beatToSec(sp.beat);
                sp.tieIn = k > 0;
                spans.push_back(sp);
            }
        }

        std::vector<Head> laid;
        laid.reserve(spans.size());
        std::map<int, QMap<int, int>> measState;
        std::unordered_map<long long, bool> seenSlots;
        for (const Span &span : spans) {
            const SheetNote &n = *span.note;
            const long long slotKey =
                (long long)std::llround(span.anchorSec * 1000.0) * 128 + n.pitch;
            if (seenSlots.find(slotKey) != seenSlots.end()) continue;
            seenSlots[slotKey] = true;
            Head h;
            h.note = &n;
            h.staff = n.pitch >= 60 ? 0 : 1;
            h.x = xAt(span.anchorSec);
            h.anchorSec = span.anchorSec;
            h.beat = span.beat;
            h.durBeats = span.durBeats;
            h.tieIn = span.tieIn;
            const int measIdx = int(std::floor(h.beat / bpmM));
            const Spelling sp = spellPitch(n.pitch, kmap, measState[measIdx]);
            const int base = h.staff == 0 ? 30 : 18;
            h.steps = sp.step - base;
            h.y = yOnStaff(qRound(h.steps * 2.0) / 2.0, h.staff);
            h.letter = sp.letter;
            h.alter = sp.alter;
            h.show = sp.show;
            if (h.steps < 0) {
                for (int s = -2; s > h.steps - 1; s -= 2) h.ledger.push_back(yOnStaff(s, h.staff));
            } else if (h.steps > 8) {
                for (int s = 10; s < h.steps + 1; s += 2) h.ledger.push_back(yOnStaff(s, h.staff));
            }
            laid.push_back(h);
        }

        // Chords: group heads on same staff and same x.
        struct Item { int staff = 0; double x = 0, beat = 0, durBeats = 0; std::vector<int> heads; };
        std::stable_sort(laid.begin(), laid.end(), [](const Head &a, const Head &b) {
            if (a.staff != b.staff) return a.staff < b.staff;
            return a.x < b.x;
        });
        std::vector<Item> items;
        for (size_t i = 0; i < laid.size();) {
            size_t j = i + 1;
            while (j < laid.size() && laid[j].staff == laid[i].staff
                   && std::abs(laid[j].x - laid[i].x) < 1e-6) ++j;
            Item it;
            it.staff = laid[i].staff;
            it.x = laid[i].x;
            it.beat = laid[i].beat;
            for (size_t k = i; k < j; ++k) it.durBeats = std::max(it.durBeats, laid[k].durBeats);
            const DurValue dv = durValueOf(it.durBeats);
            for (size_t k = i; k < j; ++k) {
                laid[k].durBeats = it.durBeats;
                laid[k].durType = QString::fromLatin1(dv.kind);
                laid[k].dots = dv.dots;
                it.heads.push_back(int(k));
            }
            items.push_back(it);
            i = j;
        }

        // Chord noteheads a second apart are staggered left/right so they
        // never overlap each other.
        for (Item &it : items) {
            std::vector<int> hs = it.heads;
            std::sort(hs.begin(), hs.end(), [&](int a, int b) {
                return laid[a].y < laid[b].y;
            });
            size_t k = 0;
            while (k < hs.size()) {
                size_t m = k + 1;
                while (m < hs.size() && laid[hs[m]].y - laid[hs[m - 1]].y < 0.95 * ls) ++m;
                if (m - k >= 2) {
                    // Second intervals share a stem but their noteheads must
                    // sit side by side without overlapping (head width is
                    // about 1.15 staff spaces).
                    for (size_t n = k; n < m; ++n)
                        laid[hs[n]].drawOffset = ((n - k) % 2 == 0 ? 0.72 : -0.72) * ls;
                }
                k = m;
            }
        }

        // Augmentation dots of a chord sit in one column to the right of the
        // widest notehead; dots that would land on the same space are nudged
        // further right so they never overlap each other or a notehead.
        for (const Item &it : items) {
            double maxX = -1e18;
            for (int hi : it.heads)
                maxX = std::max(maxX, laid[hi].x + laid[hi].drawOffset);
            std::vector<std::pair<double, int>> used;
            for (int hi : it.heads) {
                Head &h = laid[hi];
                if (h.dots <= 0) continue;
                const int st = int(std::llround(h.steps));
                const double dy = (st % 2 == 0) ? -0.5 * ls : 0.0;
                const double dotY = h.y + dy;
                int col = 0;
                for (;;) {
                    bool clash = false;
                    for (const auto &u : used) {
                        if (u.second == col && std::abs(u.first - dotY) < 0.6 * ls) {
                            clash = true;
                            break;
                        }
                    }
                    if (!clash) break;
                    ++col;
                }
                h.dotX = maxX + 0.94 * ls + col * 0.34 * ls;
                used.push_back({dotY, col});
            }
        }

        const int staffCount = showBass ? 2 : 1;
        auto stemXOf = [&](const Item &it, int dir) {
            double cx = dir > 0 ? -1e9 : 1e9;
            for (int hi : it.heads) {
                const double hx = it.x + laid[hi].drawOffset;
                if (dir > 0) cx = std::max(cx, hx); else cx = std::min(cx, hx);
            }
            return cx + dir * 0.53 * ls;
        };
        // Beams and stems.
        for (int staff = 0; staff < staffCount; ++staff) {
            std::vector<int> sitems;
            for (size_t i = 0; i < items.size(); ++i)
                if (items[i].staff == staff) sitems.push_back(int(i));
            std::stable_sort(sitems.begin(), sitems.end(), [&](int a, int b) {
                if (items[a].x != items[b].x) return items[a].x < items[b].x;
                return items[a].beat < items[b].beat;
            });
            std::vector<std::vector<int>> groups;
            std::vector<int> cur;
            for (int idx : sitems) {
                const Item &it = items[idx];
                if (it.durBeats > 0.5) {
                    if (!cur.empty()) { groups.push_back(cur); cur.clear(); }
                    groups.push_back({idx});
                    continue;
                }
                if (cur.empty()) { cur.push_back(idx); continue; }
                const Item &prev = items[cur.back()];
                const double gap = it.beat - prev.beat;
                const double span = it.beat - items[cur.front()].beat;
                const bool sameMeas = std::floor(it.beat / bpmM) == std::floor(items[cur.front()].beat / bpmM);
                const double maxSpan = (it.durBeats < 0.5 && items[cur.front()].durBeats < 0.5) ? 1.0 : 2.0;
                if (gap <= 0.62 && span <= maxSpan && sameMeas && cur.size() < 9) cur.push_back(idx);
                else { groups.push_back(cur); cur = {idx}; }
            }
            if (!cur.empty()) groups.push_back(cur);

            auto refY = [&](const Item &it, bool up) {
                double y = up ? 1e9 : -1e9;
                for (int hi : it.heads) {
                    const double hy = laid[hi].y;
                    if (up) y = std::min(y, hy); else y = std::max(y, hy);
                }
                return y;
            };
            for (const auto &g : groups) {
                double sumSteps = 0;
                int headCount = 0;
                for (int idx : g)
                    for (int hi : items[idx].heads) { sumSteps += laid[hi].steps; ++headCount; }
                const double meanSteps = headCount ? sumSteps / headCount : 0.0;
                if (g.size() == 1) {
                    const bool up = meanSteps < 4.0;
                    const int d = up ? 1 : -1;
                    const double ref = refY(items[g[0]], up);
                    const double tip = ref - d * 3.3 * ls;
                    const double sx = stemXOf(items[g[0]], d);
                    for (int hi : items[g[0]].heads) {
                        laid[hi].stemDir = d;
                        laid[hi].stemX = sx;
                        laid[hi].stemTipY = tip;
                        laid[hi].beam = -1;
                    }
                    continue;
                }
                const bool up = meanSteps < 4.2;
                const int d = up ? 1 : -1;
                double minD = 1e9;
                for (int idx : g) minD = std::min(minD, items[idx].durBeats);
                const int count = minD < 0.13 ? 3 : (minD < 0.47 ? 2 : 1);
                const Item &first = items[g.front()];
                const Item &last = items[g.back()];
                double y0 = refY(first, up) - d * 3.3 * ls;
                double y1 = refY(last, up) - d * 3.3 * ls;
                const double maxSlope = 1.5 * ls;
                if (std::abs(y1 - y0) > maxSlope) {
                    const double mid = (y0 + y1) * 0.5;
                    const double dy = (y1 > y0 ? 1.0 : -1.0) * maxSlope;
                    y0 = mid - dy * 0.5;
                    y1 = mid + dy * 0.5;
                }
                double worst = 0.0;
                const double span = std::max(0.001, last.x - first.x);
                for (int idx : g) {
                    const double f = (items[idx].x - first.x) / span;
                    const double by = y0 + (y1 - y0) * f;
                    for (int hi : items[idx].heads) {
                        const double hy = laid[hi].y;
                        if (up) worst = std::min(worst, (hy - 1.7 * ls) - by);
                        else worst = std::max(worst, (hy + 1.7 * ls) - by);
                    }
                }
                if (up && worst < 0) { y0 += worst; y1 += worst; }
                else if (!up && worst > 0) { y0 += worst; y1 += worst; }
                Beam bg;
                bg.staff = staff;
                bg.count = count;
                bg.x0 = stemXOf(first, d);
                bg.x1 = stemXOf(last, d);
                bg.y0 = y0; bg.y1 = y1; bg.stemDir = d;
                const int beamIndex = int(score.beams.size());
                for (int idx : g) {
                    const double f = (items[idx].x - first.x) / span;
                    const double tip = y0 + (y1 - y0) * f;
                    const double sx = stemXOf(items[idx], d);
                    for (int hi : items[idx].heads) {
                        laid[hi].stemDir = d;
                        laid[hi].stemX = sx;
                        laid[hi].stemTipY = tip;
                        laid[hi].beam = beamIndex;
                    }
                }
                score.beams.push_back(bg);
            }
        }

        for (Head &h : laid) {
            if (h.alter != 0 || h.show) {
                h.hasAcc = true;
                h.accShow = h.show;
                h.accKind = h.alter == -1 ? QStringLiteral("flat")
                           : h.alter == 1 ? QStringLiteral("sharp")
                                          : QStringLiteral("natural");
            }
            h.staccato = h.durBeats < 0.14;
            if (h.beam < 0) h.beam = -1;
            score.notes.push_back(h);
        }

        // Ties between the continuation heads of a split long note.
        {
            std::unordered_map<const SheetNote *, std::vector<int>> groups;
            for (int i = 0; i < int(score.notes.size()); ++i)
                groups[score.notes[size_t(i)].note].push_back(i);
            for (auto &kv : groups) {
                std::vector<int> &g = kv.second;
                if (g.size() < 2) continue;
                std::sort(g.begin(), g.end(), [&](int a, int b) {
                    return score.notes[size_t(a)].x < score.notes[size_t(b)].x;
                });
                for (size_t k = 0; k + 1 < g.size(); ++k) {
                    const Head &a = score.notes[size_t(g[k])];
                    const Head &b = score.notes[size_t(g[k + 1])];
                    if (a.staff != b.staff || std::abs(a.y - b.y) > 0.1 * ls) continue;
                    Tie tie;
                    // Start after any augmentation dots so the tie never
                    // collides with the dot next to the notehead.
                    tie.x0 = a.x + a.drawOffset
                              + (a.dots > 0 ? 0.62 + 0.34 * a.dots + 0.38 : 0.62) * ls;
                    tie.x1 = b.x + b.drawOffset - 0.62 * ls;
                    tie.y0 = a.y;
                    tie.y1 = b.y;
                    const int dir = a.stemDir != 0 ? a.stemDir : b.stemDir;
                    tie.dir = dir > 0 ? 1 : -1; // opposite the stems
                    score.ties.push_back(tie);
                }
            }
        }

        // Accidental placement: keep clear of the notehead and ledger lines,
        // and put colliding accidentals of a chord in separate columns.
        {
            std::vector<int> order;
            for (int i = 0; i < int(score.notes.size()); ++i)
                if (score.notes[i].hasAcc && score.notes[i].accShow) order.push_back(i);
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                if (std::abs(score.notes[a].x - score.notes[b].x) > 1e-6)
                    return score.notes[a].x < score.notes[b].x;
                return score.notes[a].y < score.notes[b].y;
            });
            size_t p = 0;
            while (p < order.size()) {
                size_t q = p + 1;
                while (q < order.size()
                       && std::abs(score.notes[order[q]].x - score.notes[order[p]].x) < 1e-6) ++q;
                std::vector<int> grp(order.begin() + long(p), order.begin() + long(q));
                std::sort(grp.begin(), grp.end(), [&](int a, int b) {
                    return score.notes[a].y < score.notes[b].y;
                });
                std::vector<std::vector<LBox>> cols;
                for (int idx : grp) {
                    Head &h = score.notes[idx];
                    const double noteX = h.x + h.drawOffset;
                    const double w = accWidthLs(h.accKind) * ls;
                    for (int col = 0; col < 16; ++col) {
                        if (col >= int(cols.size())) cols.push_back({});
                        const double rightEdge = noteX - 0.82 * ls - col * 1.15 * ls;
                        const double origin = rightEdge - w;
                        const double baseY = accBaselineY(h.accKind, h.y);
                        const LBox box = accBoxAt(h.accKind, origin, baseY);
                        bool hit = false;
                        for (const LBox &o : cols[size_t(col)]) {
                            if (box.y0 < o.y1 + 0.10 * ls && box.y1 > o.y0 - 0.10 * ls) {
                                hit = true;
                                break;
                            }
                        }
                        if (!hit) {
                            h.accX = origin;
                            h.accY = baseY;
                            cols[size_t(col)].push_back(box);
                            break;
                        }
                    }
                }
                p = q;
            }
        }

        // Horizontal extents of every onset slot (noteheads, stems, flags,
        // ledger lines and accidentals). Used to widen the time->x map so the
        // engraving can never overlap horizontally.
        for (const Head &h : score.notes) {
            AnchorExt &e = anchorExt[h.anchorSec];
            const double noteX = h.x + h.drawOffset;
            const double headRight = h.drawOffset + 0.60 * ls;
            const double headLeft = 0.60 * ls - h.drawOffset;
            double left = std::max(headLeft, 0.74 * ls - h.drawOffset);
            double right = std::max(headRight, 0.74 * ls + h.drawOffset);
            if (h.hasAcc && h.accShow) left = std::max(left, h.x - h.accX);
            if (h.dots > 0) {
                const double baseDotX = h.dotX > 0 ? h.dotX : noteX + 0.94 * ls;
                right = std::max(right, baseDotX - h.x + 0.18 * ls
                                           + (h.dots - 1) * 0.34 * ls);
            }
            if (h.stemDir != 0) {
                const double sL = h.x - h.stemX, sR = h.stemX - h.x;
                left = std::max(left, -sL + 0.06 * ls);
                right = std::max(right, sR + 0.06 * ls);
            }
            if (h.beam < 0 &&
                (h.durType == QLatin1String("eighth") || h.durType == QLatin1String("s16")
                 || h.durType == QLatin1String("s32"))) {
                const double fx = h.stemX - h.x;
                right = std::max(right, fx + 1.23 * ls);
                left = std::max(left, -fx);
            }
            e.left = std::max(e.left, left);
            e.right = std::max(e.right, right);
        }

        // Rests for every silence in the MIDI, split at barlines and
        // decomposed into standard note values (breve down to 64th).
        {
            static const int DUR_UNITS[] = {128, 64, 32, 16, 8, 4, 2, 1};
            static const char *DUR_KIND[] = {"breve", "whole", "half", "quarter",
                                             "eighth", "s16", "s32", "s64"};
            auto pushGapRests = [&](double gs, double ge, int staff) {
                // Ignore micro-articulation gaps (staccato note-offs) that are
                // not real silences; quantise the remaining gaps to 16th notes.
                if (ge - gs < 0.45) return;
                std::vector<double> cuts;
                cuts.push_back(gs);
                const double m0 = std::floor(gs / bpmM) * bpmM;
                for (double b = m0 + bpmM; b < ge - 1e-9; b += bpmM)
                    if (b > gs + 1e-9) cuts.push_back(b);
                cuts.push_back(ge);
                for (size_t c = 0; c + 1 < cuts.size(); ++c) {
                    // Quantise to 16th-note beats (units of 1/16 beat, rounded
                    // to multiples of 4 units = one 16th note).
                    const long long u0 = std::llround(cuts[c] * 4.0) * 4;
                    const long long u1 = std::llround(cuts[c + 1] * 4.0) * 4;
                    long long cur = u0;
                    while (cur < u1) {
                        const long long rem = u1 - cur;
                        int idx = 0;
                        while (idx < 8 && DUR_UNITS[idx] > rem) ++idx;
                        if (idx >= 8) idx = 7;
                        const int d = DUR_UNITS[idx];
                        Rest r;
                        r.kind = QString::fromLatin1(DUR_KIND[idx]);
                        r.staff = staff;
                        r.beat = double(cur) / 16.0;
                        r.dur = double(d) / 16.0;
                        r.y = (r.kind == QLatin1String("whole")) ? yOnStaff(6, staff)
                                                                 : yOnStaff(4, staff);
                        score.rests.push_back(r);
                        cur += d;
                    }
                }
            };
            for (int staff = 0; staff < staffCount; ++staff) {
                std::vector<const Item *> seq;
                for (const Item &it : items) if (it.staff == staff) seq.push_back(&it);
                std::stable_sort(seq.begin(), seq.end(), [](const Item *a, const Item *b) {
                    return a->beat < b->beat;
                });
                if (seq.empty()) continue;
                if (seq.front()->beat >= 0.45) pushGapRests(0.0, seq.front()->beat, staff);
                for (size_t k = 0; k + 1 < seq.size(); ++k) {
                    const double gs = seq[k]->beat + seq[k]->durBeats;
                    const double ge = seq[k + 1]->beat;
                    if (ge - gs >= 0.45) pushGapRests(gs, ge, staff);
                }
            }
        }

        // Anchor times used for spacing and barline placement.
        std::vector<double> anchorTimes;
        anchorTimes.push_back(0.0);
        for (const auto &kv : anchorExt)
            if (kv.first > 1e-9) anchorTimes.push_back(kv.first);

        // Barlines / clefs / key signatures / time signatures.
        const double totalBeats = song.secToBeat(song.duration) + 2.0;
        const int measuresPerSystem = 4;
        const double firstOnsetT = anchorExt.empty() ? 0.0 : anchorExt.begin()->first;
        const double firstLeftExt = anchorExt.empty() ? 0.0 : anchorExt.begin()->second.left;
        const int nAcc = std::min(int(flats.size()), 7) + std::min(int(sharps.size()), 7);
        const double accStep = 1.20 * ls;
        const double clefAdv = 3.15 * ls;
        const double tsWidth = 1.75 * ls;
        const double lead = clefAdv + nAcc * accStep + 0.15 * ls + tsWidth + 0.75 * ls
                          + std::max(0.0, firstLeftExt - mapXAt(firstOnsetT));
        auto extAt = [&](double t) -> AnchorExt {
            const auto it = anchorExt.find(t);
            return it != anchorExt.end() ? it->second : AnchorExt{};
        };
        for (int meas = 0; meas * bpmM <= totalBeats; ++meas) {
            const double b0 = meas * bpmM;
            const double t = song.beatToSec(b0);
            const bool isSys = meas % measuresPerSystem == 0;
            const double x0 = xAt(t);
            if (meas != 0) {
                const double bw = 0.13 * ls * (isSys ? 1.5 : 1.0);
                const double margin = 0.28 * ls;
                const auto it = std::lower_bound(anchorTimes.begin(), anchorTimes.end(), t - 1e-7);
                const int j = int(it - anchorTimes.begin());
                const double prevT = (j - 1 >= 0) ? anchorTimes[size_t(j - 1)] : 0.0;
                const double nextT = (j < int(anchorTimes.size())) ? anchorTimes[size_t(j)] : t;
                const double L = xAt(prevT) + extAt(prevT).right + margin + bw * 0.5;
                const double R = (j < int(anchorTimes.size()))
                    ? xAt(nextT) - extAt(nextT).left - margin - bw * 0.5
                    : 1e18;
                double bx = (L <= R) ? std::clamp(x0, L, R) : x0;
                score.barlines.push_back({bx, t, isSys});
                measureTimes.push_back(t);
                continue;
            }
            const double clefX = x0 - lead;
            const double xk = clefX + clefAdv;
            const double tsX = xk + nAcc * accStep + 0.15 * ls;
            score.barlines.push_back({clefX - 0.45 * ls, t, true});
            score.clefs.push_back({clefX, tsX, 0, true});
            if (showBass) score.clefs.push_back({clefX, tsX, 1, true});
            static const int FLAT_STEPS_T[7] = {4,7,3,6,2,5,1};
            static const int FLAT_STEPS_B[7] = {2,5,1,4,0,3,-1};
            static const int SHARP_STEPS_T[7] = {8,5,9,6,3,7,4};
            static const int SHARP_STEPS_B[7] = {6,3,7,4,1,5,2};
            for (int staff = 0; staff < staffCount; ++staff) {
                const int *fsteps = staff == 0 ? FLAT_STEPS_T : FLAT_STEPS_B;
                const int *ssteps = staff == 0 ? SHARP_STEPS_T : SHARP_STEPS_B;
                double xkk = xk;
                for (size_t idx = 0; idx < flats.size() && idx < 7; ++idx) {
                    score.keyaccs.push_back({xkk, yOnStaff(fsteps[idx], staff), staff,
                                             QStringLiteral("flat")});
                    xkk += accStep;
                }
                for (size_t idx = 0; idx < sharps.size() && idx < 7; ++idx) {
                    score.keyaccs.push_back({xkk, yOnStaff(ssteps[idx], staff), staff,
                                             QStringLiteral("sharp")});
                    xkk += accStep;
                }
            }
        }

        // Place rests in the nearest free horizontal slot so they never touch
        // notes, accidentals, barlines or other rests.
        {
            std::vector<LBox> obstacles = collectObstacleBoxes();
            std::vector<int> rorder(score.rests.size());
            for (int i = 0; i < int(rorder.size()); ++i) rorder[i] = i;
            std::vector<double> idealX(score.rests.size(), 0.0);
            for (size_t i = 0; i < score.rests.size(); ++i) {
                const Rest &r = score.rests[i];
                idealX[i] = xAt(song.beatToSec(r.beat + r.dur * 0.5));
            }
            std::sort(rorder.begin(), rorder.end(), [&](int a, int b) {
                return idealX[size_t(a)] < idealX[size_t(b)];
            });
            for (int ri : rorder) {
                Rest &r = score.rests[size_t(ri)];
                const double w = restWidthLs(r.kind) * ls;
                const double mx = 0.12 * ls, my = 0.10 * ls;
                const LBox rv = restInkBoxAt(r, 0.0);
                std::vector<std::pair<double, double>> blocked;
                for (const LBox &o : obstacles) {
                    if (rv.y0 < o.y1 + my && rv.y1 > o.y0 - my)
                        blocked.push_back({o.x0 - mx, o.x1 + mx});
                }
                std::sort(blocked.begin(), blocked.end());
                std::vector<std::pair<double, double>> merged;
                for (const auto &iv : blocked) {
                    if (merged.empty() || iv.first > merged.back().second)
                        merged.push_back(iv);
                    else
                        merged.back().second = std::max(merged.back().second, iv.second);
                }
                const double idealCenter = idealX[size_t(ri)] + w * 0.5;
                // Free gaps (including the unbounded outer ones).
                struct Gap { double l, r; };
                std::vector<Gap> gaps;
                double cursor = -1e18;
                for (const auto &iv : merged) {
                    if (iv.first > cursor) gaps.push_back({cursor, iv.first});
                    cursor = std::max(cursor, iv.second);
                }
                gaps.push_back({cursor, 1e18});
                int best = -1;
                double bestDist = 1e18;
                for (int gi = 0; gi < int(gaps.size()); ++gi) {
                    const double gl = gaps[size_t(gi)].l, gr = gaps[size_t(gi)].r;
                    if (gr - gl < w + 1e-6) continue;
                    double cx = std::clamp(idealCenter, gl + w * 0.5, gr - w * 0.5);
                    const double dist = std::abs(cx - idealCenter);
                    if (dist < bestDist) { bestDist = dist; best = gi; }
                }
                double cx = idealCenter;
                if (best >= 0) {
                    const double gl = gaps[size_t(best)].l, gr = gaps[size_t(best)].r;
                    cx = std::clamp(idealCenter, gl + w * 0.5, gr - w * 0.5);
                }
                r.x = cx - w * 0.5;
                LBox placed = restInkBoxAt(r, r.x);
                placed.x0 -= mx; placed.x1 += mx; placed.y0 -= my; placed.y1 += my;
                obstacles.push_back(placed);
            }
        }

        // Note lookup for particles, sorted by start.
        sortedNotes.clear();
        for (const SheetNote &n : song.notes) sortedNotes.push_back(&n);
        std::stable_sort(sortedNotes.begin(), sortedNotes.end(), [](const SheetNote *a, const SheetNote *b) {
            return a->start < b->start;
        });
        onsetCursor = 0;
        particles.clear();
        lastT = -1e9;
    }

    // Rebuild the time->x map with enough horizontal room for notes,
    // accidentals, rests and internal barlines.
    bool buildSpacedMap()
    {
        const double ls = geo.ls;
        std::vector<double> times;
        times.push_back(0.0);
        for (const auto &kv : anchorExt)
            if (kv.first > 1e-9) times.push_back(kv.first);
        std::vector<double> gaps(times.size() > 1 ? times.size() - 1 : 0, 0.0);
        auto extAt = [&](double t) -> AnchorExt {
            const auto it = anchorExt.find(t);
            return it != anchorExt.end() ? it->second : AnchorExt{};
        };
        const double baseGap = 0.85 * ls;
        for (size_t i = 0; i + 1 < times.size(); ++i) {
            gaps[i] = extAt(times[i]).right + extAt(times[i + 1]).left + baseGap;
        }
        const double barExtra = 0.13 * ls + 2.0 * 0.28 * ls;
        for (double tbar : measureTimes) {
            const auto it = std::lower_bound(times.begin(), times.end(), tbar - 1e-7);
            const int j = int(it - times.begin());
            const int k = j - 1;
            if (k >= 0 && k < int(gaps.size())) gaps[size_t(k)] += barExtra;
        }
        if (!gaps.empty()) {
            std::vector<std::array<double, 2>> restW(gaps.size(), {0.0, 0.0});
            for (const Rest &r : score.rests) {
                const double tr = song.beatToSec(r.beat + r.dur * 0.5);
                const auto it = std::upper_bound(times.begin(), times.end(), tr);
                const int k = int(it - times.begin()) - 1;
                if (k >= 0 && k < int(restW.size())) {
                    const int st = std::clamp(r.staff, 0, 1);
                    restW[size_t(k)][size_t(st)] += restWidthLs(r.kind) * ls + 0.28 * ls;
                }
            }
            for (size_t k = 0; k < gaps.size(); ++k)
                gaps[k] += std::max(restW[k][0], restW[k][1]);
        }
        buildTimeMap(times, gaps);
        return true;
    }

    void buildScore()
    {
        scoreReady = true;
        updateGeometry();
        buildSnapMap();
        buildTimeMap({0.0}, {});
        layoutScore();
        if (buildSpacedMap()) layoutScore();
    }

    void initNebula()
    {
        if (nebReady) return;
        nebReady = true;
        nebTW = std::max(2, int(std::round(W * 1.3)));
        nebTH = std::max(2, int(std::round(H * 1.3)));
        const int TW = nebTW, TH = nebTH;
        std::vector<float> field(size_t(TW) * size_t(TH), 0.0f);
        float amp = 1.0f;
        float total = 0.0f;
        QRandomGenerator gen(42);
        for (int oct = 0; oct < 4; ++oct) {
            const int gw = std::max(2, TW >> (5 - oct));
            const int gh = std::max(2, TH >> (5 - oct));
            QImage small(gw, gh, QImage::Format_Grayscale8);
            for (int y = 0; y < gh; ++y) {
                uchar *row = small.scanLine(y);
                for (int x = 0; x < gw; ++x) row[x] = uchar(gen.generate() & 0xFF);
            }
            const QImage scaled = small.scaled(TW, TH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            for (int y = 0; y < TH; ++y) {
                const uchar *row = scaled.constScanLine(y);
                float *dst = &field[size_t(y) * size_t(TW)];
                for (int x = 0; x < TW; ++x) dst[x] += (row[x] / 255.0f) * amp;
            }
            total += amp;
            amp *= 0.52f;
        }
        // Large-scale mask.
        const int mgw = std::max(2, TW >> 4);
        const int mgh = std::max(2, TH >> 4);
        QImage msmall(mgw, mgh, QImage::Format_Grayscale8);
        for (int y = 0; y < mgh; ++y) {
            uchar *row = msmall.scanLine(y);
            for (int x = 0; x < mgw; ++x) row[x] = uchar(gen.generate() & 0xFF);
        }
        const QImage mask = msmall.scaled(TW, TH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        nebField = QImage(TW, TH, QImage::Format_Grayscale8);
        for (int y = 0; y < TH; ++y) {
            const uchar *mrow = mask.constScanLine(y);
            uchar *orow = nebField.scanLine(y);
            const float *frow = &field[size_t(y) * size_t(TW)];
            for (int x = 0; x < TW; ++x) {
                float v = frow[x] / total;
                v = std::pow(std::clamp((v - 0.42f) * 2.3f, 0.0f, 1.0f), 1.35f);
                const float m = std::clamp((mrow[x] / 255.0f - 0.34f) * 2.1f, 0.06f, 1.0f);
                v = std::clamp(v * m, 0.0f, 1.0f);
                orow[x] = uchar(std::lround(v * 255.0f));
            }
        }

        const int nStars = std::max(1, int(std::round(double(W) * H / 2600.0)));
        stars.resize(size_t(nStars));
        for (Star &s : stars) {
            s.x = gen.generateDouble() * TW;
            s.y = gen.generateDouble() * TH;
            s.sz = gen.generateDouble();
            s.ph = gen.generateDouble() * 6.28;
            s.sp = 0.4 + gen.generateDouble() * 1.6;
            s.br = 0.35 + gen.generateDouble() * 0.65;
        }
        const int nGlints = std::max(1, int(std::round(double(W) * H / 60000.0)));
        glints.resize(size_t(nGlints));
        for (Glint &g : glints) {
            g.x = gen.generateDouble() * TW;
            g.y = gen.generateDouble() * TH;
            g.ph = gen.generateDouble() * 6.28;
        }
        nebCache.clear();
    }

    QImage coloredNebula(const Theme &th)
    {
        const auto it = nebCache.constFind(th.id);
        if (it != nebCache.constEnd()) return it.value();
        const int TW = nebTW, TH = nebTH;
        QImage colored(TW, TH, QImage::Format_RGB32);
        {
            QPainter p(&colored);
            QLinearGradient grad(0, 0, 0, TH);
            grad.setColorAt(0.0, th.bgDark);
            grad.setColorAt(0.62, th.bgCloud);
            grad.setColorAt(1.0, th.bgBright);
            p.fillRect(0, 0, TW, TH, grad);
            QImage fieldRgb(TW, TH, QImage::Format_RGB32);
            {
                QPainter fp(&fieldRgb);
                fp.drawImage(0, 0, nebField);
            }
            p.setCompositionMode(QPainter::CompositionMode_Multiply);
            p.drawImage(0, 0, fieldRgb);
            p.setCompositionMode(QPainter::CompositionMode_Screen);
            p.setOpacity(0.35);
            p.drawImage(0, 0, fieldRgb);
            p.setOpacity(1.0);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
        if (nebCache.size() > 3) nebCache.clear();
        nebCache.insert(th.id, colored);
        return colored;
    }

    void drawBackground(QPainter &p, double t, const Theme &th)
    {
        if (th.plain) {
            p.fillRect(0, 0, W, H, QColor(255, 255, 255));
            return;
        }
        initNebula();
        const int TW = nebTW, TH = nebTH;
        const int spanX = std::max(1, TW - W);
        const int spanY = std::max(1, TH - H);
        const double dx = std::fmod(t * 9.0, double(spanX));
        const double dy = std::fmod(t * 3.5, double(spanY));
        p.drawImage(QPointF(0, 0), coloredNebula(th), QRectF(dx, dy, W, H));

        for (const Star &s : stars) {
            double x = std::fmod(s.x - dx * 1.06, double(TW));
            double y = std::fmod(s.y - dy * 1.06, double(TH));
            if (x < 0) x += TW;
            if (y < 0) y += TH;
            if (x >= W || y >= H) continue;
            const double tw = 0.72 + 0.28 * std::sin(t * s.sp * 2.0 + s.ph);
            const double a = std::min(1.0, s.br * tw);
            QColor c = th.star;
            if (s.sz > 0.55) {
                c.setAlphaF(float(std::min(1.0, a)));
                p.fillRect(QRectF(x - 1, y - 1, 2.2, 2.2), c);
                c.setAlphaF(float(std::min(1.0, a * 0.4)));
                p.fillRect(QRectF(x - 3, y - 0.5, 6, 1), c);
                p.fillRect(QRectF(x - 0.5, y - 3, 1, 6), c);
            } else {
                c.setAlphaF(float(std::min(1.0, a * 0.8)));
                p.fillRect(QRectF(x, y, 1.3, 1.3), c);
            }
        }
        for (const Glint &g : glints) {
            double x = std::fmod(g.x - dx, double(TW));
            double y = std::fmod(g.y - dy, double(TH));
            if (x < 0) x += TW;
            if (y < 0) y += TH;
            if (x >= W || y >= H) continue;
            const double a = 0.55 + 0.45 * std::sin(t * 1.3 + g.ph);
            QColor c = th.star;
            c.setAlphaF(float(a));
            p.fillRect(QRectF(x - 1, y - 1, 2, 2), c);
            c.setAlphaF(float(a * 0.45));
            p.fillRect(QRectF(x - 4, y - 0.5, 8, 1), c);
            p.fillRect(QRectF(x - 0.5, y - 4, 1, 8), c);
        }

        QLinearGradient g2(0, 0, 0, H);
        g2.setColorAt(0.0, QColor(0, 0, 0, 255));
        g2.setColorAt(0.075, QColor(0, 0, 0, 0));
        g2.setColorAt(0.925, QColor(0, 0, 0, 0));
        g2.setColorAt(1.0, QColor(0, 0, 0, 255));
        p.fillRect(0, 0, W, H, g2);
    }

    void drawGlyph(QPainter &p, const QString &name, double x, double y, double ls,
                   double alpha)
    {
        const QChar ch = glyphChar(name);
        if (ch.isNull()) return;
        QFont f(fonts().bravura);
        f.setPixelSize(std::max(4, int(std::lround(ls * 4.0))));
        p.setFont(f);
        p.setPen(QColor(255, 255, 255, int(std::lround(alpha * 255.0))));
        p.drawText(QPointF(x, y), QString(ch));
    }

    void drawHeadShape(QPainter &p, double x, double y, double ls, bool open, double alpha)
    {
        const double rx = 0.59 * ls * (open ? 1.0 : 1.0);
        const double ry = 0.47 * ls;
        p.save();
        p.translate(x, y);
        p.rotate(-21.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, int(std::lround(alpha * 255.0))));
        p.drawEllipse(QPointF(0, 0), rx, ry);
        if (open) {
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.setBrush(Qt::white);
            p.drawEllipse(QPointF(0, 0), rx * 0.56, ry * 0.56);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
        p.restore();
    }

    double noteBrightness(const Head &head, double t) const
    {
        const SheetNote &n = *head.note;
        if (t < n.start) {
            const double lead = n.start - t;
            if (lead < 1.5) return 0.58 + 0.22 * (1.0 - lead / 1.5);
            return 0.55;
        }
        if (t < n.end) {
            const double vel = 0.82 + 0.18 * (n.velocity / 127.0);
            double flash = 0;
            const double age = t - n.start;
            if (age < 0.28) flash = 0.5 * (1.0 - age / 0.28);
            return std::min(1.35, vel + flash);
        }
        const double decay = std::exp(-(t - n.end) * 2.6);
        return 0.52 + 0.36 * decay;
    }

    void spawnBurst(double x, double y, int n, double speed)
    {
        for (int i = 0; i < n; ++i) {
            const double ang = rng.generateDouble() * kPi * 2.0;
            const double sp = speed * (0.25 + std::pow(rng.generateDouble(), 1.6));
            Particle p;
            p.x = x + (rng.generateDouble() - 0.5) * 8.0;
            p.y = y + (rng.generateDouble() - 0.5) * 8.0;
            p.vx = std::cos(ang) * sp;
            p.vy = std::sin(ang) * sp - speed * 0.22;
            p.life = 1.1 * (0.6 + 0.8 * rng.generateDouble());
            p.size = 2.2 * (0.55 + rng.generateDouble());
            p.bright = 0.75 + 0.45 * rng.generateDouble();
            particles.push_back(p);
        }
    }

    void updateParticles(double t)
    {
        if (lastT < -1e8 || t < lastT - 0.001 || t - lastT > 0.5) {
            particles.clear();
            onsetCursor = 0;
            while (onsetCursor < sortedNotes.size() && sortedNotes[onsetCursor]->start < t)
                ++onsetCursor;
        }
        double dt = 0.0;
        if (lastT > -1e8) dt = std::clamp(t - lastT, 0.0, 0.1);
        if (!sortedNotes.empty()) {
            while (onsetCursor < sortedNotes.size() && sortedNotes[onsetCursor]->start <= t) {
                const SheetNote *n = sortedNotes[onsetCursor++];
                const double px = geo.playheadX + mapXAt(n->start) - mapXAt(t);
                double hy = geo.sysCenterY;
                for (const Head &h : score.notes)
                    if (h.note == n) { hy = h.y; break; }
                spawnBurst(px, hy, 8, geo.ls * 5.2);
            }
        }
        // Age particles; if many frames were skipped, advance in one dt step.
        if (dt > 0.0) {
            for (Particle &p : particles) {
                p.age += dt;
                p.x += p.vx * dt;
                p.y += p.vy * dt;
                p.vx *= (1.0 - 1.6 * dt);
                p.vy *= (1.0 - 1.6 * dt);
                p.vy -= 14.0 * dt;
            }
            particles.erase(std::remove_if(particles.begin(), particles.end(),
                                           [](const Particle &p) { return p.age >= p.life; }),
                            particles.end());
        }
        lastT = t;
    }

    void drawNoteNames(QPainter &p, double t)
    {
        if (!showNoteNames) return;
        const double ls = geo.ls;
        const double W = geo.W;
        auto X = [&](double x) { return geo.playheadX + x - mapXAt(t); };
        static const char *ITALIAN[12] = {"Do", "Do#", "Re", "Mib", "Mi", "Fa",
                                          "Fa#", "Sol", "Sol#", "La", "Sib", "Si"};
        static const char *INTL[12] = {"C", "C#", "D", "Eb", "E", "F",
                                       "F#", "G", "G#", "A", "Bb", "B"};
        QFont lf(fonts().serif);
        lf.setPixelSize(std::max(6, int(std::lround(ls * 0.62))));
        lf.setBold(noteNameStyle == 1);
        lf.setWeight(noteNameStyle == 1 ? QFont::Bold : QFont::Normal);
        const QFontMetricsF lfm(lf);
        struct Label { double x = 0, y = 0, w = 0; QString text; double alpha = 1; bool visible = false; };
        std::vector<Head const *> order;
        order.reserve(score.notes.size());
        for (const Head &h : score.notes)
            if (!h.tieIn) order.push_back(&h);
        auto labelXOf = [](const Head *h) { return h->x + h->drawOffset; };
        std::stable_sort(order.begin(), order.end(), [labelXOf](const Head *a, const Head *b) {
            return labelXOf(a) < labelXOf(b);
        });
        const double bottomStaff = showBass ? geo.bassBottom : geo.trebleBottom;
        // Keep the row below the lowest engraved ink (low bass notes can have
        // several ledger lines below the staff, and 32nd/64th rests hang low).
        double lowestInk = bottomStaff;
        for (const Head &h : score.notes) {
            lowestInk = std::max(lowestInk, h.y + 0.55 * ls);
            for (double ly : h.ledger) lowestInk = std::max(lowestInk, ly + 0.10 * ls);
        }
        for (const Rest &r : score.rests) {
            const LBox rb = restInkBoxAt(r, 0.0);
            lowestInk = std::max(lowestInk, r.y + (rb.y1 - r.y));
        }
        // The label row must stay below the staff and below the lowest
        // engraved ink, but never higher than the per-note offset so the
        // syllables line up under their notes.
        const double rowY = std::max(bottomStaff + 2.5 * ls, lowestInk + 1.15 * ls);
        std::vector<Label> labels;
        labels.reserve(score.notes.size());
        for (size_t i = 0; i < order.size();) {
            size_t j = i + 1;
            while (j < order.size() && std::abs(labelXOf(order[j]) - labelXOf(order[i])) < 1e-4) ++j;
            std::vector<int> pitches;
            double bright = 0.0;
            double groupMaxY = bottomStaff;
            for (size_t k = i; k < j; ++k) {
                pitches.push_back(order[k]->note->pitch);
                bright = std::max(bright, noteBrightness(*order[k], t));
                groupMaxY = std::max(groupMaxY, order[k]->y);
            }
            std::sort(pitches.begin(), pitches.end());
            QStringList parts;
            int lastPc = -1;
            for (int pitch : pitches) {
                const int pc = ((pitch % 12) + 12) % 12;
                if (pc == lastPc) continue;
                lastPc = pc;
                parts << QString::fromLatin1(international ? INTL[pc] : ITALIAN[pc]);
            }
            Label lb;
            lb.x = X(labelXOf(order[i]));
            // Aligned with the notes: the label sits at or below the
            // lowest note of its group, but never above the shared row.
            lb.y = std::max(rowY, groupMaxY + 1.42 * ls);
            lb.text = parts.join(QLatin1Char(' '));
            lb.w = std::max(0.5 * ls, lfm.horizontalAdvance(lb.text));
            lb.alpha = std::min(1.0, 0.86 * bright);
            lb.visible = lb.x > -300.0 - lb.w && lb.x < W + 300.0 + lb.w;
            labels.push_back(lb);
            i = j;
        }
        // Guarantee no horizontal overlap, keeping every label on rowY.
        for (size_t i = 1; i < labels.size(); ++i) {
            Label &cur = labels[i];
            const Label &prev = labels[i - 1];
            const double minX = prev.x + prev.w * 0.5 + cur.w * 0.5 + 0.12 * ls;
            if (cur.x < minX) cur.x = minX;
        }
        for (const Label &lb : labels) {
            if (!lb.visible) continue;
            QPainterPath path;
            path.addText(0, 0, lf, lb.text);
            const double tw = path.boundingRect().width();
            p.save();
            p.translate(lb.x - tw * 0.5, lb.y);
            p.setBrush(QColor(255, 255, 255, int(245 * lb.alpha)));
            p.setPen(Qt::NoPen);
            if (noteNameStyle == 1) {
                // Legacy thick outlined look.
                p.setPen(QPen(QColor(255, 255, 255, int(235 * lb.alpha)), ls * 0.14,
                              Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            }
            p.drawPath(path);
            p.restore();
        }
    }

    void drawScore(QPainter &p, double t)
    {
        const double ls = geo.ls;
        const double W = geo.W, H = geo.H;
        const double xoff = -mapXAt(t);
        auto X = [&](double x) { return x + xoff; };
        auto vis = [&](double x, double margin = 200.0) {
            const double sx = x + xoff;
            return sx >= -80.0 - margin && sx <= W + 80.0 + margin;
        };
        auto fillWhite = [&](double alpha) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, int(std::lround(alpha * 255.0))));
        };

        // Staff lines.
        fillWhite(0.46);
        for (int staff = 0; staff < (showBass ? 2 : 1); ++staff) {
            const double top = staff == 0 ? geo.trebleTop : geo.bassTop;
            for (int i = 0; i < 5; ++i)
                p.fillRect(QRectF(0, top + i * ls - 0.065 * ls, W, 0.13 * ls), p.brush());
        }

        // Barlines.
        for (const Barline &bl : score.barlines) {
            if (!vis(bl.x, 40)) continue;
            const double w = 0.13 * ls * (bl.isSystem ? 1.5 : 1.0);
            fillWhite(bl.isSystem ? 0.58 : 0.44);
            const double barBottom = showBass ? geo.bassBottom : geo.trebleBottom;
            p.fillRect(QRectF(X(bl.x) - w * 0.5, geo.trebleTop - 0.55 * ls, w,
                              (barBottom + 1.1 * ls) - geo.trebleTop), p.brush());
        }

        // Clefs / time signature / key signature.
        for (const Clef &cm : score.clefs) {
            if (!vis(cm.x, 300)) continue;
            if (cm.staff == 0) drawGlyph(p, QStringLiteral("treble"), X(cm.x), geo.trebleBottom, ls, 0.63);
            else drawGlyph(p, QStringLiteral("bass"), X(cm.x), geo.bassTop + 4.0 * ls, ls, 0.63);
            if (cm.showTs) {
                const double base = cm.staff == 0 ? geo.trebleBottom : geo.bassTop + 4.0 * ls;
                const int ts = song.beatsPerMeasure, unit = song.beatUnit;
                const double xts = X(cm.tsX);
                drawGlyph(p, QStringLiteral("ts_%1").arg(ts), xts, base - 2.5 * ls, ls, 0.59);
                drawGlyph(p, QStringLiteral("ts_%1").arg(unit), xts, base - 0.5 * ls, ls, 0.59);
            }
        }
        for (const KeyAcc &ka : score.keyaccs) {
            if (!vis(ka.x, 300)) continue;
            drawGlyph(p, ka.kind, X(ka.x), accBaselineY(ka.kind, ka.y), ls, 0.61);
        }

        // Rests.
        for (const Rest &r : score.rests) {
            if (!vis(r.x, 150)) continue;
            drawGlyph(p, QStringLiteral("rest_") + r.kind, X(r.x), r.y, ls, 0.55);
        }

        // Beams.
        for (const Beam &bg : score.beams) {
            if (!vis(bg.x0, 150) && !vis(bg.x1, 150)) continue;
            const double d = bg.stemDir;
            const double tth = 0.5 * ls, gapb = 0.75 * ls;
            const double bx0 = X(bg.x0), bx1 = X(bg.x1);
            fillWhite(0.71);
            for (int k = 0; k < bg.count; ++k) {
                const double off = -d * k * gapb;
                QPolygonF poly;
                poly << QPointF(bx0, bg.y0 + off - tth / 2)
                     << QPointF(bx1, bg.y1 + off - tth / 2)
                     << QPointF(bx1, bg.y1 + off + tth / 2)
                     << QPointF(bx0, bg.y0 + off + tth / 2);
                p.drawPolygon(poly);
            }
        }

        // Ties connecting the engraved pieces of held notes.
        for (const Tie &tie : score.ties) {
            if (!vis(tie.x0, 120) && !vis(tie.x1, 120)) continue;
            const double x0 = X(tie.x0), x1 = X(tie.x1);
            const double bulge = tie.dir * 0.85 * ls;
            QPainterPath path;
            path.moveTo(x0, tie.y0);
            path.cubicTo(x0 + (x1 - x0) * 0.28, tie.y0 + bulge,
                         x0 + (x1 - x0) * 0.72, tie.y1 + bulge,
                         x1, tie.y1);
            fillWhite(0.62);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, int(std::lround(0.70 * 255.0))),
                          std::max(1.0, 0.13 * ls), Qt::SolidLine, Qt::RoundCap));
            p.drawPath(path);
            p.setPen(Qt::NoPen);
        }

        // Notes.
        for (const Head &head : score.notes) {
            if (!vis(head.x, 150)) continue;
            const double b = noteBrightness(head, t);
            const double vH = std::min(1.0, 0.855 * b);
            const double vS = std::min(1.0, 0.66 * b);
            const double hx = X(head.x + head.drawOffset);
            fillWhite(vS);
            const double llHalf = 0.74 * ls;
            for (double ly : head.ledger)
                p.fillRect(QRectF(hx - llHalf, ly - 0.08 * ls, llHalf * 2.0, 0.16 * ls), p.brush());
            if (head.durType != QLatin1String("whole") && head.stemDir != 0) {
                const double w = 0.12 * ls;
                const double x = X(head.stemX);
                const double y0 = head.beam >= 0 ? head.y : head.y - head.stemDir * 0.168 * ls;
                const double y1 = head.stemTipY;
                p.fillRect(QRectF(x - w / 2.0, std::min(y0, y1), w, std::abs(y1 - y0)), p.brush());
            }
            if (head.beam < 0 &&
                (head.durType == QLatin1String("eighth") || head.durType == QLatin1String("s16")
                 || head.durType == QLatin1String("s32"))) {
                const QString base = head.durType == QLatin1String("eighth") ? QStringLiteral("flag8")
                                   : head.durType == QLatin1String("s16") ? QStringLiteral("flag16")
                                                                          : QStringLiteral("flag32");
                const QString fn = base + (head.stemDir > 0 ? QStringLiteral("u") : QStringLiteral("d"));
                drawGlyph(p, fn, X(head.stemX), head.stemTipY, ls, vS);
            }
            drawHeadShape(p, hx, head.y, ls,
                          head.durType == QLatin1String("whole") || head.durType == QLatin1String("half"),
                          vH);
            if (head.dots > 0) {
                fillWhite(vH);
                const int st = int(std::llround(head.steps));
                const double dy = (st % 2 == 0) ? -0.5 * ls : 0.0;
                const double r = 0.14 * ls;
                const double baseDotX = head.dotX > 0 ? X(head.dotX) : hx + 0.94 * ls;
                for (int d = 0; d < head.dots; ++d) {
                    const double dx = baseDotX + d * 0.34 * ls;
                    p.drawEllipse(QPointF(dx, head.y + dy), r, r);
                }
            }
            if (head.staccato) {
                const double yy = head.stemDir ? head.y - head.stemDir * 1.25 * ls : head.y - 1.25 * ls;
                fillWhite(vH);
                p.drawEllipse(QPointF(hx, yy), 0.135 * ls, 0.135 * ls);
            }
            if (head.hasAcc && head.accShow) {
                drawGlyph(p, head.accKind, X(head.accX), head.accY, ls, vH);
            }
        }

        // Particles (skipped in print/overlay modes).
        if (!theme.plain && overlay == SheetOverlay::None) {
            for (const Particle &pt : particles) {
                const double k = 1.0 - pt.age / pt.life;
                const double v = std::min(1.0, pt.bright * std::pow(std::max(0.0, k), 1.25));
                const double r = pt.size * (0.5 + 0.5 * k) * (ls / 29.4);
                fillWhite(v);
                p.drawEllipse(QPointF(pt.x, pt.y), r, r);
            }
        }
    }

    void drawTitle(QPainter &, double)
    {
        // Titles are intentionally not drawn on the sheet music.
    }

    static QImage tintImage(const QImage &src, const QColor &color)
    {
        QImage out = src;
        QPainter p(&out);
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(out.rect(), color);
        return out;
    }
};

SheetMusicRenderer::SheetMusicRenderer() : m(std::make_unique<Impl>()) {}
SheetMusicRenderer::~SheetMusicRenderer() = default;

void SheetMusicRenderer::setSong(const SheetSong &song)
{
    m->song = song;
    m->hasSong = !song.notes.empty();
    m->scoreReady = false;
    m->particles.clear();
    m->lastT = -1e9;
}

void SheetMusicRenderer::setGeometry(int width, int height, double zoom)
{
    width = std::max(16, width);
    height = std::max(16, height);
    if (m->W == width && m->H == height && m->zoom == zoom && m->scoreReady) return;
    const bool sizeChanged = m->W != width || m->H != height;
    m->W = width; m->H = height; m->zoom = zoom;
    if (sizeChanged) { m->nebReady = false; m->nebCache.clear(); }
    m->updateGeometry();
    m->scoreReady = false;
    m->buildScore();
}

void SheetMusicRenderer::setTheme(const QString &theme)
{
    m->theme = themeByName(theme);
}

void SheetMusicRenderer::setZoom(double zoom)
{
    if (std::abs(m->zoom - zoom) < 1e-9) return;
    m->zoom = zoom;
    m->scoreReady = false;
    m->buildScore();
}

void SheetMusicRenderer::setOffset(double xFraction, double yFraction)
{
    m->offsetX = xFraction;
    m->offsetY = yFraction;
}

void SheetMusicRenderer::setNoteNotation(bool international)
{
    m->international = international;
}

void SheetMusicRenderer::setShowNoteNames(bool on)
{
    m->showNoteNames = on;
}

void SheetMusicRenderer::setNoteNameStyle(int style)
{
    m->noteNameStyle = style == 1 ? 1 : 0;
}

int SheetMusicRenderer::noteNameStyle() const
{
    return m->noteNameStyle;
}

bool SheetMusicRenderer::showNoteNames() const
{
    return m->showNoteNames;
}

void SheetMusicRenderer::setOverlay(SheetOverlay mode)
{
    m->overlay = mode;
}

SheetOverlay SheetMusicRenderer::overlay() const
{
    return m->overlay;
}

QImage SheetMusicRenderer::render(double seconds)
{
    Impl &d = *m;
    if (!d.scoreReady) d.buildScore();
    const Theme &th = d.theme;
    const int W = d.W, H = d.H;
    const SheetOverlay ov = d.overlay;

    if (ov != SheetOverlay::None) {
        // Overlay modes: transparent sheet (or translucent white paper) that
        // can sit on top of the chosen stage photo. No nebula/particles/glow.
        QImage frame(W, H, QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        if (ov == SheetOverlay::WhitePaper) {
            QPainter fp(&frame);
            fp.fillRect(0, 0, W, H, QColor(255, 255, 255, 185));
        }
        QImage em(W, H, QImage::Format_ARGB32_Premultiplied);
        em.fill(Qt::transparent);
        {
            QPainter p(&em);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);
            p.translate(d.offsetX * W, d.offsetY * H);
            d.drawScore(p, seconds);
            d.drawTitle(p, seconds);
        }
        const QColor ink = (ov == SheetOverlay::BlackNotes || ov == SheetOverlay::WhitePaper)
                               ? QColor(0, 0, 0) : QColor(255, 255, 255);
        const QImage tint = Impl::tintImage(em, ink);
        QPainter mp(&frame);
        mp.setRenderHint(QPainter::SmoothPixmapTransform, true);
        mp.setCompositionMode(QPainter::CompositionMode_SourceOver);
        mp.drawImage(0, 0, tint);
        // Note-name syllables sit in a separate layer so their colour can be
        // the opposite of the notes: white on black-notes overlays, black on
        // white-notes overlays (black on the translucent white sheet too).
        QImage lm(W, H, QImage::Format_ARGB32_Premultiplied);
        lm.fill(Qt::transparent);
        {
            QPainter p(&lm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);
            p.translate(d.offsetX * W, d.offsetY * H);
            d.drawNoteNames(p, seconds);
        }
        const QColor labelInk = ov == SheetOverlay::BlackNotes ? QColor(255, 255, 255)
                                                               : QColor(0, 0, 0);
        mp.drawImage(0, 0, Impl::tintImage(lm, labelInk));
        return frame;
    }

    QImage frame(W, H, QImage::Format_RGB32);
    {
        QPainter p(&frame);
        p.setRenderHint(QPainter::Antialiasing, true);
        d.drawBackground(p, seconds, th);
    }

    QImage em(W, H, QImage::Format_ARGB32_Premultiplied);
    em.fill(Qt::transparent);
    {
        QPainter p(&em);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        if (!th.plain) d.updateParticles(seconds);
        p.translate(d.offsetX * W, d.offsetY * H);
        d.drawScore(p, seconds);
        d.drawNoteNames(p, seconds);
        d.drawTitle(p, seconds);
    }

    QPainter mp(&frame);
    mp.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QImage tint = Impl::tintImage(em, th.ink);
    if (th.plain) {
        // Clean black-on-white print: no additive glow, no bloom.
        mp.setCompositionMode(QPainter::CompositionMode_SourceOver);
        mp.drawImage(0, 0, tint);
    } else {
        mp.setCompositionMode(QPainter::CompositionMode_Plus);
        mp.drawImage(0, 0, tint);

        // Multi-scale bloom: downscale/upscale gives a cheap blur.
        const QImage b1s = em.scaled(std::max(1, W / 2), std::max(1, H / 2),
                                     Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage b1 = Impl::tintImage(b1s, th.glow);
        mp.setOpacity(0.62);
        mp.drawImage(QRectF(0, 0, W, H), b1, QRectF(0, 0, b1.width(), b1.height()));

        const QImage b2s = em.scaled(std::max(1, W / 4), std::max(1, H / 4),
                                     Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QImage b2 = Impl::tintImage(b2s, th.halo);
        mp.setOpacity(0.55);
        mp.drawImage(QRectF(0, 0, W, H), b2, QRectF(0, 0, b2.width(), b2.height()));
        mp.setOpacity(1.0);
        mp.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }
    return frame;
}

bool SheetMusicRenderer::hasSong() const { return m->hasSong; }

QStringList SheetMusicRenderer::themeNames()
{
    QStringList out;
    for (const Theme &t : themes()) out << t.id;
    return out;
}

QString SheetMusicRenderer::themeLabel(const QString &name)
{
    return themeByName(name).label;
}
