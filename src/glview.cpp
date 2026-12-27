#include "glview.h"

#include <QFile>
#include <QImage>
#include <QLabel>
#include <QResizeEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMouseEvent>
#include <QIcon>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShader>
#include <QPushButton>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cstring>
#include <math.h>

#ifndef ASSET_DIR
#define ASSET_DIR "."
#endif

namespace {

// Reads one glTF accessor into a flat array. GLB accessors can be strided, so
// the byte stride lives on the buffer view, not on the accessor itself.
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
            std::memcpy(&value, base + qint64(i) * stride + c * int(sizeof(T)),
                        sizeof(T));
            out[i * components + c] = value;
        }
    }
    return out;
}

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

// The GLB has no UVs, so planar coordinates from object space sample the
// generated brass image. Blinn-Phong specular keeps the surface glossy.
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

// Fullscreen background picture, cropped to the viewport with the same
// cover/zoom/centre framing the settings editor previews.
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

} // namespace

GlView::GlView(QWidget *parent) : QOpenGLWidget(parent)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(16);
    connect(m_timer, &QTimer::timeout, this, &GlView::animate);

    // Overlay zoom controls on the trumpet view.
    auto makeZoomButton = [this](const QString &text, const QString &tip) {
        auto *button = new QPushButton(text, this);
        button->setFixedSize(38, 38);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tip);
        button->setFocusPolicy(Qt::NoFocus);
        button->setStyleSheet(QStringLiteral(
            "QPushButton{background:rgba(18,18,18,170);color:#EDEDED;"
            "border:1px solid rgba(255,255,255,80);border-radius:19px;"
            "font-size:22px;font-weight:600;padding:0;}"
            "QPushButton:hover{background:rgba(55,55,55,220);}"
            "QPushButton:pressed{background:rgba(90,90,90,240);}"));
        return button;
    };
    m_zoomInButton = makeZoomButton(QStringLiteral("+"), QStringLiteral("Zoom in trumpet"));
    m_zoomOutButton = makeZoomButton(QStringLiteral("\u2212"), QStringLiteral("Zoom out trumpet"));
    connect(m_zoomInButton, &QPushButton::clicked, this, [this]() { zoomBy(0.82f); });
    connect(m_zoomOutButton, &QPushButton::clicked, this, [this]() { zoomBy(1.22f); });
    m_sheetButton = makeZoomButton(QString(), QStringLiteral("Arrange sheet music"));
    const QIcon sheetIcon(QStringLiteral(ASSET_DIR "/sheet_music_icon.svg"));
    if (!sheetIcon.isNull()) {
        m_sheetButton->setIcon(sheetIcon);
        m_sheetButton->setIconSize(QSize(22, 22));
    } else {
        m_sheetButton->setText(QStringLiteral("\u266a"));
        m_sheetButton->setStyleSheet(m_sheetButton->styleSheet()
                                     + QStringLiteral("QPushButton{font-size:20px;}"));
    }
    connect(m_sheetButton, &QPushButton::clicked, this, &GlView::arrangeSheetRequested);
    m_fullscreenButton = makeZoomButton(QString(), QStringLiteral("Fullscreen viewer"));
    const QIcon fullscreenIcon(QStringLiteral(ASSET_DIR "/fullscreen.svg"));
    if (!fullscreenIcon.isNull()) {
        m_fullscreenButton->setIcon(fullscreenIcon);
        m_fullscreenButton->setIconSize(QSize(20, 20));
    } else {
        m_fullscreenButton->setText(QStringLiteral("\u26f6"));
    }
    connect(m_fullscreenButton, &QPushButton::clicked, this, &GlView::fullScreenRequested);
    placeOverlayButtons();
}

GlView::~GlView() = default;

