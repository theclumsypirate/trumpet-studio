#include "mainwindow.h"
#include "apppaths.h"
#include "pianokeyboard.h"
#include "settingsdialog.h"
#include "sheetmusiceditor.h"
#include "videoexport.h"
#include "trumpetpresets.h"

#include <QAbstractButton>
#include <QApplication>
// Forward declaration
#include <QColor>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QComboBox>
#include <QFrame>
#include <QFile>
#include <QDateTime>
#include <QDir>
#include <QDataStream>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QListWidgetItem>
#include <QLineEdit>
#include <QKeyEvent>
#include <QTextEdit>
#include <QAbstractSpinBox>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QThread>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

#ifndef ASSET_DIR
#define ASSET_DIR "."
#endif
#ifndef SF2_PATH
#define SF2_PATH ""
#endif

namespace {

bool plasmaSession()
{
    const QByteArray desktop = qgetenv("XDG_CURRENT_DESKTOP").toUpper();
    return desktop.contains("KDE") || !qgetenv("KDE_FULL_SESSION").isEmpty()
           || qgetenv("XDG_SESSION_DESKTOP").toUpper().startsWith("KDE");
}

QString kdialogTool()
{
    return QStandardPaths::findExecutable(QStringLiteral("kdialog"));
}

// Host desktop dialogs (kdialog, custom commands) must not inherit the
// AppImage's bundled libraries/plugins: kdialog would load a mismatched Qt and
// abort instead of showing a window. Strip AppDir paths from the child env.
QProcessEnvironment externalDialogEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString appDir = qEnvironmentVariable("APPDIR");
    if (appDir.isEmpty()) return env;

