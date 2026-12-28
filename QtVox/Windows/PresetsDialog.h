#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include <QTimer>

#include <optional>

#include "Project/LineRender.h"
#include "Project/Project.h"

namespace Ui { class PresetsDialog; }

// Edits the project's presets, and plays a line through the one selected
class PresetsDialog : public QDialog
{
    Q_OBJECT

public:
    // The line is what the preview plays. Imported sounds go in the project folder.
    PresetsDialog(const SoundSetup& setup, const std::optional<Line>& line, const QString& projectFolder,
        QWidget* parent = nullptr);
    ~PresetsDialog() override;

    const SoundSetup& setup() const { return m_setup; }

    bool importFile(const QString& path);
    void reject() override;

signals:
    void auditionRequested(const AudioBuffer& audio);
    void stopRequested();
    void previewReady();

private:
    struct Rendered {
        LineRender render;
        QString error;
    };

    // nullptr for a built-in preset
    Preset* editable();
    const Preset* selected() const;
    void showPresets(const QString& select);
    void showPreset();
    void showStages(int select);
    void showStage();
    void updateButtons();
    void addPreset(Preset preset);
    void removePreset();
    void rename();
    void addStage(const Stage& stage);
    void moveStage(int step);
    void onImport();
    void onExport();

    void startPreview();
    void onPreview();
    void showPreview();

    Ui::PresetsDialog* ui;
    SoundSetup m_setup;
    std::optional<Line> m_line;
    QString m_projectFolder;
    QStringList m_importedFolders;

    QTimer m_previewTimer;
    QFutureWatcher<Rendered> m_watcher;
    bool m_previewQueued = false;
    bool m_playWhenReady = false;
    Rendered m_rendered;
};