bool GlView::load(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = file.readAll();
    if (data.size() < 20 || std::memcmp(data.constData(), "glTF", 4) != 0) return false;

    QByteArray json;
    QByteArray binary;
    int offset = 12;
    while (offset + 8 <= data.size()) {
        quint32 length = 0;
        quint32 type = 0;
        std::memcpy(&length, data.constData() + offset, 4);
        std::memcpy(&type, data.constData() + offset + 4, 4);
        if (offset + 8 + int(length) > data.size()) break;
        if (type == 0x4E4F534A) json = data.mid(offset + 8, int(length));
        else if (type == 0x004E4942) binary = data.mid(offset + 8, int(length));
        offset += 8 + int(length);
    }

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return false;
    const QJsonObject root = document.object();
    const QJsonArray accessors = root.value("accessors").toArray();
    const QJsonArray views = root.value("bufferViews").toArray();
    const QJsonArray materials = root.value("materials").toArray();
    const QJsonArray meshes = root.value("meshes").toArray();
    const QJsonArray nodes = root.value("nodes").toArray();

    QVector3D low(1e9f, 1e9f, 1e9f);
    QVector3D high(-1e9f, -1e9f, -1e9f);

    for (const QJsonValue &nodeValue : nodes) {
        const QJsonObject node = nodeValue.toObject();
        const int meshIndex = node.value("mesh").toInt(-1);
        if (meshIndex < 0 || meshIndex >= meshes.size()) continue;

        int valve = 0;
        // 0 = gold body, 1 = finger button (polished gold),
        // 2 = piston stem (silver plated), 3 = mouthpiece (silver).
        // Valve casings (ValveN_body) and other tubing keep the gold body.
        int textureIndex = 0;
        const QString name = node.value("name").toString();
        if (name == QStringLiteral("Mouthpiece")) {
            textureIndex = 3;
        } else if (name.startsWith("Valve")) {
            bool ok = false;
            const int number = name.mid(5, 1).toInt(&ok);
            if (ok && number >= 1 && number <= 3) {
                if (name.contains("_button")) {
                    valve = number;
                    textureIndex = 1;
                } else if (name.contains("_stem")) {
                    valve = number;
                    textureIndex = 2;
                }
                // ValveN_body is the casing and stays with the gold body.
            }
        }

        const QJsonObject mesh = meshes.at(meshIndex).toObject();
        const QJsonArray primitives = mesh.value("primitives").toArray();
        // On each finger button the pearl top face is the thinnest primitive
        // (the other one is the silver button body). Only that top gets the
        // emerald gemstone material; the source GLB stays untouched.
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

            // ponytail: the source material colours are washed out; force a
            // warm brass read so the brushed texture is actually visible.
            QVector4D color(0.86f, 0.66f, 0.24f, 1.0f);
            const int materialIndex = primitive.value("material").toInt(-1);
            if (materialIndex >= 0 && materialIndex < materials.size()) {
                const QJsonArray factor = materials.at(materialIndex).toObject()
                    .value("pbrMetallicRoughness").toObject().value("baseColorFactor").toArray();
                if (factor.size() >= 3) {
                    const float shade = 0.90f + 0.10f * float(factor.at(0).toDouble());
                    color = QVector4D(0.86f * shade, 0.66f * shade, 0.24f * shade, 1.0f);
                }
            }

            const int vertexCount = positions.size() / 3;
            auto part = std::make_unique<Part>();
            part->cpuVertices.resize(vertexCount * 6);
            part->cpuIndices = indices;
            part->indexCount = indices.size();
            part->color = color;
            part->valve = valve;
            part->textureIndex = textureIndex;
            part->topFace = valve > 0 && primitiveIndex == topPrimitive;
            for (int i = 0; i < vertexCount; ++i) {
                for (int c = 0; c < 3; ++c) {
                    part->cpuVertices[i * 6 + c] = positions.at(i * 3 + c);
                    part->cpuVertices[i * 6 + 3 + c] = normals.at(i * 3 + c);
                }
                low.setX(qMin(low.x(), positions.at(i * 3)));
                low.setY(qMin(low.y(), positions.at(i * 3 + 1)));
                low.setZ(qMin(low.z(), positions.at(i * 3 + 2)));
                high.setX(qMax(high.x(), positions.at(i * 3)));
                high.setY(qMax(high.y(), positions.at(i * 3 + 1)));
                high.setZ(qMax(high.z(), positions.at(i * 3 + 2)));
            }
            m_parts.push_back(std::move(part));
        }
    }
    if (m_parts.empty()) return false;

    m_center = (low + high) * 0.5f;
    const QVector3D size = high - low;
    const float largest = qMax(qMax(size.x(), size.y()), size.z());
    m_scale = 5.0f / qMax(0.001f, largest);
    m_radius = size.length() * 0.5f * m_scale;
    // Frame the whole instrument on open so no manual zoom-out is needed.
    m_distance = qBound(4.0f, m_radius / 0.383f * 1.08f, 14.0f);
    return true;
}

