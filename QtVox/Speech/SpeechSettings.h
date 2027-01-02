#pragma once

#include <QJsonObject>
#include <QMap>

#include "Speech/SpokenText.h"

struct VoiceSettings {
    QString voice;          // As in VoiceLibrary; empty until chosen
    int speaker = 0;        // For voices with more than one
    double speed = 1.0;
    double pitch = 0.0;     // Semitones; the length stays the same
    double variation = 1.0; // How much takes differ; 1 is what the voice was made for
    double pause = 0.2;     // Seconds between sentences

    QJsonObject toJson() const;
    static VoiceSettings fromJson(const QJsonObject& json);
    bool operator==(const VoiceSettings& other) const { return toJson() == other.toJson(); }
};

struct SpeechSettings {
    QMap<QString, VoiceSettings> voices;    // By species
    QList<Pronunciation> pronunciations;
    bool skipHeadings = true;

    QJsonObject toJson() const;
    static SpeechSettings fromJson(const QJsonObject& json);
};
