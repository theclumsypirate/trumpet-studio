#include "videoexport.h"
#include "apppaths.h"
#include "midiplayer.h"
#include "trumpetpresets.h"

#include <QByteArray>
#include <QFont>
#include <QPainter>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QMatrix4x4>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLVersionFunctionsFactory>
#include <QOffscreenSurface>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <math.h>

namespace {

// Raw GL helper: QOpenGLWidget compiles these shaders for the live view; the
// exporter uses identical sources so the video looks like the window.
const char *kVertexShader =
    "attribute vec3 aPos;\n"
    "attribute vec3 aNormal;\n"
    "uniform mat4 uProjection;\n"
    "uniform mat4 uModelView;\n"
    "varying vec3 vNormalView;\n"
    "varying vec3 vViewPos;\n"
    "varying vec3 vObjectPos;\n"
    "void main() {\n"
    "    vec4 mv = uModelView * vec4(aPos, 1.0);\n"
    "    vViewPos = mv.xyz;\n"
    "    mat3 normalMat = mat3(uModelView[0].xyz, uModelView[1].xyz, uModelView[2].xyz);\n"
    "    vNormalView = normalize(normalMat * aNormal);\n"
    "    vObjectPos = aPos;\n"
    "    gl_Position = uProjection * mv;\n"
    "}\n";

const char *kFragmentShader =
    "varying vec3 vNormalView;\n"
    "varying vec3 vViewPos;\n"
    "varying vec3 vObjectPos;\n"
    "uniform sampler2D uTexture;\n"
    "uniform sampler2D uGemTex;\n"
    "uniform sampler2D uGemRough;\n"
    "uniform sampler2D uEnvMap;\n"
    "uniform float uHasEnv;\n"
    "uniform float uBrightness;\n"
    "uniform float uGloss;\n"
    "uniform float uGemMaterial;\n"
    "void main() {\n"
    "    vec3 n = normalize(vNormalView);\n"
    "    vec3 L = normalize(vec3(0.35, 0.65, 1.0));\n"
    "    vec3 V = normalize(-vViewPos);\n"
    "    vec3 H = normalize(L + V);\n"
    "    vec3 color;\n"
    "    if (uGemMaterial > 0.5) {\n"
    "        // Finger-button top face. Veining comes from Poly Haven CC0\n"
    "        // marble_01 maps and reflections from the studio_small_08 HDRI.\n"
    "        int gm = int(uGemMaterial + 0.5);\n"
    "        vec2 euv = vec2(vObjectPos.x, vObjectPos.z) * 3.1;\n"
    "        vec3 marble = texture2D(uGemTex, euv).rgb;\n"
    "        float lum = dot(marble, vec3(0.299, 0.587, 0.114));\n"
    "        float vein = smoothstep(0.42, 0.82, lum);\n"
    "        float crack = 1.0 - smoothstep(0.30, 0.70, lum);\n"
    "        float rough = texture2D(uGemRough, euv).r;\n"
    "        float facet = 0.5 + 0.5 * sin(vObjectPos.x * 95.0 + vObjectPos.z * 71.0)\n"
    "                                 * sin(vObjectPos.z * 83.0 - vObjectPos.x * 57.0);\n"
    "        float veinMix = clamp(0.32 + 0.48 * vein + 0.16 * facet, 0.0, 1.0);\n"
    "        vec3 base;\n"
    "        vec3 through = vec3(0.0);\n"
    "        float reflAmt = 1.0;\n"
    "        if (gm == 1) {\n"
    "            base = mix(vec3(0.004, 0.075, 0.030), vec3(0.018, 0.33, 0.13), veinMix);\n"
    "            through = vec3(0.05, 0.50, 0.20);\n"
    "        } else if (gm == 2) {\n"
    "            base = mix(vec3(0.012, 0.075, 0.045), vec3(0.16, 0.38, 0.26), veinMix);\n"
    "            base += vec3(0.62, 0.78, 0.68) * crack * 0.75;\n"
    "            through = vec3(0.03, 0.16, 0.10);\n"
    "            reflAmt = 0.80;\n"
    "        } else if (gm == 3) {\n"
    "            base = mix(vec3(0.006, 0.007, 0.010), vec3(0.035, 0.038, 0.045), veinMix);\n"
    "            base += vec3(0.78, 0.77, 0.72) * crack * 0.85;\n"
    "            through = vec3(0.0);\n"
    "            reflAmt = 0.90;\n"
    "        } else if (gm == 4) {\n"
    "            base = mix(vec3(0.58, 0.60, 0.63), vec3(0.94, 0.95, 0.96), veinMix);\n"
    "            base *= 1.0 - 0.55 * crack;\n"
    "            through = vec3(0.0);\n"
    "            reflAmt = 0.65;\n"
    "        } else if (gm == 5) {\n"
    "            base = mix(vec3(0.11, 0.004, 0.010), vec3(0.52, 0.025, 0.045), veinMix);\n"
    "            through = vec3(0.55, 0.04, 0.08);\n"
    "        } else {\n"
    "            base = mix(vec3(0.004, 0.02, 0.11), vec3(0.025, 0.11, 0.52), veinMix);\n"
    "            through = vec3(0.05, 0.14, 0.55);\n"
    "        }\n"
    "        float diff = max(dot(n, L), 0.0);\n"
    "        float fres = pow(1.0 - max(dot(n, V), 0.0), 3.2);\n"
    "        vec3 R = reflect(-V, n);\n"
    "        vec2 envUv = vec2(atan(R.z, R.x) / (2.0 * 3.14159265) + 0.5,\n"
    "                          acos(clamp(R.y, -1.0, 1.0)) / 3.14159265);\n"
    "        vec3 env = texture2D(uEnvMap, envUv).rgb;\n"
    "        if (uHasEnv < 0.5) {\n"
    "            float sky = smoothstep(-0.35, 0.85, R.y);\n"
    "            env = mix(vec3(0.03, 0.12, 0.08), vec3(0.72, 0.95, 0.84), sky);\n"
    "        }\n"
    "        float sharpness = mix(260.0, 70.0, clamp(rough * 1.6, 0.0, 1.0));\n"
    "        float spec = (pow(max(dot(n, H), 0.0), sharpness) * 2.2\n"
    "                   + pow(max(dot(n, H), 0.0), 28.0) * 0.18) * reflAmt;\n"
    "        float gleam = pow(max(dot(R, normalize(vec3(0.25, 0.9, 0.35))), 0.0), 12.0);\n"
    "        color = base * (0.22 + 0.50 * diff)\n"
    "              + env * (0.30 + 0.80 * fres) * mix(0.55, 1.08, clamp(lum, 0.0, 1.0)) * reflAmt\n"
    "              + through * fres * (0.45 + 0.55 * diff)\n"
    "              + spec * vec3(1.0, 1.0, 0.97)\n"
    "              + vec3(1.0, 0.99, 0.92) * gleam * 0.55 * reflAmt;\n"
    "    } else {\n"
    "        vec2 uv = vec2(vObjectPos.x, vObjectPos.z) * 0.5;\n"
    "        vec3 base = texture2D(uTexture, uv).rgb;\n"
    "        float diffuse = max(dot(n, L), 0.0);\n"
    "        float gloss = clamp(uGloss, 0.0, 1.0);\n"
    "        float shininess = mix(24.0, 220.0, gloss);\n"
    "        float specular = pow(max(dot(n, H), 0.0), shininess) * mix(0.22, 1.65, gloss);\n"
    "        vec3 R = reflect(-V, n);\n"
    "        vec2 envUv = vec2(atan(R.z, R.x) / (2.0 * 3.14159265) + 0.5,\n"
    "                          acos(clamp(R.y, -1.0, 1.0)) / 3.14159265);\n"
    "        vec3 env = texture2D(uEnvMap, envUv).rgb;\n"
    "        if (uHasEnv < 0.5) {\n"
    "            float sky = smoothstep(-0.35, 0.85, R.y);\n"
    "            env = mix(vec3(0.06, 0.045, 0.03), vec3(1.0, 0.93, 0.80), sky);\n"
    "        }\n"
    "        float fres = pow(1.0 - max(dot(n, V), 0.0), 3.0);\n"
    "        vec3 reflection = env * mix(vec3(1.0), base * 1.8, 0.6);\n"
    "        color = base * (0.38 + 0.62 * diffuse)\n"
    "              + specular * vec3(1.0, 0.95, 0.85)\n"
    "              + reflection * gloss * (0.10 + 0.42 * fres);\n"
    "    }\n"
    "    gl_FragColor = vec4(color * uBrightness, 1.0);\n"
    "}\n";

const char *kBackdropVertex =
    "attribute vec2 aPos;\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vUv = aPos * 0.5 + 0.5;\n"
    "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
    "}\n";

const char *kBackdropFragment =
    "varying vec2 vUv;\n"
    "uniform sampler2D uImage;\n"
    "uniform vec2 uCenter;\n"
    "uniform float uZoom;\n"
    "uniform float uImageAspect;\n"
    "uniform float uViewAspect;\n"
    "void main() {\n"
    "    vec2 vis;\n"
    "    if (uImageAspect > uViewAspect) vis = vec2(uViewAspect / uImageAspect, 1.0);\n"
    "    else vis = vec2(1.0, uImageAspect / uViewAspect);\n"
    "    vis /= uZoom;\n"
    "    vec2 uv = uCenter + (vUv - 0.5) * vis;\n"
    "    gl_FragColor = texture2D(uImage, uv);\n"
    "}\n";

unsigned compileShader(QOpenGLFunctions_3_3_Core *gl, unsigned type, const char *source)
{
    unsigned shader = gl->glCreateShader(type);
    gl->glShaderSource(shader, 1, &source, nullptr);
    gl->glCompileShader(shader);
    int ok = 0;
    gl->glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        gl->glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        fprintf(stderr, "shader error: %s\n", log);
        gl->glDeleteShader(shader);
        return 0;
    }
    return shader;
}