void GlView::setValves(const int pressed[3])
{
    for (int i = 0; i < 3; ++i) m_pressed[i] = pressed[i];
    if (!m_timer->isActive()) m_timer->start();
    update();
}

void GlView::setBrightness(float brightness)
{
    m_brightness = qBound(0.4f, brightness, 2.0f);
    update();
}

void GlView::setGloss(float gloss)
{
    m_gloss = qBound(0.0f, gloss, 1.0f);
    update();
}

void GlView::setButtonMaterial(int material)
{
    m_buttonMaterial = qBound(0, material, 6);
    update();
}

void GlView::setBackdrop(const QImage &image, float zoom, const QPointF &center)
{
    m_backdropImage = image;
    m_backdropZoom = qBound(1.0f, zoom, 8.0f);
    m_backdropCenter = center;

    // Rebuild the GPU texture now if the context already exists; otherwise it
    // is created in initializeGL when the widget first becomes visible.
    if (context() && context()->isValid() && !m_backdropImage.isNull()) {
        delete m_backdropTexture;
        m_backdropTexture = new QOpenGLTexture(m_backdropImage.flipped(Qt::Vertical));
        m_backdropTexture->setWrapMode(QOpenGLTexture::ClampToEdge);
        m_backdropTexture->setMinificationFilter(QOpenGLTexture::Linear);
        m_backdropTexture->setMagnificationFilter(QOpenGLTexture::Linear);
    } else {
        delete m_backdropTexture;
        m_backdropTexture = nullptr;
    }
    update();
}

void GlView::setSheetMusicEnabled(bool on)
{
    m_sheetMusic = on;
    update();
}

void GlView::setSheetSong(const SheetSong &song)
{
    m_sheetRenderer.setSong(song);
    m_sheetRenderer.setTheme(m_sheetTheme);
    m_sheetW = 0;
    m_sheetH = 0;
    update();
}

void GlView::setNoteNotation(bool international)
{
    m_sheetRenderer.setNoteNotation(international);
    if (m_sheetMusic) update();
}

void GlView::setSheetNameStyle(int style)
{
    m_sheetNameStyle = style == 1 ? 1 : 0;
    m_sheetRenderer.setNoteNameStyle(m_sheetNameStyle);
    if (m_sheetMusic) update();
}

void GlView::setSheetNoteNamesVisible(bool on)
{
    m_sheetRenderer.setShowNoteNames(on);
    if (m_sheetMusic) update();
}

void GlView::setSheetTime(double seconds)
{
    if (qAbs(m_sheetTime - seconds) < 1e-6) return;
    m_sheetTime = seconds;
    if (m_sheetMusic) update();
}

void GlView::setSheetTheme(const QString &theme)
{
    m_sheetTheme = theme;
    m_sheetRenderer.setTheme(theme);
    update();
}

void GlView::setSheetOffset(float xFraction, float yFraction)
{
    m_sheetOffsetX = qBound(-1.0f, xFraction, 1.0f);
    m_sheetOffsetY = qBound(-1.0f, yFraction, 1.0f);
    m_sheetRenderer.setOffset(m_sheetOffsetX, m_sheetOffsetY);
    update();
}

