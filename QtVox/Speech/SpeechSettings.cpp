#include "Speech/SpeechSettings.h"

#include <QJsonArray>

#include <algorithm>

QJsonObject VoiceSettings::toJson() const
{
    QJsonObject json{
        { "voice", voice },
        { "speaker", speaker },
        { "speed", speed },
        { "variation", variation },
        { "pause", pause },
    };
    // Left out when unused, so speech generated before there was a pitch stays up to date
    if (pitch != 0.0)
        json["pitch"] = pitch;
    return json;
}

VoiceSettings VoiceSettings::fromJson(const QJsonObject& json)
{
    VoiceSettings settings;
    settings.voice = json["voice"].toString();
    settings.speaker = std::max(0, json["speaker"].toInt());
    settings.speed = std::clamp(json["speed"].toDouble(1.0), 0.25, 4.0);
    settings.pitch = std::clamp(json["pitch"].toDouble(), -12.0, 12.0);
    settings.variation = std::clamp(json["variation"].toDouble(1.0), 0.0, 3.0);
    settings.pause = std::clamp(json["pause"].toDouble(0.2), 0.0, 10.0);
    return settings;
}

QJsonObject SpeechSettings::toJson() const
{
    QJsonObject species;
    for (auto it = voices.begin(); it != voices.end(); ++it)
        species[it.key()] = it.value().toJson();
    QJsonArray words;
    for (const Pronunciation& entry : pronunciations)
        words.append(QJsonObject{ { "word", entry.word }, { "say", entry.say } });
    return { { "voices", species }, { "pronunciations", words }, { "skipHeadings", skipHeadings } };
}

SpeechSettings SpeechSettings::fromJson(const QJsonObject& json)
{
    SpeechSettings settings;
    const QJsonObject species = json["voices"].toObject();
    for (auto it = species.begin(); it != species.end(); ++it)
        settings.voices[it.key()] = VoiceSettings::fromJson(it.value().toObject());
    const QJsonArray words = json["pronunciations"].toArray();
    for (const QJsonValue& entry : words)
        settings.pronunciations.append({ entry["word"].toString(), entry["say"].toString() });
    settings.skipHeadings = json["skipHeadings"].toBool(true);
    return settings;
}