    auto stripAppDirEntries = [&](const QString &key) {
        if (!env.contains(key)) return;
        QStringList kept;
        const QStringList entries = env.value(key).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        for (const QString &entry : entries) {
            if (entry == appDir || entry.startsWith(appDir + QLatin1Char('/'))) continue;
            kept << entry;
        }
        if (kept.isEmpty()) env.remove(key);
        else env.insert(key, kept.join(QLatin1Char(':')));
    };
    stripAppDirEntries(QStringLiteral("LD_LIBRARY_PATH"));
    stripAppDirEntries(QStringLiteral("QT_PLUGIN_PATH"));
    stripAppDirEntries(QStringLiteral("QML2_IMPORT_PATH"));
    stripAppDirEntries(QStringLiteral("QML_IMPORT_PATH"));
    stripAppDirEntries(QStringLiteral("XDG_DATA_DIRS"));
    const QString platformPlugin = env.value(QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH"));
    if (platformPlugin == appDir || platformPlugin.startsWith(appDir + QLatin1Char('/')))
        env.remove(QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH"));
    return env;
}

QString shellQuote(const QString &text)
{
    QString quoted = text;
    quoted.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QString panelStyle()
{
    const Fluent::Palette &p = Fluent::pal();
    return QStringLiteral("QFrame{background:%1;border:1px solid %2;border-radius:8px;}")
        .arg(p.card.name(), p.stroke.name());
}

QString timeText(double seconds)
{
    const int whole = qMax(0, int(seconds));
    return QStringLiteral("%1:%2").arg(whole / 60)
        .arg(whole % 60, 2, 10, QLatin1Char('0'));
}

QString recordTimeText(qint64 milliseconds)
{
    const qint64 total = qMax<qint64>(0, milliseconds / 1000);
    return QStringLiteral("%1:%2")
        .arg(total / 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

const char *kNoteNames[12][2] = {
    {"Do", "C"},   {"Do#", "C#"}, {"Re", "D"},   {"Mib", "Eb"},
    {"Mi", "E"},   {"Fa", "F"},   {"Fa#", "F#"}, {"Sol", "G"},
    {"Sol#", "G#"}, {"La", "A"},   {"Sib", "Bb"}, {"Si", "B"},
};

} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_midi(&m_audio)
{
    setWindowTitle(QStringLiteral("Trumpet Studio"));
    resize(1040, 680);
    qApp->installEventFilter(this);
    m_fingerings = defaultFingerings();

    auto *root = new QWidget(this);
    root->setStyleSheet(QStringLiteral("QWidget{background:%1;}")
                            .arg(Fluent::pal().window.name()));
    setCentralWidget(root);
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(16, 14, 16, 16);
    layout->setSpacing(10);

    auto *top = new QWidget(root);
    m_topBar = top;
    auto *topLayout = new QHBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    // Sound picker at the far top-left: choose one of the bundled trumpets.
    m_soundCombo = new QComboBox(top);
    m_soundCombo->setToolTip(QStringLiteral("Select the trumpet sound"));
    for (const TrumpetPresets::Preset &preset : TrumpetPresets::all())
        m_soundCombo->addItem(preset.name, preset.program);
    connect(m_soundCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index < 0 || !m_soundCombo) return;
                setTrumpetPreset(m_soundCombo->itemData(index).toInt());
                // Quick picker applies to every track when per-track presets are on.
                if (m_multiInstrument) {
                    for (auto it = m_trackInstruments.begin();
                         it != m_trackInstruments.end(); ++it)
                        it.value() = m_trumpetPreset;
                    m_midi.setTrackInstruments(m_trackInstruments);
                    QStringList entries;
                    for (auto it = m_trackInstruments.constBegin();
                         it != m_trackInstruments.constEnd(); ++it)
                        entries << QStringLiteral("%1:%2").arg(it.key()).arg(it.value());
                    QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
                        .setValue(QStringLiteral("midi/trackInstruments"), entries);
                }
            });
    topLayout->addWidget(m_soundCombo);
    topLayout->addStretch();
    // Recordings dropdown at the top (above everything).
    m_recordingsCombo = new QComboBox(top);
    m_recordingsCombo->setToolTip(QStringLiteral("Select a recorded take"));
    if (m_recordings.isEmpty()) {
        m_recordingsCombo->addItem(QStringLiteral("Not yet recordings"), QVariant());
    } else {
        for (const QString &p : m_recordings)
            m_recordingsCombo->addItem(QFileInfo(p).fileName(), p);
    }
    m_midiButton = new Fluent::PushButton(QStringLiteral("MIDI"),
                                          Fluent::PushButton::Subtle, top);
    m_midiButton->setCompact(true);
    m_midiButton->setFocusPolicy(Qt::NoFocus);
    connect(m_midiButton, &QAbstractButton::clicked, this, &MainWindow::openMidi);
    auto *settings = new Fluent::PushButton(QStringLiteral("Settings"),
                                            Fluent::PushButton::Subtle, top);
    settings->setCompact(true);
    settings->setFocusPolicy(Qt::NoFocus);
    connect(settings, &QAbstractButton::clicked, this, &MainWindow::openSettings);
    auto *exportButton = new Fluent::PushButton(QStringLiteral("Export video"),
                                                Fluent::PushButton::Subtle, top);
    exportButton->setCompact(true);
    exportButton->setFocusPolicy(Qt::NoFocus);
    exportButton->setToolTip(QStringLiteral("Render the loaded MIDI to a video (Ctrl+E)"));
    connect(exportButton, &QAbstractButton::clicked, this, &MainWindow::exportVideo);
    topLayout->addWidget(m_midiButton);
    topLayout->addWidget(m_recordingsCombo);
    topLayout->addWidget(settings);
    topLayout->addWidget(exportButton);
    layout->addWidget(top);

    auto *content = new QWidget(root);
    auto *contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(10);
    layout->addWidget(content, 1);

    auto *viewer = new QFrame(content);
    m_viewerFrame = viewer;
    viewer->setStyleSheet(panelStyle());
    auto *viewerLayout = new QVBoxLayout(viewer);
    viewerLayout->setContentsMargins(10, 10, 10, 10);
    m_view = new GlView(viewer);
    m_view->setMinimumHeight(300);
    connect(m_view, &GlView::arrangeSheetRequested, this, &MainWindow::arrangeSheetMusic);
    connect(m_view, &GlView::fullScreenRequested, this, &MainWindow::toggleFullScreen);
    viewerLayout->addWidget(m_view, 1);

    m_transport = new QWidget(viewer);
    auto *transportLayout = new QHBoxLayout(m_transport);
    transportLayout->setContentsMargins(4, 8, 4, 0);
    transportLayout->setSpacing(10);
    m_playButton = new QPushButton(QStringLiteral("▶"), m_transport);
    m_playButton->setFixedSize(32, 32);
    m_playButton->setFocusPolicy(Qt::NoFocus);
    m_playButton->setToolTip(QStringLiteral("Play / Pause (Space)"));
    connect(m_playButton, &QPushButton::clicked, this, &MainWindow::togglePlay);
    m_playhead = new Fluent::Playhead(m_transport);
    connect(m_playhead, &Fluent::Playhead::seeking, this, &MainWindow::seekMidi);
    connect(m_playhead, &Fluent::Playhead::seekReleased, this, &MainWindow::seekMidi);
    m_time = new QLabel(QStringLiteral("0:00 / 0:00"), m_transport);
    m_time->setObjectName("sub");
    transportLayout->addWidget(m_playButton, 0, Qt::AlignVCenter);
    transportLayout->addWidget(m_playhead, 1);
    transportLayout->addWidget(m_time, 0, Qt::AlignVCenter);
    viewerLayout->addWidget(m_transport);
    m_transport->hide();
    // Record button at the bottom right of the main viewer.
    auto *viewerStatus = new QWidget(viewer);
    auto *viewerStatusLayout = new QHBoxLayout(viewerStatus);
    viewerStatusLayout->setContentsMargins(4, 4, 4, 4);
    viewerStatusLayout->addStretch();
    m_recordButton = new Fluent::PushButton(QStringLiteral("Record"), Fluent::PushButton::Subtle, viewerStatus);
    m_recordButton->setFixedWidth(128);
    m_recordButton->setToolTip(QStringLiteral("Toggle recording of piano key presses"));
    connect(m_recordButton, &QAbstractButton::clicked, this, &MainWindow::toggleRecording);
    viewerStatusLayout->addWidget(m_recordButton);
    viewerLayout->addWidget(viewerStatus);
    contentLayout->addWidget(viewer, 1);

    // Recording status: the button pulses red every 500 ms and its label
    // counts elapsed time once per second.
    m_recordPulseTimer = new QTimer(this);
    m_recordPulseTimer->setInterval(500);
    connect(m_recordPulseTimer, &QTimer::timeout, this, [this]() {
        m_recordPulseState = !m_recordPulseState;
        if (m_recordButton) m_recordButton->setAlert(m_recordPulseState);
    });
    m_recordElapsedTimer = new QTimer(this);
    m_recordElapsedTimer->setInterval(1000);
    connect(m_recordElapsedTimer, &QTimer::timeout, this, [this]() {
        if (!m_recording || !m_recordButton) return;
        m_recordButton->setText(QStringLiteral("Stop %1")
                                    .arg(recordTimeText(m_recordTimer.elapsed())));
    });

    auto *pianoPanel = new QFrame(root);
    m_pianoPanel = pianoPanel;
    pianoPanel->setStyleSheet(panelStyle());
    auto *pianoLayout = new QVBoxLayout(pianoPanel);
    pianoLayout->setContentsMargins(10, 8, 10, 8);
    m_piano = new PianoKeyboard(pianoPanel);
    m_piano->setMinimumHeight(130);
    m_piano->setMaximumHeight(170);
    pianoLayout->addWidget(m_piano);
    layout->addWidget(pianoPanel, 0);
    connect(m_piano, &PianoKeyboard::keyPressed, this, &MainWindow::selectNote);
    connect(m_piano, &PianoKeyboard::notePressed, this, [this](int midi) {
        // Lower-octave keys (without a dedicated fingering) still sound.
        // Apply valves from the closest matching fingering by pitch class.
        int match = -1;
        for (size_t i = 0; i < m_fingerings.size(); ++i) {
            if (m_fingerings[i].midi == midi) { match = int(i); break; }
            if (match < 0 && (m_fingerings[i].midi % 12 + 12) % 12 == (midi % 12 + 12) % 12)
                match = int(i);
        }
        if (match >= 0) {
            applyValves(m_fingerings[size_t(match)]);
            if (m_piano) m_piano->setActiveRow(match);
        }
        if (m_recording) {
            const int now = int(m_recordTimer.elapsed());
            // A new key press while one is still held implicitly releases it.
            if (m_recordedHeldMidi >= 0)
                m_recordedEvents.push_back({m_recordedHeldMidi, now, false});
            m_recordedEvents.push_back({midi, now, true});
            m_recordedHeldMidi = midi;
        }
        m_audio.hold(midi);
    });
    connect(m_piano, &PianoKeyboard::keyReleased, this, [this]() {
        // Remember when the key is released so held notes keep their real
        // length in the saved recording and in exported videos.
        if (m_recording && m_recordedHeldMidi >= 0) {
            m_recordedEvents.push_back(
                {m_recordedHeldMidi, int(m_recordTimer.elapsed()), false});
            m_recordedHeldMidi = -1;
        }
        m_audio.stop();
    });
    applyNotation(m_international);
    refreshChart();

    connect(&m_midi, &MidiPlayer::notePlayed, this, &MainWindow::onMidiNote);
    connect(&m_midi, &MidiPlayer::positionChanged, this, &MainWindow::updateTime);
    connect(&m_midi, &MidiPlayer::finished, this, &MainWindow::midiFinished);

    m_audio.initialize(AppPaths::soundFont());
    m_view->load(AppPaths::asset("trumpet.glb"));
    // Default sheet before a MIDI is loaded: one simple Do-Re-Mi bar.
    m_sheetSong = SheetSong::defaultScale();
    m_view->setSheetSong(m_sheetSong);
    m_view->setNoteNotation(m_international);
    loadBackdrop();
    {
        QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
        m_multiInstrument = settings.value(QStringLiteral("midi/multiInstrument"), false).toBool();
        m_visualTrack = settings.value(QStringLiteral("midi/visualTrack"), -1).toInt();
        m_trumpetPreset = TrumpetPresets::normalize(
            settings.value(QStringLiteral("midi/trumpetPreset"), 0).toInt());
        const QStringList savedInstruments =
            settings.value(QStringLiteral("midi/trackInstruments")).toStringList();
        for (const QString &entry : savedInstruments) {
            const QStringList parts = entry.split(QLatin1Char(':'));
            if (parts.size() == 2) m_trackInstruments.insert(parts[0].toInt(), parts[1].toInt());
        }
        setTrumpetPreset(m_trumpetPreset);
        applyInstrumentSettings();
    }
    if (m_piano) m_piano->setActiveRow(0);
}

void MainWindow::applyNotation(bool international)
{
    m_international = international;
    for (Fingering &f : m_fingerings) {
        const int pitchClass = ((f.midi % 12) + 12) % 12;
        const int octave = f.midi / 12 - 1;
        if (international)
            f.name = QString::fromLatin1(kNoteNames[pitchClass][1]) + QString::number(octave);
        else
            f.name = QString::fromLatin1(kNoteNames[pitchClass][0]);
    }
    m_view->setNoteNotation(international);
}

void MainWindow::refreshChart()
{
    std::sort(m_fingerings.begin(), m_fingerings.end(),
              [](const Fingering &a, const Fingering &b) { return a.midi < b.midi; });
    if (m_piano) m_piano->setFingerings(m_fingerings);
}

void MainWindow::applyValves(const Fingering &fingering)
{
    const int valves[3] = {fingering.valves[0], fingering.valves[1], fingering.valves[2]};
    m_view->setValves(valves);
}

void MainWindow::selectNote(int row)
{
    if (row < 0 || row >= int(m_fingerings.size())) return;
    if (m_recording) m_recordedNotes.push_back(m_fingerings[size_t(row)].midi);
    applyValves(m_fingerings[size_t(row)]);
    if (m_piano) m_piano->setActiveRow(row);
}

void MainWindow::onMidiNote(int midiNote)
{
    const int pitchClass = midiNote % 12;
    int match = -1;
    for (size_t i = 0; i < m_fingerings.size(); ++i) {
        if (m_fingerings[i].midi == midiNote) {
            match = int(i);
            break;
        }
        if (match < 0 && m_fingerings[i].midi % 12 == pitchClass) match = int(i);
    }
    if (match < 0) return;
    applyValves(m_fingerings[size_t(match)]);
    if (m_piano) m_piano->setActiveRow(match);
}

bool MainWindow::useDesktopDialog() const
{
    QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
    QString selected = settings.value(QStringLiteral("dialogs/tool"), QStringLiteral("auto")).toString();
    // Self-heal a stale "kdialog" selection on machines without kdialog, so
    // picking a MIDI file always opens a dialog instead of doing nothing.
    if ((selected == QStringLiteral("kdialog") || selected == QStringLiteral("auto"))
        && kdialogTool().isEmpty()) {
        selected = QStringLiteral("builtin");
        settings.setValue(QStringLiteral("dialogs/tool"), selected);
    }
    if (selected == QStringLiteral("builtin")) return false;
    if (selected == QStringLiteral("custom")) return !dialogCommand().isEmpty();
    return selected == QStringLiteral("kdialog") || plasmaSession();
}

QString MainWindow::dialogCommand() const
{
    return QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
        .value(QStringLiteral("dialogs/custom")).toString().trimmed();
}

QString MainWindow::desktopDialog(bool save, const QString &title, const QString &start,
                                  const QString &patterns, bool *handled)
{
    *handled = false;
    const QString folder = start.isEmpty() ? QDir::homePath() : start;
    const QString selected = QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
                                 .value(QStringLiteral("dialogs/tool"), QStringLiteral("auto")).toString();
    QString program;
    QStringList args;
    if (selected == QStringLiteral("custom")) {
        QString command = dialogCommand();
        if (command.isEmpty()) return QString();
        command.replace(QStringLiteral("{title}"), shellQuote(title));
        command.replace(QStringLiteral("{mode}"), save ? QStringLiteral("save") : QStringLiteral("open"));
        command.replace(QStringLiteral("{dir}"), shellQuote(QFileInfo(folder).absolutePath()));
        command.replace(QStringLiteral("{name}"), shellQuote(QFileInfo(folder).fileName()));
        command.replace(QStringLiteral("{file}"), shellQuote(folder));
        command.replace(QStringLiteral("{filter}"), shellQuote(patterns));
        program = QStringLiteral("/bin/sh");
        args << QStringLiteral("-c") << command;
    } else {
        program = kdialogTool();
        if (program.isEmpty()) {
            // kdialog selected but not installed: fall back to the built-in
            // dialog rather than opening nothing at all.
            *handled = false;
            return QString();
        }
        args << QStringLiteral("--title") << title
             << (save ? QStringLiteral("--getsavefilename") : QStringLiteral("--getopenfilename"))
             << folder << patterns;
    }
    QProcess p;
    p.setProcessEnvironment(externalDialogEnvironment());
    QEventLoop loop;
    QObject::connect(&p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     &loop, &QEventLoop::quit);
    p.start(program, args);
    if (!p.waitForStarted(3000)) return QString();
    *handled = true;
    loop.exec();
    // A crashed or missing kdialog did not show anything; let the caller fall
    // back to the built-in Qt dialog instead of silently returning nothing.
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() == 127) {
        *handled = false;
        return QString();
    }
    if (p.exitCode() != 0) return QString();
    const QStringList lines = QString::fromLocal8Bit(p.readAllStandardOutput())
                                  .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString picked = line.trimmed();
        if (picked.isEmpty()) continue;
        if (save || QFileInfo::exists(picked)) return picked;
    }
    return QString();
}

