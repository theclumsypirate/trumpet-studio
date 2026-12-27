#pragma once

#include <QImage>
#include <QMap>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions_3_3_Core>
#include <QPointF>

#include <QString>
#include <QVector3D>
#include <atomic>
#include <memory>
#include <vector>

#include "fingering.h"
#include "midiplayer.h"
#include "sheetmusic.h"

// Renders a MIDI performance of the trumpet to a video file. Frames are drawn
// offscreen with the same shaders as the live view; audio is rendered with a
// separate FluidSynth synth, then ffmpeg muxes both into an MP4/WebM.
class VideoExporter {
public:
    struct Options {
        QString modelPath;
        QString midiPath;
        QString outputPath;
        QString soundFont;
        int width = 1280;
        int height = 720;
        int fps = 30; // smooth default; the export dialog offers 30/60/24
        std::atomic<int> *progress = nullptr; // 0..100, polled by the UI
        float brightness = 1.0f;
        float gloss = 0.65f; // trumpet body glossiness (0 matte .. 1 glossy)
        int buttonMaterial = 1; // see GlView::setButtonMaterial
        QImage backdrop;
        float backdropZoom = 1.0f;
        QPointF backdropCenter{0.5, 0.5};
        bool sheetMusic = false;
        int sheetOverlay = 0; // 0 none, 1 black ink, 2 white ink, 3 white paper
        QString sheetTheme = QStringLiteral("royal-purple");
        float sheetOffsetX = 0.0f;
        float sheetOffsetY = 0.0f;
        float sheetZoom = 1.0f;
        int sheetNameStyle = 0;
        bool multiInstrument = false;
        int trumpetPreset = 0; // sound used when per-track presets are off
        int visualTrack = -1;
        QMap<int, int> trackInstruments;
        bool international = false; // note names under the score
        bool showNoteNames = true; // solfege / note-name labels under the score
        // Same fingering chart as the live app, used to drive the valves.
        std::vector<Fingering> fingerings;
        // Camera from the live window, so export matches the on-screen view.
        float yaw = 22.0f;
        float pitch = 18.0f;
        float distance = 0.0f; // <= 0 keeps the auto-framed distance
        float radius = 0.0f;
        float modelOffsetX = 0.0f;
        float modelOffsetY = 0.0f;
    };

    ~VideoExporter();

    // Runs synchronously. `cancelled` is polled between frames and notes.
    // Returns true on success and fills `error` on failure.
    bool render(const Options &options, std::atomic<bool> *cancelled,
                QString *error);

private:
    struct Part {
        std::vector<float> vertices;
        std::vector<quint32> indices;
        unsigned vao = 0, vbo = 0, ibo = 0;
        int indexCount = 0;
        int valve = 0;
        int textureIndex = 0;
        bool topFace = false;
    };

    bool initGL(const Options &options, QString *error);
    bool loadModel(const QString &path, QString *error);
    bool renderAudio(const Options &options,
                     const std::vector<MidiPlayer::ExportNote> &notes,
                     double duration, const QString &wavPath,
                     std::atomic<bool> *cancelled);
    QImage renderFrame(const Options &options, const int pressed[3], double time);
    void releaseGL();

    struct Context {
        QOpenGLContext context;
        QOffscreenSurface surface;
        QOpenGLFunctions_3_3_Core *gl = nullptr;
    };
    std::unique_ptr<Context> m_ctx;
    std::vector<std::unique_ptr<Part>> m_parts;
    QVector3D m_center;
    float m_scale = 1.0f;
    float m_radius = 2.5f;
    float m_distance = 8.0f;

    unsigned m_program = 0;
    unsigned m_backdropProgram = 0;
    unsigned m_fbo = 0, m_color = 0, m_depth = 0;
    int m_w = 0, m_h = 0;
    std::vector<unsigned> m_textures;
    unsigned m_backdropTexture = 0;
    unsigned m_sheetTexture = 0;
    unsigned m_gemAlbedo = 0;
    unsigned m_gemRough = 0;
    unsigned m_envTexture = 0;
    unsigned m_backdropVao = 0, m_backdropVbo = 0;
    std::unique_ptr<SheetMusicRenderer> m_sheetRenderer;

    int m_posLoc = -1, m_normalLoc = -1, m_projectionLoc = -1, m_modelViewLoc = -1;
    int m_textureLoc = -1, m_brightnessLoc = -1, m_glossLoc = -1, m_gemLoc = -1;
    int m_gemTexLoc = -1, m_gemRoughLoc = -1, m_envMapLoc = -1, m_hasEnvLoc = -1;
};
