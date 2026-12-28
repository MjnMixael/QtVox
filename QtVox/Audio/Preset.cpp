#include "Audio/Preset.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "Audio/AudioFile.h"

namespace {

const struct { EqBand::Type type; const char* name; } BandTypes[] = {
    { EqBand::Type::LowShelf, "lowShelf" },
    { EqBand::Type::HighShelf, "highShelf" },
    { EqBand::Type::Peak, "peak" },
    { EqBand::Type::LowPass, "lowPass" },
    { EqBand::Type::HighPass, "highPass" },
};

QString tr(const char* text)
{
    return QCoreApplication::translate("Preset", text);
}

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

QJsonObject stageToJson(const Stage& stage)
{
    QJsonObject json;
    std::visit([&json](const auto& s) {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, EqStage>) {
            json["type"] = "eq";
            QJsonArray bands;
            for (const EqBand& band : s.bands) {
                QString type;
                for (const auto& t : BandTypes)
                    if (t.type == band.type)
                        type = t.name;
                bands.append(QJsonObject{ { "type", type }, { "frequency", band.frequency },
                    { "gainDb", band.gainDb }, { "width", band.width } });
            }
            json["bands"] = bands;
        } else if constexpr (std::is_same_v<T, DistortionStage>) {
            json["type"] = "distortion";
            QJsonArray points;
            for (const CurvePoint& point : s.points)
                points.append(QJsonObject{ { "inDb", point.inDb }, { "outDb", point.outDb } });
            json["points"] = points;
        } else if constexpr (std::is_same_v<T, GainStage>) {
            json["type"] = "gain";
            json["gainDb"] = s.gainDb;
        } else if constexpr (std::is_same_v<T, RingModulationStage>) {
            json["type"] = "ringModulation";
            json["frequency"] = s.frequency;
            json["amplitude"] = s.amplitude;
        } else if constexpr (std::is_same_v<T, TrimStage>) {
            json["type"] = "trim";
            json["thresholdDb"] = s.thresholdDb;
        } else if constexpr (std::is_same_v<T, NormalizeStage>) {
            json["type"] = "normalize";
            json["gainDb"] = s.gainDb;
        } else if constexpr (std::is_same_v<T, LimiterStage>) {
            json["type"] = "limiter";
            json["ceilingDb"] = s.ceilingDb;
            json["releaseMs"] = s.releaseMs;
        } else if constexpr (std::is_same_v<T, BackgroundStage>) {
            json["type"] = "background";
            json["sound"] = s.path;
            json["gainDb"] = s.gainDb;
        } else {
            json["type"] = "clips";
            json["intro"] = s.introPath;
            json["introGainDb"] = s.introGainDb;
            json["outro"] = s.outroPath;
            json["outroGainDb"] = s.outroGainDb;
        }
    }, stage.settings);
    json["enabled"] = stage.enabled;
    return json;
}

// Presets come from other people, and some values would break the math
double number(const QJsonValue& value, double fallback, double low, double high)
{
    return std::clamp(value.toDouble(fallback), low, high);
}

bool stageFromJson(const QJsonObject& json, Stage& stage, QString* error)
{
    const QString type = json["type"].toString();
    stage.enabled = json["enabled"].toBool(true);

    if (type == "eq") {
        EqStage eq;
        const QJsonArray bands = json["bands"].toArray();
        for (const QJsonValue& value : bands) {
            const QJsonObject b = value.toObject();
            const auto known = std::find_if(std::begin(BandTypes), std::end(BandTypes),
                [&b](const auto& t) { return b["type"].toString() == QLatin1String(t.name); });
            if (known == std::end(BandTypes))
                return fail(error, tr("Unknown EQ band type \"%1\".").arg(b["type"].toString()));
            eq.bands.push_back({ known->type, number(b["frequency"], 1000.0, 10.0, 20000.0),
                number(b["gainDb"], 0.0, -60.0, 60.0), number(b["width"], 1.0, 0.05, 10.0) });
        }
        stage.settings = eq;
    } else if (type == "distortion") {
        DistortionStage distortion;
        const QJsonArray points = json["points"].toArray();
        for (const QJsonValue& value : points)
            distortion.points.push_back({ number(value["inDb"], 0.0, -120.0, 40.0), number(value["outDb"], 0.0, -120.0, 40.0) });
        std::stable_sort(distortion.points.begin(), distortion.points.end(),
            [](const CurvePoint& a, const CurvePoint& b) { return a.inDb < b.inDb; });
        stage.settings = distortion;
    } else if (type == "gain") {
        stage.settings = GainStage{ number(json["gainDb"], 0.0, -60.0, 60.0) };
    } else if (type == "ringModulation") {
        stage.settings = RingModulationStage{ number(json["frequency"], 105.0, 1.0, 20000.0),
            number(json["amplitude"], 0.8, 0.0, 10.0) };
    } else if (type == "trim") {
        stage.settings = TrimStage{ number(json["thresholdDb"], -48.0, -120.0, 0.0) };
    } else if (type == "normalize") {
        stage.settings = NormalizeStage{ number(json["gainDb"], 5.0, -60.0, 60.0) };
    } else if (type == "limiter") {
        stage.settings = LimiterStage{ number(json["ceilingDb"], -1.0, -40.0, 0.0), number(json["releaseMs"], 100.0, 1.0, 5000.0) };
    } else if (type == "background") {
        stage.settings = BackgroundStage{ json["sound"].toString(), number(json["gainDb"], 0.0, -60.0, 60.0) };
    } else if (type == "clips") {
        stage.settings = ClipsStage{ json["intro"].toString(), number(json["introGainDb"], 0.0, -60.0, 60.0),
            json["outro"].toString(), number(json["outroGainDb"], 0.0, -60.0, 60.0) };
    } else {
        return fail(error, tr("Unknown stage type \"%1\".").arg(type));
    }
    return true;
}

