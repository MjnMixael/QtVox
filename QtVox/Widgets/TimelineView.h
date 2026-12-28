#pragma once

#include <QWidget>

#include <memory>
#include <vector>

#include "Alien/AutoPlace.h"

// A line's voice above its snippets. Drag either to move it; drop snippets from the library.
class TimelineView : public QWidget
{
    Q_OBJECT

public:
    explicit TimelineView(QWidget* parent = nullptr);

    void setVoice(const AudioBuffer& voice, std::shared_ptr<const SnippetPack> pack);
    // Keeps the selection where it still fits
    void setTrack(const std::vector<SnippetPlacement>& snippets, double voiceStart);
    void setPosition(double seconds);

    int selected() const { return m_selected; }     // -1 for none
    void setSelected(int index);
    double timeAt(const QPoint& position) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    static const char* const SnippetMimeType;

signals:
    void selectionChanged();
    void snippetMoved(int index, double start);
    void voiceMoved(double start);
    void snippetDropped(const QString& name, double start);
    void deleteRequested();
    void seekRequested(double seconds);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool event(QEvent* event) override;

private:
    enum class Drag { None, Snippet, Voice };

    double duration() const;    // Seconds the width covers
    double xAt(double seconds) const;
    double lengthOf(const SnippetPlacement& placement) const;
    QRectF voiceRect() const;
    QRectF snippetRect(int index) const;
    int snippetAt(const QPointF& position) const;
    void layoutRows();
    void drawWave(QPainter& painter, const QRectF& rect, const AudioBuffer& audio, const QColor& color) const;

    AudioBuffer m_voice;
    std::shared_ptr<const SnippetPack> m_pack;
    std::vector<SnippetPlacement> m_snippets;
    std::vector<int> m_rows;    // Overlapping snippets alternate between two rows
    double m_voiceStart = 0.0;
    double m_position = 0.0;
    int m_selected = -1;

    Drag m_drag = Drag::None;
    bool m_dragMoved = false;
    double m_dragOffset = 0.0;  // From the start of what is dragged to the mouse
    double m_dragFrom = 0.0;
    double m_dragDuration = 0.0;// Held still so the scale does not change under the mouse
};
