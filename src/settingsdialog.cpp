#include "settingsdialog.h"
#include "apppaths.h"
#include "backgroundeditor.h"
#include "trumpetpresets.h"
#include "sheetmusiceditor.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTableWidget>
#include <QtGlobal>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <cmath>

#ifndef ASSET_DIR
#define ASSET_DIR "."
#endif

namespace {

QString darkStyle()
{
    const QString checkIcon = AppPaths::asset("checkbox_check.png");
    return QStringLiteral(
        "QDialog, QWidget{background:#242424;color:#EDEDED;}"
        "QLabel{color:#B4B4B4;}"
        "QTableWidget{background:#2A2A2A;color:#EDEDED;gridline-color:#3C3C3C;"
        "border:1px solid #3C3C3C;}"
        "QHeaderView::section{background:#333333;color:#EDEDED;border:1px solid #444444;"
        "padding:6px;}"
        "QTableWidget::item{color:#EDEDED;}"
        "QTableWidget::item:selected{background:#4A4A4A;}"
        "QLineEdit{background:#2E2E2E;color:#EDEDED;border:1px solid #444444;padding:4px;}"
        "QPushButton{background:#3A3A3A;color:#EDEDED;border:1px solid #555555;"
        "padding:6px 14px;border-radius:4px;}"
        "QPushButton:hover{background:#4A4A4A;}"
        "QCheckBox{color:#EDEDED;spacing:8px;}"
        "QCheckBox::indicator{width:18px;height:18px;border:1px solid #555555;"
        "border-radius:3px;background:#2E2E2E;}"
        "QCheckBox::indicator:checked{background:#8A8A8A;border-color:#AAAAAA;"
        "image:url(%1);}"
        "QSlider::groove:horizontal{height:6px;background:#333333;border-radius:3px;}"
        "QSlider::sub-page:horizontal{background:#8A8A8A;border-radius:3px;}"
        "QSlider::handle:horizontal{width:16px;height:16px;margin:-5px 0;"
        "background:#C8C8C8;border-radius:8px;}"
        "QListWidget#settingsSidebar{background:#202020;border:1px solid #3C3C3C;"
        "border-radius:8px;padding:6px;outline:0;}"
        "QListWidget#settingsSidebar::item{color:#CFCFCF;padding:11px 12px;"
        "border-radius:6px;margin:2px 0;}"
        "QListWidget#settingsSidebar::item:hover{background:#2E2E2E;}"
        "QListWidget#settingsSidebar::item:selected{background:#3D3D3D;color:#FFFFFF;}")
        .arg(checkIcon);
}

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

// Single quotes keep the shell out of the value; escape the quote itself.
QString shellQuote(const QString &text)
{
    QString quoted = text;
    quoted.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QString lastPictureDir()
{
    const QString saved = QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
                              .value(QStringLiteral("paths/backdrop")).toString();
    if (!saved.isEmpty() && QDir(saved).exists()) return saved;
    return QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
}

} // namespace

SettingsDialog::SettingsDialog(const std::vector<Fingering> &current, QWidget *parent,
                               float brightness, bool international,
                               const QString &backdropPath, float backdropZoom,
                               const QPointF &backdropCenter,
                               const QVector<MidiPlayer::TrackInfo> &tracks,
                               int visualTrack, bool multiInstrument,
                               int trumpetPreset,
                               const QMap<int, int> &trackInstruments,
                               bool sheetMusic, float sheetOffsetX,
                               float sheetOffsetY, float sheetZoom,
                               const QString &sheetTheme, const SheetSong &sheetSong,
                               int sheetOverlay, int buttonMaterial,
                               int sheetNameStyle, float gloss)
    : QDialog(parent), m_original(current), m_backdropPath(backdropPath),
      m_backdropZoom(backdropZoom), m_backdropCenter(backdropCenter),
      m_tracks(tracks), m_trumpetPreset(TrumpetPresets::normalize(trumpetPreset)),
      m_trackInstruments(trackInstruments), m_sheetOffsetX(sheetOffsetX),
      m_sheetOffsetY(sheetOffsetY), m_sheetZoom(sheetZoom),
      m_sheetTheme(sheetTheme), m_sheetOverlay(sheetOverlay),
      m_buttonMaterial(buttonMaterial), m_sheetNameStyle(sheetNameStyle),
      m_sheetSong(sheetSong)
{
    setWindowTitle(QStringLiteral("Settings"));
    setWindowState(Qt::WindowMaximized);
    resize(900, 620);
    setStyleSheet(darkStyle());

    auto *explanation = new QLabel(
        QStringLiteral("Each position is a valve: 1, 2, 3. A dash means that valve "
                       "is not pressed. For example --3 means only valve 3 is pressed, "
                       "and --- means all valves are open."),
        this);
    explanation->setWordWrap(true);

    m_table = new QTableWidget(int(current.size()), 2, this);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Note"), QStringLiteral("Valves")});
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setAlternatingRowColors(true);
    m_table->setStyleSheet(darkStyle());
    QFont tableFont = m_table->font();
    tableFont.setPixelSize(15);
    m_table->setFont(tableFont);

    for (int row = 0; row < int(current.size()); ++row) {
        m_table->setItem(row, 0, new QTableWidgetItem(current[size_t(row)].name));
        auto *edit = new QLineEdit(patternOf(current[size_t(row)]), m_table);
        edit->setMaxLength(3);
        m_table->setCellWidget(row, 1, edit);
    }

    m_notation = new QCheckBox(
        QStringLiteral("Use international note names (C, C#, D, Eb, E, F, F#, G, G#, A, Bb, B)"),
        this);
    m_notation->setChecked(international);

    m_brightness = new QSlider(Qt::Horizontal, this);
    m_brightness->setRange(50, 180);
    m_brightness->setValue(int(qBound(0.5f, brightness, 1.8f) * 100.0f));
    auto *brightnessLabel = new QLabel(QStringLiteral("Texture brightness"), this);

    m_gloss = new QSlider(Qt::Horizontal, this);
    m_gloss->setRange(0, 100);
    m_gloss->setValue(int(qBound(0.0f, gloss, 1.0f) * 100.0f));
    auto *glossLabel = new QLabel(QStringLiteral("Trumpet glossiness"), this);
    m_gloss->setToolTip(QStringLiteral(
        "0 = matte, 100 = highly reflective. Adds glossy highlights and reflections "
        "to the 3D trumpet model; video export uses the same value."));

    auto *buttonMatLabel = new QLabel(
        QStringLiteral("Finger button texture (top surface of the piston buttons)"), this);
    m_buttonMaterialBox = new QComboBox(this);
    m_buttonMaterialBox->addItem(QStringLiteral("Gold - original"), 0);
    m_buttonMaterialBox->addItem(QStringLiteral("Emerald - green gemstone"), 1);
    m_buttonMaterialBox->addItem(QStringLiteral("Green marble"), 2);
    m_buttonMaterialBox->addItem(QStringLiteral("Black marble"), 3);
    m_buttonMaterialBox->addItem(QStringLiteral("White marble"), 4);
    m_buttonMaterialBox->addItem(QStringLiteral("Ruby - red gemstone"), 5);
    m_buttonMaterialBox->addItem(QStringLiteral("Sapphire - blue gemstone"), 6);
    m_buttonMaterialBox->setCurrentIndex(
        qMax(0, m_buttonMaterialBox->findData(buttonMaterial)));
    m_buttonMaterialBox->setToolTip(QStringLiteral(
        "Material for the upper face of the three piston finger buttons. "
        "Textures: Poly Haven marble_01 + studio_small_08 HDRI."));

    // Stage background: put a picture of your own behind the trumpet.
    auto *backdropTitle = new QLabel(QStringLiteral("Stage background"), this);
    backdropTitle->setStyleSheet(QStringLiteral("font-size:16px;font-weight:600;color:#EDEDED;"));
    auto *backdropSub = new QLabel(
        QStringLiteral("Put your own photo behind the trumpet. Choose a picture, then edit "
                       "its framing with the zoom slider and by dragging it."), this);
    backdropSub->setWordWrap(true);
    auto *backdropRow = new QHBoxLayout;
    backdropRow->setSpacing(8);
    m_backdropName = new QLabel(this);
    auto *choose = new QPushButton(QStringLiteral("Choose photo..."), this);
    m_editBackdrop = new QPushButton(QStringLiteral("Edit framing..."), this);
    m_removeBackdrop = new QPushButton(QStringLiteral("Remove"), this);
    connect(choose, &QPushButton::clicked, this, &SettingsDialog::chooseBackdrop);
    connect(m_editBackdrop, &QPushButton::clicked, this, &SettingsDialog::editBackdrop);
    connect(m_removeBackdrop, &QPushButton::clicked, this, &SettingsDialog::removeBackdrop);
    backdropRow->addWidget(m_backdropName, 1);
    backdropRow->addWidget(choose);
    backdropRow->addWidget(m_editBackdrop);
    backdropRow->addWidget(m_removeBackdrop);
    updateBackdropUi();

    m_sheetMusic = new QCheckBox(QStringLiteral("Sheet music background"), this);
    m_sheetMusic->setChecked(sheetMusic);
    auto *sheetSub = new QLabel(
        QStringLiteral("Show the scrolling sheet music of the loaded MIDI behind the "
                       "trumpet instead of the chosen photo. The key is detected "
                       "automatically from the notes."), this);
    sheetSub->setWordWrap(true);

    auto *sheetRow = new QHBoxLayout;
    sheetRow->setSpacing(10);
    m_arrangeSheet = new QPushButton(QStringLiteral("Arrange sheet music..."), this);
    connect(m_arrangeSheet, &QPushButton::clicked, this, &SettingsDialog::arrangeSheetMusic);
    m_sheetSummary = new QLabel(this);
    m_sheetSummary->setStyleSheet(QStringLiteral("color:#B4B4B4;"));
    sheetRow->addWidget(m_arrangeSheet);
    sheetRow->addWidget(m_sheetSummary, 1);
    updateSheetSummary();
    connect(m_sheetMusic, &QCheckBox::toggled, this, [this]() { emit changed(); });

    // Sheet music can sit on top of the chosen photo (transparent overlay)
    // instead of replacing it.
    auto *overlayRow = new QHBoxLayout;
    overlayRow->setSpacing(10);
    auto *overlayLabel = new QLabel(QStringLiteral("Sheet music over photo"), this);
    m_sheetOverlayBox = new QComboBox(this);
    m_sheetOverlayBox->addItem(QStringLiteral("Off - sheet replaces the photo"), 0);
    m_sheetOverlayBox->addItem(QStringLiteral("Black notes, transparent background"), 1);
    m_sheetOverlayBox->addItem(QStringLiteral("White notes, transparent background"), 2);
    m_sheetOverlayBox->addItem(QStringLiteral("Semi-transparent white sheet"), 3);
    m_sheetOverlayBox->setCurrentIndex(qMax(0, m_sheetOverlayBox->findData(sheetOverlay)));
    m_sheetOverlayBox->setToolTip(QStringLiteral(
        "Keep the chosen photo visible underneath the sheet music. "
        "Pick black or white notes on a transparent background, or a translucent white sheet."));
    connect(m_sheetOverlayBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]() { emit changed(); });
    overlayRow->addWidget(overlayLabel);
    overlayRow->addWidget(m_sheetOverlayBox, 1);