QString MainWindow::openFileDialog(const QString &title, const QString &start,
                                   const QString &filter, const QString &patterns)
{
    if (useDesktopDialog()) {
        bool handled = false;
        const QString picked = desktopDialog(false, title, start, patterns, &handled);
        if (handled) return picked;
    }
    return QFileDialog::getOpenFileName(this, title, start, filter, nullptr,
                                        QFileDialog::DontUseNativeDialog);
}

QString MainWindow::saveFileDialog(const QString &title, const QString &start,
                                   const QString &filter, const QString &patterns)
{
    if (useDesktopDialog()) {
        bool handled = false;
        const QString picked = desktopDialog(true, title, start, patterns, &handled);
        if (handled) return picked;
    }
    return QFileDialog::getSaveFileName(this, title, start, filter, nullptr,
                                        QFileDialog::DontUseNativeDialog);
}

void MainWindow::openMidi()
{
    if (m_midi.isPlaying()) {
        m_midi.stop();
        return;
    }
    const QString lastDir = QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
                                .value(QStringLiteral("paths/midi")).toString();
    const QString file = openFileDialog(
        QStringLiteral("Open MIDI"),
        lastDir.isEmpty() ? AppPaths::assetDir() : lastDir,
        QStringLiteral("MIDI files (*.mid *.midi)"),
        QStringLiteral("*.mid *.midi|MIDI files"));
    if (file.isEmpty()) return;
    QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
        .setValue(QStringLiteral("paths/midi"), QFileInfo(file).absolutePath());
    loadMidiFile(file, true);
}