void GlView::setSheetZoom(float zoom)
{
    m_sheetZoom = qBound(0.4f, zoom, 2.5f);
    m_sheetW = 0;
    m_sheetH = 0;
    update();
}

void GlView::zoomSheetIn()
{
    setSheetZoom(m_sheetZoom * 1.1f);
    emit sheetZoomChangedByUser(m_sheetZoom);
}

void GlView::zoomSheetOut()
{
    setSheetZoom(m_sheetZoom / 1.1f);
    emit sheetZoomChangedByUser(m_sheetZoom);
}

void GlView::setSheetOverlay(SheetOverlay mode)
{
    m_sheetOverlay = mode;
    m_sheetRenderer.setOverlay(mode);
    if (m_sheetMusic) update();
}


void GlView::setModelOffset(float x, float y)
{
    m_modelOffsetX = qBound(-1.0f, x, 1.0f);
    m_modelOffsetY = qBound(-1.0f, y, 1.0f);
    update();
}

void GlView::setModelDragMode(bool on)
{
    m_modelDragMode = on;
    m_modelDragging = false;
    setCursor(m_sheetArrangeMode ? Qt::OpenHandCursor : Qt::ArrowCursor);
    update();
}

void GlView::resetModelOffset()
{
    setModelOffset(0.0f, 0.0f);
}

void GlView::setTrumpetVisible(bool visible)
{
    m_trumpetVisible = visible;
    update();
}

void GlView::setSheetArrangeMode(bool on)
{
    m_sheetArrangeMode = on;
    m_sheetDragging = false;
    if (m_sheetButton) m_sheetButton->setVisible(!on);
    setCursor(on ? Qt::OpenHandCursor : Qt::ArrowCursor);
    update();
}

void GlView::resetSheetArrangement()
{
    setSheetOffset(0.0f, 0.0f);
    setSheetZoom(1.0f);
    emit sheetOffsetChangedByUser(m_sheetOffsetX, m_sheetOffsetY);
    emit sheetZoomChangedByUser(m_sheetZoom);
}

void GlView::animate()
{
    bool moving = false;
    for (int i = 0; i < 3; ++i) {
        const float target = m_pressed[i] ? -0.18f : 0.0f;
        m_travel[i] += (target - m_travel[i]) * 0.28f;
        if (qAbs(target - m_travel[i]) > 0.001f) moving = true;
        else m_travel[i] = target;
    }
    update();
    if (!moving) m_timer->stop();
}

