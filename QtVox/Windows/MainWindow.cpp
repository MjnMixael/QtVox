#include "MainWindow.h"
#include "ui_MainWindow.h"

#include <QApplication>
#include <QAudioOutput>
#include <QBuffer>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QStyle>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <QUrl>
#include <QtConcurrentMap>
#include <QtConcurrentRun>

#include <algorithm>
#include <numeric>

#include "Audio/AudioFile.h"
#include "Models/ImportModel.h"
#include "Models/LineListModel.h"
#include "Project/SoundLibrary.h"
#include "Widgets/ChoiceDelegate.h"
#include "Widgets/SnippetEditor.h"
#include "Windows/ImportDialog.h"
#include "Windows/OptionsDialog.h"
#include "Windows/PresetsDialog.h"
#include "Windows/ProjectSettingsDialog.h"
#include "Windows/SpeciesDialog.h"
#include "Windows/SpeechSettingsDialog.h"
#include "Windows/SpokenTextDialog.h"
#include "Windows/VoicesDialog.h"
#include "Speech/SpeechEngine.h"
#include "Speech/VoiceLibrary.h"

namespace {

constexpr int MaxRecentFiles = 10;
constexpr int MaxErrorsShown = 15;

class TrackCommand : public QUndoCommand
{
public:
    TrackCommand(LineListModel* model, const Line& before, const Line& after, const QString& text)
        : QUndoCommand(text)
        , m_model(model)
        , m_before(before)
        , m_after(after)
    {
    }

    void undo() override { apply(m_before); }
    void redo() override { apply(m_after); }

private:
    void apply(const Line& line) { m_model->setTrack(line.id, line.snippets, line.voiceStart, line.snippetsEdited); }

