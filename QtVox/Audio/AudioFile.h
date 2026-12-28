#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "Audio/AudioBuffer.h"

// Reads and writes audio files. Paths may be Qt resources (":/...") when reading.
namespace AudioFile {

// What load() can read, in lower case without the dot
const QStringList& extensions();

// WAV, OGG Vorbis, MP3, or FLAC, by content rather than extension.
// Converts to mono at SampleRate. Returns false and sets error on failure.
bool load(const QString& path, AudioBuffer& buffer, QString* error = nullptr);

AudioBuffer resample(const AudioBuffer& in, int rate, int newRate = SampleRate);

// Buffers are at SampleRate and converted to the rate asked for.
// Quality runs from -0.1 to 1, a tenth of the usual 0 to 10 scale. BtA uses the highest.
bool saveOgg(const QString& path, const AudioBuffer& buffer, float quality = 1.0f, QString* error = nullptr,
    int rate = SampleRate);

// 16-bit PCM; samples past full scale are clipped, as the game does
QByteArray toWav(const AudioBuffer& buffer, int rate = SampleRate);
bool saveWav(const QString& path, const AudioBuffer& buffer, QString* error = nullptr, int rate = SampleRate);

} // namespace AudioFile
