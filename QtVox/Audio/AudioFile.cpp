#include "Audio/AudioFile.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>

#include <vorbis/codec.h>
#include <vorbis/vorbisenc.h>
#include <vorbis/vorbisfile.h>

#include "Dependencies/dr_libs/dr_flac.h"
#include "Dependencies/dr_libs/dr_mp3.h"
#include "Dependencies/dr_libs/dr_wav.h"

namespace {

constexpr double Pi = 3.14159265358979323846;

QString tr(const char* text)
{
    return QCoreApplication::translate("AudioFile", text);
}

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

// Interleaved samples as they come out of a decoder
struct Decoded {
    std::vector<float> samples;
    int channels = 0;
    int rate = 0;
};

struct MemoryReader {
    const QByteArray* data;
    qint64 position;
};

size_t oggRead(void* target, size_t size, size_t count, void* source)
{
    auto* reader = static_cast<MemoryReader*>(source);
    if (size == 0)
        return 0;
    const size_t left = size_t(reader->data->size() - reader->position) / size;
    const size_t items = std::min(count, left);
    std::memcpy(target, reader->data->constData() + reader->position, items * size);
    reader->position += qint64(items * size);
    return items;
}

int oggSeek(void* source, ogg_int64_t offset, int whence)
{
    auto* reader = static_cast<MemoryReader*>(source);
    const qint64 base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? reader->position : reader->data->size();
    const qint64 position = base + offset;
    if (position < 0 || position > reader->data->size())
        return -1;
    reader->position = position;
    return 0;
}

long oggTell(void* source)
{
    return long(static_cast<MemoryReader*>(source)->position);
}

bool decodeOgg(const QByteArray& data, Decoded& out)
{
    MemoryReader reader{ &data, 0 };
    OggVorbis_File file;
    const ov_callbacks callbacks{ oggRead, oggSeek, nullptr, oggTell };
    if (ov_open_callbacks(&reader, &file, nullptr, 0, callbacks) != 0)
        return false;

    const vorbis_info* info = ov_info(&file, -1);
    out.channels = info->channels;
    out.rate = int(info->rate);

    bool ok = true;
    for (;;) {
        float** channels = nullptr;
        int section = 0;
        const long frames = ov_read_float(&file, &channels, 4096, &section);
        if (frames == 0)
            break;
        if (frames == OV_HOLE)
            continue;
        // A chained stream that changes format is not something a voice line does
        info = ov_info(&file, -1);
        if (frames < 0 || info->channels != out.channels || info->rate != out.rate) {
            ok = false;
            break;
        }
        for (long i = 0; i < frames; ++i)
            for (int c = 0; c < out.channels; ++c)
                out.samples.push_back(channels[c][i]);
    }
    ov_clear(&file);
    return ok;
}

bool decodeWav(const QByteArray& data, Decoded& out)
{
    drwav wav;
    if (!drwav_init_memory(&wav, data.constData(), size_t(data.size()), nullptr))
        return false;
    out.channels = int(wav.channels);
    out.rate = int(wav.sampleRate);

    // Read in blocks: the header's length can be wrong, so never allocate from it
    std::vector<float> block(size_t(4096) * wav.channels);
    while (const drwav_uint64 frames = drwav_read_pcm_frames_f32(&wav, 4096, block.data()))
        out.samples.insert(out.samples.end(), block.begin(), block.begin() + std::ptrdiff_t(frames * wav.channels));
    drwav_uninit(&wav);
    return true;
}

bool decodeFlac(const QByteArray& data, Decoded& out)
{
    drflac* flac = drflac_open_memory(data.constData(), size_t(data.size()), nullptr);
    if (!flac)
        return false;
    out.channels = int(flac->channels);
    out.rate = int(flac->sampleRate);

    std::vector<float> block(size_t(4096) * flac->channels);
    while (const drflac_uint64 frames = drflac_read_pcm_frames_f32(flac, 4096, block.data()))
        out.samples.insert(out.samples.end(), block.begin(), block.begin() + std::ptrdiff_t(frames * flac->channels));
    drflac_close(flac);
    return true;
}

bool decodeMp3(const QByteArray& data, Decoded& out)
{
    drmp3 mp3;
    if (!drmp3_init_memory(&mp3, data.constData(), size_t(data.size()), nullptr))
        return false;
    out.channels = int(mp3.channels);
    out.rate = int(mp3.sampleRate);

    std::vector<float> block(size_t(4096) * mp3.channels);
    while (const drmp3_uint64 frames = drmp3_read_pcm_frames_f32(&mp3, 4096, block.data()))
        out.samples.insert(out.samples.end(), block.begin(), block.begin() + std::ptrdiff_t(frames * mp3.channels));
    drmp3_uninit(&mp3);
    return true;
}

AudioBuffer toMono(const Decoded& in)
{
    if (in.channels == 1)
        return in.samples;

    const size_t channels = size_t(in.channels);
    const size_t frames = in.samples.size() / channels;
    AudioBuffer mono(frames);
    std::vector<double> energy(channels, 0.0);
    double mixEnergy = 0.0;
    for (size_t i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (size_t c = 0; c < channels; ++c) {
            const double v = in.samples[i * channels + c];
            sum += v;
            energy[c] += v * v;
        }
        mono[i] = float(sum / double(channels));
        mixEnergy += double(mono[i]) * mono[i];
    }

    // Opposite-phase channels cancel to near silence when mixed, and some of the
    // Vasudan snippets are like that. Take the loudest channel instead.
    double total = 0.0;
    for (const double e : energy)
        total += e;
    if (mixEnergy < 0.1 * total / double(channels)) {
        const size_t loudest = size_t(std::max_element(energy.begin(), energy.end()) - energy.begin());
        for (size_t i = 0; i < frames; ++i)
            mono[i] = in.samples[i * channels + loudest];
    }
    return mono;
}

bool writeFile(const QString& path, const QByteArray& data, QString* error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(error, tr("Cannot write %1: %2").arg(path, file.errorString()));
    return true;
}

void appendPage(QByteArray& out, const ogg_page& page)
{
    out.append(reinterpret_cast<const char*>(page.header), page.header_len);
    out.append(reinterpret_cast<const char*>(page.body), page.body_len);
}

} // namespace