    // Note names under the score: simple regular text or the old thick style.
    auto *nameStyleRow = new QHBoxLayout;
    nameStyleRow->setSpacing(10);
    auto *nameStyleLabel = new QLabel(QStringLiteral("Note names style (Do, Re, Mi...)"), this);
    m_sheetNameStyleBox = new QComboBox(this);
    m_sheetNameStyleBox->addItem(QStringLiteral("Simple - regular text (no bold)"), 0);
    m_sheetNameStyleBox->addItem(QStringLiteral("Bold - thick outlined"), 1);
    m_sheetNameStyleBox->setCurrentIndex(
        qMax(0, m_sheetNameStyleBox->findData(sheetNameStyle)));
    m_sheetNameStyleBox->setToolTip(QStringLiteral(
        "Choose how the note-name syllables under the score are drawn."));
    connect(m_sheetNameStyleBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]() { emit changed(); });
    nameStyleRow->addWidget(nameStyleLabel);
    nameStyleRow->addWidget(m_sheetNameStyleBox, 1);

    // File dialogs: which window opens when a picture is chosen.
    auto *dialogTitle = new QLabel(QStringLiteral("File dialogs"), this);
    dialogTitle->setStyleSheet(QStringLiteral("font-size:16px;font-weight:600;color:#EDEDED;"));
    auto *dialogRow = new QHBoxLayout;
    dialogRow->setSpacing(8);
    m_dialogBox = new QComboBox(this);
    m_dialogBox->addItem(QStringLiteral("Automatic - kdialog on Plasma"), QStringLiteral("auto"));
    m_dialogBox->addItem(QStringLiteral("kdialog"), QStringLiteral("kdialog"));
    m_dialogBox->addItem(QStringLiteral("Qt, built-in"), QStringLiteral("builtin"));
    m_dialogBox->addItem(QStringLiteral("Custom command"), QStringLiteral("custom"));
    QSettings stored(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
    QString mode = stored.value(QStringLiteral("dialogs/tool"), QStringLiteral("auto")).toString();
    // A stale kdialog choice on a machine without kdialog must not block file
    // picking: switch it to the built-in Qt dialog automatically.
    if ((mode == QStringLiteral("kdialog") || mode == QStringLiteral("auto"))
        && kdialogTool().isEmpty()) {
        mode = QStringLiteral("builtin");
        stored.setValue(QStringLiteral("dialogs/tool"), mode);
    }
    m_dialogBox->setCurrentIndex(qMax(0, m_dialogBox->findData(mode)));
    m_dialogCommandEdit = new QLineEdit(this);
    m_dialogCommandEdit->setText(QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
                                     .value(QStringLiteral("dialogs/custom")).toString());
    m_dialogCommandEdit->setPlaceholderText(
        QStringLiteral("zenity --file-selection --title={title} --filename={file}"));
    m_dialogCommandEdit->setClearButtonEnabled(true);
    m_dialogCommandEdit->setEnabled(mode == QStringLiteral("custom"));
    dialogRow->addWidget(m_dialogBox);
    dialogRow->addWidget(m_dialogCommandEdit, 1);
    connect(m_dialogBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                const QString selected = m_dialogBox->itemData(index).toString();
                QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
                    .setValue(QStringLiteral("dialogs/tool"), selected);
                m_dialogCommandEdit->setEnabled(selected == QStringLiteral("custom"));
            });
    connect(m_dialogCommandEdit, &QLineEdit::textChanged, this, [](const QString &text) {
        QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
            .setValue(QStringLiteral("dialogs/custom"), text.trimmed());
    });

    // Instruments: every track uses one of the presets bundled in the
    // trumpet soundfont; no General MIDI instruments are offered.
    auto *instrumentTitle = new QLabel(QStringLiteral("MIDI instruments"), this);
    instrumentTitle->setStyleSheet(QStringLiteral("font-size:16px;font-weight:600;color:#EDEDED;"));
    auto *instrumentSub = new QLabel(
        QStringLiteral("Choose one of the bundled trumpet presets for each track. "
                       "The trumpet track still drives the model on screen."), this);
    instrumentSub->setWordWrap(true);

    auto *presetRow = new QHBoxLayout;
    presetRow->setSpacing(8);
    presetRow->addWidget(new QLabel(QStringLiteral("Trumpet sound"), this));
    m_trumpetPresetBox = new QComboBox(this);
    m_trumpetPresetBox->setToolTip(
        QStringLiteral("Sound used for all tracks unless per-track presets are on"));
    for (const TrumpetPresets::Preset &preset : TrumpetPresets::all())
        m_trumpetPresetBox->addItem(preset.name, preset.program);
    m_trumpetPresetBox->setCurrentIndex(
        qMax(0, m_trumpetPresetBox->findData(m_trumpetPreset)));
    presetRow->addWidget(m_trumpetPresetBox, 1);

    m_multiInstrument = new QCheckBox(
        QStringLiteral("Use a separate trumpet preset for each track"), this);
    m_multiInstrument->setChecked(multiInstrument);

    auto *trackRow = new QHBoxLayout;
    trackRow->setSpacing(8);
    trackRow->addWidget(new QLabel(QStringLiteral("Trumpet track"), this));
    m_visualTrack = new QComboBox(this);
    m_visualTrack->addItem(QStringLiteral("All tracks"), -1);
    for (const MidiPlayer::TrackInfo &info : m_tracks)
        m_visualTrack->addItem(info.label(), info.index);
    const int trackPos = qMax(0, m_visualTrack->findData(visualTrack));
    m_visualTrack->setCurrentIndex(trackPos);
    trackRow->addWidget(m_visualTrack, 1);

    // Per-track instrument choice: only the five bundled trumpet presets.
    auto *trackInstrumentsLabel = new QLabel(
        QStringLiteral("Track instruments (choose what each track sounds like)"), this);
    trackInstrumentsLabel->setStyleSheet(
        QStringLiteral("font-size:16px;font-weight:600;color:#EDEDED;"));
    auto *grid = new QGridLayout;
    grid->setSpacing(8);
    int row = 0;
    for (const MidiPlayer::TrackInfo &info : m_tracks) {
        if (info.noteCount <= 0) continue;
        auto *name = new QLabel(info.label(), this);
        auto *combo = new QComboBox(this);
        for (const TrumpetPresets::Preset &preset : TrumpetPresets::all())
            combo->addItem(preset.name, preset.program);
        const int choice = TrumpetPresets::normalize(m_trackInstruments.value(info.index, -1));
        const int choicePos = qMax(0, combo->findData(choice));
        combo->setCurrentIndex(choicePos);
        grid->addWidget(name, row, 0);
        grid->addWidget(combo, row, 1);
        m_trackInstrumentBoxes.push_back(combo);
        ++row;
    }

    auto enableInstrumentControls = [this]() {
        const bool on = m_multiInstrument->isChecked();
        m_visualTrack->setEnabled(on);
        for (QComboBox *box : m_trackInstrumentBoxes) box->setEnabled(on);
    };
    enableInstrumentControls();
    connect(m_multiInstrument, &QCheckBox::toggled, this, enableInstrumentControls);

    // Live updates: every control reports changes immediately.
    connect(m_table, &QTableWidget::itemChanged, this, [this]() { emit changed(); });
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (auto *edit = qobject_cast<QLineEdit *>(m_table->cellWidget(r, 1)))
            connect(edit, &QLineEdit::textChanged, this, [this]() { emit changed(); });
    }
    connect(m_notation, &QCheckBox::toggled, this, [this]() { emit changed(); });
    connect(m_brightness, &QSlider::valueChanged, this, [this]() { emit changed(); });
    connect(m_gloss, &QSlider::valueChanged, this, [this]() { emit changed(); });
    connect(m_buttonMaterialBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]() { emit changed(); });
    connect(m_multiInstrument, &QCheckBox::toggled, this, [this]() { emit changed(); });
    connect(m_trumpetPresetBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]() { emit changed(); });
    connect(m_visualTrack, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]() { emit changed(); });
    for (QComboBox *box : m_trackInstrumentBoxes)
        connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this]() { emit changed(); });

    auto *header = new QHBoxLayout;
    auto *back = new QPushButton(QStringLiteral("\u2190 Back"), this);
    back->setToolTip(QStringLiteral("Return to the trumpet view (Esc)"));
    connect(back, &QPushButton::clicked, this, &QDialog::reject);
    auto *heading = new QLabel(QStringLiteral("Settings"), this);
    heading->setStyleSheet(QStringLiteral("font-size:22px;font-weight:600;color:#EDEDED;"));
    auto *hint = new QLabel(QStringLiteral("Changes are applied immediately."), this);
    hint->setStyleSheet(QStringLiteral("color:#8A8A8A;"));
    header->addWidget(back);
    header->addSpacing(12);
    header->addWidget(heading);
    header->addSpacing(12);
    header->addWidget(hint, 0, Qt::AlignBottom);
    header->addStretch(1);

    auto makePage = [this]() {
        auto *page = new QWidget(this);
        auto *pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(18, 14, 18, 14);
        pageLayout->setSpacing(10);
        return page;
    };

    auto *notesPage = makePage();
    auto *notesLayout = qobject_cast<QVBoxLayout *>(notesPage->layout());
    notesLayout->addWidget(explanation);
    notesLayout->addWidget(m_table, 1);
    notesLayout->addWidget(m_notation);
    notesLayout->addWidget(brightnessLabel);
    notesLayout->addWidget(m_brightness);
    notesLayout->addWidget(glossLabel);
    notesLayout->addWidget(m_gloss);
    notesLayout->addSpacing(6);
    notesLayout->addWidget(buttonMatLabel);
    notesLayout->addWidget(m_buttonMaterialBox);

    auto *stagePage = makePage();
    auto *stageLayout = qobject_cast<QVBoxLayout *>(stagePage->layout());
    stageLayout->addWidget(backdropTitle);
    stageLayout->addWidget(backdropSub);
    stageLayout->addLayout(backdropRow);
    stageLayout->addSpacing(10);
    stageLayout->addWidget(m_sheetMusic);
    stageLayout->addWidget(sheetSub);
    stageLayout->addLayout(sheetRow);
    stageLayout->addSpacing(6);
    stageLayout->addLayout(overlayRow);
    stageLayout->addLayout(nameStyleRow);
    stageLayout->addStretch(1);

    auto *dialogsPage = makePage();
    auto *dialogsLayout = qobject_cast<QVBoxLayout *>(dialogsPage->layout());
    dialogsLayout->addWidget(dialogTitle);
    dialogsLayout->addLayout(dialogRow);
    dialogsLayout->addStretch(1);

    auto *instrumentsPage = makePage();
    auto *instrumentsLayout = qobject_cast<QVBoxLayout *>(instrumentsPage->layout());
    instrumentsLayout->addWidget(instrumentTitle);
    instrumentsLayout->addWidget(instrumentSub);
    instrumentsLayout->addLayout(presetRow);
    instrumentsLayout->addWidget(m_multiInstrument);
    instrumentsLayout->addLayout(trackRow);
    instrumentsLayout->addSpacing(8);
    instrumentsLayout->addWidget(trackInstrumentsLabel);
    instrumentsLayout->addLayout(grid);
    instrumentsLayout->addStretch(1);

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(notesPage);
    m_pages->addWidget(stagePage);
    m_pages->addWidget(dialogsPage);
    m_pages->addWidget(instrumentsPage);

    m_sidebar = new QListWidget(this);
    m_sidebar->setObjectName(QStringLiteral("settingsSidebar"));
    m_sidebar->setFixedWidth(190);
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sidebar->addItem(QStringLiteral("Notes & look"));
    m_sidebar->addItem(QStringLiteral("Stage background"));
    m_sidebar->addItem(QStringLiteral("File dialogs"));
    m_sidebar->addItem(QStringLiteral("MIDI instruments"));
    m_sidebar->setCurrentRow(0);
    connect(m_sidebar, &QListWidget::currentRowChanged, m_pages,
            &QStackedWidget::setCurrentIndex);

    auto *body = new QHBoxLayout;
    body->setSpacing(14);
    body->addWidget(m_sidebar);
    body->addWidget(m_pages, 1);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 14, 18, 16);
    layout->setSpacing(12);
    layout->addLayout(header);
    layout->addLayout(body, 1);
}

