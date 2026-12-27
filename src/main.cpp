#include "mainwindow.h"
#include "apppaths.h"
#include "fluent/fluent.h"
#include "videoexport.h"

#include <atomic>

#include <QApplication>
#include <QGuiApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDebug>
#include <QSettings>
#include <QIcon>
#include <QString>
#include <QTimer>

#include "midiplayer.h"
#include "sheetmusic.h"

int main(int argc, char *argv[])
{
    if (argc == 3 && QString(argv[1]) == QStringLiteral("--midi-test")) {
        QCoreApplication app(argc, argv);
        MidiPlayer player(nullptr);
        if (!player.load(QString::fromLocal8Bit(argv[2]))) return 1;
        QObject::connect(&player, &MidiPlayer::notePlayed,
                         [](int note) { qInfo() << "note" << note; });
        QObject::connect(&player, &MidiPlayer::finished, &app, &QCoreApplication::quit);
        QTimer::singleShot(3000, &app, &QCoreApplication::quit);
        player.start();
        return app.exec();
    }

    if (argc == 3 && QString(argv[1]) == QStringLiteral("--midi-info")) {
        QCoreApplication app(argc, argv);
        MidiPlayer player(nullptr);
        if (!player.load(QString::fromLocal8Bit(argv[2]))) return 1;
        const auto tracks = player.tracks();
        qInfo() << "tracks" << tracks.size();
        for (const MidiPlayer::TrackInfo &info : tracks)
            qInfo() << "track" << info.index << info.label();
        return 0;
    }

    if (argc == 4 && QString(argv[1]) == QStringLiteral("--sheet-test")) {
        // Renders one sheet-music frame to PNG for visual checks (no window).
        QGuiApplication app(argc, argv);
        SheetMusicRenderer renderer;
        renderer.setSong(SheetSong::fromMidiFile(QString::fromLocal8Bit(argv[2])));
        renderer.setGeometry(qEnvironmentVariableIntValue("TRUMPET_SHEET_WIDTH") > 0
                                 ? qEnvironmentVariableIntValue("TRUMPET_SHEET_WIDTH") : 1280,
                             qEnvironmentVariableIntValue("TRUMPET_SHEET_HEIGHT") > 0
                                 ? qEnvironmentVariableIntValue("TRUMPET_SHEET_HEIGHT") : 720,
                             qEnvironmentVariable("TRUMPET_SHEET_ZOOM", QStringLiteral("1.0")).toDouble());
        renderer.setShowNoteNames(qEnvironmentVariableIntValue("TRUMPET_SHEET_NAMES") != 0);
        if (qEnvironmentVariableIsSet("TRUMPET_SHEET_OVERLAY"))
            renderer.setOverlay(static_cast<SheetOverlay>(
                qEnvironmentVariableIntValue("TRUMPET_SHEET_OVERLAY")));
        if (qEnvironmentVariableIsSet("TRUMPET_SHEET_THEME"))
            renderer.setTheme(qEnvironmentVariable("TRUMPET_SHEET_THEME"));
        const double t = qEnvironmentVariableIsSet("TRUMPET_SHEET_TIME")
            ? qEnvironmentVariable("TRUMPET_SHEET_TIME").toDouble() : 0.5;
        const bool ok = renderer.render(t).save(QString::fromLocal8Bit(argv[3]));
        qInfo() << (ok ? "SHEET OK" : "SHEET FAILED");
        return ok ? 0 : 1;
    }

    if (argc == 3 && QString(argv[1]) == QStringLiteral("--export-test")) {
        QGuiApplication app(argc, argv);
        VideoExporter::Options options;
        options.modelPath = AppPaths::asset("trumpet.glb");
        options.midiPath = QString::fromLocal8Bit(argv[2]);
        options.outputPath = qEnvironmentVariable("TRUMPET_EXPORT_OUTPUT",
                                                  QStringLiteral("/tmp/trumpet_export_test.mp4"));
        options.soundFont = AppPaths::soundFont();
        options.width = qEnvironmentVariableIntValue("TRUMPET_EXPORT_WIDTH") > 0
                            ? qEnvironmentVariableIntValue("TRUMPET_EXPORT_WIDTH") : 320;
        options.height = qEnvironmentVariableIntValue("TRUMPET_EXPORT_HEIGHT") > 0
                             ? qEnvironmentVariableIntValue("TRUMPET_EXPORT_HEIGHT") : 180;
        options.fps = qEnvironmentVariableIntValue("TRUMPET_EXPORT_FPS") > 0
                          ? qEnvironmentVariableIntValue("TRUMPET_EXPORT_FPS") : 10;
        // Mirror the GUI: use the saved stage backdrop and camera when provided.
        QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
        options.backdrop.load(settings.value(QStringLiteral("stage/backdrop")).toString());
        options.backdropZoom = settings.value(QStringLiteral("stage/backdropZoom"), 1.0).toFloat();
        options.backdropCenter = QPointF(
            settings.value(QStringLiteral("stage/backdropX"), 0.5).toDouble(),
            settings.value(QStringLiteral("stage/backdropY"), 0.5).toDouble());
        options.yaw = qEnvironmentVariable("TRUMPET_EXPORT_YAW", QStringLiteral("22")).toFloat();
        options.pitch = qEnvironmentVariable("TRUMPET_EXPORT_PITCH", QStringLiteral("18")).toFloat();
        options.distance = qEnvironmentVariable("TRUMPET_EXPORT_DISTANCE", QStringLiteral("0")).toFloat();
        options.international = qEnvironmentVariableIntValue("TRUMPET_EXPORT_INTERNATIONAL") != 0;
        options.showNoteNames = qEnvironmentVariableIsSet("TRUMPET_EXPORT_SHOW_NOTE_NAMES")
            ? qEnvironmentVariableIntValue("TRUMPET_EXPORT_SHOW_NOTE_NAMES") != 0
            : settings.value(QStringLiteral("stage/showNoteNames"), true).toBool();
        options.buttonMaterial = qEnvironmentVariableIsSet("TRUMPET_EXPORT_BUTTON_MATERIAL")
            ? qEnvironmentVariableIntValue("TRUMPET_EXPORT_BUTTON_MATERIAL")
            : settings.value(QStringLiteral("look/buttonMaterial"), 1).toInt();
        options.gloss = settings.value(QStringLiteral("look/gloss"), 0.65).toFloat();
        options.sheetMusic = qEnvironmentVariableIntValue("TRUMPET_EXPORT_SHEET_MUSIC") != 0;
        options.sheetOverlay = qEnvironmentVariableIntValue("TRUMPET_EXPORT_SHEET_OVERLAY");
        options.sheetTheme = qEnvironmentVariable("TRUMPET_EXPORT_SHEET_THEME",
                                                    QStringLiteral("royal-purple"));
        options.sheetZoom = qEnvironmentVariable("TRUMPET_EXPORT_SHEET_ZOOM",
                                                   QStringLiteral("1.0")).toDouble();
        options.sheetOffsetX = qEnvironmentVariable("TRUMPET_EXPORT_SHEET_OFFSET_X",
                                                      QStringLiteral("0")).toFloat();
        options.sheetOffsetY = qEnvironmentVariable("TRUMPET_EXPORT_SHEET_OFFSET_Y",
                                                      QStringLiteral("0")).toFloat();
        options.multiInstrument =
            settings.value(QStringLiteral("midi/multiInstrument"), false).toBool();
        options.trumpetPreset =
            settings.value(QStringLiteral("midi/trumpetPreset"), 0).toInt();
        const QStringList savedInstruments =
            settings.value(QStringLiteral("midi/trackInstruments")).toStringList();
        for (const QString &entry : savedInstruments) {
            const QStringList parts = entry.split(QLatin1Char(':'));
            if (parts.size() == 2)
                options.trackInstruments.insert(parts[0].toInt(), parts[1].toInt());
        }
        options.fingerings = defaultFingerings();
        std::atomic<bool> cancelled{false};
        QString error;
        VideoExporter exporter;
        const bool ok = exporter.render(options, &cancelled, &error);
        qInfo() << (ok ? "EXPORT OK" : qPrintable("EXPORT FAILED: " + error));
        return ok ? 0 : 1;
    }

    QApplication app(argc, argv);
    QApplication::setWindowIcon(QIcon(AppPaths::asset("trumpet_studio_icon.jpg")));
    Fluent::install(&app, true);
    Fluent::setAccent(QColor(0x8A, 0x8A, 0x8A));

    Fluent::Palette &p = Fluent::pal();
    p.window = QColor(0x1E, 0x1E, 0x1E);
    p.windowAlt = QColor(0x25, 0x25, 0x25);
    p.card = QColor(0x2A, 0x2A, 0x2A);
    p.cardSoft = QColor(0x24, 0x24, 0x24);
    p.stroke = QColor(0x3C, 0x3C, 0x3C);
    p.strokeSoft = QColor(0x32, 0x32, 0x32);
    p.text = QColor(0xED, 0xED, 0xED);
    p.textDim = QColor(0xB4, 0xB4, 0xB4);
    p.textFaint = QColor(0x80, 0x80, 0x80);
    p.hover = QColor(255, 255, 255, 22);
    p.press = QColor(255, 255, 255, 34);
    Fluent::refresh();

    MainWindow window;
    window.show();
    window.raise();
    window.activateWindow();
    return app.exec();
}