    LineListModel* m_model;
    Line m_before;
    Line m_after;
};

QString audioFilter()
{
    return MainWindow::tr("Audio files (*.wav *.ogg *.mp3 *.flac);;All files (*)");
}

QString projectFilter()
{
    return MainWindow::tr("QtVox projects (*.qtvox)");
}

bool isProject(const QString& path)
{
    return path.endsWith(".qtvox", Qt::CaseInsensitive);
}

bool isAudio(const QString& path)
{
    return AudioFile::extensions().contains(QFileInfo(path).suffix().toLower());
}

bool isScript(const QString& path)
{
    static const QStringList list{ "txt", "csv", "tsv" };
    return list.contains(QFileInfo(path).suffix().toLower());
}

// FreeSpace voice folders say what belongs in them
QString suggestFolder(const QString& path)
{
    const QString folder = QFileInfo(path).absoluteDir().dirName().toLower();
    return Project::voiceFolders().contains(folder) ? folder : QString();
}

Treatment suggestTreatment(const QString& path)
{
    const QString folder = suggestFolder(path);
    const bool standard = folder == "briefing" || folder == "debriefing" || folder == "command_briefings";
    return standard ? Treatment::Standard : Treatment::Radio;
}

QStringList localPaths(const QMimeData* mime)
{
    QStringList paths;
    const QList<QUrl> urls = mime->urls();
    for (const QUrl& url : urls) {
        const QString path = url.toLocalFile();
        if (isAudio(path) || isProject(path) || isScript(path) || QFileInfo(path).isDir())
            paths.append(path);
    }
    return paths;
}

QJsonObject soundsJson(const SoundSetup& sounds)
{
    QJsonObject json;
    sounds.save(json, QDir(SoundLibrary::folder()));
    return json;
}

// Voices and pronunciations last chosen, which new projects start with
void rememberSpeech(const SpeechSettings& speech)
{
    QSettings().setValue("speech/lastSettings", QJsonDocument(speech.toJson()).toJson(QJsonDocument::Compact));
}

Project emptyProject(const SoundSetup& library)
{
    Project project;
    project.sounds = library;
    project.usesLibrary = true;
    const QByteArray speech = QSettings().value("speech/lastSettings").toByteArray();
    if (!speech.isEmpty())
        project.speech = SpeechSettings::fromJson(QJsonDocument::fromJson(speech).object());
    return project;
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_model(new LineListModel(this))
    , m_recentMenu(new QMenu(tr("&Recent Projects"), this))
    , m_previewTimer(new QTimer(this))
    , m_undo(new QUndoStack(this))
{
    ui->setupUi(this);
    ui->menuFile->insertMenu(ui->actionSave, m_recentMenu);
    QAction* undo = m_undo->createUndoAction(this, tr("&Undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction* redo = m_undo->createRedoAction(this, tr("&Redo"));
    redo->setShortcut(QKeySequence::Redo);
    ui->menuEdit->addActions({ undo, redo });
    ui->snippetEditor->hide();
    m_speechPool.setMaxThreadCount(1);
    ui->mainSplitter->setSizes({ 400, 280 });
    ui->mainSplitter->setStretchFactor(0, 1);
    ui->mainSplitter->setStretchFactor(1, 0);

    // Holding an arrow key should not start a preview for every line passed
    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(120);

    setupIcons();
    setupTable();
    setupConnections();
    restoreLayout();
    updateRecentMenu();
    QString warning;
    m_project = emptyProject(SoundLibrary::load(&warning));
    projectReplaced(QString());
    if (!warning.isEmpty())
        QTimer::singleShot(0, this, [this, warning] { QMessageBox::warning(this, tr("Species and Presets"), warning); });

    statusBar()->showMessage(tr("Ready"));
}

MainWindow::~MainWindow()
{
    // Closes an open editor, which would otherwise write to the project after it is gone
    ui->lineTable->setModel(nullptr);
    if (m_exportCancel)
        *m_exportCancel = true;
    m_exportWatcher.waitForFinished();
    m_previewWatcher.waitForFinished();
    if (m_speechCancel)
        *m_speechCancel = true;
    m_speechWatcher.waitForFinished();
    delete ui;
}

void MainWindow::openProject(const QString& path)
{
    if (!maybeSave())
        return;
    QString error;
    Project project;
    if (!project.load(path, &error)) {
        removeRecentFile(path);
        QMessageBox::warning(this, tr("Open Project"), error);
        return;
    }
    SoundSetup library = SoundLibrary::load();
    const QJsonObject before = soundsJson(library);
    const SoundLibrary::Adopted adopted = SoundLibrary::adopt(project, library);
    if (soundsJson(library) != before)
        SoundLibrary::save(library, &error);
    m_project = project;
    projectReplaced(path);
    addRecentFile(path);
    QString message = tr("Opened %n line(s)", nullptr, int(m_project.lines.size()));
    if (!adopted.added.isEmpty())
        message += tr(". Added species: %1").arg(adopted.added.join(", "));
    statusBar()->showMessage(message);
    if (!error.isEmpty())
        QMessageBox::warning(this, tr("Open Project"), error);
    if (!adopted.missing.isEmpty())
        QMessageBox::warning(this, tr("Open Project"),
            tr("This project uses species whose sound files are not on this computer: %1.\n\nAsk for their species files, "
               "and import them in Tools > Species.").arg(adopted.missing.join(", ")));
}

void MainWindow::addAudioFiles(const QStringList& paths)
{
    std::vector<Line> lines;
    for (const QString& path : paths) {
        Line line;
        line.fileName = QFileInfo(path).completeBaseName();
        line.audioPath = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        line.treatment = suggestTreatment(path);
        line.folder = suggestFolder(path);
        lines.push_back(line);
    }
    if (lines.empty())
        return;
    const int first = m_model->rowCount();
    m_model->addLines(std::move(lines));
    ui->lineTable->selectRow(first);
    statusBar()->showMessage(tr("Added %n line(s)", nullptr, int(paths.size())));
}

void MainWindow::importScript(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Import Script"),
            tr("Cannot open %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
        return;
    }
    ImportDialog dialog(path, file.readAll(), m_project, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QList<ImportRow> rows = dialog.rows();
    const auto count = std::count_if(rows.begin(), rows.end(), ImportModel::willImport);
    m_model->importRows(rows);
    updateActions();
    statusBar()->showMessage(tr("Imported %n line(s)", nullptr, int(count)));
}

void MainWindow::matchRecordings(const QString& folder)
{
    const ScriptImport::Matches matches = ScriptImport::matchRecordings(m_project, folder);
    for (const auto& [row, path] : matches.audio)
        m_model->setAudio(row, path);

    QStringList details;
    const auto list = [&details](const QString& heading, const QStringList& names) {
        if (names.isEmpty())
            return;
        details.append(heading);
        for (const QString& name : names.mid(0, MaxErrorsShown))
            details.append("  " + name);
        if (names.size() > MaxErrorsShown)
            details.append("  " + tr("...and %n more", nullptr, int(names.size()) - MaxErrorsShown));
    };
    list(tr("Lines with more than one recording, left alone:"), matches.ambiguous);
    QStringList unused;
    for (const QString& path : matches.unusedFiles)
        unused.append(QDir(folder).relativeFilePath(path));
    list(tr("Recordings that match no line:"), unused);

    const auto missing = std::count_if(m_project.lines.begin(), m_project.lines.end(),
        [](const Line& line) { return line.audioPath.isEmpty(); });
    const QString summary = tr("%n recording(s) matched.", nullptr, int(matches.audio.size())) + ' '
        + tr("%n line(s) still need audio.", nullptr, int(missing));
    statusBar()->showMessage(summary);
    if (!details.isEmpty() || matches.audio.isEmpty()) {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Match Recordings"), summary, QMessageBox::Ok, this);
        box->setInformativeText(details.join('\n'));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    }
}

void MainWindow::exportRows(const QList<int>& rows, LineExport::Existing existing)
{
    if (rows.isEmpty() || !isIdle())
        return;

    const LineExport::Plan plan = LineExport::plan(m_project, rows, existing);
    m_exportErrors.clear();
    m_exported = 0;
    m_exportSkipped = plan.skipped;
    for (const ExportResult& failure : plan.failures) {
        const auto line = std::find_if(m_project.lines.begin(), m_project.lines.end(),
            [&failure](const Line& l) { return l.id == failure.lineId; });
        m_exportErrors.append(tr("%1: %2").arg(line->fileName, failure.error));
        m_model->applyResult(failure);
    }

    if (!plan.jobs.isEmpty() && !QDir().mkpath(m_project.exportSettings.folder)) {
        QMessageBox::warning(this, tr("Export"), tr("Cannot create the folder %1.")
            .arg(QDir::toNativeSeparators(m_project.exportSettings.folder)));
        emit exportFinished();
        return;
    }

    m_exportProgress = new QProgressDialog(tr("Exporting..."), tr("Cancel"), 0, int(plan.jobs.size()), this);
    m_exportProgress->setWindowTitle(tr("Export"));
    m_exportProgress->setWindowModality(Qt::WindowModal);
    m_exportProgress->setMinimumDuration(300);
    m_exportProgress->setAutoClose(false);
    m_exportProgress->setAutoReset(false);

    // QFuture's own cancel drops the results of lines still being written, which would
    // leave files on disk that the project does not know about. Skip what is left instead.
    m_exportCancel = std::make_shared<std::atomic_bool>(false);
    connect(m_exportProgress, &QProgressDialog::canceled, this, [this] { *m_exportCancel = true; });

    m_exportWatcher.setFuture(QtConcurrent::mapped(plan.jobs, [cancel = m_exportCancel](const ExportJob& job) {
        if (*cancel) {
            ExportResult result;
            result.lineId = job.line.id;
            return result;
        }
        return LineExport::run(job);
    }));
    updateActions();
}

void MainWindow::generateSpeech(const QList<int>& rows, LineSpeech::Existing existing)
{
    if (rows.isEmpty() || !isIdle())
        return;
    if (const QString problem = SpeechEngine::current().problem(); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("Generate Speech"), problem);
        return;
    }
    if (m_projectPath.isEmpty() && !m_draftSpeech) {
        m_draftSpeech = std::make_unique<QTemporaryDir>(QDir::temp().filePath("QtVox-XXXXXX"));
        if (!m_draftSpeech->isValid()) {
            QMessageBox::warning(this, tr("Generate Speech"),
                tr("Cannot create a temporary folder: %1").arg(m_draftSpeech->errorString()));
            m_draftSpeech.reset();
            return;
        }
    }
    const QString folder = m_projectPath.isEmpty() ? m_draftSpeech->path()
                                                   : QFileInfo(m_projectPath).absoluteDir().filePath("speech");
    const LineSpeech::Plan plan = LineSpeech::plan(m_project, rows, folder, existing);
    m_speechErrors.clear();
    m_spoken = 0;
    for (const SpeechResult& failure : plan.failures) {
        m_speechErrors.append(tr("%1: %2").arg(m_project.lines[size_t(m_model->rowOf(failure.lineId))].fileName, failure.error));
        m_model->applySpeech(failure);
    }
    if (!plan.jobs.isEmpty() && !QDir().mkpath(folder)) {
        QMessageBox::warning(this, tr("Generate Speech"),
            tr("Cannot create the folder %1.").arg(QDir::toNativeSeparators(folder)));
        emit speechFinished();
        return;
    }

    stopPlayback();
    m_speechProgress = new QProgressDialog(tr("Generating speech..."), tr("Cancel"), 0, int(plan.jobs.size()), this);
    m_speechProgress->setWindowTitle(tr("Generate Speech"));
    m_speechProgress->setWindowModality(Qt::WindowModal);
    m_speechProgress->setMinimumDuration(300);
    m_speechProgress->setAutoClose(false);
    m_speechProgress->setAutoReset(false);
    m_speechCancel = std::make_shared<std::atomic_bool>(false);
    connect(m_speechProgress, &QProgressDialog::canceled, this, [this] { *m_speechCancel = true; });
    m_speechWatcher.setFuture(QtConcurrent::mapped(&m_speechPool, plan.jobs,
        [cancel = m_speechCancel](const SpeechJob& job) {
            if (*cancel) {
                SpeechResult result;
                result.lineId = job.lineId;
                return result;
            }
            return LineSpeech::run(job);
        }));
    updateActions();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!isIdle() || !maybeSave()) {
        event->ignore();
        return;
    }
    stopPlayback();
    saveLayout();
    event->accept();
}

void MainWindow::changeEvent(QEvent* event)
{
    // Files may have been changed or deleted in another app
    if (event->type() == QEvent::ActivationChange && isActiveWindow())
        m_model->refreshStatus();
    QMainWindow::changeEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!localPaths(event->mimeData()).isEmpty())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QStringList paths = localPaths(event->mimeData());
    event->acceptProposedAction();
    const auto project = std::find_if(paths.begin(), paths.end(), isProject);
    const auto script = std::find_if(paths.begin(), paths.end(), isScript);
    // Let the drop finish first; these can open windows
    QTimer::singleShot(0, this, [this, paths, project = project != paths.end() ? *project : QString(),
                                    script = script != paths.end() ? *script : QString()] {
        if (!project.isEmpty()) {
            openProject(project);
        } else if (!script.isEmpty()) {
            importScript(script);
        } else {
            QStringList files;
            for (const QString& path : paths) {
                if (isAudio(path))
                    files.append(path);
                else
                    matchRecordings(path);
            }
            addAudioFiles(files);
        }
    });
}

void MainWindow::setupIcons()
{
    QStyle* s = style();
    ui->actionNew->setIcon(s->standardIcon(QStyle::SP_FileIcon));
    ui->actionOpen->setIcon(s->standardIcon(QStyle::SP_DialogOpenButton));
    ui->actionSave->setIcon(s->standardIcon(QStyle::SP_DialogSaveButton));
    ui->actionImport->setIcon(s->standardIcon(QStyle::SP_FileDialogDetailedView));
    ui->actionAddAudio->setIcon(s->standardIcon(QStyle::SP_MediaVolume));
    ui->actionExportSelected->setIcon(s->standardIcon(QStyle::SP_DialogApplyButton));
    ui->actionExportAll->setIcon(s->standardIcon(QStyle::SP_DialogApplyButton));
    ui->playButton->setIcon(s->standardIcon(QStyle::SP_MediaPlay));
    ui->stopButton->setIcon(s->standardIcon(QStyle::SP_MediaStop));
}

void MainWindow::setupTable()
{
    ui->lineTable->setModel(m_model);
    ui->lineTable->setItemDelegate(new ChoiceDelegate(this));
    QHeaderView* header = ui->lineTable->horizontalHeader();
    header->setSectionResizeMode(LineListModel::Text, QHeaderView::Stretch);
    header->resizeSection(LineListModel::FileName, 220);
    header->resizeSection(LineListModel::Speaker, 130);
    header->resizeSection(LineListModel::Species, 90);
    header->resizeSection(LineListModel::TreatmentColumn, 90);
    header->resizeSection(LineListModel::Folder, 140);
    header->resizeSection(LineListModel::Audio, 200);
    header->resizeSection(LineListModel::Status, 150);
    ui->lineTable->verticalHeader()->setDefaultSectionSize(ui->lineTable->fontMetrics().height() + 10);

    m_folderMenu = new QMenu(tr("Voice &Folder"), this);
    for (const QString& folder : QStringList{ QString() } + Project::voiceFolders())
        connect(m_folderMenu->addAction(folder.isEmpty() ? tr("None") : folder), &QAction::triggered, this,
            [this, folder] { m_model->setFolder(selectedRows(), folder); });
    ui->menuLines->insertMenu(ui->actionStandard, m_folderMenu);
    ui->menuLines->insertAction(m_folderMenu->menuAction(), ui->actionStandard);
}

void MainWindow::setupConnections()
{
    connect(ui->actionNew, &QAction::triggered, this, &MainWindow::newProject);
    connect(ui->actionOpen, &QAction::triggered, this, &MainWindow::onOpen);
    connect(ui->actionSave, &QAction::triggered, this, &MainWindow::save);
    connect(ui->actionSaveAs, &QAction::triggered, this, &MainWindow::saveAs);
    connect(ui->actionExit, &QAction::triggered, this, &QWidget::close);

    connect(ui->actionAddAudio, &QAction::triggered, this, &MainWindow::onAddAudio);
    connect(ui->actionAddLine, &QAction::triggered, this, &MainWindow::onAddLine);
    connect(ui->actionSetAudio, &QAction::triggered, this, &MainWindow::onSetAudio);
    connect(ui->actionKeepAudio, &QAction::triggered, this, [this] { m_model->acceptAudio(selectedRows()); });
    connect(ui->actionGenerate, &QAction::triggered, this, &MainWindow::onGenerate);
    connect(ui->actionSpokenText, &QAction::triggered, this, &MainWindow::onSpokenText);
    connect(ui->actionSpeechSettings, &QAction::triggered, this, &MainWindow::onSpeechSettings);
    connect(ui->actionSpecies, &QAction::triggered, this, &MainWindow::onSpecies);
    connect(ui->actionPresets, &QAction::triggered, this, &MainWindow::onPresets);
    connect(ui->actionVoices, &QAction::triggered, this, [this] { openVoices(); });
    connect(ui->actionImport, &QAction::triggered, this, &MainWindow::onImport);
    connect(ui->actionMatch, &QAction::triggered, this, &MainWindow::onMatch);
    connect(ui->actionRadio, &QAction::triggered, this,
        [this] { m_model->setTreatment(selectedRows(), Treatment::Radio); });
    connect(ui->actionStandard, &QAction::triggered, this,
        [this] { m_model->setTreatment(selectedRows(), Treatment::Standard); });
    connect(ui->actionRemove, &QAction::triggered, this, &MainWindow::onRemove);
    connect(ui->actionReroll, &QAction::triggered, this, &MainWindow::onReroll);
    connect(ui->snippetEditor, &SnippetEditor::lineEdited, this, &MainWindow::onLineEdited);
    connect(ui->snippetEditor, &SnippetEditor::auditionRequested, this, &MainWindow::audition);
    connect(ui->snippetEditor, &SnippetEditor::seekRequested, this, [this](double seconds) {
        ui->snippetEditor->setPosition(seconds);
        if (m_player && !m_auditioning && m_player->playbackState() != QMediaPlayer::StoppedState)
            m_player->setPosition(qint64((seconds + (ui->originalCheck->isChecked() ? -m_preview.render.line.voiceStart : m_preview.render.mixOffset)) * 1000));
    });

    connect(ui->actionExportSelected, &QAction::triggered, this, [this] { onExport(selectedRows()); });
    connect(ui->actionExportAll, &QAction::triggered, this, [this] { onExport(allRows()); });
    connect(ui->actionOpenFolder, &QAction::triggered, this, &MainWindow::onOpenFolder);
    connect(ui->actionProjectSettings, &QAction::triggered, this, &MainWindow::onProjectSettings);

    connect(ui->actionOptions, &QAction::triggered, this, &MainWindow::onOptions);
    connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::onAbout);
    connect(ui->actionAboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);

    connect(m_model, &LineListModel::edited, this, [this] { setModified(true); });
    const auto countChanged = [this] {
        updateActions();
        // The hint shown without a selection depends on whether there are lines
        if (previewSource().isEmpty())
            updatePreview();
    };
    connect(m_model, &QAbstractItemModel::rowsInserted, this, countChanged);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, countChanged);
    connect(m_model, &QAbstractItemModel::dataChanged, this,
        [this] {
            // Exporting or editing the text should not interrupt playback
            if (previewSource() != m_previewSource)
                updatePreview();
            updateActions();
        });
    connect(ui->lineTable, &QWidget::customContextMenuRequested, this, &MainWindow::onTableMenu);
    connect(ui->lineTable->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateActions();
        updatePreview();
    });

    connect(&m_exportWatcher, &QFutureWatcherBase::resultReadyAt, this, [this](int index) {
        const ExportResult result = m_exportWatcher.resultAt(index);
        if (result.outcome == ExportResult::Outcome::Done) {
            ++m_exported;
        } else if (result.outcome == ExportResult::Outcome::Failed) {
            for (const Line& line : m_project.lines)
                if (line.id == result.lineId)
                    m_exportErrors.append(tr("%1: %2").arg(line.fileName, result.error));
        }
        m_model->applyResult(result);
    });
    connect(&m_exportWatcher, &QFutureWatcherBase::progressValueChanged, this, [this](int value) {
        if (m_exportProgress)
            m_exportProgress->setValue(value);
    });
    connect(&m_exportWatcher, &QFutureWatcherBase::finished, this, &MainWindow::onExportDone);

    connect(&m_speechWatcher, &QFutureWatcherBase::resultReadyAt, this, [this](int index) {
        const SpeechResult result = m_speechWatcher.resultAt(index);
        const int row = m_model->rowOf(result.lineId);
        if (result.outcome == SpeechResult::Outcome::Done)
            ++m_spoken;
        else if (result.outcome == SpeechResult::Outcome::Failed && row >= 0)
            m_speechErrors.append(tr("%1: %2").arg(m_project.lines[size_t(row)].fileName, result.error));
        m_model->applySpeech(result);
    });
    connect(&m_speechWatcher, &QFutureWatcherBase::progressValueChanged, this, [this](int value) {
        if (m_speechProgress)
            m_speechProgress->setValue(value);
    });
    connect(&m_speechWatcher, &QFutureWatcherBase::finished, this, &MainWindow::onSpeechDone);

    connect(m_previewTimer, &QTimer::timeout, this, &MainWindow::startPreview);
    connect(&m_previewWatcher, &QFutureWatcherBase::finished, this, &MainWindow::onPreviewLoaded);
    connect(ui->playButton, &QToolButton::clicked, this, &MainWindow::togglePlay);
    connect(ui->stopButton, &QToolButton::clicked, this, &MainWindow::stopPlayback);
    connect(ui->originalCheck, &QCheckBox::toggled, this, &MainWindow::showPreview);
    connect(ui->waveform, &WaveformView::seekRequested, this, [this](qint64 ms) {
        if (m_player && m_player->playbackState() != QMediaPlayer::StoppedState)
            m_player->setPosition(ms);
    });
    auto* space = new QShortcut(Qt::Key_Space, ui->lineTable, nullptr, nullptr, Qt::WidgetShortcut);
    connect(space, &QShortcut::activated, this, &MainWindow::togglePlay);
}

