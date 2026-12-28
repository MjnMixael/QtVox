#include "Project/LineRender.h"

#include <QCoreApplication>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>

#include "Audio/AudioFile.h"

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("LineRender", text);
}

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

void mixInto(AudioBuffer& mix, const AudioBuffer& audio, double start, double gainDb)
{
    const size_t at = size_t(std::lround(std::max(0.0, start) * SampleRate));
    if (mix.size() < at + audio.size())
        mix.resize(at + audio.size());
    const float gain = float(Dsp::fromDb(gainDb));
    for (size_t i = 0; i < audio.size(); ++i)
        mix[at + i] += audio[i] * gain;
}

} // namespace

bool LineRender::render(const Line& line, const PlacementSettings& settings, LineRender& result, QString* error)
{
    result.line = line;
    if (!AudioFile::load(line.audioPath, result.original, error))
        return false;

    const SpeciesProfile* profile = Project::profileFor(line);
    if (!profile)
        return fail(error, tr("QtVox does not know the species \"%1\".").arg(line.species));
    const SpeciesTreatment& treatment = profile->treatment(line.treatment);

    AudioBuffer voice = result.original;
    if (!profile->hasAlienTrack()) {
        if (!treatment.mix.process(voice, error))
            return false;
        result.processed = std::move(voice);
        return true;
    }

    result.pack = SnippetPack::get(profile->snippetFolder, error);
    if (!result.pack)
        return false;
    if (result.line.snippets.empty() && !result.line.snippetsEdited) {
        AlienTrack::rerollLine(result.line, result.original, *result.pack, settings);
        result.filled = true;
    }

    if (!treatment.voice.process(voice, error))
        return false;
    AudioBuffer mix;
    mixInto(mix, voice, result.line.voiceStart, 0.0);
    for (const SnippetPlacement& placement : result.line.snippets) {
        const Snippet* snippet = result.pack->find(placement.snippet);
        if (!snippet)
            return fail(error, tr("The snippet \"%1\" is not in the pack.").arg(placement.snippet));
        AudioBuffer audio = snippet->audio;
        if (!treatment.snippets.process(audio, error))
            return false;
        mixInto(mix, audio, placement.start, placement.gainDb + settings.alienGainDb);
    }
    result.mixOffset = treatment.mix.timeShift(mix);
    if (!treatment.mix.process(mix, error))
        return false;
    result.processed = std::move(mix);
    return true;
}

void AlienTrack::rerollLine(Line& line, const AudioBuffer& original, const SnippetPack& pack,
    const PlacementSettings& settings)
{
    AutoPlace::Random random(QRandomGenerator::global()->generate());
    const std::vector<Interval> phrases = AutoPlace::findPhrases(original);
    std::vector<SnippetPlacement> kept;
    std::copy_if(line.snippets.begin(), line.snippets.end(), std::back_inserter(kept),
        [](const SnippetPlacement& p) { return p.locked; });
    // Moving the voice would move it against the locked snippets. Silence before the first
    // phrase already counts toward the lead.
    if (kept.empty())
        line.voiceStart = std::max(0.0, settings.lead - (phrases.empty() ? 0.0 : phrases.front().start));
    line.snippets = AutoPlace::fill(AutoPlace::targets(phrases, line.voiceStart, settings), kept, pack, settings, random);
}

void AlienTrack::rerollPhrase(Line& line, double time, const AudioBuffer& original, const SnippetPack& pack,
    const PlacementSettings& settings)
{
    const std::vector<Interval> targets
        = AutoPlace::targets(AutoPlace::findPhrases(original), line.voiceStart, settings);
    if (targets.empty())
        return;
    // A phrase owns the time up to the next one
    size_t index = 0;
    while (index + 1 < targets.size() && targets[index + 1].start <= time)
        ++index;
    const double from = index == 0 ? 0.0 : targets[index].start;
    const double to = index + 1 < targets.size() ? targets[index + 1].start : 1e9;

    std::vector<SnippetPlacement> kept;
    for (const SnippetPlacement& placement : line.snippets)
        if (placement.locked || placement.start < from || placement.start >= to)
            kept.push_back(placement);
    AutoPlace::Random random(QRandomGenerator::global()->generate());
    line.snippets = AutoPlace::fill({ targets[index] }, kept, pack, settings, random);
}