unsigned buildProgram(QOpenGLFunctions_3_3_Core *gl, const char *vs, const char *fs)
{
    unsigned v = compileShader(gl, GL_VERTEX_SHADER, vs);
    unsigned f = compileShader(gl, GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    unsigned p = gl->glCreateProgram();
    gl->glAttachShader(p, v);
    gl->glAttachShader(p, f);
    gl->glLinkProgram(p);
    gl->glDeleteShader(v);
    gl->glDeleteShader(f);
    int ok = 0;
    gl->glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        gl->glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        fprintf(stderr, "program error: %s\n", log);
        gl->glDeleteProgram(p);
        return 0;
    }
    return p;
}

template <typename T>
QVector<T> accessorData(const QJsonObject &accessor, const QJsonArray &views,
                        const QByteArray &binary)
{
    const int viewIndex = accessor.value("bufferView").toInt(-1);
    if (viewIndex < 0 || viewIndex >= views.size()) return {};
    const QJsonObject view = views.at(viewIndex).toObject();
    const QString type = accessor.value("type").toString();
    int components = 1;
    if (type == "VEC2") components = 2;
    else if (type == "VEC3") components = 3;
    else if (type == "VEC4") components = 4;
    const int count = accessor.value("count").toInt(0);
    int stride = view.value("byteStride").toInt(0);
    if (stride <= 0) stride = components * int(sizeof(T));
    const int offset = view.value("byteOffset").toInt(0)
                     + accessor.value("byteOffset").toInt(0);
    if (count <= 0 || offset < 0 ||
        offset + qint64(count) * stride > binary.size()) return {};
    QVector<T> out;
    out.resize(count * components);
    const char *base = binary.constData() + offset;
    for (int i = 0; i < count; ++i) {
        for (int c = 0; c < components; ++c) {
            T value{};
            std::memcpy(&value, base + qint64(i) * stride + c * int(sizeof(T)), sizeof(T));
            out[i * components + c] = value;
        }
    }
    return out;
}