void MainWindow::restoreLayout()
{
    QSettings settings;
    restoreGeometry(settings.value("window/geometry").toByteArray());
    ui->mainSplitter->restoreState(settings.value("window/mainSplitter").toByteArray());
}

void MainWindow::saveLayout()
{
    QSettings settings;
    settings.setValue("window/geometry", saveGeometry());
    settings.setValue("window/mainSplitter", ui->mainSplitter->saveState());
}

void MainWindow::updateActions()
{
    const int selected = int(selectedRows().size());
    const bool idle = isIdle();
    ui->actionGenerate->setEnabled(selected > 0 && idle);
    ui->actionSpokenText->setEnabled(selected == 1);
    ui->actionSetAudio->setEnabled(selected == 1);
    ui->actionMatch->setEnabled(m_model->rowCount() > 0);
    ui->actionRadio->setEnabled(selected > 0);
    const QList<int> rows = selectedRows();
    ui->actionKeepAudio->setEnabled(std::any_of(rows.begin(), rows.end(),
        [this](int row) {
            const LineStatus status = m_project.status(m_project.lines[size_t(row)]);
            return status == LineStatus::TextChanged || status == LineStatus::SpeechChanged;
        }));
    ui->actionStandard->setEnabled(selected > 0);
    const bool subfolders = m_project.exportSettings.subfolders;
    m_folderMenu->setEnabled(selected > 0 && subfolders);
    ui->lineTable->setColumnHidden(LineListModel::Folder, !subfolders);
    ui->actionRemove->setEnabled(selected > 0);
    ui->actionReroll->setEnabled(std::any_of(rows.begin(), rows.end(), [this](int row) {
        const Line& line = m_project.lines[size_t(row)];
        return m_project.hasAlienTrack(line) && !line.audioPath.isEmpty();
    }));
    ui->actionExportSelected->setEnabled(selected > 0 && idle);
    ui->actionExportAll->setEnabled(m_model->rowCount() > 0 && idle);
    ui->actionOpenFolder->setEnabled(!m_project.exportSettings.folder.isEmpty());
}

