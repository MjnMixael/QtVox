#pragma once

#include <QFutureWatcher>
#include <QList>
#include <QMainWindow>

#include <atomic>
#include <memory>

#include "Audio/AudioBuffer.h"
#include "Project/LineExport.h"
#include "Project/Project.h"

class LineListModel;
class QAudioOutput;
class QBuffer;
class QMediaPlayer;
class QMenu;
class QProgressDialog;
class QTimer;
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
    void exportRows(const QList<int>& rows, LineExport::Existing existing);

signals:
    void exportFinished();
    void previewReady();

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct Preview {
        int request = 0;
        AudioBuffer original;
        AudioBuffer processed;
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
    bool saveTo(const QString& path);
    bool maybeSave();
    void projectReplaced(const QString& path);

    void onAddAudio();
    void onAddLine();
    void onSetAudio();
    void onImport();
    void onMatch();
    void onRemove();
    void onTableMenu(const QPoint& position);
    QList<int> selectedRows() const;
    QList<int> allRows() const;

    void onExport(const QList<int>& rows);
    bool chooseExportFolder();
    void onExportDone();
    void onOpenFolder();
    void onProjectSettings();

    // Changes when the selected line would sound different
    QString previewSource() const;
    void updatePreview();
    void startPreview();
    void onPreviewLoaded();
    void showPreview();
    void togglePlay();
    void stopPlayback();
    void unloadPlayer();

    void addRecentFile(const QString& path);
    void removeRecentFile(const QString& path);
    void updateRecentMenu();

    void onOptions();
    void onAbout();

    Ui::MainWindow* ui;
    Project m_project;
    LineListModel* m_model;
    QMenu* m_recentMenu;
    QString m_projectPath;

    QFutureWatcher<ExportResult> m_exportWatcher;
    std::shared_ptr<std::atomic_bool> m_exportCancel;
    QProgressDialog* m_exportProgress = nullptr;
    QStringList m_exportErrors;
    int m_exported = 0;
    int m_exportSkipped = 0;

    // One preview loads at a time; results for anything but the newest request are dropped
    QFutureWatcher<Preview> m_previewWatcher;
    QTimer* m_previewTimer;
    int m_previewRequest = 0;
    bool m_previewQueued = false;
    Preview m_preview;
    QString m_previewSource;

    QMediaPlayer* m_player = nullptr;   // Created on first play
    QAudioOutput* m_audioOutput = nullptr;
    QBuffer* m_playBuffer = nullptr;
};