unsigned uploadTexture(QOpenGLFunctions_3_3_Core *gl, const QImage &image, bool repeat)
{
    QImage img = image.convertToFormat(QImage::Format_RGBA8888).mirrored(false, true);
    unsigned tex = 0;
    gl->glGenTextures(1, &tex);
    gl->glBindTexture(GL_TEXTURE_2D, tex);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(), 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, img.constBits());
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                        repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                        repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return tex;
}

// Load a brass/silver PNG from the asset directory.
unsigned loadAssetTexture(QOpenGLFunctions_3_3_Core *gl, const QString &dir, const char *file)
{
    QImage image(dir + QStringLiteral("/") + QString::fromLatin1(file));
    if (image.isNull()) return 0;
    return uploadTexture(gl, image, true);
}

// Mirrors MainWindow::onMidiNote(): exact MIDI note first, otherwise the
// matching pitch class in the user's fingering chart.
int fingeringIndexFor(const std::vector<Fingering> &chart, int midiNote)
{
    const int pitchClass = ((midiNote % 12) + 12) % 12;
    int match = -1;
    for (size_t i = 0; i < chart.size(); ++i) {
        if (chart[i].midi == midiNote) return int(i);
        if (match < 0 && ((chart[i].midi % 12) + 12) % 12 == pitchClass)
            match = int(i);
    }
    return match;
}

void writeWavHeader(QDataStream &ds, quint32 dataBytes, int rate)
{
    ds.setByteOrder(QDataStream::LittleEndian);
    ds.writeRawData("RIFF", 4);
    ds << (quint32)(36 + dataBytes);
    ds.writeRawData("WAVE", 4);
    ds.writeRawData("fmt ", 4);
    ds << (quint32)16 << (quint16)1 << (quint16)2 << (quint32)rate
       << (quint32)(rate * 4) << (quint16)4 << (quint16)16;
    ds.writeRawData("data", 4);
    ds << dataBytes;
}

} // namespace

VideoExporter::~VideoExporter()
{
    releaseGL();
}

void VideoExporter::releaseGL()
{
    if (!m_ctx) return;
    QOpenGLFunctions_3_3_Core *gl = m_ctx->gl;
    for (auto &part : m_parts) {
        if (part->vao) gl->glDeleteVertexArrays(1, &part->vao);
        if (part->vbo) gl->glDeleteBuffers(1, &part->vbo);
        if (part->ibo) gl->glDeleteBuffers(1, &part->ibo);
    }
    m_parts.clear();
    for (unsigned tex : m_textures) gl->glDeleteTextures(1, &tex);
    m_textures.clear();
    if (m_backdropTexture) gl->glDeleteTextures(1, &m_backdropTexture);
    if (m_sheetTexture) gl->glDeleteTextures(1, &m_sheetTexture);
    if (m_backdropVao) gl->glDeleteVertexArrays(1, &m_backdropVao);
    if (m_backdropVbo) gl->glDeleteBuffers(1, &m_backdropVbo);
    if (m_fbo) gl->glDeleteFramebuffers(1, &m_fbo);
    if (m_color) gl->glDeleteTextures(1, &m_color);
    if (m_depth) gl->glDeleteRenderbuffers(1, &m_depth);
    if (m_program) gl->glDeleteProgram(m_program);
    if (m_backdropProgram) gl->glDeleteProgram(m_backdropProgram);
    m_ctx->context.makeCurrent(&m_ctx->surface);
    m_ctx.reset();
}

