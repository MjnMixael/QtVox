#include "Widgets/TimelineView.h"

#include <QApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <cmath>

const char* const TimelineView::SnippetMimeType = "application/x-qtvox-snippet";

namespace {

constexpr double RoomAtEnd = 0.4;
constexpr double Nudge = 0.01;

double rounded(double seconds)
{
    return std::round(std::max(0.0, seconds) * 1000.0) / 1000.0;
}

} // namespace

TimelineView::TimelineView(QWidget* parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
}

void TimelineView::setVoice(const AudioBuffer& voice, std::shared_ptr<const SnippetPack> pack)
{
    m_voice = voice;
    m_pack = std::move(pack);
    m_drag = Drag::None;
    m_position = 0.0;
    setSelected(-1);
    update();
}

void TimelineView::setTrack(const std::vector<SnippetPlacement>& snippets, double voiceStart)
{
    m_drag = Drag::None;
    m_snippets = snippets;
    m_voiceStart = voiceStart;
    layoutRows();
    if (m_selected >= int(m_snippets.size()))
        setSelected(-1);
    update();
}

void TimelineView::setPosition(double seconds)
{
    if (seconds == m_position)
        return;
    m_position = seconds;
    update();
}

void TimelineView::setSelected(int index)
{
    if (index == m_selected)
        return;
    m_selected = index;
    update();
    emit selectionChanged();
}

double TimelineView::timeAt(const QPoint& position) const
{
    return std::max(0.0, double(position.x()) / std::max(1, width()) * duration());
}

QSize TimelineView::sizeHint() const
{
    return QSize(600, 200);
}

QSize TimelineView::minimumSizeHint() const
{
    return QSize(200, 110);
}

void TimelineView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());

    // Second marks
    painter.setPen(QPen(palette().color(QPalette::Mid), 1, Qt::DotLine));
    for (int second = 1; second < duration(); ++second)
        painter.drawLine(QPointF(xAt(second), 0), QPointF(xAt(second), height()));

    drawWave(painter, voiceRect(), m_voice, palette().color(QPalette::Highlight));

    const QColor alien(64, 160, 96);
    for (int i = 0; i < int(m_snippets.size()); ++i) {
        const SnippetPlacement& placement = m_snippets[size_t(i)];
        const Snippet* snippet = m_pack ? m_pack->find(placement.snippet) : nullptr;
        const QRectF block = snippetRect(i);
        QColor fill = snippet ? alien : QColor(214, 84, 84);
        fill.setAlpha(i == m_selected ? 110 : 45);
        painter.setPen(QPen(i == m_selected ? palette().color(QPalette::Text) : alien, i == m_selected ? 2 : 1));
        painter.setBrush(fill);
        painter.drawRoundedRect(block.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        if (snippet)
            drawWave(painter, block, snippet->audio, alien);
        painter.setPen(palette().color(QPalette::Text));
        const QRectF label = block.adjusted(4, 1, -2, -1);
        const QString name = placement.locked ? tr("[Locked] %1").arg(placement.snippet) : placement.snippet;
        painter.drawText(label, Qt::AlignTop | Qt::AlignLeft,
            fontMetrics().elidedText(name, Qt::ElideRight, int(label.width())));
    }

    painter.setPen(palette().color(QPalette::Text));
    painter.drawLine(QPointF(xAt(m_position), 0), QPointF(xAt(m_position), height()));
}

void TimelineView::mousePressEvent(QMouseEvent* event)
{
    const int index = snippetAt(event->position());
    if (event->button() == Qt::RightButton) {
        setSelected(index);
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    setSelected(index);
    const double time = timeAt(event->position().toPoint());
    m_dragMoved = false;
    m_dragDuration = duration();
    if (index >= 0) {
        m_drag = Drag::Snippet;
        m_dragFrom = m_snippets[size_t(index)].start;
    } else if (voiceRect().contains(event->position())) {
        m_drag = Drag::Voice;
        m_dragFrom = m_voiceStart;
    } else {
        emit seekRequested(time);
        return;
    }
    m_dragOffset = time - m_dragFrom;
}

void TimelineView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_drag == Drag::None)
        return;
    const double start = rounded(timeAt(event->position().toPoint()) - m_dragOffset);
    // A click is not a move
    if (!m_dragMoved && std::abs(xAt(start) - xAt(m_dragFrom)) < QApplication::startDragDistance() / 2.0)
        return;
    m_dragMoved = true;
    if (m_drag == Drag::Voice) {
        m_voiceStart = start;
    } else {
        m_snippets[size_t(m_selected)].start = start;
        layoutRows();
    }
    update();
}

void TimelineView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || m_drag == Drag::None)
        return;
    const Drag drag = m_drag;
    m_drag = Drag::None;
    update();
    if (!m_dragMoved)
        emit seekRequested(timeAt(event->position().toPoint()));
    else if (drag == Drag::Voice)
        emit voiceMoved(m_voiceStart);
    else
        emit snippetMoved(m_selected, m_snippets[size_t(m_selected)].start);
}