bool SettingsDialog::useInternational() const
{
    return m_notation && m_notation->isChecked();
}

float SettingsDialog::brightness() const
{
    return m_brightness ? float(m_brightness->value()) / 100.0f : 1.0f;
}

float SettingsDialog::gloss() const
{
    return m_gloss ? float(m_gloss->value()) / 100.0f : 0.65f;
}

std::vector<Fingering> SettingsDialog::fingerings() const
{
    std::vector<Fingering> result = m_original;
    for (int row = 0; row < m_table->rowCount() && row < int(result.size()); ++row) {
        auto *edit = qobject_cast<QLineEdit *>(m_table->cellWidget(row, 1));
        if (!edit) continue;
        if (auto *nameItem = m_table->item(row, 0)) {
            const QString name = nameItem->text().trimmed();
            if (!name.isEmpty() && name != m_original[size_t(row)].name) {
                result[size_t(row)].name = name;
                result[size_t(row)].midi = midiFromName(name, m_original[size_t(row)].midi);
            }
        }
        const QString text = edit->text();
        for (int i = 0; i < 3; ++i) {
            const QChar c = i < text.size() ? text.at(i) : QChar('-');
            const int digit = c.isDigit() ? c.digitValue() : 0;
            result[size_t(row)].valves[i] = (digit >= 1 && digit <= 3) ? digit : 0;
        }
    }
    return result;
}