void GlView::initializeGL()
{
    initializeOpenGLFunctions();
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    m_program.addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader);
    m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader);
    m_program.link();
    m_posLoc = m_program.attributeLocation("aPos");
    m_normalLoc = m_program.attributeLocation("aNormal");
    m_projectionLoc = m_program.uniformLocation("uProjection");
    m_modelViewLoc = m_program.uniformLocation("uModelView");
    m_textureLoc = m_program.uniformLocation("uTexture");
    m_brightnessLoc = m_program.uniformLocation("uBrightness");
    m_glossLoc = m_program.uniformLocation("uGloss");
    m_gemLoc = m_program.uniformLocation("uGemMaterial");
    m_gemTexLoc = m_program.uniformLocation("uGemTex");
    m_gemRoughLoc = m_program.uniformLocation("uGemRough");
    m_envMapLoc = m_program.uniformLocation("uEnvMap");
    m_hasEnvLoc = m_program.uniformLocation("uHasEnv");

    // Backdrop program: one fullscreen quad drawn behind the instrument.
    m_backdropProgram.addShaderFromSourceCode(QOpenGLShader::Vertex, kBackdropVertex);
    m_backdropProgram.addShaderFromSourceCode(QOpenGLShader::Fragment, kBackdropFragment);
    m_backdropProgram.link();
    m_bdPosLoc = m_backdropProgram.attributeLocation("aPos");
    m_bdImageLoc = m_backdropProgram.uniformLocation("uImage");
    m_bdCenterLoc = m_backdropProgram.uniformLocation("uCenter");
    m_bdZoomLoc = m_backdropProgram.uniformLocation("uZoom");
    m_bdImageAspectLoc = m_backdropProgram.uniformLocation("uImageAspect");
    m_bdViewAspectLoc = m_backdropProgram.uniformLocation("uViewAspect");
    const float quad[] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
    m_backdropQuad.create();
    m_backdropQuad.bind();
    m_backdropQuad.allocate(quad, sizeof(quad));

    if (!m_backdropImage.isNull()) {
        m_backdropTexture = new QOpenGLTexture(m_backdropImage.flipped(Qt::Vertical));
        m_backdropTexture->setWrapMode(QOpenGLTexture::ClampToEdge);
        m_backdropTexture->setMinificationFilter(QOpenGLTexture::Linear);
        m_backdropTexture->setMagnificationFilter(QOpenGLTexture::Linear);
    }

    auto loadTexture = [](const char *file) -> QOpenGLTexture * {
        const QImage image(QStringLiteral(ASSET_DIR) + QStringLiteral("/") +
                           QString::fromLatin1(file));
        if (image.isNull()) return nullptr;
        auto *texture = new QOpenGLTexture(image.flipped(Qt::Vertical));
        texture->setWrapMode(QOpenGLTexture::Repeat);
        texture->setMinificationFilter(QOpenGLTexture::Linear);
        texture->setMagnificationFilter(QOpenGLTexture::Linear);
        return texture;
    };
    // Standard golden brass look: prefer the bright brass texture. The older
    // reference-derived texture is dark and reads almost black in the GUI.
    m_texture = loadTexture("brass_texture.png");
    if (!m_texture) m_texture = loadTexture("high_res_trumpet_texture.png");
    m_valveTexture = loadTexture("valve_high_res_texture.png");
    if (!m_valveTexture) m_valveTexture = loadTexture("valve_texture.png");
    m_buttonTexture = loadTexture("valve_button_gold.png");
    m_pistonTexture = loadTexture("piston_silver.png");
    m_mouthpieceTexture = loadTexture("mouthpiece_silver.png");
    // Poly Haven CC0 sources: marble_01 (emerald veining) + studio_small_08
    // HDRI (tonemapped preview) for crisp gemstone reflections.
    m_gemAlbedo = loadTexture("emerald_marble_diffuse.jpg");
    m_gemRough = loadTexture("emerald_marble_rough.jpg");
    m_envTexture = loadTexture("emerald_env.jpg");
    if (m_envTexture) m_envTexture->setWrapMode(QOpenGLTexture::DirectionS, QOpenGLTexture::Repeat);
    if (m_envTexture) m_envTexture->setWrapMode(QOpenGLTexture::DirectionT, QOpenGLTexture::ClampToEdge);

    for (auto &part : m_parts) {
        part->vertices.create();
        part->vertices.bind();
        part->vertices.allocate(part->cpuVertices.constData(),
                                part->cpuVertices.size() * int(sizeof(float)));
        part->indices.create();
        part->indices.bind();
        part->indices.allocate(part->cpuIndices.constData(),
                               part->cpuIndices.size() * int(sizeof(quint32)));
        part->cpuVertices.clear();
        part->cpuIndices.clear();
    }
}

void GlView::resizeGL(int w, int h)
{
    glViewport(0, 0, w, qMax(1, h));
}