bool loadClip(const QString& path, double gainDb, AudioBuffer& clip, QString* error)
{
    if (path.isEmpty())
        return true;
    if (!AudioFile::load(path, clip, error))
        return false;
    Dsp::applyGain(clip, gainDb);
    return true;
}

bool runStage(const Stage& stage, AudioBuffer& buffer, QString* error)
{
    return std::visit([&](const auto& s) {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, EqStage>) {
            for (const EqBand& band : s.bands)
                Dsp::applyEq(buffer, band);
        } else if constexpr (std::is_same_v<T, DistortionStage>) {
            Dsp::applyCurve(buffer, s.points);
        } else if constexpr (std::is_same_v<T, GainStage>) {
            Dsp::applyGain(buffer, s.gainDb);
        } else if constexpr (std::is_same_v<T, RingModulationStage>) {
            Dsp::applyRingModulation(buffer, s.frequency, s.amplitude);
        } else if constexpr (std::is_same_v<T, TrimStage>) {
            Dsp::trimSilence(buffer, s.thresholdDb);
            if (buffer.empty())
                return fail(error, tr("The line is silent."));
        } else if constexpr (std::is_same_v<T, NormalizeStage>) {
            const double loudness = Dsp::loudnessDb(buffer);
            // Raising near-silence this far only brings up noise
            if (loudness < -90.0)
                return fail(error, tr("The line is too quiet to normalize."));
            Dsp::applyGain(buffer, Dsp::ReplayGainReferenceDb + s.gainDb - loudness);
        } else if constexpr (std::is_same_v<T, LimiterStage>) {
            Dsp::applyLimiter(buffer, s.ceilingDb, s.releaseMs);
        } else if constexpr (std::is_same_v<T, BackgroundStage>) {
            AudioBuffer sound;
            if (!loadClip(s.path, s.gainDb, sound, error))
                return false;
            if (!sound.empty())
                for (size_t i = 0; i < buffer.size(); ++i)
                    buffer[i] += sound[i % sound.size()];
        } else {
            AudioBuffer intro, outro;
            if (!loadClip(s.introPath, s.introGainDb, intro, error)
                || !loadClip(s.outroPath, s.outroGainDb, outro, error))
                return false;
            buffer.insert(buffer.begin(), intro.begin(), intro.end());
            buffer.insert(buffer.end(), outro.begin(), outro.end());
        }
        return true;
    }, stage.settings);
}

} // namespace

QList<QString*> Stage::soundPaths()
{
    if (auto* clips = std::get_if<ClipsStage>(&settings))
        return { &clips->introPath, &clips->outroPath };
    if (auto* background = std::get_if<BackgroundStage>(&settings))
        return { &background->path };
    return {};
}

QJsonObject Preset::toJson() const
{
    QJsonArray array;
    for (const Stage& stage : stages)
        array.append(stageToJson(stage));
    return { { "name", name }, { "stages", array } };
}

bool Preset::fromJson(const QJsonObject& json, Preset& preset, QString* error)
{
    Preset loaded;
    loaded.name = json["name"].toString();
    const QJsonArray array = json["stages"].toArray();
    for (const QJsonValue& value : array) {
        Stage stage;
        if (!stageFromJson(value.toObject(), stage, error))
            return false;
        loaded.stages.push_back(stage);
    }
    preset = loaded;
    return true;
}