bool MainWindow::loadMidiFile(const QString &file, bool autoplay)
{
    if (file.isEmpty() || !m_midi.load(file)) return false;
    m_sheetSong = SheetSong::fromMidiFile(file);
    m_view->setSheetSong(m_sheetSong);
    m_view->setSheetTime(0.0);

    // Default the trumpet track to the one carrying the melody (most notes),
    // so a multi-track file immediately sounds right without extra setup.
    const QVector<MidiPlayer::TrackInfo> tracks = m_midi.tracks();
    int best = -1;
    int bestCount = 0;
    for (const MidiPlayer::TrackInfo &track : tracks) {
        if (track.noteCount > bestCount) { bestCount = track.noteCount; best = track.index; }
    }
    if (best >= 0) {
        m_visualTrack = best;
        m_midi.setVisualTrack(best);
        QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
            .setValue(QStringLiteral("midi/visualTrack"), best);
    }

    m_playhead->setDuration(m_midi.duration());
    m_playhead->setPosition(0.0);
    m_time->setText(QStringLiteral("0:00 / %1").arg(timeText(m_midi.duration())));
    m_transport->show();
    if (autoplay) {
        m_midiButton->setText(QStringLiteral("Stop"));
        m_playButton->setText(QStringLiteral("❚❚"));
        m_midi.start();
    } else {
        m_midiButton->setText(QStringLiteral("MIDI"));
        m_playButton->setText(QStringLiteral("▶"));
    }
    return true;
}

void MainWindow::toggleRecording()
{
    m_recording = !m_recording;
    // Do not mute audio - user should hear trumpet while recording
    if (m_recording) {
        m_recordedNotes.clear();
        m_recordedEvents.clear();
        m_recordedHeldMidi = -1;
        m_recordTimer.start();
        m_recordPulseState = false;
        if (m_recordButton) {
            m_recordButton->setText(QStringLiteral("Stop 00:00"));
            m_recordButton->setAlert(false);
        }
        if (m_recordPulseTimer) m_recordPulseTimer->start();
        if (m_recordElapsedTimer) m_recordElapsedTimer->start();
    } else {
        if (m_recordPulseTimer) m_recordPulseTimer->stop();
        if (m_recordElapsedTimer) m_recordElapsedTimer->stop();
        m_recordPulseState = false;
        if (m_recordButton) {
            m_recordButton->setAlert(false);
            m_recordButton->setText(QStringLiteral("Record"));
        }
        // Close a note that is still held when recording stops.
        if (m_recordedHeldMidi >= 0) {
            m_recordedEvents.push_back(
                {m_recordedHeldMidi, int(m_recordTimer.elapsed()), false});
            m_recordedHeldMidi = -1;
        }
        saveRecording();
    }
}


void MainWindow::togglePlay()
{
    if (m_midi.isPlaying()) {
        m_midi.stop();
        m_playButton->setText(QStringLiteral("▶"));
    } else {
        if (!m_midi.path().isEmpty()) {
            m_midi.start();
            m_playButton->setText(QStringLiteral("❚❚"));
        }
    }
}

void MainWindow::midiFinished()
{
    m_midiButton->setText(QStringLiteral("MIDI"));
    m_playButton->setText(QStringLiteral("▶"));
    m_playhead->setPosition(m_midi.duration());
}