bool VideoExporter::initGL(const Options &options, QString *error)
{
    m_ctx = std::make_unique<Context>();
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    m_ctx->context.setFormat(format);
    m_ctx->surface.setFormat(format);
    m_ctx->surface.create();
    if (!m_ctx->context.create()) {
        if (error) *error = QStringLiteral("Could not create an OpenGL context");
        m_ctx.reset();
        return false;
    }
    if (!m_ctx->context.makeCurrent(&m_ctx->surface)) {
        if (error) *error = QStringLiteral("Could not make the OpenGL context current");
        m_ctx.reset();
        return false;
    }
    m_ctx->gl = QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_3_3_Core>(&m_ctx->context);
    if (!m_ctx->gl) {
        if (error) *error = QStringLiteral("OpenGL 3.3 core is not available");
        m_ctx.reset();
        return false;
    }
    QOpenGLFunctions_3_3_Core *gl = m_ctx->gl;

    m_program = buildProgram(gl, kVertexShader, kFragmentShader);
    m_backdropProgram = buildProgram(gl, kBackdropVertex, kBackdropFragment);
    if (!m_program || !m_backdropProgram) {
        if (error) *error = QStringLiteral("Shader compilation failed");
        return false;
    }
    m_posLoc = gl->glGetAttribLocation(m_program, "aPos");
    m_normalLoc = gl->glGetAttribLocation(m_program, "aNormal");
    m_projectionLoc = gl->glGetUniformLocation(m_program, "uProjection");
    m_modelViewLoc = gl->glGetUniformLocation(m_program, "uModelView");
    m_textureLoc = gl->glGetUniformLocation(m_program, "uTexture");
    m_brightnessLoc = gl->glGetUniformLocation(m_program, "uBrightness");
    m_glossLoc = gl->glGetUniformLocation(m_program, "uGloss");
    m_gemLoc = gl->glGetUniformLocation(m_program, "uGemMaterial");
    m_gemTexLoc = gl->glGetUniformLocation(m_program, "uGemTex");
    m_gemRoughLoc = gl->glGetUniformLocation(m_program, "uGemRough");
    m_envMapLoc = gl->glGetUniformLocation(m_program, "uEnvMap");
    m_hasEnvLoc = gl->glGetUniformLocation(m_program, "uHasEnv");

    // Framebuffer for offscreen rendering.
    m_w = options.width;
    m_h = options.height;
    gl->glGenFramebuffers(1, &m_fbo);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    gl->glGenTextures(1, &m_color);
    gl->glBindTexture(GL_TEXTURE_2D, m_color);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_w, m_h, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, m_color, 0);
    gl->glGenRenderbuffers(1, &m_depth);
    gl->glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
    gl->glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_w, m_h);
    gl->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  GL_RENDERBUFFER, m_depth);
    if (gl->glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (error) *error = QStringLiteral("Framebuffer incomplete");
        return false;
    }
    gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // Backdrop quad.
    const float quad[] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
    gl->glGenVertexArrays(1, &m_backdropVao);
    gl->glBindVertexArray(m_backdropVao);
    gl->glGenBuffers(1, &m_backdropVbo);
    gl->glBindBuffer(GL_ARRAY_BUFFER, m_backdropVbo);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    int bdPos = gl->glGetAttribLocation(m_backdropProgram, "aPos");
    gl->glEnableVertexAttribArray(bdPos);
    gl->glVertexAttribPointer(bdPos, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    gl->glBindVertexArray(0);
    if (!options.backdrop.isNull())
        m_backdropTexture = uploadTexture(gl, options.backdrop, false);

    // Brass/silver textures for the instrument parts.
    const QString assetDir = AppPaths::assetDir();
    m_textures.push_back(loadAssetTexture(gl, assetDir, "brass_texture.png"));           // 0 body
    if (!m_textures.back())
        m_textures.back() = loadAssetTexture(gl, assetDir, "high_res_trumpet_texture.png");
    m_textures.push_back(loadAssetTexture(gl, assetDir, "valve_button_gold.png"));       // 1 button
    m_textures.push_back(loadAssetTexture(gl, assetDir, "piston_silver.png"));           // 2 piston
    m_textures.push_back(loadAssetTexture(gl, assetDir, "mouthpiece_silver.png"));       // 3 mouthpiece
    // Poly Haven CC0: marble_01 veining + studio_small_08 HDRI reflections.
    m_gemAlbedo = loadAssetTexture(gl, assetDir, "emerald_marble_diffuse.jpg");
    m_gemRough = loadAssetTexture(gl, assetDir, "emerald_marble_rough.jpg");
    m_envTexture = loadAssetTexture(gl, assetDir, "emerald_env.jpg");

    gl->glEnable(GL_DEPTH_TEST);
    gl->glDisable(GL_CULL_FACE);
    return true;
}