void MainWindow::updateTitle()
{
    const QString name = m_projectPath.isEmpty() ? tr("Untitled") : QFileInfo(m_projectPath).fileName();
    setWindowTitle(tr("%1[*] - QtVox").arg(name));
}

void MainWindow::setModified(bool modified)
{
    setWindowModified(modified);
}

void MainWindow::newProject()
{
    if (!maybeSave())
        return;
    m_project = emptyProject(SoundLibrary::load());
    projectReplaced(QString());
}

void MainWindow::onOpen()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open Project"),
        QSettings().value("paths/lastProjectDir").toString(), projectFilter());
    if (!path.isEmpty())
        openProject(path);
}

bool MainWindow::save()
{
    return m_projectPath.isEmpty() ? saveAs() : saveTo(m_projectPath);
}

bool MainWindow::saveAs()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Save Project"),
        m_projectPath.isEmpty() ? QSettings().value("paths/lastProjectDir").toString() : m_projectPath, projectFilter());
    if (path.isEmpty())
        return false;
    if (!isProject(path))
        path += ".qtvox";
    return saveTo(path);
}

bool MainWindow::saveTo(const QString& path)
{
    QString error;
    QHash<QString, QString> moved;
    const bool previewCurrent = previewSource() == m_previewSource;
    if (m_draftSpeech) {
        m_previewWatcher.waitForFinished();     // It may be reading one of the files
        if (!LineSpeech::copyAudio(m_project, m_draftSpeech->path(), QFileInfo(path).absoluteDir().filePath("speech"),
                moved, &error)) {
            QMessageBox::warning(this, tr("Save Project"), error);
            return false;
        }
        m_model->moveAudio(moved);
    }
    if (!m_project.save(path, &error)) {
        QHash<QString, QString> back;
        for (auto it = moved.constBegin(); it != moved.constEnd(); ++it) {
            back.insert(it.value(), it.key());
            QFile::remove(it.value());
        }
        m_model->moveAudio(back);
        QMessageBox::warning(this, tr("Save Project"), error);
        return false;
    }
    m_draftSpeech.reset();
    // The same sound from another place
    if (!moved.isEmpty() && previewCurrent) {
        m_previewSource = previewSource();
        m_previewVoice = previewSource(false);
    }
    m_projectPath = path;
    updateTitle();
    setModified(false);
    addRecentFile(path);
    statusBar()->showMessage(tr("Saved %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

bool MainWindow::maybeSave()
{
    if (!isWindowModified())
        return true;
    QMessageBox box(QMessageBox::Question, tr("Unsaved Changes"), tr("Save the changes to this project?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setDefaultButton(QMessageBox::Save);
    if (m_draftSpeech)
        box.setInformativeText(tr("The speech generated for it will be deleted if you do not."));
    const int answer = box.exec();
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::projectReplaced(const QString& path)
{
    m_previewWatcher.waitForFinished();
    m_draftSpeech.reset();
    m_projectPath = path;
    m_undo->clear();
    m_model->setProject(&m_project);
    updateTitle();
    setModified(false);
    updateActions();
    updatePreview();
}

void MainWindow::onAddAudio()
{
    QSettings settings;
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Add Audio Files"),
        settings.value("paths/lastAudioDir").toString(), audioFilter());
    if (paths.isEmpty())
        return;
    settings.setValue("paths/lastAudioDir", QFileInfo(paths.first()).absolutePath());
    addAudioFiles(paths);
}

void MainWindow::onAddLine()
{
    Line line;
    // The first name no line has yet
    for (int n = 1;; ++n) {
        line.fileName = QString("line_%1").arg(n, 3, 10, QChar('0'));
        const bool taken = std::any_of(m_project.lines.begin(), m_project.lines.end(),
            [&line](const Line& l) { return l.fileName.compare(line.fileName, Qt::CaseInsensitive) == 0; });
        if (!taken)
            break;
    }
    m_model->addLines({ line });
    const QModelIndex index = m_model->index(m_model->rowCount() - 1, LineListModel::FileName);
    ui->lineTable->setCurrentIndex(index);
    ui->lineTable->edit(index);
}

void MainWindow::onSetAudio()
{
    const QList<int> rows = selectedRows();
    if (rows.size() != 1)
        return;
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, tr("Choose Audio"),
        settings.value("paths/lastAudioDir").toString(), audioFilter());
    if (path.isEmpty())
        return;
    settings.setValue("paths/lastAudioDir", QFileInfo(path).absolutePath());
    m_model->setAudio(rows.first(), path);
}

void MainWindow::onImport()
{
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Script"),
        settings.value("paths/lastScriptDir").toString(), tr("Scripts (*.txt *.csv *.tsv);;All files (*)"));
    if (path.isEmpty())
        return;
    settings.setValue("paths/lastScriptDir", QFileInfo(path).absolutePath());
    importScript(path);
}

void MainWindow::onMatch()
{
    QSettings settings;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Match Recordings"),
        settings.value("paths/lastAudioDir").toString());
    if (folder.isEmpty())
        return;
    settings.setValue("paths/lastAudioDir", folder);
    matchRecordings(folder);
}

void MainWindow::onRemove()
{
    const QList<int> rows = selectedRows();
    if (rows.isEmpty())
        return;
    const auto answer = QMessageBox::question(this, tr("Remove Lines"),
        tr("Remove %n line(s) from the project? Audio files are not deleted.", nullptr, int(rows.size())));
    if (answer == QMessageBox::Yes)
        m_model->removeRows(rows);
}

void MainWindow::onReroll()
{
    QList<int> rows;
    bool edited = false;
    for (const int row : selectedRows()) {
        const Line& line = m_project.lines[size_t(row)];
        if (!m_project.hasAlienTrack(line) || line.audioPath.isEmpty())
            continue;
        rows.append(row);
        edited = edited || line.snippetsEdited;
    }
    if (rows.isEmpty())
        return;
    if (edited && QMessageBox::question(this, tr("Reroll Snippets"),
            tr("Some of these lines have snippets placed by hand. Reroll them too? Locked snippets stay.")) != QMessageBox::Yes)
        return;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList failed;
    m_undo->beginMacro(tr("Reroll Snippets"));
    for (const int row : rows) {
        const Line before = m_project.lines[size_t(row)];
        Line after = before;
        AudioBuffer original;
        const LineSound sound = m_project.soundFor(before);
        const auto pack = sound.packs.isEmpty() ? nullptr : SnippetPack::get(sound.packs, sound.snippetSettings);
        if (!pack || !AudioFile::load(before.audioPath, original)) {
            failed.append(before.fileName);
            continue;
        }
        AlienTrack::rerollLine(after, original, *pack, sound.placement);
        after.snippetsEdited = std::any_of(after.snippets.begin(), after.snippets.end(),
            [](const SnippetPlacement& p) { return p.locked; });
        editTrack(before, after, tr("Reroll Line"));
    }
    m_undo->endMacro();
    QApplication::restoreOverrideCursor();
    statusBar()->showMessage(failed.isEmpty() ? tr("Rerolled %n line(s)", nullptr, int(rows.size()))
                                              : tr("Could not read the audio of: %1").arg(failed.join(", ")));
}

void MainWindow::editTrack(const Line& before, const Line& after, const QString& description)
{
    m_undo->push(new TrackCommand(m_model, before, after, description));
}

void MainWindow::onLineEdited(const Line& line, const QString& description)
{
    const int row = m_model->rowOf(line.id);
    if (row >= 0)
        editTrack(m_project.lines[size_t(row)], line, description);
}

void MainWindow::onTableMenu(const QPoint& position)
{
    QMenu menu(this);
    menu.addAction(ui->actionGenerate);
    menu.addAction(ui->actionSpokenText);
    menu.addSeparator();
    menu.addAction(ui->actionSetAudio);
    menu.addAction(ui->actionKeepAudio);
    menu.addAction(ui->actionRadio);
    menu.addAction(ui->actionStandard);
    menu.addMenu(m_folderMenu);
    menu.addAction(ui->actionReroll);
    menu.addSeparator();
    menu.addAction(ui->actionExportSelected);
    menu.addSeparator();
    menu.addAction(ui->actionRemove);
    menu.exec(ui->lineTable->viewport()->mapToGlobal(position));
}

QList<int> MainWindow::selectedRows() const
{
    QList<int> rows;
    const QModelIndexList indexes = ui->lineTable->selectionModel()->selectedRows();
    for (const QModelIndex& index : indexes)
        rows.append(index.row());
    std::sort(rows.begin(), rows.end());
    return rows;
}

QList<int> MainWindow::allRows() const
{
    QList<int> rows(m_model->rowCount());
    std::iota(rows.begin(), rows.end(), 0);
    return rows;
}

bool MainWindow::isIdle() const
{
    return !m_exportWatcher.isRunning() && !m_speechWatcher.isRunning();
}

void MainWindow::onGenerate()
{
    const QList<int> rows = selectedRows();
    int recordings = 0, current = 0;
    for (const int row : rows) {
        const Line& line = m_project.lines[size_t(row)];
        if (LineSpeech::isNeeded(m_project, line))
            continue;
        ++(line.speechKey.isEmpty() ? recordings : current);
    }
    auto existing = LineSpeech::Existing::Needed;
    if (rows.size() == 1 && current == 1) {
        existing = LineSpeech::Existing::Replace;   // Another take
    } else if (recordings + current > 0) {
        QStringList details;
        if (recordings > 0)
            details.append(tr("%n of these lines use a recording. The file stays on disk, but the line will use the speech instead.",
                nullptr, recordings));
        if (current > 0)
            details.append(tr("%n of these lines already have speech that is up to date.", nullptr, current));
        QMessageBox box(QMessageBox::Question, tr("Generate Speech"), tr("Replace the audio these lines already have?"),
            QMessageBox::Cancel, this);
        const auto* replace = box.addButton(tr("&Replace All"), QMessageBox::AcceptRole);
        auto* needed = box.addButton(tr("&Only What Is Needed"), QMessageBox::AcceptRole);
        needed->setEnabled(recordings + current < rows.size());
        box.setInformativeText(details.join('\n'));
        box.exec();
        if (box.clickedButton() == replace)
            existing = LineSpeech::Existing::Replace;
        else if (box.clickedButton() != needed)
            return;
    }
    generateSpeech(rows, existing);
}

void MainWindow::onSpeechDone()
{
    m_speechProgress->deleteLater();
    m_speechProgress = nullptr;
    updateActions();
    const auto check = std::count_if(m_project.lines.begin(), m_project.lines.end(), [this](const Line& line) {
        return !line.speechKey.isEmpty() && !m_project.spokenTextFor(line).notes.isEmpty();
    });
    QString summary = tr("Generated %n line(s).", nullptr, m_spoken);
    if (check > 0)
        summary += ' ' + tr("%n line(s) had something left out or guessed; point at the text to see it.", nullptr, int(check));
    statusBar()->showMessage(summary);
    if (!m_speechErrors.isEmpty()) {
        QStringList shown = m_speechErrors.mid(0, MaxErrorsShown);
        if (m_speechErrors.size() > MaxErrorsShown)
            shown.append(tr("...and %n more", nullptr, int(m_speechErrors.size()) - MaxErrorsShown));
        auto* box = new QMessageBox(QMessageBox::Warning, tr("Generate Speech"),
            tr("%n line(s) could not be generated.", nullptr, int(m_speechErrors.size())), QMessageBox::Ok, this);
        box->setInformativeText(shown.join('\n'));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    }
    emit speechFinished();
}

void MainWindow::onSpokenText()
{
    const QList<int> rows = selectedRows();
    if (rows.size() != 1)
        return;
    SpokenTextDialog dialog(m_project, m_project.lines[size_t(rows.first())], this);
    connect(&dialog, &SpokenTextDialog::auditionRequested, this, &MainWindow::audition);
    if (dialog.exec() == QDialog::Accepted)
        m_model->setSpeech(rows.first(), dialog.spokenText(), dialog.voice());
    unloadPlayer();
}

void MainWindow::onSpeechSettings()
{
    SpeechSettingsDialog dialog(m_project.speech, m_project.sounds.speciesNames(), this);
    connect(&dialog, &SpeechSettingsDialog::auditionRequested, this, &MainWindow::audition);
    if (dialog.exec() == QDialog::Accepted) {
        m_project.speech = dialog.settings();
        rememberSpeech(m_project.speech);
        setModified(true);
        m_model->refreshStatus();
        updateActions();
    }
    unloadPlayer();
}

void MainWindow::openVoices(const QString& download)
{
    VoicesDialog dialog(this);
    if (!download.isEmpty())
        QTimer::singleShot(0, &dialog, [&dialog, download] { dialog.startDownload(download); });
    dialog.exec();
    if (dialog.downloaded().isEmpty())
        return;
    // Ready to generate without another trip to the settings
    bool changed = false;
    for (const QString& species : m_project.sounds.speciesNames()) {
        VoiceSettings& voice = m_project.speech.voices[species];
        if (voice.voice.isEmpty()) {
            voice.voice = dialog.downloaded().first();
            changed = true;
        }
    }
    if (!changed)
        return;
    rememberSpeech(m_project.speech);
    if (!m_project.lines.empty())
        setModified(true);
    m_model->refreshStatus();
    statusBar()->showMessage(tr("Species without a voice now use %1. Change it in Tools > Speech Settings.")
        .arg(dialog.downloaded().first()));
}

void MainWindow::offerVoice()
{
    QSettings settings;
    const QList<RecommendedVoice> voices = VoiceLibrary::recommended();
    if (settings.value("speech/voiceOffered").toBool() || voices.isEmpty() || !VoiceLibrary::installed().isEmpty()
        || !SpeechEngine::current().problem().isEmpty())
        return;
    settings.setValue("speech/voiceOffered", true);
    const RecommendedVoice& first = voices.first();
    QMessageBox box(QMessageBox::Question, tr("Voices"),
        tr("QtVox can read lines aloud, but it needs a voice first. Download the recommended one?"), QMessageBox::NoButton, this);
    box.setInformativeText(tr("%1\n%2\n%3 MB from huggingface.co. License: %4\n\nYou can also do this later in Tools > Voices.")
        .arg(first.offer.name, first.note).arg(double(first.offer.size()) / 1e6, 0, 'f', 0).arg(first.license()));
    const auto* download = box.addButton(tr("&Download"), QMessageBox::AcceptRole);
    const auto* listen = box.addButton(tr("&Listen to Voices..."), QMessageBox::ActionRole);
    box.setEscapeButton(box.addButton(tr("&Not Now"), QMessageBox::RejectRole));
    box.exec();
    if (box.clickedButton() == download)
        openVoices(first.offer.name);
    else if (box.clickedButton() == listen)
        openVoices();
}

void MainWindow::onSpecies()
{
    reloadSounds();
    QSet<QString> inUse;
    for (const Line& line : m_project.lines)
        inUse.insert(line.species);
    SpeciesDialog dialog(m_project.sounds, inUse, SoundLibrary::folder(), this);
    connect(&dialog, &SpeciesDialog::auditionRequested, this, &MainWindow::audition);
    if (dialog.exec() == QDialog::Accepted && soundsChanged(dialog.setup())) {
        const QHash<QString, QString> renamed = dialog.renamed();
        QMap<QString, VoiceSettings> voices;
        for (auto it = m_project.speech.voices.begin(); it != m_project.speech.voices.end(); ++it)
            voices.insert(renamed.value(it.key(), it.key()), it.value());
        if (m_project.speech.voices.keys() != voices.keys()) {
            m_project.speech.voices = voices;
            rememberSpeech(m_project.speech);
            setModified(true);
        }
        m_model->renameSpecies(renamed);
        m_model->refreshStatus();
        updateActions();
        updatePreview();
    }
    unloadPlayer();
}

void MainWindow::onPresets()
{
    reloadSounds();
    const QList<int> rows = selectedRows();
    std::optional<Line> line;
    if (rows.size() == 1)
        line = m_project.lines[size_t(rows.first())];
    PresetsDialog dialog(m_project.sounds, line, SoundLibrary::folder(), this);
    connect(&dialog, &PresetsDialog::auditionRequested, this, &MainWindow::audition);
    connect(&dialog, &PresetsDialog::stopRequested, this, &MainWindow::unloadPlayer);
    if (dialog.exec() == QDialog::Accepted)
        soundsChanged(dialog.setup());
    unloadPlayer();
}

void MainWindow::reloadSounds()
{
    const SoundSetup library = SoundLibrary::load();
    if (soundsJson(library) == soundsJson(m_project.sounds))
        return;
    m_project.sounds = library;
    ++m_soundRevision;
    m_model->refreshStatus();
    updatePreview();
}

bool MainWindow::soundsChanged(const SoundSetup& sounds)
{
    QString error;
    if (!SoundLibrary::save(sounds, &error)) {
        QMessageBox::warning(this, tr("Species and Presets"), error);
        return false;
    }
    // The project only holds what its lines use
    QSet<QString> used;
    for (const Line& line : m_project.lines)
        used.insert(line.species);
    const bool affected = soundsJson(m_project.sounds.usedBy(used)) != soundsJson(sounds.usedBy(used));
    m_project.sounds = sounds;
    ++m_soundRevision;
    if (affected)
        setModified(true);
    m_model->refreshStatus();
    updateActions();
    updatePreview();
    return true;
}

void MainWindow::onExport(const QList<int>& rows)
{
    if (rows.isEmpty() || (m_project.exportSettings.folder.isEmpty() && !chooseExportFolder()))
        return;

    auto existing = LineExport::Existing::Replace;
    if (const int count = LineExport::countExisting(m_project, rows)) {
        QMessageBox box(QMessageBox::Question, tr("Export"),
            tr("%n file(s) already exist in the export folder.", nullptr, count), QMessageBox::Cancel, this);
        const auto* changed = box.addButton(tr("Replace &Changed"), QMessageBox::AcceptRole);
        const auto* all = box.addButton(tr("Replace &All"), QMessageBox::AcceptRole);
        const auto* skip = box.addButton(tr("&Skip Existing"), QMessageBox::AcceptRole);
        box.setInformativeText(tr("Replace Changed leaves files alone if exporting them again would give the same result."));
        box.exec();
        if (box.clickedButton() == changed)
            existing = LineExport::Existing::ReplaceChanged;
        else if (box.clickedButton() == skip)
            existing = LineExport::Existing::Skip;
        else if (box.clickedButton() != all)
            return;
    }
    exportRows(rows, existing);
}

bool MainWindow::chooseExportFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Export Folder"),
        QSettings().value("paths/lastExportDir").toString());
    if (folder.isEmpty())
        return false;
    QSettings().setValue("paths/lastExportDir", folder);
    m_project.exportSettings.folder = QDir::cleanPath(folder);
    setModified(true);
    m_model->refreshStatus();
    updateActions();
    return true;
}