// The EQ and distortion were fitted to BtA's raw and finished lines; see PLAN.md
Preset Preset::terranRadio()
{
    using Band = EqBand::Type;
    return { "Terran Radio", {
        { EqStage{ {
            { Band::LowShelf, 261.6, -32.8, 1.0 },
            { Band::Peak, 1808.5, 12.6, 1.45 },
            { Band::Peak, 3536.8, 5.39, 1.75 },
        } } },
        { DistortionStage{ {
            { -63.8, -76.2 }, { -45.8, -59.6 }, { -33.8, -41.0 }, { -21.8, -24.7 }, { -9.8, -16.2 }, { 2.2, -5.5 },
        } } },
        { TrimStage{ -48.0 } },
        { NormalizeStage{ 15.0 } },
        { ClipsStage{ ":/Clips/MsgIntro.wav", 0.0, ":/Clips/MsgOutro.wav", 0.0 } },
    } };
}

Preset Preset::terranStandard()
{
    return { "Terran Standard", {
        { TrimStage{ -48.0 } },
        { NormalizeStage{ 5.0 } },
    } };
}

// There is no raw take of any finished Vasudan line. The settings start from the Vegas
// project and are fitted to the tone and level of the English at the ends of finished
// lines, where it is heard alone. The last curve stands in for an effect whose formula is
// not known.
Preset Preset::vasudanRadioVoice()
{
    using Band = EqBand::Type;
    return { "Vasudan Radio: Voice", {
        { NormalizeStage{ 5.0 } },
        { EqStage{ { { Band::Peak, 1090.0, 3.41, 1.6 } } } },
        { DistortionStage{ { { -84.0, -84.0 }, { -68.7, -56.8 }, { -34.6, -45.0 }, { -14.4, -30.8 }, { 0.0, 0.0 } } } },
        { EqStage{ { { Band::Peak, 1779.4, 14.54, 1.81 }, { Band::Peak, 4300.0, 6.21, 1.7 } } } },
        { DistortionStage{ { { -60.0, -48.0 }, { -40.0, -28.0 }, { -20.0, -10.4 }, { 0.0, -4.0 } } } },
        { GainStage{ 0.9 } },
    } };
}

// Fitted to the starts of finished lines, where the snippet is heard alone
Preset Preset::vasudanRadioSnippets()
{
    using Band = EqBand::Type;
    return { "Vasudan Radio: Snippets", {
        { EqStage{ {
            { Band::LowShelf, 63.8, -34.1, 1.0 },
            { Band::Peak, 1518.0, 5.0, 0.82 },
            { Band::Peak, 3361.3, 6.48, 2.45 },
        } } },
        { DistortionStage{ { { -60.0, -72.0 }, { -45.3, -52.0 }, { -30.0, -33.86 }, { -18.0, -20.55 }, { 0.0, -7.4 } } } },
        { GainStage{ 3.2 } },
    } };
}

Preset Preset::vasudanRadioMix()
{
    return { "Vasudan Radio: Mix", {
        { TrimStage{ -48.0 } },
        { RingModulationStage{ 105.0, 0.8 } },
        { NormalizeStage{ 15.0 } },
        { ClipsStage{ ":/Clips/MsgIntro.wav", 0.0, ":/Clips/MsgOutro.wav", 0.0 } },
    } };
}

Preset Preset::vasudanStandardVoice()
{
    return { "Vasudan Standard: Voice", { { NormalizeStage{ 5.0 } } } };
}

Preset Preset::vasudanStandardSnippets()
{
    return { "Vasudan Standard: Snippets", { { GainStage{ 0.0 } } } };
}

// The macro leaves the level alone, which only works while every voice comes from the
// same place. This level is what BtA's two finished Vasudan briefings came out at.
Preset Preset::vasudanStandardMix()
{
    return { "Vasudan Standard: Mix", {
        { TrimStage{ -48.0 } },
        { RingModulationStage{ 105.0, 0.8 } },
        { NormalizeStage{ 3.5 } },
    } };
}

QList<Preset> Preset::builtIns()
{
    return { terranRadio(), terranStandard(), vasudanRadioVoice(), vasudanRadioSnippets(), vasudanRadioMix(),
        vasudanStandardVoice(), vasudanStandardSnippets(), vasudanStandardMix() };
}

double Preset::timeShift(const AudioBuffer& buffer) const
{
    double shift = 0;
    for (const Stage& stage : stages) {
        if (!stage.enabled)
            continue;
        if (const auto* trim = std::get_if<TrimStage>(&stage.settings)) {
            const double threshold = Dsp::fromDb(trim->thresholdDb);
            const auto first = std::find_if(buffer.begin(), buffer.end(),
                [threshold](float v) { return std::abs(double(v)) > threshold; });
            shift -= double(first - buffer.begin()) / SampleRate;
        } else if (const auto* clips = std::get_if<ClipsStage>(&stage.settings)) {
            AudioBuffer intro;
            if (loadClip(clips->introPath, 0.0, intro, nullptr))
                shift += double(intro.size()) / SampleRate;
        }
    }
    return shift;
}

bool Preset::process(AudioBuffer& buffer, QString* error) const
{
    for (const Stage& stage : stages)
        if (stage.enabled && !runStage(stage, buffer, error))
            return false;
    return true;
}
