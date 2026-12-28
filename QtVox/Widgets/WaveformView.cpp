#include "Widgets/WaveformView.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

WaveformView::WaveformView(QWidget* parent)
    : QWidget(parent)
{
}

void WaveformView::setAudio(const AudioBuffer& buffer)
{
    m_buffer = buffer;
    m_position = 0;
    update();
}

void WaveformView::setMessage(const QString& text)
{
    m_buffer.clear();
    m_message = text;
    m_position = 0;
    update();
}

void WaveformView::setPosition(qint64 ms)
{
    if (ms == m_position)
        return;
    m_position = ms;
    update();
}

QSize WaveformView::sizeHint() const
{
    return QSize(600, 140);
}

QSize WaveformView::minimumSizeHint() const
{
    return QSize(120, 60);
}

void WaveformView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());

    if (m_buffer.empty()) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(rect().adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap, m_message);
        return;
    }

    // Full scale is the widget's height. Anything past it is cut off here as it is in the
    // game, and those columns are drawn in red.
    const double middle = height() / 2.0;
    const QColor normal = palette().color(QPalette::Highlight);
    const QColor clipped(214, 84, 84);
    painter.setPen(palette().color(QPalette::Mid));
    painter.drawLine(QPointF(0, middle), QPointF(width(), middle));
    for (int x = 0; x < width(); ++x) {
        const size_t first = size_t(double(x) / width() * double(m_buffer.size()));
        const size_t last = std::min(m_buffer.size(),
            std::max(first + 1, size_t(double(x + 1) / width() * double(m_buffer.size()))));
        if (first >= last)
            continue;
        const auto [low, high] = std::minmax_element(m_buffer.begin() + std::ptrdiff_t(first),
            m_buffer.begin() + std::ptrdiff_t(last));
        painter.setPen(*low < -1.0f || *high > 1.0f ? clipped : normal);
        painter.drawLine(QPointF(x + 0.5, middle - std::min(1.0f, *high) * middle),
            QPointF(x + 0.5, middle - std::max(-1.0f, *low) * middle));
    }

    const double x = double(m_position) / double(std::max<qint64>(1, durationMs())) * width();
    painter.setPen(QPen(palette().color(QPalette::Text), 1));
    painter.drawLine(QPointF(x, 0), QPointF(x, height()));
}

void WaveformView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        seekTo(event->position().x());
}

void WaveformView::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton)
        seekTo(event->position().x());
}

void WaveformView::seekTo(double x)
{
    if (m_buffer.empty())
        return;
    const qint64 ms = qint64(std::clamp(x / std::max(1, width()), 0.0, 1.0) * double(durationMs()));
    setPosition(ms);
    emit seekRequested(ms);
}

qint64 WaveformView::durationMs() const
{
    return qint64(m_buffer.size()) * 1000 / SampleRate;
}