void MainWindow::onExportDone()
{
    const bool cancelled = m_exportCancel && *m_exportCancel;
    if (m_exportProgress) {
        m_exportProgress->hide();
        m_exportProgress->deleteLater();
        m_exportProgress = nullptr;
    }
    updateActions();

    QStringList parts{ tr("%n line(s) exported", nullptr, m_exported) };
    if (m_exportSkipped > 0)
        parts.append(tr("%n skipped", nullptr, m_exportSkipped));
    if (!m_exportErrors.isEmpty())
        parts.append(tr("%n failed", nullptr, int(m_exportErrors.size())));
    if (cancelled)
        parts.append(tr("cancelled"));
    statusBar()->showMessage(parts.join(", "));

    if (!m_exportErrors.isEmpty()) {
        QStringList shown = m_exportErrors.mid(0, MaxErrorsShown);
        if (m_exportErrors.size() > shown.size())
            shown.append(tr("...and %n more", nullptr, int(m_exportErrors.size() - shown.size())));
        auto* box = new QMessageBox(QMessageBox::Warning, tr("Export"),
            tr("%n line(s) could not be exported.", nullptr, int(m_exportErrors.size())), QMessageBox::Ok, this);
        box->setInformativeText(shown.join('\n'));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    }
    emit exportFinished();
}