void GlView::paintGL()
{
    glClearColor(0.08f, 0.09f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Draw the background first, without depth writes, so the trumpet sits on
    // top. In overlay modes the chosen photo stays underneath and the sheet
    // (transparent / translucent) is drawn over it; otherwise the sheet
    // replaces the photo while enabled.
    const bool overlaySheet = m_sheetMusic && m_sheetOverlay != SheetOverlay::None;
    if (m_sheetMusic) {
        const int sw = qMax(16, width());
        const int sh = qMax(16, height());
        m_sheetRenderer.setGeometry(sw, sh, m_sheetZoom);
        m_sheetRenderer.setOffset(m_sheetOffsetX, m_sheetOffsetY);
        m_sheetRenderer.setOverlay(m_sheetOverlay);
        m_sheetW = sw;
        m_sheetH = sh;
        const QImage frame = m_sheetRenderer.render(m_sheetTime)
                                 .convertToFormat(QImage::Format_RGBA8888)
                                 .flipped(Qt::Vertical);
        if (!m_sheetTexture || m_sheetTexture->width() != frame.width()
            || m_sheetTexture->height() != frame.height()) {
            delete m_sheetTexture;
            m_sheetTexture = new QOpenGLTexture(QOpenGLTexture::Target2D);
            m_sheetTexture->setSize(frame.width(), frame.height());
            m_sheetTexture->setFormat(QOpenGLTexture::RGBA8_UNorm);
            m_sheetTexture->setMipLevels(1);
            m_sheetTexture->allocateStorage(QOpenGLTexture::RGBA, QOpenGLTexture::UInt8);
            m_sheetTexture->setWrapMode(QOpenGLTexture::ClampToEdge);
            m_sheetTexture->setMinificationFilter(QOpenGLTexture::Linear);
            m_sheetTexture->setMagnificationFilter(QOpenGLTexture::Linear);
        }
        // Upload directly with glTexSubImage2D: QOpenGLTexture::setData(QImage)
        // on an already allocated texture is unreliable in Qt 6 (it warns and
        // can leave stale rows from a previous frame size on screen).
        m_sheetTexture->bind();
        if (QOpenGLContext *ctx = QOpenGLContext::currentContext()) {
            ctx->functions()->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            ctx->functions()->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                                              frame.width(), frame.height(),
                                              GL_RGBA, GL_UNSIGNED_BYTE,
                                              frame.constBits());
        }
        m_sheetTexture->release();
    }

    auto drawQuad = [&](QOpenGLTexture *texture, float zoom, QPointF center,
                        float aspect, bool blend) {
        if (!texture) return;
        glDisable(GL_DEPTH_TEST);
        if (blend) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glDisable(GL_BLEND);
        }
        m_backdropProgram.bind();
        m_backdropQuad.bind();
        glVertexAttribPointer(m_bdPosLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(m_bdPosLoc);
        glActiveTexture(GL_TEXTURE0);
        m_backdropProgram.setUniformValue(m_bdImageLoc, 0);
        texture->bind();
        m_backdropProgram.setUniformValue(m_bdCenterLoc,
                                          float(center.x()), float(center.y()));
        m_backdropProgram.setUniformValue(m_bdZoomLoc, zoom);
        m_backdropProgram.setUniformValue(m_bdImageAspectLoc, aspect);
        m_backdropProgram.setUniformValue(m_bdViewAspectLoc,
                                          float(width()) / float(qMax(1, height())));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(m_bdPosLoc);
        if (blend) glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
    };

    const float photoAspect = !m_backdropImage.isNull()
        ? float(m_backdropImage.width()) / float(qMax(1, m_backdropImage.height()))
        : 1.0f;
    if (overlaySheet) {
        drawQuad(m_backdropTexture, m_backdropZoom, m_backdropCenter, photoAspect, false);
        const float sheetAspect = float(qMax(1, m_sheetW)) / float(qMax(1, m_sheetH));
        drawQuad(m_sheetTexture, 1.0f, QPointF(0.5, 0.5), sheetAspect, true);
    } else if (m_sheetMusic && m_sheetTexture) {
        const float sheetAspect = float(qMax(1, m_sheetW)) / float(qMax(1, m_sheetH));
        drawQuad(m_sheetTexture, 1.0f, QPointF(0.5, 0.5), sheetAspect, false);
    } else if (m_backdropTexture) {
        drawQuad(m_backdropTexture, m_backdropZoom, m_backdropCenter, photoAspect, false);
    }

    if (!m_trumpetVisible || m_parts.empty()) return;

    QMatrix4x4 projection;
    projection.perspective(45.0f, float(width()) / float(qMax(1, height())),
                           0.05f, 200.0f);
    const float yaw = float(m_yaw * M_PI / 180.0);
    const float pitch = float(m_pitch * M_PI / 180.0);
    const QVector3D eye(m_distance * std::sin(yaw) * std::cos(pitch),
                        m_distance * std::sin(pitch),
                        m_distance * std::cos(yaw) * std::cos(pitch));
    QMatrix4x4 view;
    view.lookAt(eye, QVector3D(0, 0, 0), QVector3D(0, 1, 0));

    QMatrix4x4 model;
    model.translate(-m_center * m_scale);
    model.scale(m_scale);
    model.translate(m_modelOffsetX, m_modelOffsetY, 0.0f);

    m_program.bind();
    m_program.setUniformValue(m_projectionLoc, projection);
    m_program.setUniformValue(m_brightnessLoc, m_brightness);
    m_program.setUniformValue(m_glossLoc, m_gloss);
    m_program.setUniformValue(m_textureLoc, 0);
    m_program.setUniformValue(m_gemTexLoc, 1);
    m_program.setUniformValue(m_gemRoughLoc, 2);
    m_program.setUniformValue(m_envMapLoc, 3);
    m_program.setUniformValue(m_hasEnvLoc, m_envTexture ? 1.0f : 0.0f);
    glActiveTexture(GL_TEXTURE1);
    if (m_gemAlbedo) m_gemAlbedo->bind();
    glActiveTexture(GL_TEXTURE2);
    if (m_gemRough) m_gemRough->bind();
    glActiveTexture(GL_TEXTURE3);
    if (m_envTexture) m_envTexture->bind();
    glActiveTexture(GL_TEXTURE0);
    for (const auto &part : m_parts) {
        // Choose texture by component type: gold body, polished gold finger
        // buttons, or silver-plated piston stems.
        QOpenGLTexture *texture = m_texture;
        if (part->textureIndex == 1 && m_buttonTexture) texture = m_buttonTexture;
        else if (part->textureIndex == 2 && m_pistonTexture) texture = m_pistonTexture;
        else if (part->textureIndex == 3 && m_mouthpieceTexture) texture = m_mouthpieceTexture;
        if (texture) texture->bind();
        m_program.setUniformValue(m_gemLoc, part->topFace && m_buttonMaterial > 0 ? float(m_buttonMaterial) : 0.0f);
        QMatrix4x4 local = model;
        if (part->valve > 0) local.translate(0, m_travel[part->valve - 1], 0);
        m_program.setUniformValue(m_modelViewLoc, view * local);

        part->vertices.bind();
        glVertexAttribPointer(m_posLoc, 3, GL_FLOAT, GL_FALSE,
                              6 * int(sizeof(float)), nullptr);
        glEnableVertexAttribArray(m_posLoc);
        glVertexAttribPointer(m_normalLoc, 3, GL_FLOAT, GL_FALSE,
                              6 * int(sizeof(float)),
                              reinterpret_cast<void *>(3 * sizeof(float)));
        glEnableVertexAttribArray(m_normalLoc);
        part->indices.bind();
        glDrawElements(GL_TRIANGLES, part->indexCount, GL_UNSIGNED_INT, nullptr);
    }
}