void TimelineView::keyPressEvent(QKeyEvent* event)
{
    const bool delta = event->key() == Qt::Key_Left || event->key() == Qt::Key_Right;
    if (m_selected >= 0 && m_drag == Drag::None && delta) {
        const double step = event->key() == Qt::Key_Left ? -Nudge : Nudge;
        emit snippetMoved(m_selected, rounded(m_snippets[size_t(m_selected)].start + step));
    } else if (m_selected >= 0 && m_drag == Drag::None
        && (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)) {
        emit deleteRequested();
    } else {
        QWidget::keyPressEvent(event);
    }
}

void TimelineView::dragEnterEvent(QDragEnterEvent* event)
{
    if (m_pack && event->mimeData()->hasFormat(SnippetMimeType))
        event->acceptProposedAction();
}

void TimelineView::dropEvent(QDropEvent* event)
{
    const QString name = QString::fromUtf8(event->mimeData()->data(SnippetMimeType));
    event->acceptProposedAction();
    emit snippetDropped(name, rounded(timeAt(event->position().toPoint())));
}

bool TimelineView::event(QEvent* event)
{
    // Delete is also the main window's Remove Lines shortcut; here it means the snippet
    if (event->type() == QEvent::ShortcutOverride && m_selected >= 0) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
            event->accept();
            return true;
        }
    }
    if (event->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(event);
        const int index = snippetAt(help->pos());
        if (index >= 0) {
            const SnippetPlacement& placement = m_snippets[size_t(index)];
            QToolTip::showText(help->globalPos(), tr("%1\n%2 s, %3 dB").arg(placement.snippet)
                .arg(placement.start, 0, 'f', 2).arg(placement.gainDb, 0, 'f', 1), this);
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    return QWidget::event(event);
}

double TimelineView::duration() const
{
    if (m_drag != Drag::None)
        return m_dragDuration;
    double end = m_voiceStart + double(m_voice.size()) / SampleRate;
    for (const SnippetPlacement& placement : m_snippets)
        end = std::max(end, placement.start + lengthOf(placement));
    return end + RoomAtEnd;
}

double TimelineView::xAt(double seconds) const
{
    return seconds / duration() * width();
}

double TimelineView::lengthOf(const SnippetPlacement& placement) const
{
    const Snippet* snippet = m_pack ? m_pack->find(placement.snippet) : nullptr;
    return snippet ? snippet->seconds() : 0.3;
}

QRectF TimelineView::voiceRect() const
{
    const double left = xAt(m_voiceStart);
    return QRectF(left, 0, xAt(m_voiceStart + double(m_voice.size()) / SampleRate) - left, height() * 0.4);
}

QRectF TimelineView::snippetRect(int index) const
{
    const SnippetPlacement& placement = m_snippets[size_t(index)];
    const double top = height() * 0.42;
    const double row = (height() - top) / 2.0;
    const double left = xAt(placement.start);
    return QRectF(left, top + row * m_rows[size_t(index)], xAt(placement.start + lengthOf(placement)) - left, row - 1);
}

int TimelineView::snippetAt(const QPointF& position) const
{
    for (int i = int(m_snippets.size()) - 1; i >= 0; --i)
        if (snippetRect(i).contains(position))
            return i;
    return -1;
}

void TimelineView::layoutRows()
{
    m_rows.assign(m_snippets.size(), 0);
    std::vector<size_t> order(m_snippets.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(),
        [this](size_t a, size_t b) { return m_snippets[a].start < m_snippets[b].start; });
    double ends[2] = { 0.0, 0.0 };
    for (const size_t i : order) {
        const double start = m_snippets[i].start;
        const int row = start >= ends[0] ? 0 : start >= ends[1] ? 1 : ends[0] <= ends[1] ? 0 : 1;
        m_rows[i] = row;
        ends[row] = start + lengthOf(m_snippets[i]);
    }
}

void TimelineView::drawWave(QPainter& painter, const QRectF& rect, const AudioBuffer& audio, const QColor& color) const
{
    if (audio.empty() || rect.width() < 1)
        return;
    // Scaled to fill its space: this is for finding words, not for judging level
    float peak = 1e-6f;
    for (const float v : audio)
        peak = std::max(peak, std::abs(v));
    painter.setPen(color);
    const double middle = rect.center().y();
    const double scale = rect.height() / 2.0 * 0.9 / peak;
    const int first = std::max(0, int(rect.left()));
    const int last = std::min(width(), int(std::ceil(rect.right())));
    for (int x = first; x < last; ++x) {
        const double from = std::max(0.0, (x - rect.left()) / rect.width());
        const double to = std::min(1.0, (x + 1 - rect.left()) / rect.width());
        const size_t a = size_t(from * double(audio.size()));
        const size_t b = std::min(audio.size(), std::max(a + 1, size_t(to * double(audio.size()))));
        if (a >= b)
            continue;
        const auto [low, high] = std::minmax_element(audio.begin() + std::ptrdiff_t(a), audio.begin() + std::ptrdiff_t(b));
        painter.drawLine(QPointF(x + 0.5, middle - *high * scale), QPointF(x + 0.5, middle - *low * scale));
    }
}