void MainWindow::onOpenFolder()
{
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(m_project.exportSettings.folder)))
        statusBar()->showMessage(tr("Could not open the export folder."));
}

void MainWindow::onProjectSettings()
{
    ProjectSettingsDialog dialog(m_project.exportSettings, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_project.exportSettings = dialog.settings();
    setModified(true);
    m_model->refreshStatus();
    updateActions();
    if (previewSource() != m_previewSource)
        updatePreview();
}

QString MainWindow::previewSource(bool withTrack) const
{
    const QList<int> rows = selectedRows();
    if (rows.size() != 1)
        return QString();
    const Line& line = m_project.lines[size_t(rows.first())];
    QString source = QString("%1|%2|%3|%4").arg(line.id).arg(int(line.treatment)).arg(line.species, line.audioPath);
    // Generating again writes the same file
    source += '|' + Project::audioStamp(line.audioPath);
    source += '|' + QString::number(m_soundRevision);
    if (withTrack && m_project.hasAlienTrack(line)) {
        source += '|' + QString::number(line.voiceStart);
        for (const SnippetPlacement& s : line.snippets)
            source += QString("|%1|%2|%3|%4").arg(s.snippet).arg(s.start).arg(s.gainDb).arg(int(s.locked));
    }
    return source;
}

void MainWindow::updatePreview()
{
    m_previewSource = previewSource();
    ++m_previewRequest;
    unloadPlayer();

    // Editing the track keeps the timeline up while the sound catches up
    const QString voice = previewSource(false);
    if (!voice.isEmpty() && voice == m_previewVoice && showsTrack()) {
        const Line& line = m_project.lines[size_t(selectedRows().first())];
        // A cleared track is about to be filled again
        if (!line.snippets.empty() || line.snippetsEdited)
            ui->snippetEditor->setTrack(line, m_project.soundFor(line).placement);
        m_previewTimer->start();
        return;
    }
    m_previewVoice = voice;
    m_playWhenReady = false;
    m_preview = Preview();
    ui->snippetEditor->hide();
    ui->waveform->show();
    ui->previewInfo->clear();
    ui->playButton->setEnabled(false);
    ui->stopButton->setEnabled(false);

    const QList<int> rows = selectedRows();
    m_previewTimer->stop();
    if (rows.size() != 1) {
        ui->waveform->setMessage(m_model->rowCount() == 0
            ? tr("Import a script or add audio files, or drop them here") : tr("Select one line to preview it"));
    } else if (m_project.lines[size_t(rows.first())].audioPath.isEmpty()) {
        ui->waveform->setMessage(tr("This line has no audio yet"));
    } else {
        ui->waveform->setMessage(tr("Loading..."));
        m_previewTimer->start();
    }
}

void MainWindow::startPreview()
{
    if (m_previewWatcher.isRunning()) {
        m_previewQueued = true;
        return;
    }
    const QList<int> rows = selectedRows();
    if (rows.size() != 1)
        return;
    const Line& line = m_project.lines[size_t(rows.first())];
    m_previewWatcher.setFuture(QtConcurrent::run([request = m_previewRequest, line, sound = m_project.soundFor(line)] {
        Preview preview;
        preview.request = request;
        LineRender::render(line, sound, preview.render, &preview.error);
        return preview;
    }));
}

void MainWindow::onPreviewLoaded()
{
    const Preview preview = m_previewWatcher.result();
    if (m_previewQueued) {
        m_previewQueued = false;
        startPreview();
    }
    if (preview.request != m_previewRequest)
        return;
    m_preview = preview;
    if (preview.render.filled) {
        // Not an edit to undo: a line without a track just gets one. Taken as shown before
        // the model reports it, so it does not start another preview.
        const Line& line = preview.render.line;
        Line& stored = m_project.lines[size_t(m_model->rowOf(line.id))];
        stored.snippets = line.snippets;
        stored.voiceStart = line.voiceStart;
        m_previewSource = previewSource();
        m_model->setTrack(line.id, line.snippets, line.voiceStart, false);
    }
    showPreview();
    if (m_playWhenReady) {
        m_playWhenReady = false;
        togglePlay();
    }
    emit previewReady();
}

// Shows whichever of the two versions is picked
void MainWindow::showPreview()
{
    if (m_preview.request == 0)
        return;
    unloadPlayer();
    const LineRender& render = m_preview.render;
    const AudioBuffer& buffer = ui->originalCheck->isChecked() ? render.original : render.processed;
    const bool track = render.pack != nullptr;
    ui->waveform->setVisible(!track);
    ui->snippetEditor->setVisible(track);
    if (track)
        ui->snippetEditor->setLine(render.line, render.original, render.pack, m_project.soundFor(render.line).placement);
    ui->playButton->setEnabled(!buffer.empty());
    ui->stopButton->setEnabled(!buffer.empty());
    if (buffer.empty()) {
        // The timeline has no room for a message
        ui->previewInfo->setText(track ? m_preview.error : QString());
        ui->waveform->setMessage(m_preview.error);
        return;
    }
    ui->waveform->setAudio(buffer);

    const double peak = Dsp::peakDb(buffer);
    QString info = tr("%1 s, peak %2 dB").arg(double(buffer.size()) / SampleRate, 0, 'f', 2).arg(peak, 0, 'f', 1);
    if (peak > 0.05)
        info += tr(" (clips in game)");
    ui->previewInfo->setText(info);
}

void MainWindow::togglePlay()
{
    if (!ui->playButton->isEnabled())
        return;
    if (m_player && !m_auditioning && m_player->playbackState() == QMediaPlayer::PlayingState) {
        m_player->pause();
        return;
    }
    // An edit is still being worked in
    if (m_previewTimer->isActive() || m_preview.request != m_previewRequest) {
        m_playWhenReady = true;
        return;
    }
    if (m_auditioning)
        unloadPlayer();
    play(ui->originalCheck->isChecked() ? m_preview.render.original : m_preview.render.processed);
}

// Carries on with the audio already loaded, if there is any
void MainWindow::play(const AudioBuffer& audio)
{
    if (!m_player) {
        m_player = new QMediaPlayer(this);
        m_audioOutput = new QAudioOutput(this);
        m_playBuffer = new QBuffer(this);
        m_player->setAudioOutput(m_audioOutput);
        connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
            ui->playButton->setIcon(style()->standardIcon(state == QMediaPlayer::PlayingState
                ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
            if (state == QMediaPlayer::StoppedState)
                onPosition(0);
        });
        connect(m_player, &QMediaPlayer::positionChanged, this, &MainWindow::onPosition);
        connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& text) {
            statusBar()->showMessage(tr("Could not play the line: %1").arg(text));
        });
    }
    if (!m_playBuffer->isOpen()) {
        m_playBuffer->setData(AudioFile::toWav(audio));
        m_playBuffer->open(QIODevice::ReadOnly);
        // The name tells the backend what format to expect
        m_player->setSourceDevice(m_playBuffer, QUrl("preview.wav"));
    }
    m_player->play();
}