void GlView::mousePressEvent(QMouseEvent *event)
{
    if (m_sheetArrangeMode && event->button() == Qt::LeftButton) {
        if (m_modelDragMode) {
            m_modelDragging = true;
            m_modelDragFrom = event->position();
            m_modelDragOffsetX = m_modelOffsetX;
            m_modelDragOffsetY = m_modelOffsetY;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        m_sheetDragging = true;
        m_sheetDragFrom = event->position();
        m_sheetDragOffsetX = m_sheetOffsetX;
        m_sheetDragOffsetY = m_sheetOffsetY;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    m_lastMouse = event->pos();
    QOpenGLWidget::mousePressEvent(event);
}

void GlView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_sheetDragging) {
        const QPointF delta = event->position() - m_sheetDragFrom;
        const float nx = qBound(-1.0f, m_sheetDragOffsetX
                                        + float(delta.x() / qMax(1, width())), 1.0f);
        const float ny = qBound(-1.0f, m_sheetDragOffsetY
                                        + float(delta.y() / qMax(1, height())), 1.0f);
        setSheetOffset(nx, ny);
        emit sheetOffsetChangedByUser(nx, ny);
        event->accept();
        return;
    }
    if (m_modelDragging) {
        const QPointF delta = event->position() - m_modelDragFrom;
        const float nx = qBound(-1.0f, m_modelDragOffsetX
                                        + float(delta.x() / qMax(1, width())), 1.0f);
        const float ny = qBound(-1.0f, m_modelDragOffsetY
                                        + float(delta.y() / qMax(1, height())), 1.0f);
        setModelOffset(nx, ny);
        event->accept();
        return;
    }
    if (event->buttons() & Qt::LeftButton) {
        const QPoint delta = event->pos() - m_lastMouse;
        m_lastMouse = event->pos();
        m_yaw -= delta.x() * 0.45f;
        m_pitch = qBound(-80.0f, m_pitch + delta.y() * 0.45f, 80.0f);
        update();
    }
    QOpenGLWidget::mouseMoveEvent(event);
}