bool SettingsDialog::useDesktopDialog() const
{
    QSettings settings(QStringLiteral("Trumpet"), QStringLiteral("Studio"));
    QString selected = settings.value(QStringLiteral("dialogs/tool"), QStringLiteral("auto")).toString();
    // Self-heal a stale "kdialog" selection on machines without kdialog, so
    // picking a picture always opens a dialog instead of doing nothing.
    if ((selected == QStringLiteral("kdialog") || selected == QStringLiteral("auto"))
        && kdialogTool().isEmpty()) {
        selected = QStringLiteral("builtin");
        settings.setValue(QStringLiteral("dialogs/tool"), selected);
    }
    if (selected == QStringLiteral("builtin")) return false;
    if (selected == QStringLiteral("custom")) return !dialogCommand().isEmpty();
    return selected == QStringLiteral("kdialog") || plasmaSession();
}

QString SettingsDialog::dialogCommand() const
{
    return QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
        .value(QStringLiteral("dialogs/custom")).toString().trimmed();
}

QString SettingsDialog::desktopDialog(bool save, const QString &title, const QString &start,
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
            // kdialog selected but not installed: let the caller open the
            // built-in Qt dialog instead of silently doing nothing.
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

QString SettingsDialog::openFileDialog(const QString &title, const QString &start,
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

void SettingsDialog::updateBackdropUi()
{
    if (!m_backdropName) return;
    const bool hasPhoto = !m_backdropPath.isEmpty() && QFileInfo::exists(m_backdropPath);
    m_backdropName->setText(hasPhoto ? QFileInfo(m_backdropPath).fileName()
                                     : QStringLiteral("No picture - plain background"));
    m_editBackdrop->setEnabled(hasPhoto);
    m_removeBackdrop->setEnabled(hasPhoto);
}

void SettingsDialog::chooseBackdrop()
{
    const QString file = openFileDialog(QStringLiteral("Choose a background picture"),
                                        lastPictureDir(),
                                        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp)"),
                                        QStringLiteral("*.png *.jpg *.jpeg *.webp *.bmp|Images"));
    if (file.isEmpty()) return;
    const QImage photo(file);
    if (photo.isNull()) return;

    QSettings(QStringLiteral("Trumpet"), QStringLiteral("Studio"))
        .setValue(QStringLiteral("paths/backdrop"), QFileInfo(file).absolutePath());

    BackgroundEditor editor(photo, 1.0f, QPointF(0.5, 0.5), this);
    if (editor.exec() != QDialog::Accepted) return;
    m_backdropPath = file;
    m_backdropZoom = editor.zoom();
    m_backdropCenter = editor.center();
    updateBackdropUi();
    emit changed();
}

void SettingsDialog::editBackdrop()
{
    const QImage photo(m_backdropPath);
    if (photo.isNull()) {
        chooseBackdrop();
        return;
    }
    BackgroundEditor editor(photo, m_backdropZoom, m_backdropCenter, this);
    if (editor.exec() != QDialog::Accepted) return;
    m_backdropZoom = editor.zoom();
    m_backdropCenter = editor.center();
    emit changed();
}

void SettingsDialog::removeBackdrop()
{
    m_backdropPath.clear();
    m_backdropZoom = 1.0f;
    m_backdropCenter = QPointF(0.5, 0.5);
    updateBackdropUi();
    emit changed();
}

bool SettingsDialog::sheetMusic() const
{
    return m_sheetMusic && m_sheetMusic->isChecked();
}

int SettingsDialog::sheetOverlay() const
{
    return m_sheetOverlayBox ? m_sheetOverlayBox->currentData().toInt() : m_sheetOverlay;
}

int SettingsDialog::sheetNameStyle() const
{
    return m_sheetNameStyleBox ? m_sheetNameStyleBox->currentData().toInt()
                               : m_sheetNameStyle;
}

int SettingsDialog::buttonMaterial() const
{
    return m_buttonMaterialBox ? m_buttonMaterialBox->currentData().toInt() : m_buttonMaterial;
}

void SettingsDialog::updateSheetSummary()
{
    if (!m_sheetSummary) return;
    m_sheetSummary->setText(
        QStringLiteral("Position %1 / %2  ·  Zoom %3%  ·  %4")
            .arg(int(std::lround(m_sheetOffsetX * 100.0f)))
            .arg(int(std::lround(m_sheetOffsetY * 100.0f)))
            .arg(int(std::lround(m_sheetZoom * 100.0f)))
            .arg(SheetMusicRenderer::themeLabel(m_sheetTheme)));
}

void SettingsDialog::arrangeSheetMusic()
{
    const QImage backdrop(m_backdropPath);
    SheetMusicEditor editor(m_sheetSong, m_sheetOffsetX, m_sheetOffsetY,
                            m_sheetZoom, m_sheetTheme, useInternational(),
                            SheetOverlay(sheetOverlay()), this,
                            backdrop, m_backdropZoom, m_backdropCenter,
                            sheetNameStyle());
    if (editor.exec() != QDialog::Accepted) return;
    m_sheetOffsetX = editor.offsetX();
    m_sheetOffsetY = editor.offsetY();
    m_sheetZoom = editor.zoom();
    m_sheetTheme = editor.theme();
    updateSheetSummary();
    emit changed();
}

int SettingsDialog::visualTrack() const
{
    return m_visualTrack ? m_visualTrack->currentData().toInt() : -1;
}

bool SettingsDialog::multiInstrument() const
{
    return m_multiInstrument && m_multiInstrument->isChecked();
}

int SettingsDialog::trumpetPreset() const
{
    return TrumpetPresets::normalize(
        m_trumpetPresetBox ? m_trumpetPresetBox->currentData().toInt() : m_trumpetPreset);
}

QMap<int, int> SettingsDialog::trackInstruments() const
{
    QMap<int, int> result;
    int row = 0;
    for (const MidiPlayer::TrackInfo &info : m_tracks) {
        if (info.noteCount <= 0) continue;
        if (row < m_trackInstrumentBoxes.size())
            result.insert(info.index, m_trackInstrumentBoxes[row]->currentData().toInt());
        ++row;
    }
    return result;
}