const QStringList& AudioFile::extensions()
{
    static const QStringList list{ "wav", "ogg", "mp3", "flac" };
    return list;
}

bool AudioFile::load(const QString& path, AudioBuffer& buffer, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, tr("Cannot open %1: %2").arg(path, file.errorString()));
    const QByteArray data = file.readAll();

    // MP3 has no reliable signature, so it is what is left
    Decoded decoded;
    bool ok = false;
    if (data.startsWith("OggS"))
        ok = decodeOgg(data, decoded);
    else if (data.startsWith("fLaC"))
        ok = decodeFlac(data, decoded);
    else if (data.startsWith("RIFF") || data.startsWith("RIFX") || data.startsWith("RF64"))
        ok = decodeWav(data, decoded);
    else
        ok = decodeMp3(data, decoded);

    if (!ok || decoded.channels < 1 || decoded.rate < 1)
        return fail(error, tr("%1 is not a readable WAV, OGG Vorbis, MP3, or FLAC file.").arg(path));
    if (decoded.samples.empty())
        return fail(error, tr("%1 has no audio in it.").arg(path));

    buffer = resample(toMono(decoded), decoded.rate);
    return true;
}

// Windowed sinc, so 11 kHz snippets come up clean and 48 kHz comes down without aliasing
AudioBuffer AudioFile::resample(const AudioBuffer& in, int rate, int newRate)
{
    if (rate == newRate || in.empty())
        return in;

    const double step = double(rate) / newRate;
    const double cutoff = std::min(1.0, 1.0 / step);
    const double reach = 24.0 / cutoff;
    const int span = int(std::floor(reach)) + 1;

    // Output samples fall at only a few different places between input samples, so the
    // filter for each is worked out once
    const int common = std::gcd(rate, newRate);
    std::vector<std::vector<double>> filters(size_t(newRate / common));

    AudioBuffer out(size_t(std::ceil(double(in.size()) / step)));
    for (size_t i = 0; i < out.size(); ++i) {
        const qint64 position = qint64(i) * rate;
        const qint64 whole = position / newRate;
        const int part = int(position % newRate);
        std::vector<double>& filter = filters[size_t(part / common)];
        if (filter.empty()) {
            for (int k = -span; k <= span; ++k) {
                const double t = double(k) - double(part) / newRate;
                const double x = Pi * t * cutoff;
                const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(x) / x;
                filter.push_back(std::abs(t) > reach ? 0.0 : cutoff * sinc * (0.5 + 0.5 * std::cos(Pi * t / reach)));
            }
        }
        const qint64 first = std::max<qint64>(0, whole - span);
        const qint64 last = std::min<qint64>(qint64(in.size()) - 1, whole + span);
        double sum = 0.0;
        for (qint64 k = first; k <= last; ++k)
            sum += in[size_t(k)] * filter[size_t(k - whole + span)];
        out[i] = float(sum);
    }
    return out;
}