bool VideoExporter::loadModel(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Could not open the model");
        return false;
    }
    const QByteArray data = file.readAll();
    if (data.size() < 20 || std::memcmp(data.constData(), "glTF", 4) != 0) {
        if (error) *error = QStringLiteral("Invalid GLB");
        return false;
    }

    QByteArray json;
    QByteArray binary;
    int offset = 12;
    while (offset + 8 <= data.size()) {
        quint32 length = 0, type = 0;
        std::memcpy(&length, data.constData() + offset, 4);
        std::memcpy(&type, data.constData() + offset + 4, 4);
        if (offset + 8 + int(length) > data.size()) break;
        if (type == 0x4E4F534A) json = data.mid(offset + 8, int(length));
        else if (type == 0x004E4942) binary = data.mid(offset + 8, int(length));
        offset += 8 + int(length);
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Invalid GLB JSON");
        return false;
    }
    const QJsonObject root = document.object();
    const QJsonArray accessors = root.value("accessors").toArray();
    const QJsonArray views = root.value("bufferViews").toArray();
    const QJsonArray meshes = root.value("meshes").toArray();
    const QJsonArray nodes = root.value("nodes").toArray();

    QVector3D low(1e9f, 1e9f, 1e9f);
    QVector3D high(-1e9f, -1e9f, -1e9f);
    QOpenGLFunctions_3_3_Core *gl = m_ctx->gl;

    for (const QJsonValue &nodeValue : nodes) {
        const QJsonObject node = nodeValue.toObject();
        const int meshIndex = node.value("mesh").toInt(-1);
        if (meshIndex < 0 || meshIndex >= meshes.size()) continue;

        int valve = 0;
        int textureIndex = 0;
        const QString name = node.value("name").toString();
        if (name == QStringLiteral("Mouthpiece")) {
            textureIndex = 3;
        } else if (name.startsWith("Valve")) {
            bool ok = false;
            const int number = name.mid(5, 1).toInt(&ok);
            if (ok && number >= 1 && number <= 3) {
                if (name.contains("_button")) { valve = number; textureIndex = 1; }
                else if (name.contains("_stem")) { valve = number; textureIndex = 2; }
            }
        }

        const QJsonObject mesh = meshes.at(meshIndex).toObject();
        const QJsonArray primitives = mesh.value("primitives").toArray();
        int topPrimitive = -1;
        if (name.contains("_button")) {
            double bestSpan = 1e9;
            for (int pi = 0; pi < primitives.size(); ++pi) {
                const QJsonObject prim = primitives.at(pi).toObject();
                const int pidx = prim.value("attributes").toObject().value("POSITION").toInt(-1);
                if (pidx < 0 || pidx >= accessors.size()) continue;
                const QJsonObject acc = accessors.at(pidx).toObject();
                const QJsonArray mn = acc.value("min").toArray();
                const QJsonArray mx = acc.value("max").toArray();
                if (mn.size() < 2 || mx.size() < 2) continue;
                const double span = mx.at(1).toDouble() - mn.at(1).toDouble();
                if (span < bestSpan) { bestSpan = span; topPrimitive = pi; }
            }
        }
        int primitiveIndex = -1;
        for (const QJsonValue &primitiveValue : primitives) {
            ++primitiveIndex;
            const QJsonObject primitive = primitiveValue.toObject();
            const QJsonObject attributes = primitive.value("attributes").toObject();
            const int positionIndex = attributes.value("POSITION").toInt(-1);
            const int normalIndex = attributes.value("NORMAL").toInt(-1);
            if (positionIndex < 0 || positionIndex >= accessors.size() ||
                normalIndex < 0 || normalIndex >= accessors.size()) continue;

            const QVector<float> positions =
                accessorData<float>(accessors.at(positionIndex).toObject(), views, binary);
            const QVector<float> normals =
                accessorData<float>(accessors.at(normalIndex).toObject(), views, binary);
            if (positions.isEmpty() || positions.size() != normals.size()) continue;

            QVector<quint32> indices;
            const int indexAccessor = primitive.value("indices").toInt(-1);
            if (indexAccessor >= 0 && indexAccessor < accessors.size()) {
                const QJsonObject accessor = accessors.at(indexAccessor).toObject();
                const int componentType = accessor.value("componentType").toInt(5123);
                if (componentType == 5125) {
                    indices = accessorData<quint32>(accessor, views, binary);
                } else if (componentType == 5123) {
                    const QVector<quint16> small = accessorData<quint16>(accessor, views, binary);
                    indices.resize(small.size());
                    for (int i = 0; i < small.size(); ++i) indices[i] = small.at(i);
                } else if (componentType == 5121) {
                    const QVector<quint8> small = accessorData<quint8>(accessor, views, binary);
                    indices.resize(small.size());
                    for (int i = 0; i < small.size(); ++i) indices[i] = small.at(i);
                }
            } else {
                indices.resize(positions.size() / 3);
                for (int i = 0; i < indices.size(); ++i) indices[i] = quint32(i);
            }
            if (indices.isEmpty()) continue;

            auto part = std::make_unique<Part>();
            const int vertexCount = positions.size() / 3;
            part->vertices.resize(vertexCount * 6);
            part->indexCount = indices.size();
            part->indices.assign(indices.begin(), indices.end());
            part->valve = valve;
            part->textureIndex = textureIndex;
            part->topFace = valve > 0 && primitiveIndex == topPrimitive;
            for (int i = 0; i < vertexCount; ++i) {
                for (int c = 0; c < 3; ++c) {
                    part->vertices[i * 6 + c] = positions.at(i * 3 + c);
                    part->vertices[i * 6 + 3 + c] = normals.at(i * 3 + c);
                }
                low.setX(qMin(low.x(), positions.at(i * 3)));
                low.setY(qMin(low.y(), positions.at(i * 3 + 1)));
                low.setZ(qMin(low.z(), positions.at(i * 3 + 2)));
                high.setX(qMax(high.x(), positions.at(i * 3)));
                high.setY(qMax(high.y(), positions.at(i * 3 + 1)));
                high.setZ(qMax(high.z(), positions.at(i * 3 + 2)));
            }

            gl->glGenVertexArrays(1, &part->vao);
            gl->glBindVertexArray(part->vao);
            gl->glGenBuffers(1, &part->vbo);
            gl->glBindBuffer(GL_ARRAY_BUFFER, part->vbo);
            gl->glBufferData(GL_ARRAY_BUFFER,
                             part->vertices.size() * sizeof(float),
                             part->vertices.data(), GL_STATIC_DRAW);
            gl->glEnableVertexAttribArray(m_posLoc);
            gl->glVertexAttribPointer(m_posLoc, 3, GL_FLOAT, GL_FALSE,
                                      6 * sizeof(float), nullptr);
            gl->glEnableVertexAttribArray(m_normalLoc);
            gl->glVertexAttribPointer(m_normalLoc, 3, GL_FLOAT, GL_FALSE,
                                      6 * sizeof(float),
                                      reinterpret_cast<void *>(3 * sizeof(float)));
            gl->glGenBuffers(1, &part->ibo);
            gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, part->ibo);
            gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                             part->indices.size() * sizeof(quint32),
                             part->indices.data(), GL_STATIC_DRAW);
            gl->glBindVertexArray(0);
            m_parts.push_back(std::move(part));
        }
    }
    gl->glBindVertexArray(0);
    if (m_parts.empty()) {
        if (error) *error = QStringLiteral("No geometry in the model");
        return false;
    }

    m_center = (low + high) * 0.5f;
    const QVector3D size = high - low;
    const float largest = qMax(qMax(size.x(), size.y()), size.z());
    m_scale = 5.0f / qMax(0.001f, largest);
    m_radius = size.length() * 0.5f * m_scale;
    m_distance = qBound(4.0f, m_radius / 0.383f * 1.08f, 14.0f);
    return true;
}

