#include "Project/SoundSetup.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>

#include <algorithm>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("SoundSetup", text);
}

QJsonObject treatmentToJson(const SpeciesTreatment& t)
{
    return { { "mix", t.mix }, { "voice", t.voice }, { "snippets", t.snippets } };
}

SpeciesTreatment treatmentFromJson(const QJsonValue& json)
{
    return { json["mix"].toString(), json["voice"].toString(), json["snippets"].toString() };
}

QString freeName(const QString& name, const QStringList& taken)
{
    QString free = name;
    for (int n = 2; taken.contains(free, Qt::CaseInsensitive); ++n)
        free = QString("%1 (%2)").arg(name).arg(n);
    return free;
}

} // namespace

QJsonObject SpeciesProfile::toJson() const
{
    QJsonObject settings;
    for (auto it = snippetSettings.begin(); it != snippetSettings.end(); ++it)
        settings[it.key()] = it.value().toJson();
    return {
        { "name", name },
        { "radio", treatmentToJson(radio) },
        { "standard", treatmentToJson(standard) },
        { "importWords", QJsonArray::fromStringList(importWords) },
        { "alienTrack", hasAlienTrack },
        { "packs", QJsonArray::fromStringList(packs) },
        { "snippets", settings },
        { "placement", placement.toJson() },
    };
}

SpeciesProfile SpeciesProfile::fromJson(const QJsonObject& json)
{
    const auto strings = [](const QJsonValue& value) {
        QStringList list;
        const QJsonArray array = value.toArray();
        for (const QJsonValue& v : array)
            list.append(v.toString());
        return list;
    };
    SpeciesProfile profile;
    profile.name = json["name"].toString();
    profile.radio = treatmentFromJson(json["radio"]);
    profile.standard = treatmentFromJson(json["standard"]);
    profile.importWords = strings(json["importWords"]);
    profile.hasAlienTrack = json["alienTrack"].toBool();
    profile.packs = strings(json["packs"]);
    const QJsonObject settings = json["snippets"].toObject();
    for (auto it = settings.begin(); it != settings.end(); ++it)
        profile.snippetSettings.insert(it.key(), SnippetSettings::fromJson(it.value().toObject()));
    profile.placement = PlacementSettings::fromJson(json["placement"].toObject());
    return profile;
}

const QList<SpeciesProfile>& SoundSetup::builtInSpecies()
{
    static const QList<SpeciesProfile> list = [] {
        SpeciesProfile terran;
        terran.name = "Terran";
        terran.radio.mix = Preset::terranRadio().name;
        terran.standard.mix = Preset::terranStandard().name;
        SpeciesProfile vasudan;
        vasudan.name = "Vasudan";
        vasudan.radio = { Preset::vasudanRadioMix().name, Preset::vasudanRadioVoice().name,
            Preset::vasudanRadioSnippets().name };
        vasudan.standard = { Preset::vasudanStandardMix().name, Preset::vasudanStandardVoice().name,
            Preset::vasudanStandardSnippets().name };
        // -VP covers head animation style personas such as Ast-VP1
        vasudan.importWords = QStringList{ "Vasudan", "-VP" };
        vasudan.hasAlienTrack = true;
        vasudan.packs = QStringList{ ":/Snippets/Vasudan" };
        return QList<SpeciesProfile>{ terran, vasudan };
    }();
    return list;
}

const QList<Preset>& SoundSetup::builtInPresets()
{
    static const QList<Preset> list = Preset::builtIns();
    return list;
}

bool SoundSetup::isBuiltInSpecies(const QString& name)
{
    return std::any_of(builtInSpecies().begin(), builtInSpecies().end(),
        [&name](const SpeciesProfile& p) { return p.name == name; });
}

bool SoundSetup::isBuiltInPreset(const QString& name)
{
    return std::any_of(builtInPresets().begin(), builtInPresets().end(),
        [&name](const Preset& p) { return p.name == name; });
}

const Preset* SoundSetup::preset(const QString& name) const
{
    // The user's own come first, so a later version that builds in the same name
    // does not change how it sounds
    for (const QList<Preset>* list : { &presets, &builtInPresets() })
        for (const Preset& preset : *list)
            if (preset.name == name)
                return &preset;
    return nullptr;
}

const SpeciesProfile* SoundSetup::profile(const QString& name) const
{
    for (const SpeciesProfile& profile : species)
        if (profile.name == name)
            return &profile;
    return nullptr;
}