void GlView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_modelDragging) {
        m_modelDragging = false;
        setCursor(m_sheetArrangeMode ? Qt::OpenHandCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }
    if (m_sheetDragging) {
        m_sheetDragging = false;
        setCursor(m_sheetArrangeMode ? Qt::OpenHandCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }
    QOpenGLWidget::mouseReleaseEvent(event);
}

void GlView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_sheetArrangeMode && event->button() == Qt::LeftButton) {
        resetSheetArrangement();
        event->accept();
        return;
    }
    QOpenGLWidget::mouseDoubleClickEvent(event);
}

void GlView::wheelEvent(QWheelEvent *event)
{
    if (m_sheetArrangeMode) {
        const float factor = event->angleDelta().y() > 0 ? 1.1f : 1.0f / 1.1f;
        setSheetZoom(m_sheetZoom * factor);
        emit sheetZoomChangedByUser(m_sheetZoom);
        event->accept();
        return;
    }
    const float factor = event->angleDelta().y() > 0 ? 0.78f : 1.28f;
    zoomBy(factor);
}

void GlView::zoomBy(float factor)
{
    m_distance = qBound(m_radius * 1.1f, m_distance * factor, m_radius * 5.0f);
    update();
}

void GlView::placeOverlayButtons()
{
    if (!m_zoomInButton || !m_zoomOutButton) return;
    const int button = 38;
    const int margin = 14;
    const int gap = 8;
    const int x = qMax(margin, width() - margin - button);
    const int bottomY = qMax(margin, height() - margin - button);
    m_zoomInButton->move(x, bottomY);
    m_zoomOutButton->move(x, qMax(margin, bottomY - gap - button));
    m_zoomInButton->raise();
    m_zoomOutButton->raise();
    if (m_sheetButton) {
        m_sheetButton->move(x, qMax(margin, bottomY - 2 * (gap + button)));
        m_sheetButton->raise();
    }
    if (m_fullscreenButton) {
        m_fullscreenButton->move(x, qMax(margin, bottomY - 3 * (gap + button)));
        m_fullscreenButton->raise();
    }
}

void GlView::resizeEvent(QResizeEvent *event)
{
    QOpenGLWidget::resizeEvent(event);
    placeOverlayButtons();
}