QImage VideoExporter::renderFrame(const Options &options, const int pressed[3], double time)
{
    QOpenGLFunctions_3_3_Core *gl = m_ctx->gl;
    gl->glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    gl->glViewport(0, 0, m_w, m_h);
    gl->glClearColor(0.08f, 0.09f, 0.12f, 1.0f);
    gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Backdrop first, without depth writes. In overlay modes the chosen photo
    // stays visible and the transparent/translucent sheet is drawn on top;
    // otherwise sheet-music mode replaces the photo at the current song time.
    const bool overlaySheet = options.sheetMusic && m_sheetRenderer
                              && options.sheetOverlay != 0;
    if (options.sheetMusic && m_sheetRenderer) {
        const QImage frame = m_sheetRenderer->render(time)
                                 .convertToFormat(QImage::Format_RGBA8888)
                                 .mirrored(false, true);
        if (!m_sheetTexture) gl->glGenTextures(1, &m_sheetTexture);
        gl->glBindTexture(GL_TEXTURE_2D, m_sheetTexture);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, frame.width(), frame.height(), 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, frame.constBits());
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    auto drawBackdropQuad = [&](unsigned texture, float zoom, QPointF center,
                                float aspect, bool blend) {
        if (!texture) return;
        gl->glDisable(GL_DEPTH_TEST);
        if (blend) {
            gl->glEnable(GL_BLEND);
            gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            gl->glDisable(GL_BLEND);
        }
        gl->glUseProgram(m_backdropProgram);
        gl->glBindVertexArray(m_backdropVao);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, texture);
        gl->glUniform1i(gl->glGetUniformLocation(m_backdropProgram, "uImage"), 0);
        gl->glUniform2f(gl->glGetUniformLocation(m_backdropProgram, "uCenter"),
                        center.x(), center.y());
        gl->glUniform1f(gl->glGetUniformLocation(m_backdropProgram, "uZoom"), zoom);
        gl->glUniform1f(gl->glGetUniformLocation(m_backdropProgram, "uImageAspect"), aspect);
        gl->glUniform1f(gl->glGetUniformLocation(m_backdropProgram, "uViewAspect"),
                        float(m_w) / float(qMax(1, m_h)));
        gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        if (blend) gl->glDisable(GL_BLEND);
        gl->glEnable(GL_DEPTH_TEST);
    };

    const float photoAspect = options.backdrop.width() > 0
        ? float(options.backdrop.width()) / float(qMax(1, options.backdrop.height()))
        : 1.0f;
    if (overlaySheet) {
        drawBackdropQuad(m_backdropTexture, options.backdropZoom, options.backdropCenter,
                         photoAspect, false);
        const float sheetAspect = float(options.width) / float(qMax(1, options.height));
        drawBackdropQuad(m_sheetTexture, 1.0f, QPointF(0.5, 0.5), sheetAspect, true);
    } else if (options.sheetMusic && m_sheetRenderer && m_sheetTexture) {
        const float sheetAspect = float(options.width) / float(qMax(1, options.height));
        drawBackdropQuad(m_sheetTexture, 1.0f, QPointF(0.5, 0.5), sheetAspect, false);
    } else if (m_backdropTexture) {
        drawBackdropQuad(m_backdropTexture, options.backdropZoom, options.backdropCenter,
                         photoAspect, false);
    }

    QMatrix4x4 projection;
    projection.perspective(45.0f, float(m_w) / float(qMax(1, m_h)), 0.05f, 200.0f);
    const float yaw = float(options.yaw * M_PI / 180.0);
    const float pitch = float(options.pitch * M_PI / 180.0);
    // Use the distance from the live view; fall back to auto-framing if not set.
    const float distance = options.distance > 0.0f ? options.distance : m_distance;
    const QVector3D eye(distance * std::sin(yaw) * std::cos(pitch),
                        distance * std::sin(pitch),
                        distance * std::cos(yaw) * std::cos(pitch));
    QMatrix4x4 view;
    view.lookAt(eye, QVector3D(0, 0, 0), QVector3D(0, 1, 0));
    QMatrix4x4 model;
    model.translate(-m_center * m_scale);
    model.scale(m_scale);
    model.translate(options.modelOffsetX, options.modelOffsetY, 0.0f);

    gl->glUseProgram(m_program);
    gl->glUniformMatrix4fv(m_projectionLoc, 1, GL_FALSE, projection.constData());
    gl->glUniform1f(m_brightnessLoc, options.brightness);
    gl->glUniform1f(m_glossLoc, options.gloss);
    gl->glUniform1i(m_textureLoc, 0);
    gl->glUniform1i(m_gemTexLoc, 1);
    gl->glUniform1i(m_gemRoughLoc, 2);
    gl->glUniform1i(m_envMapLoc, 3);
    gl->glUniform1f(m_hasEnvLoc, m_envTexture ? 1.0f : 0.0f);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, m_gemAlbedo);
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, m_gemRough);
    gl->glActiveTexture(GL_TEXTURE3);
    gl->glBindTexture(GL_TEXTURE_2D, m_envTexture);
    gl->glActiveTexture(GL_TEXTURE0);

    for (const auto &part : m_parts) {
        const int ti = qBound(0, part->textureIndex, int(m_textures.size()) - 1);
        unsigned tex = m_textures[size_t(ti)];
        gl->glBindTexture(GL_TEXTURE_2D, tex);
        gl->glUniform1f(m_gemLoc, part->topFace && options.buttonMaterial > 0 ? float(options.buttonMaterial) : 0.0f);
        QMatrix4x4 local = model;
        if (part->valve > 0) local.translate(0, pressed[part->valve - 1] != 0 ? -0.18f : 0.0f, 0);
        const QMatrix4x4 mv = view * local;
        gl->glUniformMatrix4fv(m_modelViewLoc, 1, GL_FALSE, mv.constData());
        gl->glBindVertexArray(part->vao);
        gl->glDrawElements(GL_TRIANGLES, part->indexCount, GL_UNSIGNED_INT, nullptr);
    }
    gl->glBindVertexArray(0);

    QImage image(m_w, m_h, QImage::Format_RGBA8888);
    gl->glReadPixels(0, 0, m_w, m_h, GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
    image = image.mirrored(false, true);
    return image.convertToFormat(QImage::Format_RGB888);
}

