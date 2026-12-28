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

struct GainStage {
    double gainDb = 0.0;
};

struct RingModulationStage {
    double frequency = 105.0;
    double amplitude = 0.8;
};

struct TrimStage {
    double thresholdDb = -48.0;
};

// Matches the Audacity macros: gainDb is their ReplayGain "amp" value
struct NormalizeStage {
    double gainDb = 5.0;
};

// Goes after normalizing and before the clips, so the beeps are left alone
struct LimiterStage {
    double ceilingDb = -1.0;
    double releaseMs = 100.0;
};

// Static or other noise, repeated for as long as the line lasts. An empty path means none.
struct BackgroundStage {
    QString path;
    double gainDb = 0.0;
};

// Beeps. An empty path means none; ":/Clips/..." is built in.
struct ClipsStage {
    QString introPath;
    double introGainDb = 0.0;
    QString outroPath;
    double outroGainDb = 0.0;
};

struct Stage {
    std::variant<EqStage, DistortionStage, GainStage, RingModulationStage, TrimStage, NormalizeStage, LimiterStage,
        BackgroundStage, ClipsStage> settings;
    bool enabled = true;

    // The sound files it uses, some of which may be empty or built in
    QList<QString*> soundPaths();
};

// A complete treatment for a line: stages run in order
struct Preset {
    QString name;
    std::vector<Stage> stages;

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject& json, Preset& preset, QString* error = nullptr);

    static Preset terranRadio();
    static Preset terranStandard();

    // A species with an alien track has one preset for each track, before they are mixed,
    // and one for the mix
    static Preset vasudanRadioVoice();
    static Preset vasudanRadioSnippets();
    static Preset vasudanRadioMix();
    static Preset vasudanStandardVoice();
    static Preset vasudanStandardSnippets();
    static Preset vasudanStandardMix();
    static QList<Preset> builtIns();

    // How far process() moves the audio, in seconds: later for an intro clip, earlier for
    // silence trimmed off the start
    double timeShift(const AudioBuffer& buffer) const;

    // Returns false and sets error if the line is silent or a clip cannot be read
    bool process(AudioBuffer& buffer, QString* error = nullptr) const;
};
