#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include <variant>
#include <vector>

#include "Audio/Dsp.h"

struct EqStage {
    std::vector<EqBand> bands;
};

struct DistortionStage {
    std::vector<CurvePoint> points;
};

struct TrimStage {
    double thresholdDb = -48.0;
};

// Matches the Audacity macros: gainDb is their ReplayGain "amp" value
struct NormalizeStage {
    double gainDb = 5.0;
};

// Beeps. An empty path means none; ":/Clips/..." is built in.
struct ClipsStage {
    QString introPath;
    double introGainDb = 0.0;
    QString outroPath;
    double outroGainDb = 0.0;
};

struct Stage {
    std::variant<EqStage, DistortionStage, TrimStage, NormalizeStage, ClipsStage> settings;
    bool enabled = true;
};

// A complete treatment for a line: stages run in order
struct Preset {
    QString name;
    std::vector<Stage> stages;

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject& json, Preset& preset, QString* error = nullptr);

    static Preset terranRadio();
    static Preset terranStandard();
    static QList<Preset> builtIns();

    // Returns false and sets error if the line is silent or a clip cannot be read
    bool process(AudioBuffer& buffer, QString* error = nullptr) const;
};