bool VideoExporter::renderAudio(const Options &options,
                                const std::vector<MidiPlayer::ExportNote> &notes,
                                double duration, const QString &wavPath,
                                std::atomic<bool> *cancelled)
{
    // Load FluidSynth in this process and render with a private synth so the
    // live PortAudio stream is never disturbed.
    QLibrary library(QStringLiteral("libfluidsynth.so.3"));
    if (!library.load()) return false;
    using NewSettings = void *(*)();
    using DeleteSettings = void (*)(void *);
    using NewSynth = void *(*)(void *);
    using DeleteSynth = void (*)(void *);
    using SfLoad = int (*)(void *, const char *, int);
    using ProgramSelect = int (*)(void *, int, unsigned int, unsigned int, unsigned int);
    using NoteOn = int (*)(void *, int, int, int);
    using NoteOff = int (*)(void *, int, int);
    using WriteFloat = int (*)(void *, int, void *, int, int, void *, int, int);
    auto settings = (NewSettings)library.resolve("new_fluid_settings");
    auto deleteSettings = (DeleteSettings)library.resolve("delete_fluid_settings");
    auto newSynth = (NewSynth)library.resolve("new_fluid_synth");
    auto deleteSynth = (DeleteSynth)library.resolve("delete_fluid_synth");
    auto sfLoad = (SfLoad)library.resolve("fluid_synth_sfload");
    auto programSelect = (ProgramSelect)library.resolve("fluid_synth_program_select");
    auto noteOn = (NoteOn)library.resolve("fluid_synth_noteon");
    auto noteOff = (NoteOff)library.resolve("fluid_synth_noteoff");
    auto writeFloat = (WriteFloat)library.resolve("fluid_synth_write_float");
    if (!settings || !newSynth || !sfLoad || !writeFloat || !noteOn || !noteOff) return false;

    void *cfg = settings();
    void *synth = newSynth(cfg);
    if (!synth) { deleteSettings(cfg); return false; }
    // Export audio always uses the bundled trumpet soundfont and only its
    // trumpet presets; MIDI program changes are ignored so the exported video
    // never turns into piano or another General MIDI instrument.
    const int globalPreset = TrumpetPresets::normalize(options.trumpetPreset);
    const int fontId = sfLoad(synth, options.soundFont.toUtf8().constData(), 1);
    if (fontId < 0 || !programSelect
        || programSelect(synth, 0, fontId, 0, unsigned(globalPreset)) < 0) {
        deleteSynth(synth); deleteSettings(cfg); return false;
    }

    const int rate = 44100;
    const long long total = (long long)(duration * rate) + rate; // one-second tail
    QFile out(wavPath);
    if (!out.open(QIODevice::WriteOnly)) {
        deleteSynth(synth); deleteSettings(cfg); return false;
    }
    QByteArray header;
    QDataStream ds(&header, QIODevice::WriteOnly);
    writeWavHeader(ds, (quint32)(total * 4), rate);
    out.write(header);

    struct Scheduled {
        long long frame; int note; int velocity; bool on;
        int channel; int preset;
    };
    std::vector<Scheduled> events;
    for (const MidiPlayer::ExportNote &n : notes) {
        const long long on = (long long)(n.seconds * rate);
        const long long off = on + (long long)(n.durationMs / 1000.0 * rate);
        const int channel = options.multiInstrument
            ? TrumpetPresets::channelForTrack(n.track) : 0;
        int preset = globalPreset;
        if (options.multiInstrument) {
            const auto chosen = options.trackInstruments.constFind(n.track);
            if (chosen != options.trackInstruments.constEnd()
                && TrumpetPresets::contains(chosen.value()))
                preset = chosen.value();
        }
        events.push_back({on, n.note, n.velocity, true, channel, preset});
        events.push_back({off, n.note, 0, false, channel, preset});
    }
    std::stable_sort(events.begin(), events.end(),
                     [](const Scheduled &a, const Scheduled &b) { return a.frame < b.frame; });

    const int block = 1024;
    std::vector<float> buffer(block * 2);
    QByteArray pcm;
    size_t next = 0;
    for (long long done = 0; done < total; done += block) {
        if (cancelled && cancelled->load()) {
            out.close(); out.remove();
            deleteSynth(synth); deleteSettings(cfg);
            return false;
        }
        const int count = (int)std::min<long long>(block, total - done);
        while (next < events.size() && events[next].frame <= done) {
            const Scheduled &ev = events[next++];
            if (ev.on) {
                if (programSelect)
                    programSelect(synth, ev.channel, unsigned(fontId), 0,
                                  unsigned(ev.preset));
                noteOn(synth, ev.channel, ev.note, ev.velocity);
            } else {
                noteOff(synth, ev.channel, ev.note);
            }
        }
        writeFloat(synth, count, buffer.data(), 0, 2, buffer.data(), 1, 2);
        pcm.resize(count * 4);
        char *bytes = pcm.data();
        for (int i = 0; i < count * 2; ++i) {
            const float v = qBound(-1.0f, buffer[i], 1.0f);
            const qint16 sample = (qint16)(v * 32767);
            bytes[i * 2] = char(sample & 0xff);
            bytes[i * 2 + 1] = char((sample >> 8) & 0xff);
        }
        out.write(pcm);
    }
    out.close();
    deleteSynth(synth);
    deleteSettings(cfg);
    return true;
}