bool AudioFile::saveOgg(const QString& path, const AudioBuffer& input, float quality, QString* error, int rate)
{
    const AudioBuffer buffer = resample(input, SampleRate, rate);
    vorbis_info info;
    vorbis_info_init(&info);
    if (vorbis_encode_init_vbr(&info, 1, rate, quality) != 0) {
        vorbis_info_clear(&info);
        return fail(error, tr("The OGG encoder does not accept quality %1.").arg(quality));
    }

    vorbis_comment comment;
    vorbis_dsp_state dsp;
    vorbis_block block;
    ogg_stream_state stream;
    vorbis_comment_init(&comment);
    vorbis_analysis_init(&dsp, &info);
    vorbis_block_init(&dsp, &block);
    // A fixed serial keeps the output identical when nothing changed
    ogg_stream_init(&stream, 1);

    QByteArray out;
    ogg_page page;
    ogg_packet packet, commentPacket, codebookPacket;
    vorbis_analysis_headerout(&dsp, &comment, &packet, &commentPacket, &codebookPacket);
    ogg_stream_packetin(&stream, &packet);
    ogg_stream_packetin(&stream, &commentPacket);
    ogg_stream_packetin(&stream, &codebookPacket);
    while (ogg_stream_flush(&stream, &page))
        appendPage(out, page);

    size_t position = 0;
    bool done = false;
    while (!done) {
        const size_t count = std::min<size_t>(1024, buffer.size() - position);
        if (count > 0) {
            float** target = vorbis_analysis_buffer(&dsp, int(count));
            std::copy_n(buffer.data() + position, count, target[0]);
            position += count;
        }
        // A write of 0 marks the end of the stream
        vorbis_analysis_wrote(&dsp, int(count));
        done = count == 0;

        while (vorbis_analysis_blockout(&dsp, &block) == 1) {
            vorbis_analysis(&block, nullptr);
            vorbis_bitrate_addblock(&block);
            while (vorbis_bitrate_flushpacket(&dsp, &packet)) {
                ogg_stream_packetin(&stream, &packet);
                while (ogg_stream_pageout(&stream, &page))
                    appendPage(out, page);
            }
        }
    }
    while (ogg_stream_flush(&stream, &page))
        appendPage(out, page);

    ogg_stream_clear(&stream);
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&dsp);
    vorbis_comment_clear(&comment);
    vorbis_info_clear(&info);
    return writeFile(path, out, error);
}

QByteArray AudioFile::toWav(const AudioBuffer& input, int rate)
{
    const AudioBuffer buffer = resample(input, SampleRate, rate);
    const quint32 bytes = quint32(buffer.size() * 2);
    QByteArray out;
    out.reserve(qsizetype(bytes) + 44);
    QDataStream stream(&out, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + bytes);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2)
           << quint16(2) << quint16(16);
    stream.writeRawData("data", 4);
    stream << bytes;
    for (const float v : buffer)
        stream << qint16(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
    return out;
}

bool AudioFile::saveWav(const QString& path, const AudioBuffer& buffer, QString* error, int rate)
{
    return writeFile(path, toWav(buffer, rate), error);
}
