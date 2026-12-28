#include "Alien/AutoPlace.h"

#include <QSet>

#include <algorithm>
#include <cmath>

#include "Audio/Dsp.h"

namespace {

// Same results everywhere, unlike the standard distributions
double between(AutoPlace::Random& random, double low, double high)
{
    return low + (high - low) * (double(random()) / 4294967296.0);
}

const Snippet* pick(const std::vector<const Snippet*>& choices, AutoPlace::Random& random)
{
    return choices[std::min(choices.size() - 1, size_t(between(random, 0.0, double(choices.size()))))];
}

} // namespace

QJsonObject PlacementSettings::toJson() const
{
    return { { "lead", lead }, { "earlyEnd", earlyEnd }, { "shortestBreak", shortestBreak },
        { "longestBreak", longestBreak }, { "alienGainDb", alienGainDb } };
}

PlacementSettings PlacementSettings::fromJson(const QJsonObject& json)
{
    PlacementSettings p;
    p.lead = std::clamp(json["lead"].toDouble(p.lead), 0.0, 5.0);
    p.earlyEnd = std::clamp(json["earlyEnd"].toDouble(p.earlyEnd), 0.0, 5.0);
    p.shortestBreak = std::clamp(json["shortestBreak"].toDouble(p.shortestBreak), -1.0, 5.0);
    p.longestBreak = std::clamp(json["longestBreak"].toDouble(p.longestBreak), p.shortestBreak, 5.0);
    p.alienGainDb = std::clamp(json["alienGainDb"].toDouble(p.alienGainDb), -60.0, 60.0);
    return p;
}

std::vector<Interval> AutoPlace::findPhrases(const AudioBuffer& voice)
{
    constexpr size_t Window = SampleRate / 100;
    constexpr double Step = double(Window) / SampleRate;
    constexpr double RangeDb = 25.0;
    constexpr double Pause = 0.2;

    std::vector<double> levels;
    for (size_t at = 0; at < voice.size(); at += Window) {
        double sum = 0;
        const size_t end = std::min(voice.size(), at + Window);
        for (size_t i = at; i < end; ++i)
            sum += double(voice[i]) * voice[i];
        levels.push_back(Dsp::toDb(std::sqrt(sum / double(end - at))));
    }
    if (levels.empty())
        return {};
    std::vector<double> sorted = levels;
    std::sort(sorted.begin(), sorted.end());
    const double threshold = sorted[size_t(double(sorted.size() - 1) * 0.95)] - RangeDb;

    std::vector<Interval> phrases;
    for (size_t i = 0; i < levels.size(); ++i) {
        if (levels[i] < threshold)
            continue;
        const double start = double(i) * Step;
        if (phrases.empty() || start - phrases.back().end >= Pause)
            phrases.push_back({ start, start });
        phrases.back().end = start + Step;
    }
    return phrases;
}

std::vector<Interval> AutoPlace::targets(const std::vector<Interval>& phrases, double voiceStart,
    const PlacementSettings& settings)
{
    std::vector<Interval> result;
    for (const Interval& phrase : phrases) {
        const double length = phrase.end - phrase.start;
        // A short phrase cannot give up half a second of its end
        const double early = std::min(settings.earlyEnd, length * 0.4);
        const double start = std::max(0.0, voiceStart + phrase.start - settings.lead);
        result.push_back({ start, std::max(start, voiceStart + phrase.end - early) });
    }
    return result;
}

std::vector<SnippetPlacement> AutoPlace::fill(const std::vector<Interval>& targets,
    const std::vector<SnippetPlacement>& kept, const SnippetPack& pack, const PlacementSettings& settings, Random& random)
{
    constexpr double Overshoot = 0.25;      // How far past its target a snippet may run
    constexpr double SmallestGap = 0.35;    // Less than this is left empty
    constexpr double LastRoom = 1.0;        // With no more room than this, look for one that fills it

    // Take the kept snippets' time out of the targets
    struct Space {
        double start;
        double end;
        bool blocked;   // Something kept follows, so running past the end would cover it
    };
    std::vector<Space> spaces;
    for (const Interval& target : targets)
        spaces.push_back({ target.start, target.end, false });
    QSet<QString> used;
    for (const SnippetPlacement& placement : kept) {
        used.insert(placement.snippet);
        const Snippet* snippet = pack.find(placement.snippet);
        const double start = placement.start;
        const double end = start + (snippet ? snippet->seconds() : 0.0);
        std::vector<Space> cut;
        for (const Space& space : spaces) {
            if (end <= space.start || start >= space.end) {
                cut.push_back(space);
                continue;
            }
            if (start - space.start >= SmallestGap)
                cut.push_back({ space.start, start, true });
            if (space.end - end >= SmallestGap)
                cut.push_back({ end, space.end, space.blocked });
        }
        spaces = cut;
    }

    std::vector<const Snippet*> available;
    for (const Snippet& snippet : pack.snippets)
        if (snippet.autoFill)
            available.push_back(&snippet);
    std::sort(available.begin(), available.end(),
        [](const Snippet* a, const Snippet* b) { return a->audio.size() < b->audio.size(); });

    std::vector<SnippetPlacement> result = kept;
    for (const Space& space : spaces) {
        double at = space.start;
        bool first = true;
        while (!available.empty() && (first || space.end - at >= SmallestGap)) {
            const double room = space.end - at;
            std::vector<const Snippet*> unused, fitting, finishing;
            for (const Snippet* snippet : available)
                if (!used.contains(snippet->name))
                    unused.push_back(snippet);
            if (unused.empty()) {
                // A very long line can use up the pack
                used.clear();
                continue;
            }
            for (const Snippet* snippet : unused) {
                const double over = snippet->seconds() - room;
                if (over > (space.blocked ? 0.0 : Overshoot))
                    break;
                fitting.push_back(snippet);
                if (room <= LastRoom && over > -Overshoot)
                    finishing.push_back(snippet);
            }
            if (fitting.empty()) {
                // Every phrase gets something, however short it is
                if (!first || space.blocked)
                    break;
                fitting.assign(unused.begin(), unused.begin() + std::ptrdiff_t(std::min<size_t>(5, unused.size())));
            }
            const Snippet* snippet = pick(finishing.empty() ? fitting : finishing, random);
            used.insert(snippet->name);
            result.push_back({ snippet->name, std::round(at * 1000.0) / 1000.0, 0.0, false });
            at += snippet->seconds() + between(random, settings.shortestBreak, settings.longestBreak);
            first = false;
        }
    }
    std::stable_sort(result.begin(), result.end(),
        [](const SnippetPlacement& a, const SnippetPlacement& b) { return a.start < b.start; });
    return result;
}

void AutoPlace::reroll(std::vector<SnippetPlacement>& placements, size_t index, const SnippetPack& pack, Random& random)
{
    if (index >= placements.size())
        return;
    const Snippet* current = pack.find(placements[index].snippet);
    const double length = current ? current->seconds() : 0.8;

    std::vector<const Snippet*> others;
    for (const Snippet& snippet : pack.snippets) {
        const bool used = std::any_of(placements.begin(), placements.end(),
            [&snippet](const SnippetPlacement& p) { return p.snippet == snippet.name; });
        if (snippet.autoFill && !used)
            others.push_back(&snippet);
    }
    if (others.empty())
        return;
    std::stable_sort(others.begin(), others.end(), [length](const Snippet* a, const Snippet* b) {
        return std::abs(a->seconds() - length) < std::abs(b->seconds() - length);
    });
    others.resize(std::min<size_t>(others.size(), 15));
    placements[index].snippet = pick(others, random)->name;
}