void MainWindow::audition(const AudioBuffer& audio)
{
    unloadPlayer();
    m_auditioning = true;
    play(audio);
}

void MainWindow::onPosition(qint64 ms)
{
    if (m_auditioning)
        return;
    ui->waveform->setPosition(ms);
    if (!showsTrack())
        return;
    const LineRender& render = m_preview.render;
    const double shift = ui->originalCheck->isChecked() ? render.line.voiceStart : -render.mixOffset;
    ui->snippetEditor->setPosition(ms == 0 ? 0.0 : double(ms) / 1000.0 + shift);
}

bool MainWindow::showsTrack() const
{
    return m_preview.request != 0 && m_preview.render.pack != nullptr;
}

void MainWindow::stopPlayback()
{
    if (m_player)
        m_player->stop();
}

// Lets go of the audio being played, so the next play loads the current one
void MainWindow::unloadPlayer()
{
    if (m_player) {
        m_player->stop();
        m_player->setSourceDevice(nullptr);
        m_playBuffer->close();
    }
    m_auditioning = false;
}

void MainWindow::addRecentFile(const QString& path)
{
    QSettings settings;
    const QString native = QDir::toNativeSeparators(path);
    settings.setValue("paths/lastProjectDir", QFileInfo(path).absolutePath());
    QStringList files = settings.value("recentFiles").toStringList();
    files.removeAll(native);
    files.prepend(native);
    settings.setValue("recentFiles", files.mid(0, MaxRecentFiles));
    updateRecentMenu();
}

void MainWindow::removeRecentFile(const QString& path)
{
    QSettings settings;
    QStringList files = settings.value("recentFiles").toStringList();
    files.removeAll(QDir::toNativeSeparators(path));
    settings.setValue("recentFiles", files);
    updateRecentMenu();
}

void MainWindow::updateRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = QSettings().value("recentFiles").toStringList();
    for (const QString& path : files) {
        QString label = path;
        QAction* action = m_recentMenu->addAction(label.replace('&', "&&"));
        // Queued, because opening rebuilds this menu and deletes the action that fired
        connect(action, &QAction::triggered, this,
            [this, path] { openProject(QDir::fromNativeSeparators(path)); }, Qt::QueuedConnection);
    }
    m_recentMenu->setEnabled(!files.isEmpty());
}

void MainWindow::onOptions()
{
    OptionsDialog dialog(this);
    dialog.exec();
}

void MainWindow::onAbout()
{
    QMessageBox::about(this, tr("About QtVox"),
        tr("<h3>QtVox %1</h3>"
           "<p>A voice line processor and generator for FreeSpace Open.</p>"
           "<p>Licensed under the GNU GPL v3.</p>")
            .arg(QCoreApplication::applicationVersion()));
}
