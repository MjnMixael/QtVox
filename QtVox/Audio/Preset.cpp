#include "Audio/Preset.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <algorithm>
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
        } else if constexpr (std::is_same_v<T, TrimStage>) {
            json["type"] = "trim";
            json["thresholdDb"] = s.thresholdDb;
        } else if constexpr (std::is_same_v<T, NormalizeStage>) {
            json["type"] = "normalize";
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
            eq.bands.push_back({ known->type, b["frequency"].toDouble(1000.0), b["gainDb"].toDouble(),
                b["width"].toDouble(1.0) });
        }
        stage.settings = eq;
    } else if (type == "distortion") {
        DistortionStage distortion;
        const QJsonArray points = json["points"].toArray();
        for (const QJsonValue& value : points)
            distortion.points.push_back({ value["inDb"].toDouble(), value["outDb"].toDouble() });
        std::stable_sort(distortion.points.begin(), distortion.points.end(),
            [](const CurvePoint& a, const CurvePoint& b) { return a.inDb < b.inDb; });
        stage.settings = distortion;
    } else if (type == "trim") {
        stage.settings = TrimStage{ json["thresholdDb"].toDouble(-48.0) };
    } else if (type == "normalize") {
        stage.settings = NormalizeStage{ json["gainDb"].toDouble(5.0) };
    } else if (type == "clips") {
        stage.settings = ClipsStage{ json["intro"].toString(), json["introGainDb"].toDouble(),
            json["outro"].toString(), json["outroGainDb"].toDouble() };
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

QList<Preset> Preset::builtIns()
{
    return { terranRadio(), terranStandard() };
}

bool Preset::process(AudioBuffer& buffer, QString* error) const
{
    for (const Stage& stage : stages)
        if (stage.enabled && !runStage(stage, buffer, error))
            return false;
    return true;
}
