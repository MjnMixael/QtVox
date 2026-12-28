#pragma once

#include <QWidget>

#include "Audio/AudioBuffer.h"

// Draws a line's waveform and playback position. Click or drag to seek.
class WaveformView : public QWidget
{
    Q_OBJECT

public:
    explicit WaveformView(QWidget* parent = nullptr);

    void setAudio(const AudioBuffer& buffer);
    // Shown when there is no waveform
    void setMessage(const QString& text);
    void setPosition(qint64 ms);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void seekRequested(qint64 ms);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    void seekTo(double x);
    qint64 durationMs() const;

    AudioBuffer m_buffer;
    QString m_message;
    qint64 m_position = 0;
};