void MainWindow::updateTime(double seconds)
{
    m_view->setSheetTime(seconds);
    m_playhead->setPosition(seconds);
    m_time->setText(QStringLiteral("%1 / %2")
                        .arg(timeText(seconds), timeText(m_midi.duration())));
}

void MainWindow::seekMidi(double seconds)
{
    m_midi.seek(seconds);
}

void MainWindow::arrangeSheetMusic()
{
    SheetMusicEditor editor(m_sheetSong, m_sheetOffsetX, m_sheetOffsetY,
                            m_sheetZoom, m_sheetTheme, m_international,
                            SheetOverlay(m_sheetOverlay), this,
                            m_view->backdropImage(), m_view->backdropZoom(),
                            m_view->backdropCenter(), m_sheetNameStyle,
                            m_modelOffsetX, m_modelOffsetY, m_showNoteNames);
    if (editor.exec() != QDialog::Accepted) return;
    m_sheetOffsetX = editor.offsetX();
    m_sheetOffsetY = editor.offsetY();
    m_sheetZoom = editor.zoom();
    m_sheetTheme = editor.theme();
    m_modelOffsetX = editor.modelOffsetX();
    m_modelOffsetY = editor.modelOffsetY();
    m_showNoteNames = editor.showNoteNames();
    QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
    settings.setValue(QStringLiteral("stage/sheetOffsetX"), m_sheetOffsetX);
    settings.setValue(QStringLiteral("stage/sheetOffsetY"), m_sheetOffsetY);
    settings.setValue(QStringLiteral("stage/sheetZoom"), m_sheetZoom);
    settings.setValue(QStringLiteral("stage/sheetTheme"), m_sheetTheme);
    settings.setValue(QStringLiteral("stage/modelOffsetX"), m_modelOffsetX);
    settings.setValue(QStringLiteral("stage/modelOffsetY"), m_modelOffsetY);
    settings.setValue(QStringLiteral("stage/showNoteNames"), m_showNoteNames);
    m_view->setSheetTheme(m_sheetTheme);
    m_view->setSheetOffset(m_sheetOffsetX, m_sheetOffsetY);
    m_view->setSheetZoom(m_sheetZoom);
    m_view->setModelOffset(m_modelOffsetX, m_modelOffsetY);
    m_view->setSheetNoteNamesVisible(m_showNoteNames);
}

void MainWindow::openSettings()
{
    QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
    SettingsDialog dialog(m_fingerings, this, m_brightness, m_international,
                          settings.value(QStringLiteral("stage/backdrop")).toString(),
                          settings.value(QStringLiteral("stage/backdropZoom"), 1.0).toFloat(),
                          QPointF(settings.value(QStringLiteral("stage/backdropX"), 0.5).toDouble(),
                                  settings.value(QStringLiteral("stage/backdropY"), 0.5).toDouble()),
                          m_midi.tracks(), m_visualTrack, m_multiInstrument,
                          m_trumpetPreset, m_trackInstruments, m_sheetMusic,
                          m_sheetOffsetX, m_sheetOffsetY, m_sheetZoom,
                          m_sheetTheme, m_sheetSong, m_sheetOverlay,
                          m_buttonMaterial, m_sheetNameStyle, m_gloss);

    auto apply = [&]() {
        m_brightness = dialog.brightness();
        m_view->setBrightness(m_brightness);
        m_gloss = dialog.gloss();
        m_view->setGloss(m_gloss);
        settings.setValue(QStringLiteral("look/gloss"), m_gloss);
        m_buttonMaterial = dialog.buttonMaterial();
        m_view->setButtonMaterial(m_buttonMaterial);
        settings.setValue(QStringLiteral("look/buttonMaterial"), m_buttonMaterial);
        m_fingerings = dialog.fingerings();
        applyNotation(dialog.useInternational());
        refreshChart();

        // Instrument / MIDI track choices.
        m_multiInstrument = dialog.multiInstrument();
        m_visualTrack = dialog.visualTrack();
        m_trackInstruments = dialog.trackInstruments();
        setTrumpetPreset(dialog.trumpetPreset());
        applyInstrumentSettings();
        settings.setValue(QStringLiteral("midi/multiInstrument"), m_multiInstrument);
        settings.setValue(QStringLiteral("midi/visualTrack"), m_visualTrack);
        QStringList instrumentEntries;
        for (auto it = m_trackInstruments.constBegin(); it != m_trackInstruments.constEnd(); ++it)
            instrumentEntries << QStringLiteral("%1:%2").arg(it.key()).arg(it.value());
        settings.setValue(QStringLiteral("midi/trackInstruments"), instrumentEntries);

        // Sheet music background replaces the chosen photo while enabled.
        m_sheetMusic = dialog.sheetMusic();
        m_sheetOffsetX = dialog.sheetOffsetX();
        m_sheetOffsetY = dialog.sheetOffsetY();
        m_sheetZoom = dialog.sheetZoom();
        m_sheetTheme = dialog.sheetTheme();
        m_sheetOverlay = dialog.sheetOverlay();
        m_sheetNameStyle = dialog.sheetNameStyle();
        settings.setValue(QStringLiteral("stage/sheetMusic"), m_sheetMusic);
        settings.setValue(QStringLiteral("stage/sheetOffsetX"), m_sheetOffsetX);
        settings.setValue(QStringLiteral("stage/sheetOffsetY"), m_sheetOffsetY);
        settings.setValue(QStringLiteral("stage/sheetZoom"), m_sheetZoom);
        settings.setValue(QStringLiteral("stage/sheetTheme"), m_sheetTheme);
        settings.setValue(QStringLiteral("stage/sheetOverlay"), m_sheetOverlay);
        settings.setValue(QStringLiteral("stage/sheetNameStyle"), m_sheetNameStyle);
        m_view->setSheetTheme(m_sheetTheme);
        m_view->setSheetOffset(m_sheetOffsetX, m_sheetOffsetY);
        m_view->setSheetZoom(m_sheetZoom);
        m_view->setSheetOverlay(SheetOverlay(m_sheetOverlay));
        m_view->setSheetNameStyle(m_sheetNameStyle);
        m_view->setSheetMusicEnabled(m_sheetMusic);

        const QString path = dialog.backdropPath();
        const float zoom = dialog.backdropZoom();
        const QPointF center = dialog.backdropCenter();
        if (path.isEmpty()) {
            // Fall back to the default painting.jpg instead of clearing the backdrop
            QString newPath = AppPaths::asset("painting.jpg");
            const QImage fallback(newPath);
            if (!fallback.isNull()) {
                settings.setValue(QStringLiteral("stage/backdrop"), newPath);
                settings.setValue(QStringLiteral("stage/backdropZoom"), zoom > 0.0f ? zoom : 1.0f);
                settings.setValue(QStringLiteral("stage/backdropX"), center.x());
                settings.setValue(QStringLiteral("stage/backdropY"), center.y());
                m_view->setBackdrop(fallback, zoom > 0.0f ? zoom : 1.0f, center);
            }
            return;
        }
        settings.setValue(QStringLiteral("stage/backdrop"), path);
        settings.setValue(QStringLiteral("stage/backdropZoom"), zoom);
        settings.setValue(QStringLiteral("stage/backdropX"), center.x());
        settings.setValue(QStringLiteral("stage/backdropY"), center.y());
        m_view->setBackdrop(QImage(path), zoom, center);
    };

    connect(&dialog, &SettingsDialog::changed, this, apply);
    dialog.exec();
    apply();
}