bool VideoExporter::render(const Options &options, std::atomic<bool> *cancelled,
                           QString *error)
{
    // Load the MIDI file to get the note timeline and duration.
    // MidiPlayer is used only as a parser here; no audio device is opened.
    MidiPlayer parser(nullptr);
    if (!parser.load(options.midiPath)) {
        if (error) *error = QStringLiteral("Could not read the MIDI file");
        return false;
    }
    const std::vector<MidiPlayer::ExportNote> notes = parser.exportNotes();
    double duration = parser.duration();
    if (duration < 1.0) duration = 1.0;

    QTemporaryDir work;
    if (!work.isValid()) {
        if (error) *error = QStringLiteral("Could not create a temporary folder");
        return false;
    }
    const QString wavPath = work.path() + QStringLiteral("/audio.wav");
    if (!renderAudio(options, notes, duration, wavPath, cancelled)) {
        if (error) *error = QStringLiteral("Could not render the audio");
        return false;
    }
    if (cancelled && cancelled->load()) return false;

    if (!initGL(options, error)) { releaseGL(); return false; }
    if (!loadModel(options.modelPath, error)) { releaseGL(); return false; }
    if (options.sheetMusic) {
        m_sheetRenderer = std::make_unique<SheetMusicRenderer>();
        m_sheetRenderer->setSong(SheetSong::fromMidiFile(options.midiPath));
        m_sheetRenderer->setNoteNotation(options.international);
        m_sheetRenderer->setShowNoteNames(options.showNoteNames);
        m_sheetRenderer->setNoteNameStyle(options.sheetNameStyle);
        m_sheetRenderer->setOverlay(static_cast<SheetOverlay>(options.sheetOverlay));
        m_sheetRenderer->setTheme(options.sheetTheme);
        m_sheetRenderer->setGeometry(options.width, options.height, options.sheetZoom);
        m_sheetRenderer->setOffset(options.sheetOffsetX, options.sheetOffsetY);
    }

    // Pipe raw RGB frames into ffmpeg; mux with the rendered WAV.
    const int fps = qMax(1, options.fps);
    // Round up so the last fraction of a held/final note is never dropped.
    const long long frames = (long long)std::ceil(duration * fps);
    QProcess ffmpeg;
    QStringList args;
    args << QStringLiteral("-y")
         << QStringLiteral("-f") << QStringLiteral("rawvideo")
         << QStringLiteral("-pix_fmt") << QStringLiteral("rgb24")
         << QStringLiteral("-s") << QStringLiteral("%1x%2").arg(options.width).arg(options.height)
         << QStringLiteral("-r") << QString::number(fps)
         << QStringLiteral("-i") << QStringLiteral("-")
         << QStringLiteral("-i") << wavPath
         << QStringLiteral("-c:v") << QStringLiteral("libx264")
         << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
         << QStringLiteral("-preset") << QStringLiteral("veryfast")
         << QStringLiteral("-c:a") << QStringLiteral("aac")
         << QStringLiteral("-shortest")
         << QStringLiteral("-movflags") << QStringLiteral("+faststart")
         << options.outputPath;
    ffmpeg.start(QStringLiteral("ffmpeg"), args);
    if (!ffmpeg.waitForStarted(5000)) {
        if (error) *error = QStringLiteral("Could not start ffmpeg");
        releaseGL();
        return false;
    }

    // Match the live app: the visual track is the selected one, or (when set
    // to "all") the track with the most notes. Each note start picks its
    // fingering and note name from the same chart the live view uses.
    int visualTrack = options.visualTrack;
    bool trackHasNotes = false;
    if (visualTrack >= 0) {
        for (const MidiPlayer::ExportNote &n : notes) {
            if (n.track == visualTrack) { trackHasNotes = true; break; }
        }
    }
    if (visualTrack < 0 || !trackHasNotes) {
        // The chosen track may not exist in this file (a recorded take is
        // single-track while the loaded MIDI had another track selected).
        // Fall back to the track with the most notes so the valves still move.
        QMap<int, int> counts;
        for (const MidiPlayer::ExportNote &n : notes) ++counts[n.track];
        int bestCount = 0;
        visualTrack = -1;
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
            if (it.value() > bestCount) { bestCount = it.value(); visualTrack = it.key(); }
        }
    }
    std::vector<const MidiPlayer::ExportNote *> visualNotes;
    for (const MidiPlayer::ExportNote &n : notes)
        if (visualTrack < 0 || n.track == visualTrack) visualNotes.push_back(&n);
    std::stable_sort(visualNotes.begin(), visualNotes.end(),
                     [](const MidiPlayer::ExportNote *a, const MidiPlayer::ExportNote *b) {
                         return a->seconds < b->seconds;
                     });
    const std::vector<Fingering> chart =
        options.fingerings.empty() ? defaultFingerings() : options.fingerings;

    const double step = 1.0 / fps;
    bool ok = true;
    QByteArray frameBuffer;
    frameBuffer.resize(m_w * m_h * 3);
    size_t noteCursor = 0;
    int pressed[3] = {0, 0, 0}; // valves stay on the last fingering, like the live view
    for (long long frame = 0; frame < frames; ++frame) {
        if (cancelled && cancelled->load()) { ok = false; break; }
        const double t = frame * step;
        while (noteCursor < visualNotes.size() &&
               visualNotes[noteCursor]->seconds <= t) {
            const int midiNote = visualNotes[noteCursor++]->note;
            const int match = fingeringIndexFor(chart, midiNote);
            if (match >= 0) {
                const Fingering &f = chart[size_t(match)];
                for (int i = 0; i < 3; ++i) pressed[i] = f.valves[i];
            }
        }
        const QImage image = renderFrame(options, pressed, t);
        if (image.isNull()) { ok = false; break; }
        // renderFrame returns RGB888. Its scanlines are padded to 4 bytes, but
        // ffmpeg's rgb24 pipe expects exactly width*3 per row, so strip the
        // padding once into a compact buffer.
        for (int y = 0; y < m_h; ++y)
            std::memcpy(frameBuffer.data() + y * m_w * 3,
                        image.constScanLine(y), size_t(m_w) * 3);
        // QProcess::write can be partial; push the whole frame before the next.
        const char *data = frameBuffer.constData();
        qint64 remaining = frameBuffer.size();
        while (remaining > 0) {
            const qint64 written = ffmpeg.write(data, remaining);
            if (written <= 0) { ok = false; break; }
            data += written;
            remaining -= written;
        }
        if (!ok || ffmpeg.state() != QProcess::Running) { ok = false; break; }
        if (options.progress && (frame % 5 == 0 || frame == frames - 1))
            *options.progress = int((frame + 1) * 100 / frames);
    }
    ffmpeg.closeWriteChannel();
    // Wait until ffmpeg actually finalises the MP4 (moov atom). A short timeout
    // used to kill it mid-encode, producing an unplayable file.
    if (ok) ok = ffmpeg.waitForFinished(10 * 60 * 1000);
    const bool ffmpegOk = ok && ffmpeg.exitCode() == 0;
    releaseGL();

    if (!ok || !ffmpegOk) {
        QFile::remove(options.outputPath);
        if (error) *error = !ok ? QStringLiteral("Export cancelled")
                                : QStringLiteral("ffmpeg failed");
        return false;
    }
    return true;
}
