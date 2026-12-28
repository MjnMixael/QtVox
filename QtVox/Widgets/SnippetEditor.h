#pragma once

#include <QListWidget>
#include <QWidget>

#include <memory>

#include "Project/LineRender.h"

namespace Ui { class SnippetEditor; }

// The library list. Its items can be dragged onto the timeline.
class SnippetList : public QListWidget
{
    Q_OBJECT

public:
    using QListWidget::QListWidget;

protected:
    QMimeData* mimeData(const QList<QListWidgetItem*>& items) const override;
};

// Edits one line's alien track. Changes nothing itself: every edit goes out as lineEdited,
// and comes back through setTrack.
class SnippetEditor : public QWidget
{
    Q_OBJECT

public:
    explicit SnippetEditor(QWidget* parent = nullptr);
    ~SnippetEditor() override;

    void setLine(const Line& line, const AudioBuffer& voice, std::shared_ptr<const SnippetPack> pack,
        const PlacementSettings& settings);
    void setTrack(const Line& line, const PlacementSettings& settings);
    void setPosition(double seconds);

signals:
    void lineEdited(const Line& line, const QString& description);
    void auditionRequested(const AudioBuffer& audio);
    void seekRequested(double seconds);

private:
    void updateButtons();
    void filterLibrary();
    void onMenu(const QPoint& position);
    void rerollLine();
    void rerollPhrase(double time);
    void rerollSnippet();
    void toggleLock();
    void deleteSnippet();
    void setGain(double gainDb);
    void addSnippet(const QString& name, double start);
    void swapSnippet();
    // The chosen snippet in the library, or empty
    QString libraryChoice() const;
    // Marks the line as edited by hand, puts its snippets in order, and sends it out
    void commit(Line line, const QString& description, const SnippetPlacement* select = nullptr);

    Ui::SnippetEditor* ui;
    Line m_line;
    AudioBuffer m_voice;
    std::shared_ptr<const SnippetPack> m_pack;
    PlacementSettings m_settings;
    double m_position = 0.0;
};