void MainWindow::loadBackdrop()
{
    QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
    m_sheetMusic = settings.value(QStringLiteral("stage/sheetMusic"), true).toBool();
    // Offsets are fractions of the view. Older builds could persist -1/-1
    // (or the even larger legacy defaults), which pushed the whole score
    // off-screen; treat those extreme values as the centered default.
    auto readSheetOffset = [&settings](const char *key) {
        const float value = settings.value(QString::fromLatin1(key), 0.0).toFloat();
        return (value > -0.9f && value < 0.9f) ? value : 0.0f;
    };
    m_sheetOffsetX = readSheetOffset("stage/sheetOffsetX");
    m_sheetOffsetY = readSheetOffset("stage/sheetOffsetY");
    settings.setValue(QStringLiteral("stage/sheetOffsetX"), m_sheetOffsetX);
    settings.setValue(QStringLiteral("stage/sheetOffsetY"), m_sheetOffsetY);
    m_sheetZoom = settings.value(QStringLiteral("stage/sheetZoom"), 1.41).toFloat();
    m_modelOffsetX = settings.value(QStringLiteral("stage/modelOffsetX"), 0.0).toFloat();
    m_modelOffsetY = settings.value(QStringLiteral("stage/modelOffsetY"), 0.0).toFloat();
    m_showNoteNames = settings.value(QStringLiteral("stage/showNoteNames"), true).toBool();
    m_sheetTheme = settings.value(QStringLiteral("stage/sheetTheme"),
                                  QStringLiteral("royal-purple")).toString();
    m_sheetOverlay = settings.value(QStringLiteral("stage/sheetOverlay"), 1).toInt();
    m_sheetNameStyle = settings.value(QStringLiteral("stage/sheetNameStyle"), 0).toInt();
    m_buttonMaterial = settings.value(QStringLiteral("look/buttonMaterial"), 1).toInt();
    m_gloss = qBound(0.0f,
                     settings.value(QStringLiteral("look/gloss"), 0.65).toFloat(), 1.0f);
    m_view->setButtonMaterial(m_buttonMaterial);
    m_view->setGloss(m_gloss);
    m_view->setSheetNameStyle(m_sheetNameStyle);
    m_view->setSheetTheme(m_sheetTheme);
    m_view->setSheetOffset(m_sheetOffsetX, m_sheetOffsetY);
    m_view->setSheetZoom(m_sheetZoom);
    m_view->setModelOffset(m_modelOffsetX, m_modelOffsetY);
    m_view->setSheetNoteNamesVisible(m_showNoteNames);
    m_view->setSheetOverlay(SheetOverlay(m_sheetOverlay));
    m_view->setSheetMusicEnabled(m_sheetMusic);
    QString path = settings.value(QStringLiteral("stage/backdrop")).toString();
    if (path.isEmpty()) path = AppPaths::asset("painting.jpg");
    const QImage photo(path);
    if (photo.isNull()) return;
    m_view->setBackdrop(photo,
                        settings.value(QStringLiteral("stage/backdropZoom"), 1.0).toFloat(),
                        QPointF(settings.value(QStringLiteral("stage/backdropX"), 0.5).toDouble(),
                                settings.value(QStringLiteral("stage/backdropY"), 0.5).toDouble()));
}

void MainWindow::setTrumpetPreset(int preset)
{
    m_trumpetPreset = TrumpetPresets::normalize(preset);
    if (m_soundCombo) {
        const QSignalBlocker blocker(m_soundCombo);
        const int pos = m_soundCombo->findData(m_trumpetPreset);
        if (pos >= 0) m_soundCombo->setCurrentIndex(pos);
    }
    m_audio.setTrumpetPreset(m_trumpetPreset);
    m_midi.setTrumpetPreset(m_trumpetPreset);
    QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
        .setValue(QStringLiteral("midi/trumpetPreset"), m_trumpetPreset);
}

void MainWindow::applyInstrumentSettings()
{
    m_midi.setMultiInstrument(m_multiInstrument);
    m_midi.setVisualTrack(m_visualTrack);
    m_midi.setTrackInstruments(m_trackInstruments);
    m_audio.setMultiInstrument(m_multiInstrument);
}

