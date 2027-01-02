#pragma once

#include <QFutureWatcher>
#include <QList>
#include <QMainWindow>
#include <QThreadPool>

#include <atomic>
#include <memory>

#include "Audio/AudioBuffer.h"
#include "Project/LineExport.h"
#include "Project/LineRender.h"
#include "Project/Project.h"
#include "Speech/LineSpeech.h"

class LineListModel;
class QAudioOutput;
class QBuffer;
class QMediaPlayer;
class QMenu;
class QProgressDialog;
class QTemporaryDir;
class QTimer;
class QUndoStack;
namespace Ui { class MainWindow; }

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // Asks about unsaved changes first
    void openProject(const QString& path);

    void addAudioFiles(const QStringList& paths);
    void importScript(const QString& path);
    void matchRecordings(const QString& folder);
    // Speaks lines into a "speech" folder beside the project, or a temporary one until it is saved
    void generateSpeech(const QList<int>& rows, LineSpeech::Existing existing);
    void exportRows(const QList<int>& rows, LineExport::Existing existing);
    bool saveTo(const QString& path);
    // The first time QtVox runs without a voice
    void offerVoice();

signals:
    void exportFinished();
    void speechFinished();
    void previewReady();

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct Preview {
        int request = 0;
        LineRender render;
        QString error;
    };

    void setupIcons();
    void setupTable();
    void setupConnections();
    void restoreLayout();
    void saveLayout();
    void updateActions();
    void updateTitle();
    void setModified(bool modified);

    void newProject();
    void onOpen();
    bool save();
    bool saveAs();
    bool maybeSave();
    void projectReplaced(const QString& path);

    void onAddAudio();
    void onAddLine();
    void onSetAudio();
    void onImport();
    void onMatch();
    void onRemove();
    void onReroll();
    void editTrack(const Line& before, const Line& after, const QString& description);
    void onLineEdited(const Line& line, const QString& description);
    void onTableMenu(const QPoint& position);
    QList<int> selectedRows() const;
    QList<int> allRows() const;

    void onGenerate();
    void onSpokenText();
    void onSpeechSettings();
    void onSpecies();
    void onPresets();
    bool soundsChanged(const SoundSetup& sounds);
    // Another QtVox window may have changed them
    void reloadSounds();
    void openVoices(const QString& download = QString());
    void onSpeechDone();
    // Nothing long is running
    bool isIdle() const;
    void onExport(const QList<int>& rows);
    bool chooseExportFolder();
    void onExportDone();
    void onOpenFolder();
    void onProjectSettings();

    // Changes when the selected line would sound different. Without the track, only when it
    // is a different line or voice.
    QString previewSource(bool withTrack = true) const;
    void updatePreview();
    void startPreview();
    void onPreviewLoaded();
    void showPreview();
    void togglePlay();
    void stopPlayback();
    void play(const AudioBuffer& audio);
    void audition(const AudioBuffer& audio);
    void onPosition(qint64 ms);
    bool showsTrack() const;
    void unloadPlayer();

    void addRecentFile(const QString& path);
    void removeRecentFile(const QString& path);
    void updateRecentMenu();

    void onOptions();
    void onAbout();

    Ui::MainWindow* ui;
    Project m_project;
    LineListModel* m_model;
    QMenu* m_folderMenu = nullptr;
    QMenu* m_recentMenu;
    QString m_projectPath;
    std::unique_ptr<QTemporaryDir> m_draftSpeech;   // Until the project has a place

    QFutureWatcher<ExportResult> m_exportWatcher;
    std::shared_ptr<std::atomic_bool> m_exportCancel;
    QProgressDialog* m_exportProgress = nullptr;
    QStringList m_exportErrors;
    int m_exported = 0;
    int m_exportSkipped = 0;

    QThreadPool m_speechPool;       // One thread: a voice already uses every core
    QFutureWatcher<SpeechResult> m_speechWatcher;
    std::shared_ptr<std::atomic_bool> m_speechCancel;
    QProgressDialog* m_speechProgress = nullptr;
    QStringList m_speechErrors;
    int m_spoken = 0;

    // One preview loads at a time; results for anything but the newest request are dropped
    QFutureWatcher<Preview> m_previewWatcher;
    QTimer* m_previewTimer;
    int m_previewRequest = 0;
    bool m_previewQueued = false;
    Preview m_preview;
    int m_soundRevision = 0;        // Counts changes to species and presets
    QString m_previewSource;
    QString m_previewVoice;         // previewSource() without the track
    bool m_playWhenReady = false;
    bool m_auditioning = false;     // Playing a snippet from the library, not the line

    QUndoStack* m_undo;

    QMediaPlayer* m_player = nullptr;   // Created on first play
    QAudioOutput* m_audioOutput = nullptr;
    QBuffer* m_playBuffer = nullptr;
};