LineSound SoundSetup::sound(const QString& speciesName, Treatment treatment) const
{
    LineSound sound;
    const SpeciesProfile* found = profile(speciesName);
    if (!found) {
        sound.problem = tr("QtVox has no species \"%1\". Add or import it in Tools > Species.").arg(speciesName);
        return sound;
    }
    const auto look = [this, &sound](const QString& name, Preset& result) {
        if (name.isEmpty())
            return;
        if (const Preset* known = preset(name))
            result = *known;
        else
            sound.problem = tr("QtVox has no preset \"%1\". Add or import it in Tools > Presets.").arg(name);
    };
    const SpeciesTreatment& names = found->treatment(treatment);
    look(names.mix, sound.mix);
    sound.hasAlienTrack = found->hasAlienTrack;
    if (found->hasAlienTrack) {
        look(names.voice, sound.voice);
        look(names.snippets, sound.snippets);
        sound.packs = found->packs;
        sound.snippetSettings = found->snippetSettings;
        sound.placement = found->placement;
        if (sound.packs.isEmpty())
            sound.problem = tr("%1 has no snippet pack. Add one in Tools > Species.").arg(speciesName);
    }
    return sound;
}

QStringList SoundSetup::presetNames() const
{
    QStringList names;
    for (const QList<Preset>* list : { &builtInPresets(), &presets })
        for (const Preset& preset : *list)
            names.append(preset.name);
    names.removeDuplicates();
    return names;
}

QStringList SoundSetup::speciesNames() const
{
    QStringList names;
    for (const SpeciesProfile& profile : species)
        names.append(profile.name);
    return names;
}

QStringList SoundSetup::usersOf(const QString& preset) const
{
    QStringList names;
    for (const SpeciesProfile& profile : species)
        for (const SpeciesTreatment* t : { &profile.radio, &profile.standard })
            if (t->mix == preset || t->voice == preset || t->snippets == preset)
                names.append(profile.name);
    names.removeDuplicates();
    return names;
}

SoundSetup SoundSetup::usedBy(const QSet<QString>& names) const
{
    SoundSetup used;
    for (const SpeciesProfile& profile : species) {
        if (!names.contains(profile.name))
            continue;
        const auto same = std::find_if(used.species.begin(), used.species.end(),
            [&profile](const SpeciesProfile& p) { return p.name == profile.name; });
        if (same != used.species.end())
            *same = profile;
        else
            used.species.append(profile);
    }
    for (const Preset& preset : presets) {
        const QStringList users = usersOf(preset.name);
        if (std::any_of(users.begin(), users.end(), [&names](const QString& user) { return names.contains(user); }))
            used.presets.append(preset);
    }
    return used;
}

QString SoundSetup::freePresetName(const QString& name) const
{
    return freeName(name, presetNames());
}

QString SoundSetup::freeSpeciesName(const QString& name) const
{
    return freeName(name, speciesNames());
}

void SoundSetup::save(QJsonObject& json, const QDir& base) const
{
    const PathMap relative = [&base](const QString& path) { return base.relativeFilePath(path); };
    QJsonArray presetArray, speciesArray;
    for (const Preset& preset : presets)
        presetArray.append(mapPaths(preset, relative).toJson());
    for (const SpeciesProfile& profile : species) {
        const QJsonObject saved = profile.toJson();
        const bool untouched = std::any_of(builtInSpecies().begin(), builtInSpecies().end(),
            [&saved](const SpeciesProfile& p) { return p.toJson() == saved; });
        if (!untouched)
            speciesArray.append(mapPaths(profile, relative).toJson());
    }
    if (!presetArray.isEmpty())
        json["presets"] = presetArray;
    if (!speciesArray.isEmpty())
        json["species"] = speciesArray;
}

bool SoundSetup::load(const QJsonObject& json, const QDir& base, SoundSetup& setup, QString* error)
{
    const PathMap absolute = [&base](const QString& path) { return QDir::cleanPath(base.absoluteFilePath(path)); };
    SoundSetup loaded;
    const QJsonArray presetArray = json["presets"].toArray();
    for (const QJsonValue& value : presetArray) {
        Preset preset;
        if (!Preset::fromJson(value.toObject(), preset, error))
            return false;
        loaded.presets.append(mapPaths(preset, absolute));
    }
    const QJsonArray speciesArray = json["species"].toArray();
    for (const QJsonValue& value : speciesArray) {
        const SpeciesProfile profile = mapPaths(SpeciesProfile::fromJson(value.toObject()), absolute);
        const auto same = std::find_if(loaded.species.begin(), loaded.species.end(),
            [&profile](const SpeciesProfile& p) { return p.name == profile.name; });
        if (same != loaded.species.end())
            *same = profile;
        else if (!profile.name.isEmpty())
            loaded.species.append(profile);
    }
    setup = loaded;
    return true;
}

Preset SoundSetup::mapPaths(Preset preset, const PathMap& map)
{
    for (Stage& stage : preset.stages)
        for (QString* path : stage.soundPaths())
            if (!path->isEmpty() && !path->startsWith(":/"))
                *path = map(*path);
    return preset;
}

SpeciesProfile SoundSetup::mapPaths(SpeciesProfile profile, const PathMap& map)
{
    for (QString& path : profile.packs)
        if (!path.startsWith(":/"))
            path = map(path);
    return profile;
}