void MainWindow::exportVideo()
{
    // A selected recording takes precedence over the loaded MIDI file.
    const QString selectedRecording = m_recordingsCombo
        ? m_recordingsCombo->currentData().toString()
        : QString();
    const QString exportPath = selectedRecording.isEmpty() ? m_midi.path()
                                                           : selectedRecording;
    if (exportPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Export video"),
                                 QStringLiteral("Load a MIDI file or select a recording first."));
        return;
    }

    // Choose the output resolution before anything is rendered. The dialog is
    // cancellable, and so is the render itself.
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Export video"));
    dialog.setStyleSheet(QStringLiteral(
        "QDialog,QWidget{background:#242424;color:#EDEDED;}"
        "QLabel{color:#EDEDED;}"
        "QComboBox{background:#2E2E2E;color:#EDEDED;border:1px solid #444444;padding:6px;}"
        "QPushButton{background:#3A3A3A;color:#EDEDED;border:1px solid #555555;"
        "padding:8px 18px;border-radius:4px;}"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("Render the loaded MIDI to an MP4 video."), &dialog));
    layout->addWidget(new QLabel(QStringLiteral("Resolution"), &dialog));
    auto *resolution = new QComboBox(&dialog);
    resolution->addItem(QStringLiteral("1280 x 720 (16:9)"), QSize(1280, 720));
    resolution->addItem(QStringLiteral("1920 x 1080 (16:9)"), QSize(1920, 1080));
    resolution->addItem(QStringLiteral("2560 x 1080 (21:9 ultrawide)"), QSize(2560, 1080));
    resolution->addItem(QStringLiteral("3440 x 1440 (21:9 ultrawide)"), QSize(3440, 1440));
    resolution->addItem(QStringLiteral("960 x 540 (16:9)"), QSize(960, 540));
    resolution->addItem(QStringLiteral("854 x 480 (16:9)"), QSize(854, 480));
    // Default to ultrawide so the exported stage is wider than 16:9.
    resolution->setCurrentIndex(2);
    layout->addWidget(resolution);
    layout->addWidget(new QLabel(QStringLiteral("Frame rate"), &dialog));
    auto *frameRate = new QComboBox(&dialog);
    frameRate->addItem(QStringLiteral("30 fps (smooth, default)"), 30);
    frameRate->addItem(QStringLiteral("60 fps (very smooth)"), 60);
    frameRate->addItem(QStringLiteral("24 fps (cinematic)"), 24);
    layout->addWidget(frameRate);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), &dialog);
    auto *exportButton = new QPushButton(QStringLiteral("Export"), &dialog);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(exportButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(exportButton);
    layout->addLayout(buttons);
    if (dialog.exec() != QDialog::Accepted) return;

    const QSize size = resolution->currentData().toSize();
    const QString suggested = QFileInfo(exportPath).completeBaseName()
                              + QStringLiteral(".mp4");
    const QString out = saveFileDialog(
        QStringLiteral("Export video"), suggested,
        QStringLiteral("MP4 video (*.mp4);;WebM video (*.webm)"),
        QStringLiteral("*.mp4 *.webm|Video"));
    if (out.isEmpty()) return;

    VideoExporter::Options options;
    options.modelPath = AppPaths::asset("trumpet.glb");
    options.midiPath = exportPath;
    options.outputPath = out;
    options.soundFont = AppPaths::soundFont();
    options.width = size.width();
    options.height = size.height();
    options.fps = qBound(1, frameRate->currentData().toInt(), 120);
    options.brightness = m_view->brightness();
    options.gloss = m_view->gloss();
    options.buttonMaterial = m_view->buttonMaterial();
    // Take the stage straight from the live view so the exported video keeps
    // the background, its crop/zoom and the camera exactly as displayed.
    options.backdrop = m_view->backdropImage();
    options.backdropZoom = m_view->backdropZoom();
    options.backdropCenter = m_view->backdropCenter();
    options.sheetMusic = m_view->sheetMusicEnabled();
    options.sheetOverlay = int(m_view->sheetOverlay());
    options.sheetNameStyle = m_view->sheetNameStyle();
    options.sheetTheme = m_view->sheetTheme();
    options.sheetOffsetX = m_view->sheetOffsetX();
    options.sheetOffsetY = m_view->sheetOffsetY();
    options.sheetZoom = m_view->sheetZoom();
    options.multiInstrument = m_multiInstrument;
    options.trumpetPreset = m_trumpetPreset;
    options.visualTrack = m_visualTrack;
    options.trackInstruments = m_trackInstruments;
    options.fingerings = m_fingerings;
    // Export exactly the angle/zoom the user is looking at in the window.
    options.yaw = m_view->yaw();
    options.pitch = m_view->pitch();
    options.distance = m_view->distance();
    options.radius = m_view->radius();
    options.modelOffsetX = m_view->modelOffsetX();
    options.modelOffsetY = m_view->modelOffsetY();
    options.international = m_international;
    options.showNoteNames = m_view->sheetNoteNamesVisible();

    std::atomic<bool> cancelled{false};
    std::atomic<int> renderProgress{0};
    options.progress = &renderProgress;
    QProgressDialog progress(QStringLiteral("Rendering video..."),
                             QStringLiteral("Cancel"), 0, 100, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setCancelButtonText(QStringLiteral("Cancel"));
    progress.setMinimumDuration(0);
    progress.setValue(0);
    connect(&progress, &QProgressDialog::canceled, this, [&cancelled]() {
        cancelled = true;
    });

    // Render in a worker thread; use a short wait so the UI stays responsive
    // without a tight busy loop. Progress comes from the exporter itself.
    QString error;
    bool ok = false;
    QThread *worker = QThread::create([&]() {
        VideoExporter exporter;
        ok = exporter.render(options, &cancelled, &error);
    });
    worker->start();
    while (!worker->isFinished()) {
        QApplication::processEvents();
        worker->wait(20);
        progress.setValue(qMin(99, renderProgress.load()));
    }
    worker->wait();
    delete worker;

    progress.setValue(100);
    if (!ok) {
        QFile::remove(out);
        if (!cancelled)
            QMessageBox::warning(this, QStringLiteral("Export video"),
                                 QStringLiteral("Export failed: %1").arg(error));
    }
}

void MainWindow::toggleFullScreen()
{
    // Fullscreen only the trumpet viewer by hiding the rest of the UI and
    // expanding the main window. Reparenting the QOpenGLWidget into a separate
    // top-level window destroys its GL context and crashes on the next bind.
    m_viewerFullscreen = !m_viewerFullscreen;
    if (m_viewerFullscreen) {
        if (m_topBar) m_topBar->hide();
        if (m_pianoPanel) m_pianoPanel->hide();
        showFullScreen();
    } else {
        showNormal();
        if (m_topBar) m_topBar->show();
        if (m_pianoPanel) m_pianoPanel->show();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // Space must always mean play/pause in the main window. Without this a
    // focused push button (MIDI / Settings / Export, or the Settings button
    // regaining focus after its dialog closes) treats Space as a click and
    // re-opens Settings. Dialogs and text fields keep their normal Space.
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
        // While the viewer is fullscreen its own top-level window has focus,
        // so handle Escape/F11 here (qApp forwards every event to this filter).
        if (m_viewerFullscreen && event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape || key->key() == Qt::Key_F11) {
                toggleFullScreen();
                key->accept();
                return true;
            }
        }
        // Decide by the focus widget's window, not by the active window:
        // after a dialog closes the active window may still be the dialog
        // window, while a push button in the main window has focus.
        QWidget *focus = QApplication::focusWidget();
        const bool mainWindowFocus = focus
            && (focus->window() == this
                || (m_viewerFullscreen && focus->window() == m_viewerFrame));
        if (focus && mainWindowFocus) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Space
                && !qobject_cast<QLineEdit *>(focus)
                && !qobject_cast<QTextEdit *>(focus)
                && !qobject_cast<QAbstractSpinBox *>(focus)) {
                if (event->type() == QEvent::ShortcutOverride) {
                    key->accept();
                    return true;
                }
                if (!key->isAutoRepeat()) togglePlay();
                key->accept();
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space) {
        if (!event->isAutoRepeat()) togglePlay();
        event->accept();
    } else if (event->key() == Qt::Key_F11) {
        toggleFullScreen();
        event->accept();
    } else if (event->key() == Qt::Key_Escape && (m_viewerFullscreen || isFullScreen())) {
        toggleFullScreen();
        event->accept();
    } else {
        QMainWindow::keyPressEvent(event);
    }
}

void MainWindow::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && QApplication::activeWindow() == this) {
        event->accept();
        return;
    }
    QMainWindow::keyReleaseEvent(event);
}


void MainWindow::saveRecording()
{
    if (m_recordedEvents.isEmpty()) return;
    QDir dir(QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (!dir.exists()) dir.mkpath(QStringLiteral("."));
    const QString path = dir.filePath(QStringLiteral("recording_%1.mid").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_hhmmss"))));
    // Build a minimal type-0 MIDI file. Note-on/note-off pairs keep the
    // durations captured while recording, so held notes stay held.
    struct Ev { int time; int status; int note; int vel; };
    QVector<Ev> events;
    // tempo: 120 bpm => 500000 us/qn; division 480
    QMap<int, int> openTicks;
    int lastTick = 0;
    auto addPair = [&](int startTick, int endTick, int midi) {
        if (endTick <= startTick) endTick = startTick + 1;
        events.push_back({startTick, 0x90, midi, 100});
        events.push_back({endTick, 0x80, midi, 0});
    };
    for (const RecordedEvent &e : m_recordedEvents) {
        const int t = qMax(0, e.timeMs) * 480 / 500;
        lastTick = qMax(lastTick, t);
        if (e.on) {
            const auto it = openTicks.constFind(e.midi);
            if (it != openTicks.constEnd()) {
                addPair(it.value(), t, e.midi);
                openTicks.remove(e.midi);
            }
            openTicks.insert(e.midi, t);
        } else {
            const auto it = openTicks.constFind(e.midi);
            if (it != openTicks.constEnd()) {
                addPair(it.value(), t, e.midi);
                openTicks.remove(e.midi);
            }
        }
    }
    for (auto it = openTicks.constBegin(); it != openTicks.constEnd(); ++it)
        addPair(it.value(), qMax(lastTick, it.value() + 1), it.key());
    std::sort(events.begin(), events.end(), [](const Ev &a, const Ev &b) {
        if (a.time != b.time) return a.time < b.time;
        // Note-offs first so a repeated note does not cut off its new attack.
        return a.status < b.status;
    });

    // Write file
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    QDataStream out(&f);
    out.setByteOrder(QDataStream::BigEndian);
    // Header chunk
    out.writeRawData("MThd", 4);
    quint32 hdrLen = 6; out << hdrLen;
    quint16 format = 0; out << format;
    quint16 ntracks = 1; out << ntracks;
    quint16 division = 480; out << division;

    // Build track data in a buffer
    QByteArray track;
    QDataStream ts(&track, QIODevice::WriteOnly);
    ts.setByteOrder(QDataStream::BigEndian);
    // Tempo meta event at time 0
    // delta 0, FF 51 03, tempo 500000
    ts << (quint8)0x00;
    // Tempo meta event: FF 51 03 07 A1 20 (500000 us per quarter = 120 bpm).
    { const unsigned char tempoMeta[3] = {0xFF, 0x51, 0x03};
      ts.writeRawData(reinterpret_cast<const char *>(tempoMeta), 3); }
    ts << (quint8)0x07; ts << (quint8)0xA1; ts << (quint8)0x20;

    int prevTime = 0;
    for (const Ev &e : events) {
        int delta = e.time - prevTime;
        if (delta < 0) delta = 0;
        // variable length encode delta
        auto writeVL = [&](int v) {
            if (v > 0x1FFFFF) { ts << (quint8)((v >> 21) | 0x80); }
            if (v > 0x3FFF) { ts << (quint8)(((v >> 14) & 0x7F) | 0x80); }
            if (v > 0x7F) { ts << (quint8)(((v >> 7) & 0x7F) | 0x80); }
            ts << (quint8)(v & 0x7F);
        };
        writeVL(delta);
        ts << (quint8)e.status;
        ts << (quint8)e.note;
        ts << (quint8)e.vel;
        prevTime = e.time;
    }
    // End of track
    ts << (quint8)0x00;
    { const unsigned char endOfTrack[3] = {0xFF, 0x2F, 0x00};
      ts.writeRawData(reinterpret_cast<const char *>(endOfTrack), 3); }

    out.writeRawData("MTrk", 4);
    quint32 trkLen = track.size(); out << trkLen;
    out.writeRawData(track.constData(), track.size());
    f.close();

    m_recordings.append(path);
    if (m_recordingsCombo) {
        if (m_recordingsCombo->count() == 1
            && !m_recordingsCombo->itemData(0).isValid()) {
            m_recordingsCombo->removeItem(0);
        }
        m_recordingsCombo->addItem(QFileInfo(path).fileName(), path);
        m_recordingsCombo->setCurrentIndex(m_recordingsCombo->count() - 1);
    }
}

