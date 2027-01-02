// Developer tests, not shipped. The window tests run the real MainWindow; use
// QT_QPA_PLATFORM=offscreen to run them without a display.
// Set QTVOX_TEST_SCREENSHOTS to a folder to keep pictures of the window, and
// QTVOX_TEST_AUDIO to a folder of recordings to export those too. QTVOX_TEST_SCRIPTS is a
// folder of FRED scripts, each with a .json of the same name holding what it should read
// as: { template, lines: [{ section (0 to 3), file, text, persona }] }.

#include <QtTest>

#include <QAction>
#include <QAudioDevice>
#include <QAudioOutput>
#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QCborMap>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTableView>
#include <QTabWidget>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

#include "Alien/AutoPlace.h"
#include "Audio/AudioFile.h"
#include "Audio/Dsp.h"
#include "Models/ImportModel.h"
#include "Models/LineListModel.h"
#include "Project/LineExport.h"
#include "Project/LineRender.h"
#include "Project/Project.h"
#include "Script/ScriptFile.h"
#include "Project/SoundBundle.h"
#include "Project/SoundLibrary.h"
#include "Script/ScriptImport.h"
#include "Speech/LineSpeech.h"
#include "Speech/SpeechEngine.h"
#include "Speech/VoiceLibrary.h"
#include "Theme.h"
#include "Windows/ImportDialog.h"
#include "Windows/MainWindow.h"
#include "Windows/PresetsDialog.h"
#include "Windows/ProjectSettingsDialog.h"
#include "Windows/SpeciesDialog.h"
#include "Windows/SpeechSettingsDialog.h"
#include "Windows/SpokenTextDialog.h"
#include "Windows/VoicesDialog.h"
#include "Widgets/StageEditor.h"
#include "Widgets/TimelineView.h"

namespace {

// Bursts of tone with gaps, loud enough to survive trimming
AudioBuffer speechLike(double seconds, double frequency)
{
    AudioBuffer buffer(size_t(seconds * SampleRate));
    for (size_t i = 0; i < buffer.size(); ++i) {
        const double t = double(i) / SampleRate;
        const bool on = std::fmod(t, 0.4) < 0.3;
        buffer[i] = on ? float(0.4 * std::sin(2 * 3.14159265358979 * frequency * t)) : 0.0f;
    }
    return buffer;
}

QString cell(const MainWindow& window, int row, int column)
{
    const auto* model = window.findChild<LineListModel*>();
    return model->index(row, column).data().toString();
}

void screenshot(QWidget& widget, const QString& name)
{
    const QString folder = qEnvironmentVariable("QTVOX_TEST_SCREENSHOTS");
    if (folder.isEmpty())
        return;
    QTest::qWait(50);   // Let the layout settle
    widget.grab().save(QDir(folder).filePath(name + ".png"));
}

// Stands in for Piper: half a second for every word, at a pitch set by the voice's name
class FakeEngine : public SpeechEngine
{
public:
    QString problem() override { return QString(); }
    bool speak(const QString& text, const VoiceSettings& settings, AudioBuffer& audio, QString* error) override
    {
        spoken.append(text);
        if (text.contains("unspeakable")) {
            *error = "Cannot say that.";
            return false;
        }
        audio = speechLike(0.5 * double(text.split(' ').size()), 400 + 50 * double(settings.voice.size()));
        return true;
    }
    static inline QStringList spoken;
};

// Answers the next message box, which would otherwise block the test
void closeNextMessageBox(QString* text = nullptr, int tries = 50)
{
    QTimer::singleShot(200, qApp, [text, tries] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (text)
                *text = box->text() + '\n' + box->informativeText();
            box->close();
        } else if (tries > 1) {
            closeNextMessageBox(text, tries - 1);
        }
    });
}

} // namespace

class QtVoxTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void projectRoundTrip();
    void projectRejectsBadFiles();
    void fileNames();
    void planChecksLines();
    void decodesText();
    void readsFredScripts();
    void readsRealScripts();
    void readsCsv();
    void checksImportRows();
    void matchesRecordings();
    void placesSnippets();
    void rendersAlienLines();
    void preparesSpokenText();
    void preparesRealText();
    void readsVoiceCatalog();
    void plansSpeech();
    void limits();
    void init();
    void savesSounds();
    void sharesSoundsBetweenProjects();
    void adoptsSounds();
    void recommendsVoices();
    void changesPitch();
    void windowPlaysSamples();
    void windowOffersVoice();
    void windowSharesSounds();
    void exportsRatesAndFolders();
    void windowSortsFolders();
    void windowOpensChoices();
    void windowClosesWithListOpen_data();
    void windowClosesWithListOpen();
    void windowSpeaksUnsaved();
    void combinesPacks();
    void sharesSpecies();
    void windowEditsPresets();
    void windowEditsSpecies();
    void windowImports();
    void windowExports();
    void windowPreviews();
    void windowEditsSnippets();
    void speaksWithPiper();
    void windowGeneratesSpeech();
    void windowPlays();
    void windowHandlesRecordings();
    void windowSavesAndOpens();
    void windowHandlesLargeBatch();

private:
    QString path(const QString& name) const { return m_dir.filePath(name); }
    void writeAudio(const QString& name, double seconds = 1.0, double frequency = 1000);

    QTemporaryDir m_dir;
};

void QtVoxTests::initTestCase()
{
    QVERIFY(m_dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, path("settings"));
    Theme::apply(Theme::Mode::Dark);
    QVERIFY(QDir(m_dir.path()).mkpath("audio/briefing"));
    QStandardPaths::setTestModeEnabled(true);
}

// Species, presets, and voices chosen in one test would carry over to the next
void QtVoxTests::init()
{
    SoundLibrary::setFolder(path("library"));
    QDir(path("library")).removeRecursively();
    QSettings().remove("speech");
}

void QtVoxTests::sharesSoundsBetweenProjects()
{
    QString warning;
    SoundSetup library = SoundLibrary::load(&warning);
    QCOMPARE(library.speciesNames(), QStringList({ "Terran", "Vasudan" }));
    QVERIFY(warning.isEmpty());
    SpeciesProfile alien = SoundSetup::builtInSpecies()[1];
    alien.name = "Ancient";
    alien.radio.mix = "Mine";
    library.presets = { Preset{ "Mine", { { LimiterStage() } } }, Preset{ "Other", {} } };
    library.species.append(alien);
    QVERIFY(SoundLibrary::save(library));
    SoundSetup loaded = SoundLibrary::load(&warning);
    QVERIFY(warning.isEmpty());
    QVERIFY(loaded.species[2].toJson() == alien.toJson());
    QCOMPARE(loaded.presetNames().mid(loaded.presetNames().size() - 2), QStringList({ "Mine", "Other" }));

    // A project file only carries what its lines use
    Project project;
    project.sounds = loaded;
    project.usesLibrary = true;
    project.lines.resize(1);
    QVERIFY(project.save(path("carry.qtvox")));
    Project back;
    QVERIFY(back.load(path("carry.qtvox")) && back.usesLibrary);
    QCOMPARE(back.sounds.speciesNames().size(), 2);
    QVERIFY(back.sounds.presets.isEmpty());
    project.lines[0].species = "Ancient";
    QVERIFY(project.save(path("carry.qtvox")));
    QVERIFY(back.load(path("carry.qtvox")));
    QCOMPARE(back.sounds.speciesNames().last(), "Ancient");
    QCOMPARE(back.sounds.presets.size(), 1);

    // A damaged file is kept and not fatal
    QFile file(path("library/sounds.json"));
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write("{\"app\":") > 0);
    file.close();
    loaded = SoundLibrary::load(&warning);
    QCOMPARE(loaded.species.size(), 2);
    QVERIFY(warning.contains("sounds-unread-1.json") && QFile::exists(path("library/sounds-unread-1.json")));
}

void QtVoxTests::adoptsSounds()
{
    SpeciesProfile alien = SoundSetup::builtInSpecies()[1];
    alien.name = "Ancient";
    alien.radio.mix = "Mine";
    Project project;
    project.usesLibrary = true;
    project.sounds.presets = { Preset{ "Mine", { { LimiterStage{ -3, 100 } } } } };
    project.sounds.species.append(alien);
    project.lines.resize(1);
    project.lines[0].species = "Ancient";
    project.speech.voices["Ancient"].voice = "creaky";

    // From another computer: added with its presets
    SoundSetup library;
    Project copy = project;
    SoundLibrary::Adopted adopted = SoundLibrary::adopt(copy, library);
    QCOMPARE(adopted.added, QStringList("Ancient"));
    QCOMPARE(library.presets.size(), 1);
    QVERIFY(copy.sounds.profile("Ancient") && copy.usesLibrary);

    // In the library already: the library's is used
    library.presets[0].stages[0].settings = LimiterStage{ -9, 100 };
    copy = project;
    adopted = SoundLibrary::adopt(copy, library);
    QVERIFY(adopted.added.isEmpty());
    QCOMPARE(std::get<LimiterStage>(copy.sounds.preset("Mine")->stages[0].settings).ceilingDb, -9.0);

    // A species new to the library whose preset name is taken by something else
    library.species.removeLast();
    copy = project;
    SoundLibrary::adopt(copy, library);
    QCOMPARE(copy.sounds.profile("Ancient")->radio.mix, "Mine (2)");
    QCOMPARE(std::get<LimiterStage>(copy.sounds.preset("Mine (2)")->stages[0].settings).ceilingDb, -3.0);

    // Files that are not here
    Project away = project;
    away.sounds.species[2].packs = QStringList{ path("not here") };
    library = SoundSetup();
    adopted = SoundLibrary::adopt(away, library);
    QCOMPARE(adopted.missing, QStringList("Ancient"));
    QCOMPARE(library.species.size(), 2);
    QCOMPARE(away.lines[0].species, "Ancient");
    QVERIFY(away.soundFor(away.lines[0]).problem.contains("Ancient"));

    // Older projects had their own. The first to change a built-in species becomes the library's...
    Project older;
    older.sounds.species[1].placement.lead = 0.4;
    older.sounds.presets = { Preset{ "Spare", {} } };
    older.lines.resize(1);
    older.lines[0].species = "Vasudan";
    older.speech.voices["Vasudan"].voice = "deep";
    library = SoundSetup();
    copy = older;
    adopted = SoundLibrary::adopt(copy, library);
    QVERIFY(adopted.added.isEmpty());
    QCOMPARE(library.species.size(), 2);
    QCOMPARE(library.profile("Vasudan")->placement.lead, 0.4);
    QVERIFY(library.preset("Spare"));
    // ...and the next is kept beside it, once, however often it is opened
    older.sounds.species[1].placement.lead = 0.7;
    for (int i = 0; i < 2; ++i) {
        copy = older;
        adopted = SoundLibrary::adopt(copy, library);
        QCOMPARE(library.speciesNames(), QStringList({ "Terran", "Vasudan", "Vasudan (2)" }));
        QCOMPARE(copy.lines[0].species, "Vasudan (2)");
        QCOMPARE(copy.soundFor(copy.lines[0]).placement.lead, 0.7);
        QCOMPARE(copy.speech.voices["Vasudan (2)"].voice, "deep");
        QCOMPARE(library.presets.size(), 1);
    }
}

void QtVoxTests::windowSharesSounds()
{
    // Made without a project, and there in the next window
    {
        MainWindow window;
        window.show();
        bool ran = false;
        QTimer::singleShot(200, qApp, [&] {
            auto* dialog = qobject_cast<SpeciesDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QPushButton*>("newButton")->click();
            auto* name = dialog->findChild<QLineEdit*>("nameEdit");
            name->setText("Shivan");
            emit name->editingFinished();
            ran = true;
            dialog->accept();
        });
        window.findChild<QAction*>("actionSpecies")->trigger();
        QVERIFY(ran);
        QVERIFY(!window.isWindowModified());    // It is not part of the project
    }
    Project other;
    other.lines.resize(1);
    QVERIFY(other.save(path("other.qtvox")));
    MainWindow window;
    window.openProject(path("other.qtvox"));
    auto* model = window.findChild<LineListModel*>();
    const auto choices = [&] {
        return model->index(0, LineListModel::Species).data(LineListModel::ChoicesRole).toStringList();
    };
    QCOMPARE(choices().last(), "Shivan");
    QVERIFY(model->setData(model->index(0, LineListModel::Species), "Shivan"));
    QVERIFY(window.saveTo(path("other.qtvox")));
    // Somewhere without it
    QVERIFY(QDir(path("library")).removeRecursively());
    window.openProject(path("other.qtvox"));
    QCOMPARE(choices().last(), "Shivan");
    QVERIFY(QFile::exists(path("library/sounds.json")));
}

void QtVoxTests::changesPitch()
{
    // Like Piper, a faster voice gives less audio at the same pitch
    class ToneEngine : public SpeechEngine
    {
    public:
        QString problem() override { return QString(); }
        bool speak(const QString&, const VoiceSettings& settings, AudioBuffer& audio, QString*) override
        {
            audio.resize(size_t(SampleRate * (2.0 / settings.speed + settings.pause)));
            for (size_t i = 0; i < audio.size(); ++i)
                audio[i] = float(0.3 * std::sin(2 * 3.14159265358979 * 400 * double(i) / SampleRate));
            return true;
        }
    };
    SpeechEngine::replace(std::make_unique<ToneEngine>());
    const auto restore = qScopeGuard([] { SpeechEngine::replace(nullptr); });
    for (const double pitch : { 0.0, -12.0, -3.5, 2.0, 12.0 }) {
        VoiceSettings voice;
        voice.pitch = pitch;
        voice.speed = 0.8;
        AudioBuffer audio;
        QVERIFY(LineSpeech::speak("x", voice, audio, nullptr));
        const double seconds = double(audio.size()) / SampleRate;
        QVERIFY2(std::abs(seconds - 2.7) < 0.01, qPrintable(QString::number(seconds)));
        int crossings = 0;
        for (size_t i = 1; i < audio.size(); ++i)
            crossings += audio[i - 1] < 0 && audio[i] >= 0;
        const double wanted = 400 * std::pow(2.0, pitch / 12);
        QVERIFY2(std::abs(crossings / seconds / wanted - 1) < 0.005, qPrintable(QString("%1: %2").arg(pitch).arg(crossings / seconds)));
    }
    // Existing speech stays up to date
    VoiceSettings voice;
    QVERIFY(!voice.toJson().contains("pitch"));
    voice.pitch = -2.5;
    QVERIFY(VoiceSettings::fromJson(voice.toJson()) == voice);
}

void QtVoxTests::recommendsVoices()
{
    const QList<RecommendedVoice>& voices = VoiceLibrary::recommended();
    QCOMPARE(voices.size(), 7);
    for (const RecommendedVoice& voice : voices) {
        QVERIFY(!voice.note.isEmpty() && !voice.license().isEmpty());
        QVERIFY(voice.offer.size() > 50000000);
        QVERIFY(voice.offer.sampleUrl.startsWith("https://") && voice.offer.sampleUrl.endsWith("/samples/speaker_0.mp3"));
        for (const VoiceOffer::File& file : voice.offer.files)
            QCOMPARE(file.md5.size(), 32);
    }
}

void QtVoxTests::windowPlaysSamples()
{
    writeAudio("audio/sample.wav", 3.0, 600);
    QFile file(path("audio/sample.wav"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray body = file.readAll();
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int requests = 0;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        QTcpSocket* socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            const QByteArray request = socket->readAll();
            if (!request.startsWith("GET"))
                return;
            const bool found = request.contains("good");
            if (found)
                ++requests;
            socket->write(found ? "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body
                                : QByteArray("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"));
            socket->disconnectFromHost();
        });
    });
    const QString base = QString("http://127.0.0.1:%1/").arg(server.serverPort());
    VoiceOffer good;
    good.name = "aa-good";
    good.languageCode = "en_GB";
    good.sampleUrl = base + "good.mp3";
    VoiceOffer bad = good;
    bad.name = "bb-bad";
    bad.sampleUrl = base + "gone.mp3";

    VoicesDialog dialog;
    dialog.show();
    // Something to hear before the list is fetched
    auto* list = dialog.findChild<QListWidget*>("voiceList");
    auto* combo = dialog.findChild<QComboBox*>("languageCombo");
    auto* play = dialog.findChild<QPushButton*>("playButton");
    combo->setCurrentIndex(0);
    QCOMPARE(list->count(), 7);
    QVERIFY(list->item(0)->text().contains("en_US-ryan-medium"));
    QVERIFY(play->isEnabled());
    QVERIFY(dialog.findChild<QPushButton*>("downloadButton")->isEnabled());     // Its license came with QtVox
    screenshot(dialog, "voices_recommended");

    dialog.setOffers({ good, bad });
    QCOMPARE(list->count(), 2);
    list->setCurrentRow(0);
    AudioBuffer heard;
    int prepared = 0;
    connect(&dialog, &VoicesDialog::samplePrepared, this, [&](const AudioBuffer& audio) { heard = audio; ++prepared; });
    play->click();
    QTRY_COMPARE(prepared, 1);
    QVERIFY(std::abs(double(heard.size()) / SampleRate - 3.0) < 0.1);
    QTRY_VERIFY(play->isEnabled());
    const AudioBuffer plain = heard;
    // With the effect, and without getting it again
    dialog.findChild<QComboBox*>("effectCombo")->setCurrentIndex(1);
    play->click();
    QTRY_COMPARE(prepared, 2);
    QVERIFY(heard.size() > plain.size() && heard != plain);
    QCOMPARE(requests, 1);
    list->setCurrentRow(1);
    QTRY_VERIFY(play->isEnabled());
    play->click();
    QTRY_COMPARE(prepared, 3);
    QVERIFY(heard.empty());
    QVERIFY(dialog.findChild<QLabel*>("message")->text().contains("Could not get the sample"));
    QVERIFY(play->isEnabled());
}

void QtVoxTests::windowOffersVoice()
{
    SpeechEngine::replace(std::make_unique<FakeEngine>());
    VoiceLibrary::setFolder(path("no voices"));
    const auto restore = qScopeGuard([] { SpeechEngine::replace(nullptr); VoiceLibrary::setFolder(QString()); });
    MainWindow window;
    window.show();
    QString message;
    closeNextMessageBox(&message);
    window.offerVoice();
    QVERIFY(message.contains("en_US-ryan-medium") && message.contains("MB") && message.contains("CC BY-NC-SA 4.0")
        && message.contains("Non-commercial"));
    // Only once
    message.clear();
    window.offerVoice();
    QVERIFY(message.isEmpty());
}

void QtVoxTests::writeAudio(const QString& name, double seconds, double frequency)
{
    QString error;
    QVERIFY2(AudioFile::saveWav(path(name), speechLike(seconds, frequency), &error), qPrintable(error));
}

void QtVoxTests::projectRoundTrip()
{
    writeAudio("audio/round.wav");
    Project project;
    project.exportSettings = { path("out dir"), ExportSettings::Format::Wav, 7 };
    Line line;
    line.fileName = "m1_01";
    line.text = QString::fromUtf8("Alpha 1, \"form up\"\nn\xc3\xb3w");
    line.treatment = Treatment::Standard;
    line.audioPath = path("audio/round.wav");
    line.exportKey = "abc";
    line.snippets = { { "krax-nif", 0.125, -2.5, true }, { "arr!", 1.5, 0.0, false } };
    line.voiceStart = 0.15;
    line.spokenText = "Alpha One, form up";
    line.speechKey = "def";
    line.voice = VoiceSettings{ "own", 3, 1.25, 0.5, 0.75 };
    project.speech.voices["Vasudan"] = { "shared", 0, 0.9, 1.0, 0.2 };
    project.speech.pronunciations = { { "GTD", "G T D" } };
    project.speech.skipHeadings = false;
    line.snippetsEdited = true;
    project.sounds.species[1].placement.lead = 0.3;
    project.sounds.species[1].placement.alienGainDb = -4.5;
    project.lines = { line, Line() };

    QString error;
    QVERIFY2(project.save(path("round.qtvox"), &error), qPrintable(error));

    // Paths are stored relative, so the folder can move
    QFile file(path("round.qtvox"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray data = file.readAll();
    QVERIFY(data.contains("\"audio/round.wav\""));
    QVERIFY(!data.contains(m_dir.path().toUtf8()));

    Project loaded;
    QVERIFY2(loaded.load(path("round.qtvox"), &error), qPrintable(error));
    QCOMPARE(loaded.lines.size(), size_t(2));
    QCOMPARE(loaded.lines[0].fileName, line.fileName);
    QCOMPARE(loaded.lines[0].text, line.text);
    QVERIFY(loaded.lines[0].treatment == Treatment::Standard);
    QCOMPARE(loaded.lines[0].audioPath, QDir::cleanPath(line.audioPath));
    QCOMPARE(loaded.lines[0].exportKey, line.exportKey);
    QVERIFY(loaded.lines[1].audioPath.isEmpty());
    QVERIFY(loaded.lines[0].snippets == line.snippets);
    QCOMPARE(loaded.lines[0].voiceStart, 0.15);
    QCOMPARE(loaded.lines[0].spokenText, line.spokenText);
    QCOMPARE(loaded.lines[0].speechKey, line.speechKey);
    QVERIFY(loaded.lines[0].voice == line.voice && !loaded.lines[1].voice);
    QVERIFY(loaded.speech.toJson() == project.speech.toJson());
    QVERIFY(loaded.lines[0].snippetsEdited && !loaded.lines[1].snippetsEdited);
    QVERIFY(loaded.sounds.species[1].placement == project.sounds.species[1].placement);
    QCOMPARE(loaded.exportSettings.folder, QDir::cleanPath(path("out dir")));
    QVERIFY(loaded.exportSettings.format == ExportSettings::Format::Wav);
    QCOMPARE(loaded.exportSettings.quality, 7);
}

void QtVoxTests::projectRejectsBadFiles()
{
    const struct { const char* name; const char* data; } files[] = {
        { "bad1.qtvox", "not json" },
        { "bad2.qtvox", "{\"app\":\"Other\"}" },
        { "bad3.qtvox", "{\"app\":\"QtVox\",\"version\":999}" },
    };
    for (const auto& f : files) {
        QFile file(path(f.name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(f.data);
        file.close();
        Project project;
        project.lines.resize(3);
        QString error;
        QVERIFY(!project.load(path(f.name), &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(project.lines.size(), size_t(3));
    }
    QString error;
    QVERIFY(!Project().load(path("missing.qtvox"), &error));
}

void QtVoxTests::fileNames()
{
    QVERIFY(Project::fileNameProblem("bta2_m1_05_ms001").isEmpty());
    QVERIFY(Project::fileNameProblem("line one").isEmpty());
    for (const char* bad : { "", " ", "../up", "a/b", "a\\b", "c:x", "..", ".hidden", "end.", " lead", "q?" })
        QVERIFY2(!Project::fileNameProblem(bad).isEmpty(), bad);
}

void QtVoxTests::planChecksLines()
{
    writeAudio("audio/plan.wav");
    Project project;
    project.exportSettings.folder = path("audio");
    const auto add = [&](const QString& name, const QString& audio, const QString& species = "Terran") {
        Line line;
        line.id = Project::nextLineId();
        line.fileName = name;
        line.audioPath = audio;
        line.species = species;
        project.lines.push_back(line);
    };
    add("fine", path("audio/plan.wav"));
    add("twice", path("audio/plan.wav"));
    add("TWICE", path("audio/plan.wav"));
    add("noaudio", QString());
    add("alien", path("audio/plan.wav"), "Shivan");
    add("../escape", path("audio/plan.wav"));
    const LineExport::Plan ogg = LineExport::plan(project, { 0, 1, 2, 3, 4, 5 }, LineExport::Existing::Replace);
    QCOMPARE(ogg.jobs.size(), 1);
    QCOMPARE(ogg.failures.size(), 5);

    // Exporting WAV into the source folder must not replace the source
    project.exportSettings.format = ExportSettings::Format::Wav;
    project.lines[0].fileName = "plan";
    const LineExport::Plan wav = LineExport::plan(project, { 0 }, LineExport::Existing::Replace);
    QCOMPARE(wav.jobs.size(), 0);
    QCOMPARE(wav.failures.size(), 1);
}

namespace {

const char* const Script =
    "test.fs2\nThe Mission\n\n"
    "\n\nBriefings\n---------\n\n"
    "Sender: <no sender specified>\nPersona: <no persona specified>\nFile: t_br01.ogg\nMessage: Pilots.\n\nTwo paragraphs.\n\n\n"
    "\n\nMessages\n--------\n\n"
    "Sender: Alpha 2\nPersona: Wingman 1\nFile: t_ms01.ogg\nMessage: On it, \"sir\".\n\n\n"
    "Sender: Astarte\nPersona: Ast-VP1\nFile: t_ms02.wav\nMessage: A gap.\n\n\n\nStill the same message.\n\n\n"
    "Sender: <none>\nPersona: <none>\nFile: none.wav\nMessage: No file.\n\n\n"
    "Sender: Alpha 3\nPersona: <none>\nFile: t_ms01.ogg\nMessage: On it, \"sir\".\n\n\n"
    "Sender: Alpha 3\nPersona: <none>\nFile: T_MS01.ogg\nMessage: Different.\n\n\n"
    "Sender: Alpha 4\nPersona: <none>\nFile: t_ms03.ogg\nMessage: \n\n\n";

} // namespace

void QtVoxTests::decodesText()
{
    QCOMPARE(ScriptFile::decode("a\r\nb\rc"), "a\nb\nc");
    QCOMPARE(ScriptFile::decode("\xEF\xBB\xBF" "caf\xC3\xA9"), QString::fromUtf8("caf\xC3\xA9"));
    QCOMPARE(ScriptFile::decode("it\x92s caf\xE9"), QString::fromUtf8("it\xE2\x80\x99s caf\xC3\xA9"));
}

void QtVoxTests::readsFredScripts()
{
    using Section = ScriptLine::Section;
    QVERIFY(ScriptFile::looksLikeFred(Script));
    const ScriptContents read = ScriptFile::readFred(Script, ScriptFile::defaultTemplate());
    QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
    QVERIFY2(read.unread.isEmpty(), qPrintable(read.unread.join('|')));
    QCOMPARE(read.lines.size(), 7);
    QVERIFY(read.lines[0].section == Section::Briefing);
    QCOMPARE(read.lines[0].text, "Pilots.\n\nTwo paragraphs.");
    QVERIFY(read.lines[0].sender.isEmpty() && read.lines[0].persona.isEmpty());
    QVERIFY(read.lines[1].section == Section::Message);
    QCOMPARE(read.lines[1].sender, "Alpha 2");
    QCOMPARE(read.lines[2].text, "A gap.\n\n\n\nStill the same message.");
    QVERIFY(read.lines[6].text.isEmpty());

    // The wrong format says so and does not guess
    QVERIFY(!ScriptFile::readFred(Script, "Who: $sender\nWave: $filename\nSays: $message").error.isEmpty());
    QVERIFY(!ScriptFile::readFred(Script, "$message").error.isEmpty());
    QVERIFY(!ScriptFile::readFred("", ScriptFile::defaultTemplate()).error.isEmpty());

    // Characters that mean something to a regular expression
    const ScriptContents odd = ScriptFile::readFred(
        "m.fs2\nM\n\n\n\nMessages\n--------\n\n(a.ogg)* $5+ Hi there\n\n\n(b.ogg)* $5+ Bye\n\n\n", "($filename)* $5+ $message");
    QCOMPARE(odd.lines.size(), 2);
    QCOMPARE(odd.lines[0].text, "Hi there");
}

void QtVoxTests::readsRealScripts()
{
    const QString folder = qEnvironmentVariable("QTVOX_TEST_SCRIPTS");
    if (folder.isEmpty())
        QSKIP("QTVOX_TEST_SCRIPTS is not set");
    int count = 0, lines = 0;
    for (const QFileInfo& info : QDir(folder).entryInfoList({ "*.txt" }, QDir::Files)) {
        QFile script(info.absoluteFilePath());
        QFile answers(info.absoluteFilePath().chopped(4) + ".json");
        QVERIFY(script.open(QIODevice::ReadOnly) && answers.open(QIODevice::ReadOnly));
        const QJsonObject expected = QJsonDocument::fromJson(answers.readAll()).object();
        const ScriptContents read = ScriptFile::readFred(ScriptFile::decode(script.readAll()), expected["template"].toString());
        QVERIFY2(read.error.isEmpty(), qPrintable(info.fileName() + ": " + read.error));
        QVERIFY2(read.unread.isEmpty(), qPrintable(info.fileName() + ": " + read.unread.value(0).left(200)));
        const QJsonArray array = expected["lines"].toArray();
        QVERIFY2(read.lines.size() == array.size(), qPrintable(QString("%1: %2 of %3").arg(info.fileName())
            .arg(read.lines.size()).arg(array.size())));
        for (int i = 0; i < array.size(); ++i) {
            const QJsonObject line = array[i].toObject();
            QCOMPARE(read.lines[i].fileName, line["file"].toString());
            QCOMPARE(read.lines[i].text, line["text"].toString());
            QCOMPARE(read.lines[i].persona, line["persona"].toString());
            QCOMPARE(int(read.lines[i].section), line["section"].toInt() + 1);
        }
        ++count;
        lines += int(array.size());
    }
    QVERIFY(count > 0);
    qInfo("%d scripts, %d lines", count, lines);
}

void QtVoxTests::readsCsv()
{
    const auto rows = ScriptFile::readCsv("File Name,Text,Character,Treatment\n"
        "a.ogg,\"Hello, \"\"pilot\"\".\nGo.\",Alpha 1,Standard\n\n b.ogg , Plain ,,\n");
    QCOMPARE(rows.size(), 3);
    const ScriptFile::CsvColumns columns = ScriptFile::guessColumns(rows);
    QVERIFY(columns.hasHeader);
    const ScriptContents read = ScriptFile::linesFromCsv(rows, columns);
    QCOMPARE(read.lines.size(), 2);
    QCOMPARE(read.lines[0].text, "Hello, \"pilot\".\nGo.");
    QCOMPARE(read.lines[0].sender, "Alpha 1");
    QCOMPARE(read.lines[1].fileName, "b.ogg");
    QCOMPARE(read.lines[1].text, "Plain");
    const auto made = ScriptImport::makeRows(read.lines, SoundSetup::builtInSpecies());
    QVERIFY(made.rows[0].treatment == Treatment::Standard && made.rows[1].treatment == Treatment::Radio);

    // Tabs, commas in the text, no headings, and the text first
    const auto tabs = ScriptFile::readCsv("Hello, there, pilot\tx_01\nAnd you too\tx_02");
    const ScriptFile::CsvColumns guess = ScriptFile::guessColumns(tabs);
    QVERIFY(!guess.hasHeader);
    QCOMPARE(guess.text, 0);
    QCOMPARE(guess.fileName, 1);
    QCOMPARE(ScriptFile::linesFromCsv(tabs, guess).lines.size(), 2);
    QVERIFY(!ScriptFile::linesFromCsv({}, {}).error.isEmpty());
}

void QtVoxTests::checksImportRows()
{
    using Action = ImportRow::Action;
    const ScriptContents read = ScriptFile::readFred(Script, ScriptFile::defaultTemplate());
    ScriptImport::Rows made = ScriptImport::makeRows(read.lines, SoundSetup::builtInSpecies());
    QCOMPARE(made.repeats, 1);
    QCOMPARE(made.rows.size(), 6);
    QVERIFY(made.rows[0].treatment == Treatment::Standard);
    QVERIFY(made.rows[1].treatment == Treatment::Radio);
    QCOMPARE(made.rows[1].species, "Terran");
    QCOMPARE(made.rows[2].species, "Vasudan");
    QCOMPARE(made.rows[2].fileName, "t_ms02");

    Project project;
    Line line;
    line.fileName = "T_BR01";
    line.text = "Old text";
    project.lines.push_back(line);
    line.fileName = "t_ms02";
    line.text = made.rows[2].text;
    project.lines.push_back(line);
    ScriptImport::check(made.rows, project);
    QVERIFY(made.rows[0].action == Action::UpdateText);
    QVERIFY(made.rows[1].action == Action::Add);
    QVERIFY(made.rows[2].action == Action::Unchanged);
    QVERIFY(made.rows[3].action == Action::Blocked);   // none.wav
    ScriptLine empty;
    empty.fileName = "EmptyMsg.wav";
    QVERIFY(ScriptImport::makeRows({ empty }, {}).rows[0].fileName.isEmpty());
    QVERIFY(made.rows[4].action == Action::Blocked);   // Same name, other text
    QVERIFY(made.rows[5].action == Action::Add && !made.rows[5].note.isEmpty());

    // Leaving the first out frees its name
    made.rows[1].include = false;
    ScriptImport::check(made.rows, project);
    QVERIFY(made.rows[4].action == Action::Add);
}

void QtVoxTests::matchesRecordings()
{
    QVERIFY(QDir(m_dir.path()).mkpath("takes/sub"));
    QVERIFY(QDir(m_dir.path()).mkpath("takes/out"));
    for (const char* name : { "takes/A1.wav", "takes/sub/a2.wav", "takes/a3.wav", "takes/sub/a3.wav", "takes/extra.wav",
             "takes/have.wav", "takes/out/a4.wav" })
        writeAudio(name, 0.2);
    Project project;
    project.exportSettings.folder = path("takes/out");
    for (const char* name : { "a1", "a2", "a3", "a4", "have" }) {
        Line line;
        line.fileName = name;
        project.lines.push_back(line);
    }
    project.lines[4].audioPath = path("takes/extra.wav");
    const ScriptImport::Matches matches = ScriptImport::matchRecordings(project, path("takes"));
    QCOMPARE(matches.audio.size(), 2);
    QCOMPARE(matches.audio[1].first, 1);
    QVERIFY(matches.audio[1].second.endsWith("sub/a2.wav"));
    QCOMPARE(matches.ambiguous, QStringList("a3"));
    QCOMPARE(matches.unusedFiles.size(), 1);
}

void QtVoxTests::placesSnippets()
{
    const auto pack = SnippetPack::get(":/Snippets/Vasudan");
    QVERIFY(pack);
    QCOMPARE(pack->snippets.size(), size_t(159));
    QVERIFY(!SnippetPack::get(path("no such folder")));

    // Two phrases with a pause between them
    AudioBuffer voice = speechLike(3.0, 500);
    voice.resize(voice.size() + SampleRate);
    const AudioBuffer second = speechLike(2.0, 500);
    voice.insert(voice.end(), second.begin(), second.end());
    // The gaps in speechLike are shorter than a pause
    const std::vector<Interval> phrases = AutoPlace::findPhrases(voice);
    QCOMPARE(phrases.size(), size_t(2));
    QVERIFY(std::abs(phrases[1].start - 4.0) < 0.03);
    QVERIFY(AutoPlace::findPhrases({}).empty());

    const PlacementSettings settings;
    const std::vector<Interval> targets = AutoPlace::targets(phrases, settings.lead, settings);
    for (unsigned seed = 0; seed < 200; ++seed) {
        AutoPlace::Random random(seed);
        std::vector<SnippetPlacement> placed = AutoPlace::fill(targets, {}, *pack, settings, random);
        QVERIFY(placed.size() >= 2);
        QCOMPARE(placed.front().start, 0.0);
        QSet<QString> names;
        bool inSecond = false;
        for (size_t i = 0; i < placed.size(); ++i) {
            const Snippet* snippet = pack->find(placed[i].snippet);
            QVERIFY(snippet && snippet->autoFill);
            names.insert(snippet->name);
            const double end = placed[i].start + snippet->seconds();
            // The pause stays a pause, and nothing outlasts the voice
            QVERIFY(end < 6.0);
            QVERIFY(placed[i].start < 3.0 || placed[i].start >= 3.99);
            QVERIFY(placed[i].start >= 3.0 || end < 3.3);
            inSecond = inSecond || placed[i].start >= 3.99;
            if (i + 1 < placed.size())
                QVERIFY(placed[i + 1].start - end > settings.shortestBreak - 0.002);
        }
        QVERIFY(inSecond);
        QCOMPARE(names.size(), qsizetype(placed.size()));

        // Filling around a kept snippet leaves it where it is and does not cover it
        SnippetPlacement kept = placed[1];
        kept.locked = true;
        const double keptEnd = kept.start + pack->find(kept.snippet)->seconds();
        placed = AutoPlace::fill(targets, { kept }, *pack, settings, random);
        QCOMPARE(std::count(placed.begin(), placed.end(), kept), 1);
        for (const SnippetPlacement& p : placed)
            if (!(p == kept))
                QVERIFY(p.start + pack->find(p.snippet)->seconds() <= kept.start + 0.002 || p.start >= keptEnd - 0.002);

        const SnippetPlacement before = placed[0];
        AutoPlace::reroll(placed, 0, *pack, random);
        QVERIFY(placed[0].snippet != before.snippet);
        QCOMPARE(placed[0].start, before.start);
    }

    // Short lines are not always given the same few snippets
    QSet<QString> firsts;
    for (unsigned seed = 0; seed < 200; ++seed) {
        AutoPlace::Random random(seed);
        firsts.insert(AutoPlace::fill({ { 0.0, 2.3 } }, {}, *pack, settings, random).front().snippet);
    }
    QVERIFY(firsts.size() > 80);

    // A line long enough to use every snippet still ends
    AutoPlace::Random random(1);
    QVERIFY(AutoPlace::fill({ { 0.0, 600.0 } }, {}, *pack, settings, random).size() > 200);
}

void QtVoxTests::rendersAlienLines()
{
    writeAudio("audio/alien.wav", 4.0, 700);
    Line line;
    line.id = Project::nextLineId();
    line.fileName = "alien";
    line.species = "Vasudan";
    line.audioPath = path("audio/alien.wav");

    LineRender radio, again, standard;
    QString error;
    QVERIFY2(LineRender::render(line, SoundSetup().sound(line.species, line.treatment), radio, &error), qPrintable(error));
    QVERIFY(radio.filled && !radio.line.snippets.empty());
    QVERIFY(std::abs(Dsp::loudnessDb(radio.processed) - -10.6) < 1.5);

    // Once filled, a line comes out the same every time
    QVERIFY(LineRender::render(radio.line, SoundSetup().sound(line.species, line.treatment), again));
    QVERIFY(!again.filled);
    QVERIFY(again.processed == radio.processed);

    // Standard has no beeps
    line = radio.line;
    line.treatment = Treatment::Standard;
    QVERIFY(LineRender::render(line, SoundSetup().sound(line.species, line.treatment), standard));
    AudioBuffer intro, outro;
    QVERIFY(AudioFile::load(":/Clips/MsgIntro.wav", intro) && AudioFile::load(":/Clips/MsgOutro.wav", outro));
    QVERIFY(std::abs(double(radio.processed.size()) - double(standard.processed.size() + intro.size() + outro.size()))
        < SampleRate * 0.05);

    // Every part of the track counts toward the export key, and locking does not
    Project project;
    const QString key = project.exportKeyFor(line);
    Line moved = line;
    moved.snippets[0].start += 0.01;
    QVERIFY(project.exportKeyFor(moved) != key);
    moved = line;
    moved.snippets[0].gainDb = -3;
    QVERIFY(project.exportKeyFor(moved) != key);
    moved = line;
    moved.snippets[0].locked = true;
    QCOMPARE(project.exportKeyFor(moved), key);

    // A deleted track stays empty; an unknown snippet explains itself
    line.snippets.clear();
    line.snippetsEdited = true;
    QVERIFY(LineRender::render(line, SoundSetup().sound(line.species, line.treatment), again));
    QVERIFY(!again.filled && again.line.snippets.empty());
    line.snippets = { { "not in the pack", 0.0, 0.0, false } };
    QVERIFY(!LineRender::render(line, SoundSetup().sound(line.species, line.treatment), again, &error));
    QVERIFY(error.contains("not in the pack"));
}

void QtVoxTests::preparesSpokenText()
{
    const struct { const char* display; const char* spoken; int notes; } cases[] = {
        { "Alpha 1, form up.", "Alpha 1, form up.", 0 },
        { "Two\nparagraphs", "Two. paragraphs.", 0 },
        { "!html <div class='blue'>GTD Nereid<br/>Vasuda<br/>2359/03/17</div>\n\n<span class='blue'>Operation Templar</span>\n\n"
          "Welcome to the <span class='red'>Hammer</span> of Light.", "Welcome to the Hammer of Light.", 1 },
        { "!html <span class='blue'>Only a title</span>", "Only a title.", 0 },
        { "Get <span class='blue'>two</span> of them.", "Get two of them.", 0 },
        { "Hold on. <static> We are hit!", "Hold on. We are hit!", 1 },
        { "Press [$Tab$] or $Alt-H$ now.", "Press Tab or Alt-H now.", 2 },
        { "Keep $$ away", "Keep $$ away.", 0 },
        { "The $r Lucifer and $b{ two ships $} left.", "The Lucifer and two ships left.", 0 },
        { "You have $shotCounter shots, #callsign#.", "You have shots,.", 2 },
        { "He said $quotehello$quote$semicolon go", "He said \"hello\"; go.", 0 },
        { "It cost $5 million & more.", "It cost $5 million and more.", 0 },
        { "From zod@gta to you.", "From zod at gta to you.", 0 },
        { "*** <static> ***", "", 1 },
        { "", "", 0 },
    };
    for (const auto& c : cases) {
        const SpokenText result = SpokenText::prepare(QString::fromUtf8(c.display), true, {});
        QCOMPARE(result.text, QString::fromUtf8(c.spoken));
        QCOMPARE(result.notes.size(), c.notes);
    }
    QCOMPARE(SpokenText::prepare("!html <div>The Place<br/>Today</div>Hello.", false, {}).text, "The Place. Today. Hello.");
    QCOMPARE(SpokenText::prepare(QString::fromUtf8("Don\xe2\x80\x99t \xe2\x80\x9cwait\xe2\x80\x9d"), true, {}).text, "Don't \"wait\"");

    const QList<Pronunciation> words{ { "GTD", "G T D" }, { "IN", "eye en" }, { "GTD Orion", "the Orion" }, { "zod", "zahd" },
        { "Orion", "GTD" }, { "a.b", "dot" }, { "", "nothing" } };
    QCOMPARE(SpokenText::pronounce("GTD Orion, GTD Zod in IN. gtd zods axb a.b Orion", words),
        "the Orion, G T D zahd in eye en. gtd zods axb dot GTD");
}

void QtVoxTests::preparesRealText()
{
    const QString folder = qEnvironmentVariable("QTVOX_TEST_SCRIPTS");
    if (folder.isEmpty())
        QSKIP("QTVOX_TEST_SCRIPTS is not set");
    QFile report(QDir(folder).filePath("../spoken.txt"));
    QVERIFY(report.open(QIODevice::WriteOnly));
    int count = 0, noted = 0;
    for (const QFileInfo& info : QDir(folder).entryInfoList({ "*_0.json" }, QDir::Files)) {
        QFile file(info.filePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonArray lines = QJsonDocument::fromJson(file.readAll()).object()["lines"].toArray();
        for (const QJsonValue& line : lines) {
            const SpokenText spoken = SpokenText::prepare(line["text"].toString(), true, {});
            ++count;
            noted += !spoken.notes.isEmpty();
            QVERIFY2(!spoken.text.contains(QRegularExpression("[<>\\[\\]{}|]|class=|html")), qPrintable(spoken.text));
            report.write((spoken.text + "\n    " + spoken.notes.join(" / ") + "\n").toUtf8());
        }
    }
    QVERIFY(count > 0);
    qInfo("%d texts, %d with notes", count, noted);
}

void QtVoxTests::readsVoiceCatalog()
{
    const QByteArray json = R"({
        "en_GB-test-medium": { "language": { "code": "en_GB", "name_english": "English", "country_english": "Great Britain" },
            "quality": "medium", "num_speakers": 3, "files": {
                "en/x/en_GB-test-medium.onnx": { "size_bytes": 3000000000, "md5_digest": "AB" },
                "en/x/en_GB-test-medium.onnx.json": { "size_bytes": 5, "md5_digest": "cd" },
                "en/x/MODEL_CARD": { "size_bytes": 1 } } },
        "../escape": { "files": { "a.onnx": {}, "a.onnx.json": {} } },
        "no-model": { "files": { "a.onnx.json": {} } } })";
    const QList<VoiceOffer> offers = VoiceLibrary::readCatalog(json);
    QCOMPARE(offers.size(), 1);
    QCOMPARE(offers[0].size(), 3000000005LL);
    QCOMPARE(offers[0].files.last().name, "en_GB-test-medium.onnx");
    QVERIFY(offers[0].files.last().url.endsWith("/en/x/en_GB-test-medium.onnx"));
    QVERIFY(offers[0].cardUrl.endsWith("/en/x/MODEL_CARD"));
    QVERIFY(VoiceLibrary::readCatalog("not json").isEmpty());

    VoicesDialog dialog;
    dialog.show();
    dialog.setOffers(offers);
    QCOMPARE(dialog.findChild<QListWidget*>("voiceList")->count(), 1);
    // Not before the license has been shown
    QVERIFY(!dialog.findChild<QPushButton*>("downloadButton")->isEnabled());
    screenshot(dialog, "voices");
}

void QtVoxTests::plansSpeech()
{
    writeAudio("audio/recorded.wav");
    QVERIFY(QDir(m_dir.path()).mkpath("speech1"));
    writeAudio("speech1/taken.wav");
    writeAudio("speech1/mine.wav");
    Project project;
    project.speech.voices["Vasudan"].voice = "v";
    const auto add = [&project](const QString& name, const QString& text, const QString& species = "Vasudan") -> Line& {
        Line line;
        line.id = Project::nextLineId();
        line.fileName = name;
        line.text = text;
        line.species = species;
        project.lines.push_back(line);
        return project.lines.back();
    };
    add("new", "Hello.");
    add("taken", "Someone else's file is in the way.");
    add("mine", "My own speech.").audioPath = path("speech1/mine.wav");
    project.lines.back().speechKey = "old";
    add("recorded", "A recording.").audioPath = path("audio/recorded.wav");
    add("novoice", "Terran has no voice.", "Terran");
    add("empty", "<static>");
    add("NEW", "The same name.");
    const QList<int> all{ 0, 1, 2, 3, 4, 5, 6 };
    const LineSpeech::Plan plan = LineSpeech::plan(project, all, path("speech1"), LineSpeech::Existing::Needed);
    QCOMPARE(plan.skipped, 1);
    QCOMPARE(plan.failures.size(), 2);
    QCOMPARE(plan.jobs.size(), 4);
    QVERIFY(plan.jobs[0].path.endsWith("/new.wav"));
    QVERIFY(plan.jobs[1].path.endsWith("/taken_2.wav"));
    QVERIFY(plan.jobs[2].path.endsWith("/mine.wav"));
    QVERIFY(plan.jobs[3].path.endsWith("/NEW_2.wav"));
    // A recording that already sits in the speech folder is not written over either
    project.lines[3].audioPath = path("speech1/taken.wav");
    project.lines[3].fileName = "taken";
    const LineSpeech::Plan replace = LineSpeech::plan(project, { 3 }, path("speech1"), LineSpeech::Existing::Replace);
    QCOMPARE(replace.jobs.size(), 1);
    QVERIFY(replace.jobs[0].path.endsWith("/taken_2.wav"));
}

void QtVoxTests::limits()
{
    // Quiet, a loud stretch, one lone peak, quiet again
    AudioBuffer in(SampleRate * 2);
    for (size_t i = 0; i < in.size(); ++i) {
        const double t = double(i) / SampleRate;
        in[i] = float((t > 0.5 && t < 0.8 ? 3.0 : 0.3) * std::sin(2 * 3.14159265358979 * 440 * t));
    }
    in[size_t(SampleRate * 1.6)] = -5.0f;
    AudioBuffer out = in;
    Dsp::applyLimiter(out, -1.0, 100.0);
    QCOMPARE(out.size(), in.size());
    const float ceiling = float(Dsp::fromDb(-1.0));
    double steepest = 0, before = 1;
    for (size_t i = 0; i < out.size(); ++i) {
        QVERIFY(std::abs(out[i]) <= ceiling + 1e-6f);
        if (std::abs(in[i]) < 0.05)
            continue;
        const double gain = double(out[i]) / double(in[i]);
        QVERIFY(gain > 0 && gain < 1.0001);
        steepest = std::max(steepest, std::abs(gain - before));
        before = gain;
    }
    QVERIFY2(steepest < 0.1, qPrintable(QString::number(steepest)));     // Turned down gradually
    // Untouched well before a peak, still loud during it, and recovered after
    for (size_t i = 0; i < size_t(SampleRate * 0.49); ++i)
        QCOMPARE(out[i], in[i]);
    QVERIFY(Dsp::peakDb(AudioBuffer(out.begin() + SampleRate * 6 / 10, out.begin() + SampleRate * 7 / 10)) > -1.5);
    QVERIFY(std::abs(Dsp::peakDb(AudioBuffer(out.end() - 1000, out.end())) - Dsp::toDb(0.3)) < 0.3);
    AudioBuffer quiet = speechLike(0.5, 500), same = quiet;
    Dsp::applyLimiter(same, -1.0, 100.0);
    QVERIFY(same == quiet);
    AudioBuffer tiny{ 4.0f }, none;
    Dsp::applyLimiter(tiny, -6.0, 100.0);
    Dsp::applyLimiter(none, -6.0, 100.0);
    QVERIFY(std::abs(tiny[0] - float(Dsp::fromDb(-6.0))) < 1e-6f && none.empty());

    // In a preset it holds the voice down and leaves the beeps alone
    Preset plain = Preset::terranRadio(), limited = plain;
    limited.stages.insert(limited.stages.end() - 1, Stage{ LimiterStage{ -20.0, 100.0 } });
    AudioBuffer a = speechLike(2.0, 700), b = a, intro, outro;
    QVERIFY(plain.process(a) && limited.process(b) && AudioFile::load(":/Clips/MsgIntro.wav", intro)
        && AudioFile::load(":/Clips/MsgOutro.wav", outro));
    QCOMPARE(a.size(), b.size());
    QVERIFY(std::equal(intro.begin(), intro.end(), b.begin()));
    const auto voice = [&](const AudioBuffer& line) {
        return Dsp::peakDb(AudioBuffer(line.begin() + qsizetype(intro.size()), line.end() - qsizetype(outro.size())));
    };
    QVERIFY(voice(a) > -15.0);
    QVERIFY(std::abs(voice(b) - -20.0) < 0.01);
}

void QtVoxTests::savesSounds()
{
    writeAudio("audio/beep.wav", 0.2);
    Project project;
    project.sounds = SoundSetup();
    QCOMPARE(project.sounds.speciesNames(), QStringList({ "Terran", "Vasudan" }));
    QVERIFY(project.save(path("plain.qtvox")));
    QFile plain(path("plain.qtvox"));
    QVERIFY(plain.open(QIODevice::ReadOnly));
    QVERIFY(!plain.readAll().contains("species"));  // Nothing changed, so nothing to say

    // One of every stage survives
    Preset preset{ "Mine", {} };
    for (const Stage& stage : StageEditor::newStages())
        preset.stages.push_back(stage);
    std::get<ClipsStage>(preset.stages.back().settings).introPath = QDir::cleanPath(path("audio/beep.wav"));
    preset.stages[2].enabled = false;
    std::get<BackgroundStage>(preset.stages[7].settings).path = QDir::cleanPath(path("audio/beep.wav"));
    project.sounds.presets.append(preset);
    SpeciesProfile alien = SoundSetup::builtInSpecies()[1];
    alien.name = "Ancient";
    alien.radio.mix = "Mine";
    alien.importWords = QStringList{ "ANC" };
    alien.packs.append(QDir::cleanPath(path("audio")));
    alien.snippetSettings["krax-nif"] = { false, -3.0 };
    project.sounds.species.append(alien);
    project.sounds.species[0].standard.mix = "Mine";
    QVERIFY(project.save(path("sounds.qtvox")));
    QFile saved(path("sounds.qtvox"));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    const QByteArray data = saved.readAll();
    QVERIFY(data.contains("\"audio/beep.wav\"") && !data.contains(m_dir.path().toUtf8()));

    Project loaded;
    QString error;
    QVERIFY2(loaded.load(path("sounds.qtvox"), &error), qPrintable(error));
    QCOMPARE(loaded.sounds.speciesNames(), QStringList({ "Terran", "Vasudan", "Ancient" }));
    QVERIFY(loaded.sounds.presets[0].toJson() == preset.toJson());
    for (int i = 0; i < 3; ++i)
        QVERIFY(loaded.sounds.species[i].toJson() == project.sounds.species[i].toJson());
    QCOMPARE(loaded.sounds.usersOf("Mine"), QStringList({ "Terran", "Ancient" }));
    QCOMPARE(loaded.sounds.freePresetName("mine"), "mine (2)");

    // Projects from before species had their own timing
    QFile old(path("old.qtvox"));
    QVERIFY(old.open(QIODevice::WriteOnly));
    old.write(R"({"app":"QtVox","version":1,"placement":{"lead":0.4},"lines":[]})");
    old.close();
    QVERIFY(loaded.load(path("old.qtvox")));
    QCOMPARE(loaded.sounds.profile("Vasudan")->placement.lead, 0.4);

    // A background sound repeats to the end of the line and does not make it longer
    AudioBuffer hum(SampleRate, 0.0f), beep;
    QVERIFY(AudioFile::load(path("audio/beep.wav"), beep));
    const Preset noisy{ "", { { BackgroundStage{ path("audio/beep.wav"), 0.0 } } } };
    QVERIFY(noisy.process(hum));
    QCOMPARE(hum.size(), size_t(SampleRate));
    QVERIFY(std::equal(beep.begin(), beep.end(), hum.begin() + qsizetype(beep.size() * 3)));

    // What is missing says so
    SoundSetup broken;
    broken.species[0].radio.mix = "Gone";
    broken.species[1].packs.clear();
    QVERIFY(broken.sound("Terran", Treatment::Radio).problem.contains("Gone"));
    QVERIFY(broken.sound("Terran", Treatment::Standard).problem.isEmpty());
    QVERIFY(!broken.sound("Vasudan", Treatment::Radio).problem.isEmpty());
    QVERIFY(broken.sound("Nobody", Treatment::Radio).problem.contains("Nobody"));

    // Values that would break the math are brought into range
    Preset wild;
    QVERIFY(Preset::fromJson(QJsonDocument::fromJson(R"({"stages":[{"type":"eq","bands":[{"type":"peak",
        "frequency":0,"gainDb":999,"width":0}]},{"type":"limiter","ceilingDb":50,"releaseMs":0}]})").object(), wild));
    AudioBuffer audio = speechLike(0.5, 700);
    QVERIFY(wild.process(audio));
    QVERIFY(std::all_of(audio.begin(), audio.end(), [](float v) { return std::isfinite(v); }));

    // Species from a script go by each species' own words
    ScriptLine line;
    line.fileName = "x";
    line.persona = "Anc-1";
    QCOMPARE(ScriptImport::makeRows({ line }, project.sounds.species).rows[0].species, "Ancient");
}

void QtVoxTests::exportsRatesAndFolders()
{
    writeAudio("audio/rate.wav", 2.0, 1000);
    Project project;
    project.exportSettings.folder = path("rates");
    Line line;
    line.fileName = "rate";
    line.audioPath = path("audio/rate.wav");
    line.folder = "briefing";
    project.lines = { line };
    const QString usual = project.exportKeyFor(line);

    // The header has the rate, and the audio comes back the same length and level
    AudioBuffer reference;
    double level = 0;
    for (const int rate : { 44100, 22050, 48000 }) {
        for (const auto format : { ExportSettings::Format::Wav, ExportSettings::Format::Ogg }) {
            project.exportSettings.sampleRate = rate;
            project.exportSettings.format = format;
            const auto plan = LineExport::plan(project, { 0 }, LineExport::Existing::Replace);
            QCOMPARE(plan.jobs.size(), 1);
            const ExportResult result = LineExport::run(plan.jobs[0]);
            QVERIFY2(result.outcome == ExportResult::Outcome::Done, qPrintable(result.error));
            QFile file(project.outputPath(line));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray data = file.readAll();
            const qsizetype at = format == ExportSettings::Format::Wav ? 24 : data.indexOf("\x01vorbis") + 12;
            QCOMPARE(int(qFromLittleEndian<quint32>(data.constData() + at)), rate);
            AudioBuffer back;
            QVERIFY(AudioFile::load(project.outputPath(line), back));
            double sum = 0;
            for (const float v : back)
                sum += double(v) * double(v);
            const double power = 10 * std::log10(sum / double(back.size()));
            if (reference.empty()) {
                reference = back;
                level = power;
            }
            QVERIFY(std::abs(double(back.size()) - double(reference.size())) <= 4);
            QVERIFY2(std::abs(power - level) < 0.5, qPrintable(QString("%1 %2").arg(rate).arg(power - level)));
        }
    }
    QVERIFY(project.exportKeyFor(line) != usual);

    // Folders only count when asked for
    QCOMPARE(project.outputPath(line), path("rates/rate.ogg"));
    project.exportSettings.subfolders = true;
    QCOMPARE(project.outputPath(line), path("rates/briefing/rate.ogg"));
    const auto plan = LineExport::plan(project, { 0 }, LineExport::Existing::Replace);
    QVERIFY(LineExport::run(plan.jobs[0]).outcome == ExportResult::Outcome::Done);
    QVERIFY(QFile::exists(path("rates/briefing/rate.ogg")));

    QVERIFY(project.save(path("rates.qtvox")));
    Project loaded;
    QVERIFY(loaded.load(path("rates.qtvox")));
    QCOMPARE(loaded.exportSettings.sampleRate, 48000);
    QVERIFY(loaded.exportSettings.subfolders);
    QCOMPARE(loaded.lines[0].folder, "briefing");
    QFile bad(path("badfolder.qtvox"));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write(R"({"app":"QtVox","version":1,"export":{"sampleRate":7,"subfolders":true},"lines":[{"file":"a","folder":"../.."}]})");
    bad.close();
    QVERIFY(loaded.load(path("badfolder.qtvox")));
    QCOMPARE(loaded.exportSettings.sampleRate, 44100);
    QVERIFY(loaded.lines[0].folder.isEmpty());

    // Script sections all go to folders the game knows
    for (const auto section : { ScriptLine::Section::CommandBriefing, ScriptLine::Section::Briefing,
             ScriptLine::Section::Debriefing, ScriptLine::Section::Message })
        QVERIFY(Project::voiceFolders().contains(ScriptImport::voiceFolder(section)));
}

void QtVoxTests::windowOpensChoices()
{
    Project setup;
    for (const char* name : { "one", "two", "three" }) {
        Line line;
        line.fileName = name;
        setup.lines.push_back(line);
    }
    QVERIFY(setup.save(path("choices.qtvox")));
    MainWindow window;
    window.resize(1100, 600);
    window.show();
    window.openProject(path("choices.qtvox"));
    auto* table = window.findChild<QTableView*>("lineTable");
    const auto at = [&](int row, int column) {
        return table->visualRect(table->model()->index(row, column)).center();
    };
    const auto click = [&](int row, int column, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::mouseClick(table->viewport(), Qt::LeftButton, modifiers, at(row, column));
        QTest::qWait(50);
    };
    const auto editors = [&] { return table->viewport()->findChildren<QComboBox*>().size(); };
    const auto popup = [] { return QApplication::activePopupWidget(); };

    // One click opens the list, and picking from it is the whole edit
    click(1, LineListModel::Species);
    QTRY_VERIFY(popup());
    auto* combo = table->viewport()->findChild<QComboBox*>();
    QVERIFY(combo && combo->view()->isVisible());
    QCOMPARE(combo->currentText(), "Terran");
    screenshot(window, "choices_open");
    QTest::keyClick(combo->view(), Qt::Key_Down);
    QTest::keyClick(combo->view(), Qt::Key_Return);
    QTRY_COMPARE(editors(), 0);
    QVERIFY(!popup());
    QCOMPARE(cell(window, 1, LineListModel::Species), "Vasudan");
    QCOMPARE(cell(window, 0, LineListModel::Species), "Terran");

    // Again on the same cell, now with the mouse
    click(1, LineListModel::Species);
    QTRY_VERIFY(popup());
    combo = table->viewport()->findChild<QComboBox*>();
    QVERIFY(combo);
    QCOMPARE(combo->currentText(), "Vasudan");
    QTest::qWait(QApplication::doubleClickInterval());  // The list ignores a release right after it opens
    const QPoint first = combo->view()->visualRect(combo->model()->index(0, 0)).center();
    QTest::mouseMove(combo->view()->viewport(), first);
    QTest::mouseClick(combo->view()->viewport(), Qt::LeftButton, Qt::NoModifier, first);
    QTRY_COMPARE(editors(), 0);
    QCOMPARE(cell(window, 1, LineListModel::Species), "Terran");

    // Closing it without a choice changes nothing and leaves no combo box behind
    click(2, LineListModel::TreatmentColumn);
    QTRY_VERIFY(popup());
    combo = table->viewport()->findChild<QComboBox*>();
    QVERIFY(combo);
    QTest::keyClick(combo->view(), Qt::Key_Escape);
    QTRY_COMPARE(editors(), 0);
    QCOMPARE(cell(window, 2, LineListModel::TreatmentColumn), "Radio");

    // Selecting several lines, or clicking other cells, does not open anything
    click(0, LineListModel::TreatmentColumn, Qt::ControlModifier);
    click(1, LineListModel::TreatmentColumn, Qt::ShiftModifier);
    QVERIFY(!popup() && editors() == 0);
    click(0, LineListModel::Status);
    click(0, LineListModel::FileName);
    QVERIFY(!popup());
    QTest::mousePress(table->viewport(), Qt::LeftButton, Qt::NoModifier, at(0, LineListModel::Species));
    QTest::mouseMove(table->viewport(), at(2, LineListModel::Species));
    QTest::mouseRelease(table->viewport(), Qt::LeftButton, Qt::NoModifier, at(2, LineListModel::Species));
    QTest::qWait(50);
    QVERIFY(!popup() && editors() == 0);
}

void QtVoxTests::windowClosesWithListOpen_data()
{
    QTest::addColumn<int>("wait");
    for (const int ms : { 0, 1, 5, 20, 200 })
        QTest::addRow("%d ms", ms) << ms;
}

void QtVoxTests::windowClosesWithListOpen()
{
    QFETCH(int, wait);
    Project setup;
    setup.lines.resize(2);
    QVERIFY(setup.save(path("closing.qtvox")));
    {
        MainWindow window;
        window.show();
        window.openProject(path("closing.qtvox"));
        auto* table = window.findChild<QTableView*>("lineTable");
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
            table->visualRect(table->model()->index(0, LineListModel::Species)).center());
        QTest::qWait(wait);
        // Another project can replace the lines under an open list too
        if (wait == 20)
            window.openProject(path("closing.qtvox"));
    }
    QTest::qWait(50);
}

void QtVoxTests::windowSpeaksUnsaved()
{
    SpeechEngine::replace(std::make_unique<FakeEngine>());
    const auto restore = qScopeGuard([] { SpeechEngine::replace(nullptr); });
    QVERIFY(QDir(m_dir.path()).mkpath("draft/speech"));
    writeAudio("draft/speech/line_001.wav", 0.3);   // Someone else's, in the way
    const auto original = [&] {
        QFile file(path("draft/speech/line_001.wav"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QByteArray before = original();

    QString draft;
    {
        MainWindow window;
        window.show();
        auto* model = window.findChild<LineListModel*>();
        const auto audio = [&](int row) {
            return QDir::fromNativeSeparators(model->index(row, LineListModel::Audio).data(Qt::ToolTipRole).toString());
        };
        for (int row = 0; row < 2; ++row) {
            window.findChild<QAction*>("actionAddLine")->trigger();
            QVERIFY(model->setData(model->index(row, LineListModel::Text), "Good hunting, pilots."));
        }
        // A voice, without going through the window for it
        QVERIFY(QDir().mkpath(VoiceLibrary::folder()));
        bool chosen = false;
        QTimer::singleShot(200, qApp, [&] {
            auto* dialog = qobject_cast<SpeechSettingsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            for (auto* combo : dialog->findChildren<QComboBox*>())
                if (combo->count() > 1)
                    combo->setCurrentIndex(combo->count() - 1);
            chosen = true;
            dialog->accept();
        });
        for (const char* name : { "fake-a", "fake-many" }) {
            QFile voice(QDir(VoiceLibrary::folder()).filePath(QString(name) + ".onnx"));
            QFile config(voice.fileName() + ".json");
            QVERIFY(voice.open(QIODevice::WriteOnly) && config.open(QIODevice::WriteOnly));
            config.write(QByteArray(name) == "fake-many" ? R"({"num_speakers":2,"speaker_id_map":{"ann":0,"bob":1}})" : R"({"num_speakers":1})");
        }
        window.findChild<QAction*>("actionSpeechSettings")->trigger();
        QVERIFY(chosen);

        // Nothing is asked
        QSignalSpy spoken(&window, &MainWindow::speechFinished);
        window.generateSpeech({ 0, 1 }, LineSpeech::Existing::Needed);
        QVERIFY(spoken.wait(10000));
        QCOMPARE(cell(window, 0, LineListModel::Status), "Ready");
        draft = QFileInfo(audio(0)).absolutePath();
        QVERIFY(QFile::exists(audio(0)) && !draft.startsWith(m_dir.path()));
        // A second take goes over the first
        window.generateSpeech({ 0 }, LineSpeech::Existing::Replace);
        QVERIFY(spoken.wait(10000));
        QCOMPARE(QDir(draft).entryList(QDir::Files).size(), 2);

        // A failed save changes nothing
        const QString drafted = audio(0);
        QVERIFY(QDir(m_dir.path()).mkpath("draft/taken.qtvox"));
        QString message;
        closeNextMessageBox(&message);
        QVERIFY(!window.saveTo(path("draft/taken.qtvox")));
        QVERIFY(!message.isEmpty());
        QCOMPARE(audio(0), drafted);
        QVERIFY(QFile::exists(drafted));
        QCOMPARE(QDir(path("draft/speech")).entryList(QDir::Files), QStringList("line_001.wav"));

        const QDateTime made = QFileInfo(drafted).lastModified();
        QVERIFY(window.saveTo(path("draft/job.qtvox")));
        QCOMPARE(audio(0), path("draft/speech/line_001_2.wav"));
        QCOMPARE(audio(1), path("draft/speech/line_002.wav"));
        QCOMPARE(QFileInfo(audio(0)).lastModified(), made);
        QCOMPARE(cell(window, 0, LineListModel::Status), "Ready");
        QCOMPARE(original(), before);
        QVERIFY(!QFileInfo::exists(draft));
        QVERIFY(!window.isWindowModified());
        Project saved;
        QVERIFY(saved.load(path("draft/job.qtvox")));
        QCOMPARE(saved.lines[0].audioPath, path("draft/speech/line_001_2.wav"));
        QVERIFY(!saved.lines[0].speechKey.isEmpty());

        // From now on it goes straight to the project's folder
        window.generateSpeech({ 1 }, LineSpeech::Existing::Replace);
        QVERIFY(spoken.wait(10000));
        QCOMPARE(audio(1), path("draft/speech/line_002.wav"));
        window.saveTo(path("draft/job.qtvox"));

        // Dropping an unsaved project deletes its speech, after a warning
        window.findChild<QAction*>("actionNew")->trigger();
        window.findChild<QAction*>("actionAddLine")->trigger();
        QVERIFY(model->setData(model->index(0, LineListModel::Text), "Good hunting, pilots."));
        chosen = false;
        QTimer::singleShot(200, qApp, [&] {
            auto* dialog = qobject_cast<SpeechSettingsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            for (auto* combo : dialog->findChildren<QComboBox*>())
                if (combo->count() > 1)
                    combo->setCurrentIndex(combo->count() - 1);
            chosen = true;
            dialog->accept();
        });
        window.findChild<QAction*>("actionSpeechSettings")->trigger();
        window.generateSpeech({ 0 }, LineSpeech::Existing::Needed);
        QVERIFY(spoken.wait(10000));
        draft = QFileInfo(audio(0)).absolutePath();
        QVERIFY(QFileInfo::exists(draft));
        QTimer::singleShot(200, qApp, [&message] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            message = box->informativeText();
            box->button(QMessageBox::Discard)->click();
        });
        window.findChild<QAction*>("actionNew")->trigger();
        QVERIFY(message.contains("deleted"));
        QVERIFY(!QFileInfo::exists(draft));
        QCOMPARE(model->rowCount(), 0);
    }
}

void QtVoxTests::windowSortsFolders()
{
    QVERIFY(QDir(m_dir.path()).mkpath("audio/debriefing"));
    writeAudio("audio/debriefing/sorted.wav", 1.0, 800);
    writeAudio("audio/unsorted.wav", 1.0, 800);
    Project setup;
    setup.exportSettings.folder = path("sorted_out");
    QVERIFY(setup.save(path("sorted.qtvox")));
    MainWindow window;
    window.resize(1200, 600);
    window.show();
    window.openProject(path("sorted.qtvox"));
    window.addAudioFiles({ path("audio/debriefing/sorted.wav"), path("audio/unsorted.wav") });
    auto* table = window.findChild<QTableView*>("lineTable");
    QVERIFY(table->isColumnHidden(LineListModel::Folder));

    bool ran = false;
    QTimer::singleShot(200, qApp, [&] {
        auto* dialog = qobject_cast<ProjectSettingsDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        QCOMPARE(dialog->findChild<QComboBox*>("rateCombo")->currentData().toInt(), 44100);
        dialog->findChild<QCheckBox*>("subfoldersCheck")->setChecked(true);
        screenshot(*dialog, "project_settings");
        ran = true;
        dialog->accept();
    });
    window.findChild<QAction*>("actionProjectSettings")->trigger();
    QVERIFY(ran);
    QVERIFY(!table->isColumnHidden(LineListModel::Folder));
    QCOMPARE(cell(window, 0, LineListModel::Folder), "debriefing");
    QCOMPARE(cell(window, 1, LineListModel::Folder), "");

    // The menu sets the selected lines
    table->selectRow(1);
    bool set = false;
    for (QAction* action : window.findChild<QMenu*>("menuLines")->actions())
        if (action->menu())
            for (QAction* folder : action->menu()->actions())
                if (folder->text() == "personas") {
                    folder->trigger();
                    set = true;
                }
    QVERIFY(set);
    QSignalSpy exported(&window, &MainWindow::exportFinished);
    window.exportRows({ 0, 1 }, LineExport::Existing::Replace);
    QVERIFY(exported.wait(10000));
    QVERIFY(QFile::exists(path("sorted_out/debriefing/sorted.ogg")));
    QVERIFY(QFile::exists(path("sorted_out/personas/unsorted.ogg")));
    QCOMPARE(cell(window, 1, LineListModel::Status), "Exported");
    screenshot(window, "folders");
}

void QtVoxTests::combinesPacks()
{
    QVERIFY(QDir(m_dir.path()).mkpath("packA") && QDir(m_dir.path()).mkpath("packB"));
    writeAudio("packA/one.wav", 0.7);
    writeAudio("packA/both.wav", 0.7);
    writeAudio("packB/both.wav", 1.1);
    writeAudio("packB/long.wav", 3.0);
    QFile json(path("packA/pack.json"));
    QVERIFY(json.open(QIODevice::WriteOnly));
    json.write(R"({"name":"First","author":"Someone","snippets":{"one":{"autoFill":false,"gainDb":-3}}})");
    json.close();
    const auto first = SnippetPack::get(path("packA"));
    QVERIFY(first);
    QCOMPARE(first->name, "First");
    QCOMPARE(first->author, "Someone");
    QVERIFY(!first->find("one")->autoFill && first->find("one")->gainDb == -3.0);

    const QStringList folders{ path("packA"), path("packB") };
    const SnippetSettingsMap settings{ { "one", { true, -2.0 } }, { "long", { true, 0.0 } } };
    const auto pack = SnippetPack::get(folders, settings);
    QCOMPARE(pack->snippets.size(), size_t(3));
    QVERIFY(pack->find("both")->seconds() < 1.0);   // From the first folder
    QVERIFY(pack->find("one")->autoFill && pack->find("one")->gainDb == -5.0);
    QVERIFY(pack->find("long")->autoFill && !SnippetPack::get(folders, {})->find("long")->autoFill);
    QCOMPARE(SnippetPack::get(folders, settings), pack);    // Kept, not built again
    QString error;
    QVERIFY(!SnippetPack::get(QStringList{ path("packA"), path("nowhere") }, {}, &error) && error.contains("nowhere"));

    // New files show up without a restart
    writeAudio("packA/two.wav", 0.6);
    QVERIFY(SnippetPack::get(path("packA"))->find("two"));

    // Volume reaches the audio, and the export key
    writeAudio("audio/packline.wav", 2.0, 700);
    Project project;
    project.sounds.species[1].packs = folders;
    Line line;
    line.fileName = "packline";
    line.species = "Vasudan";
    line.audioPath = path("audio/packline.wav");
    line.snippets = { { "both", 0.0, 0.0, false } };
    LineRender before, after;
    QVERIFY2(LineRender::render(line, project.soundFor(line), before, &error), qPrintable(error));
    const QString key = project.exportKeyFor(line);
    project.sounds.species[1].snippetSettings["both"] = { {}, -20.0 };
    QVERIFY(LineRender::render(line, project.soundFor(line), after));
    QVERIFY(before.processed != after.processed);
    QVERIFY(project.exportKeyFor(line) != key);
}

void QtVoxTests::sharesSpecies()
{
    QVERIFY(QDir(m_dir.path()).mkpath("from/clicks") && QDir(m_dir.path()).mkpath("to"));
    writeAudio("from/clicks/click.wav", 0.7);
    writeAudio("from/clicks/clack.wav", 0.6);
    writeAudio("from/beep.wav", 0.2);
    QFile notes(path("from/clicks/notes.txt"));
    QVERIFY(notes.open(QIODevice::WriteOnly) && notes.write("private") > 0);
    notes.close();
    SoundSetup setup;
    Preset preset = Preset::terranRadio();
    preset.name = "Clicker Radio";
    std::get<ClipsStage>(preset.stages.back().settings).introPath = path("from/beep.wav");
    setup.presets = { preset, { "Unrelated", {} } };
    SpeciesProfile clicker = SoundSetup::builtInSpecies()[1];
    clicker.name = "Clicker";
    clicker.radio.mix = "Clicker Radio";
    clicker.packs = QStringList{ path("from/clicks") };
    setup.species.append(clicker);
    const QString file = path("Clicker.qtvoxspecies");
    QString error;
    QVERIFY2(SoundBundle::save(file, setup, { "Clicker" }, {}, &error), qPrintable(error));
    QFile written(file);
    QVERIFY(written.open(QIODevice::ReadOnly));
    const QByteArray data = written.readAll();
    QVERIFY(!data.contains("private") && !data.contains(m_dir.path().toUtf8()) && !data.contains("Unrelated"));
    QVERIFY(QDir(path("from")).removeRecursively());

    // Into another project, twice: the second gets its own names and folder
    SoundSetup target;
    SoundBundle::Imported imported;
    QVERIFY(!SoundBundle::import(file, QString(), target, imported, &error));  // Nowhere to put it
    QCOMPARE(target.species.size(), 2);
    QVERIFY2(SoundBundle::import(file, path("to"), target, imported, &error), qPrintable(error));
    QCOMPARE(imported.species, QStringList("Clicker"));
    QVERIFY(QFile::exists(path("to/sounds/Clicker")));
    QVERIFY(SoundBundle::import(file, path("to"), target, imported, &error));
    QCOMPARE(imported.species, QStringList("Clicker (2)"));
    QCOMPARE(target.profile("Clicker (2)")->radio.mix, "Clicker Radio (2)");
    QCOMPARE(imported.folder, QDir::cleanPath(path("to/sounds/Clicker_2")));

    writeAudio("audio/clicker.wav", 2.0, 700);
    Line line;
    line.species = "Clicker (2)";
    line.audioPath = path("audio/clicker.wav");
    LineRender render;
    QVERIFY2(LineRender::render(line, target.sound(line.species, Treatment::Radio), render, &error), qPrintable(error));
    QCOMPARE(render.pack->snippets.size(), size_t(2));

    // Files that try to write elsewhere, or anything but audio, change nothing
    const auto tampered = [&](const QString& name, const QString& packPath) {
        QCborMap bundle = QCborValue::fromCbor(data).toMap();
        if (!name.isEmpty()) {
            QCborMap files = bundle.value("files").toMap();
            files.insert(name, QByteArray("x"));
            bundle[QStringLiteral("files")] = files;
        }
        if (!packPath.isEmpty()) {
            QCborArray species = bundle.value("species").toArray();
            QCborMap one = species.at(0).toMap();
            one[QStringLiteral("packs")] = QCborArray{ packPath };
            species[0] = one;
            bundle[QStringLiteral("species")] = species;
        }
        QFile out(path("bad.qtvoxspecies"));
        if (!out.open(QIODevice::WriteOnly) || out.write(QCborValue(bundle).toCbor()) <= 0)
            return false;
        out.close();
        SoundSetup copy = target;
        error.clear();
        return !SoundBundle::import(path("bad.qtvoxspecies"), path("to"), copy, imported, &error)
            && !error.isEmpty() && copy.species.size() == target.species.size();
    };
    for (const char* name : { "../escape.wav", "clips/../../escape.wav", "C:/escape.wav", "/escape.wav", "clips/run.exe",
             "a\\..\\b.wav", "clips//x.wav" })
        QVERIFY2(tampered(name, QString()), name);
    QVERIFY(tampered(QString(), "C:/Users"));
    QVERIFY(tampered(QString(), "bundle:../.."));
    QCOMPARE(QDir(path("to/sounds")).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList({ "Clicker", "Clicker_2" }));
    QVERIFY(!QFile::exists(path("to/escape.wav")) && !QFile::exists(path("escape.wav")));
    QFile junk(path("junk.qtvoxspecies"));
    QVERIFY(junk.open(QIODevice::WriteOnly) && junk.write("junk") > 0);
    junk.close();
    QVERIFY(!SoundBundle::import(path("junk.qtvoxspecies"), path("to"), target, imported, &error));
}

void QtVoxTests::windowEditsPresets()
{
    writeAudio("audio/preset1.wav", 2.0, 700);
    Project setup;
    setup.exportSettings.folder = path("preset_out");
    Line line;
    line.fileName = "preset1";
    line.audioPath = path("audio/preset1.wav");
    setup.lines = { line };
    QVERIFY(setup.save(path("presets.qtvox")));
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    window.openProject(path("presets.qtvox"));
    QSignalSpy exported(&window, &MainWindow::exportFinished);
    window.exportRows({ 0 }, LineExport::Existing::Replace);
    QVERIFY(exported.wait(10000));
    window.findChild<QTableView*>("lineTable")->selectRow(0);

    bool ran = false;
    const auto inDialog = [&](const std::function<void(PresetsDialog&)>& steps) {
        ran = false;
        QTimer::singleShot(200, qApp, [&ran, steps] {
            auto* dialog = qobject_cast<PresetsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            steps(*dialog);
            ran = true;
            dialog->close();    // Only matters if the steps did not get to the end
        });
        window.findChild<QAction*>("actionPresets")->trigger();
    };
    const auto click = [](QWidget& dialog, const char* name) { dialog.findChild<QPushButton*>(name)->click(); };

    inDialog([&](PresetsDialog& dialog) {
        QSignalSpy ready(&dialog, &PresetsDialog::previewReady);
        // It may have finished before this runs
        QTRY_VERIFY(!dialog.findChild<QLabel*>("previewInfo")->text().isEmpty());
        // Opens on the line's own preset, which is built in and read only
        QCOMPARE(dialog.findChild<QLineEdit*>("nameEdit")->text(), "Terran Radio");
        QVERIFY(!dialog.findChild<StageEditor*>()->isEnabled());
        AudioBuffer heard;
        connect(&dialog, &PresetsDialog::auditionRequested, &dialog, [&heard](const AudioBuffer& audio) { heard = audio; });
        click(dialog, "playButton");
        const AudioBuffer plain = heard;
        QVERIFY(!plain.empty());
        screenshot(dialog, "presets_builtin");

        click(dialog, "duplicateButton");
        auto* name = dialog.findChild<QLineEdit*>("nameEdit");
        QCOMPARE(name->text(), "Terran Radio (2)");
        name->setText("Tame Radio");
        emit name->editingFinished();
        auto* stages = dialog.findChild<QListWidget*>("stageList");
        auto* menu = dialog.findChild<QPushButton*>("addStageButton")->menu();
        for (QAction* action : menu->actions())
            if (action->text() == "Limiter")
                action->trigger();
        QCOMPARE(stages->count(), 6);
        QCOMPARE(stages->currentRow(), 4);      // Before the beeps
        dialog.findChild<QDoubleSpinBox*>("ceilingSpin")->setValue(-20.0);
        // Asked for before the change is worked in, so it waits for it
        heard.clear();
        click(dialog, "playButton");
        QVERIFY(heard.empty());
        QVERIFY(ready.wait(5000));
        const auto middle = [](const AudioBuffer& audio) {
            const auto center = audio.begin() + qsizetype(audio.size() / 2);
            return Dsp::peakDb(AudioBuffer(center - 20000, center + 20000));
        };
        QCOMPARE(heard.size(), plain.size());
        QVERIFY(middle(plain) > -15.0 && middle(heard) < -19.9);
        screenshot(dialog, "presets");

        // Table edits, and moving stages
        stages->setCurrentRow(0);
        auto* bands = dialog.findChild<QTableWidget*>("bandTable");
        QCOMPARE(bands->rowCount(), 3);
        bands->item(1, 2)->setData(Qt::EditRole, 500.0);
        screenshot(dialog, "presets_eq");
        const auto eq = std::get<EqStage>(dialog.setup().presets[0].stages[0].settings);
        QCOMPARE(eq.bands[1].gainDb, 60.0);
        QCOMPARE(bands->item(1, 2)->text(), "60");
        QCOMPARE(eq.bands[1].frequency, 1808.5);
        click(dialog, "downButton");
        QVERIFY(std::holds_alternative<EqStage>(dialog.setup().presets[0].stages[1].settings));
        click(dialog, "upButton");
        bands->item(1, 2)->setData(Qt::EditRole, 12.6);
        stages->setCurrentRow(5);
        screenshot(dialog, "presets_beeps");
        dialog.accept();
    });
    QVERIFY(ran);
    QVERIFY(window.isWindowModified());
    // No species uses it yet, so the line is still as exported
    QCOMPARE(cell(window, 0, LineListModel::Status), "Exported");

    inDialog([&](PresetsDialog& dialog) {
        QCOMPARE(dialog.setup().presets.size(), 1);
        click(dialog, "newButton");
        dialog.reject();
    });
    QVERIFY(ran);
    window.findChild<QAction*>("actionSave")->trigger();
    Project saved;
    QVERIFY(saved.load(path("presets.qtvox")));
    QVERIFY(saved.sounds.presets.isEmpty());    // None of its lines use it
    const SoundSetup library = SoundLibrary::load();
    QCOMPARE(library.presetNames().last(), "Tame Radio");
    QCOMPARE(std::get<LimiterStage>(library.presets[0].stages[4].settings).ceilingDb, -20.0);
}

void QtVoxTests::windowEditsSpecies()
{
    writeAudio("audio/sp1.wav", 2.0, 700);
    QVERIFY(QDir(m_dir.path()).mkpath("chirps"));
    for (const char* name : { "chirp1", "chirp2", "chirp3" })
        writeAudio(QString("chirps/%1.wav").arg(name), 0.5, 900);
    Project setup;
    setup.exportSettings.folder = path("species_out");
    setup.speech.voices["Bird"].voice = "tweet";
    SpeciesProfile bird = SoundSetup::builtInSpecies()[0];
    bird.name = "Bird";
    setup.sounds.species.append(bird);
    for (const char* species : { "Terran", "Bird" }) {
        Line line;
        line.fileName = QString("sp_") + species;
        line.species = species;
        line.audioPath = path("audio/sp1.wav");
        setup.lines.push_back(line);
    }
    QVERIFY(setup.save(path("species.qtvox")));
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    window.openProject(path("species.qtvox"));
    QSignalSpy exported(&window, &MainWindow::exportFinished);
    window.exportRows({ 0, 1 }, LineExport::Existing::Replace);
    QVERIFY(exported.wait(10000));
    QCOMPARE(cell(window, 1, LineListModel::Status), "Exported");

    bool ran = false;
    QTimer::singleShot(200, qApp, [&] {
        auto* dialog = qobject_cast<SpeciesDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        auto* list = dialog->findChild<QListWidget*>("speciesList");
        auto* name = dialog->findChild<QLineEdit*>("nameEdit");
        auto* remove = dialog->findChild<QPushButton*>("removeButton");
        QVERIFY(!name->isEnabled() && !remove->isEnabled());    // Terran
        list->setCurrentRow(1);
        auto* tabs = dialog->findChild<QTabWidget*>("tabs");
        screenshot(*dialog, "species_sound");
        tabs->setCurrentIndex(1);
        screenshot(*dialog, "species_alien");
        tabs->setCurrentIndex(2);
        screenshot(*dialog, "species_snippets");
        QCOMPARE(dialog->findChild<QTableWidget*>("snippetTable")->rowCount(), 159);

        // A species in use can be renamed but not removed
        list->setCurrentRow(2);
        QString message;
        closeNextMessageBox(&message);
        remove->click();
        QVERIFY(message.contains("Change their species first"));
        QCOMPARE(list->count(), 3);
        name->setText("terran");
        emit name->editingFinished();
        QCOMPARE(name->text(), "terran (2)");
        name->setText("Avian");
        emit name->editingFinished();

        dialog->findChild<QCheckBox*>("alienCheck")->setChecked(true);
        dialog->addPack(path("chirps"));
        auto* snippets = dialog->findChild<QTableWidget*>("snippetTable");
        QCOMPARE(snippets->rowCount(), 3);
        snippets->item(0, 0)->setCheckState(Qt::Unchecked);
        snippets->item(1, 2)->setData(Qt::EditRole, -4.0);
        dialog->findChild<QDoubleSpinBox*>("leadSpin")->setValue(0.5);
        const SpeciesProfile& changed = dialog->setup().species[2];
        QCOMPARE(changed.snippetSettings.size(), 2);
        QVERIFY(changed.snippetSettings["chirp1"].autoFill == std::optional(false));
        QCOMPARE(changed.snippetSettings["chirp2"].gainDb, -4.0);
        snippets->item(0, 0)->setCheckState(Qt::Checked);   // Back to how it came
        QCOMPARE(dialog->setup().species[2].snippetSettings.size(), 1);
        snippets->item(0, 0)->setCheckState(Qt::Unchecked);
        ran = true;
        dialog->accept();
    });
    window.findChild<QAction*>("actionSpecies")->trigger();
    QVERIFY(ran);
    QCOMPARE(cell(window, 1, LineListModel::Species), "Avian");
    QCOMPARE(cell(window, 0, LineListModel::Status), "Exported");
    QCOMPARE(cell(window, 1, LineListModel::Status), "Changed since export");

    // Its lines now get an alien track from the new pack
    window.exportRows({ 1 }, LineExport::Existing::Replace);
    QVERIFY(exported.wait(10000));
    QCOMPARE(cell(window, 1, LineListModel::Status), "Exported");
    window.findChild<QAction*>("actionSave")->trigger();
    Project saved;
    QVERIFY(saved.load(path("species.qtvox")));
    QCOMPARE(saved.lines[1].species, "Avian");
    QCOMPARE(saved.speech.voices["Avian"].voice, "tweet");
    QVERIFY(!saved.speech.voices.contains("Bird"));
    QVERIFY(!saved.lines[1].snippets.empty());
    for (const SnippetPlacement& p : saved.lines[1].snippets)
        QVERIFY(p.snippet == "chirp2" || p.snippet == "chirp3");
    QCOMPARE(saved.sounds.species[2].packs, QStringList(QDir::cleanPath(path("chirps"))));
}

void QtVoxTests::windowImports()
{
    QFile file(path("script.txt"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(Script);
    file.close();
    writeAudio("audio/t_ms01.wav");

    MainWindow window;
    window.resize(1100, 700);
    window.show();

    // Fix a line in the review window, then import
    const auto withDialog = [](const std::function<void(ImportDialog*)>& action) {
        QTimer::singleShot(200, qApp, [action] {
            auto* dialog = qobject_cast<ImportDialog*>(QApplication::activeModalWidget());
            if (dialog)
                action(dialog);
        });
    };
    QString summary;
    withDialog([&](ImportDialog* dialog) {
        auto* model = dialog->findChild<ImportModel*>();
        summary = dialog->findChild<QLabel*>("summary")->text();
        screenshot(*dialog, "import");
        model->setData(model->index(3, ImportModel::FileName), "t_fixed.ogg");
        QCOMPARE(model->importCount(), 5);
        dialog->accept();
    });
    window.importScript(path("script.txt"));
    QVERIFY(summary.contains("4 new"));
    auto* model = window.findChild<LineListModel*>();
    QCOMPARE(model->rowCount(), 5);
    QCOMPARE(cell(window, 0, LineListModel::TreatmentColumn), "Standard");
    QCOMPARE(cell(window, 1, LineListModel::Speaker), "Alpha 2 (Wingman 1)");
    QCOMPARE(cell(window, 1, LineListModel::Status), "Needs audio");
    QCOMPARE(cell(window, 2, LineListModel::Species), "Vasudan");
    QCOMPARE(cell(window, 3, LineListModel::FileName), "t_fixed");

    // Typing a bad format shows the problem and blocks the import; it is not remembered
    withDialog([&](ImportDialog* dialog) {
        dialog->findChild<QPlainTextEdit*>("templateEdit")->setPlainText("nothing");
        dialog->accept();
        QVERIFY(dialog->isVisible());
        QVERIFY(dialog->findChild<QLabel*>("summary")->text().contains("$filename"));
        dialog->reject();
    });
    window.importScript(path("script.txt"));
    QCOMPARE(model->rowCount(), 5);

    QVERIFY(QDir(m_dir.path()).mkpath("one"));
    writeAudio("one/t_ms01.wav");
    window.matchRecordings(path("one"));
    QCOMPARE(cell(window, 1, LineListModel::Status), "Ready");

    // An updated script changes the text, keeps the audio, and flags it
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(Script).replace("On it, \"sir\".", "On my way."));
    file.close();
    QVERIFY(model->setData(model->index(1, LineListModel::TreatmentColumn), "Standard"));
    withDialog([&](ImportDialog* dialog) {
        summary = dialog->findChild<QLabel*>("summary")->text();
        screenshot(*dialog, "reimport");
        dialog->accept();
    });
    window.importScript(path("script.txt"));
    QVERIFY(summary.contains("1 with changed text"));
    QCOMPARE(cell(window, 1, LineListModel::Text), "On my way.");
    QCOMPARE(cell(window, 1, LineListModel::Audio), "t_ms01.wav");
    QCOMPARE(cell(window, 1, LineListModel::Status), "Text changed");
    QCOMPARE(cell(window, 1, LineListModel::TreatmentColumn), "Standard");
    model->acceptAudio({ 1 });
    QCOMPARE(cell(window, 1, LineListModel::Status), "Ready");
    screenshot(window, "imported");

    // A real script, for a look at a full window
    const QString folder = qEnvironmentVariable("QTVOX_TEST_SCRIPTS");
    if (!folder.isEmpty()) {
        withDialog([&](ImportDialog* dialog) {
            screenshot(*dialog, "import_real");
            dialog->reject();
        });
        window.importScript(QDir(folder).filePath("bta2_m1_05_0.txt"));
    }
}

void QtVoxTests::windowExports()
{
    writeAudio("audio/one.wav", 1.0, 800);
    writeAudio("audio/two.wav", 2.0, 1500);
    writeAudio("audio/briefing/brief.wav", 1.5, 500);
    QVERIFY(AudioFile::saveWav(path("audio/silent.wav"), AudioBuffer(SampleRate, 0.0f)));

    // Set up through a project file, so no folder dialog is needed
    Project setup;
    setup.exportSettings.folder = path("export/voice");
    QVERIFY(setup.save(path("export.qtvox")));

    MainWindow window;
    window.resize(1100, 700);
    window.show();
    window.openProject(path("export.qtvox"));
    window.addAudioFiles({ path("audio/one.wav"), path("audio/two.wav"), path("audio/briefing/brief.wav"),
        path("audio/silent.wav") });
    QVERIFY(window.isWindowModified());
    QCOMPARE(cell(window, 0, LineListModel::TreatmentColumn), "Radio");
    QCOMPARE(cell(window, 2, LineListModel::TreatmentColumn), "Standard");
    QCOMPARE(cell(window, 0, LineListModel::Status), "Ready");

    QString message;
    closeNextMessageBox(&message);
    QSignalSpy finished(&window, &MainWindow::exportFinished);
    window.exportRows({ 0, 1, 2, 3 }, LineExport::Existing::Replace);
    QVERIFY(finished.wait(10000));
    screenshot(window, "exported");
    QTRY_VERIFY(!message.isEmpty());
    QVERIFY(message.contains("silent"));

    for (int row = 0; row < 3; ++row)
        QCOMPARE(cell(window, row, LineListModel::Status), "Exported");
    QCOMPARE(cell(window, 3, LineListModel::Status), "Failed");
    QVERIFY(!QFile::exists(path("export/voice/silent.ogg")));

    // Radio adds the beeps, Standard does not
    AudioBuffer radio, standard, intro, outro;
    QVERIFY(AudioFile::load(path("export/voice/one.ogg"), radio));
    QVERIFY(AudioFile::load(path("export/voice/brief.ogg"), standard));
    QVERIFY(AudioFile::load(":/Clips/MsgIntro.wav", intro));
    QVERIFY(AudioFile::load(":/Clips/MsgOutro.wav", outro));
    const double beeps = double(intro.size() + outro.size()) / SampleRate;
    QVERIFY(std::abs(double(radio.size()) / SampleRate - beeps - 1.0) < 0.12);
    QVERIFY(std::abs(double(standard.size()) / SampleRate - 1.5) < 0.12);

    // Changing the treatment marks the line, and Replace Changed redoes only that one
    auto* model = window.findChild<LineListModel*>();
    QVERIFY(model->setData(model->index(0, LineListModel::TreatmentColumn), "Standard"));
    QCOMPARE(cell(window, 0, LineListModel::Status), "Changed since export");
    const QDateTime before = QFileInfo(path("export/voice/two.ogg")).lastModified();
    QTest::qWait(50);
    window.exportRows({ 0, 1, 2 }, LineExport::Existing::ReplaceChanged);
    QVERIFY(finished.wait(10000));
    QCOMPARE(cell(window, 0, LineListModel::Status), "Exported");
    QCOMPARE(QFileInfo(path("export/voice/two.ogg")).lastModified(), before);

    // A deleted output is noticed
    QVERIFY(QFile::remove(path("export/voice/two.ogg")));
    model->refreshStatus();
    QCOMPARE(cell(window, 1, LineListModel::Status), "Ready");
}

void QtVoxTests::windowPreviews()
{
    writeAudio("audio/preview.wav", 2.0, 1800);
    MainWindow window;
    window.resize(1100, 700);
    window.show();
    screenshot(window, "empty");

    QSignalSpy ready(&window, &MainWindow::previewReady);
    window.addAudioFiles({ path("audio/preview.wav"), path("audio/gone.wav") });
    QVERIFY(ready.wait(5000));
    auto* info = window.findChild<QLabel*>("previewInfo");
    auto* play = window.findChild<QToolButton*>("playButton");
    auto* table = window.findChild<QTableView*>("lineTable");
    QVERIFY(info->text().contains("s, peak"));
    QVERIFY(play->isEnabled());
    screenshot(window, "preview");

    const QString processed = info->text();
    window.findChild<QCheckBox*>("originalCheck")->setChecked(true);
    QVERIFY(info->text() != processed);
    QVERIFY(info->text().startsWith("2.00 s"));

    // A missing file explains itself instead of playing
    QCOMPARE(cell(window, 1, LineListModel::Status), "Audio missing");
    table->selectRow(1);
    QVERIFY(ready.wait(5000));
    QVERIFY(!play->isEnabled());
    screenshot(window, "missing");

    // Quick changes settle on the last line picked
    for (int i = 0; i < 9; ++i)
        table->selectRow(i % 2);
    QVERIFY(ready.wait(5000));
    QVERIFY(play->isEnabled());

    ProjectSettingsDialog dialog({ path("x"), ExportSettings::Format::Ogg, 10 }, &window);
    dialog.show();
    screenshot(dialog, "settings");
    QCOMPARE(dialog.settings().folder, QDir::cleanPath(path("x")));
    QCOMPARE(dialog.settings().quality, 10);
}

void QtVoxTests::windowEditsSnippets()
{
    writeAudio("audio/zod1.wav", 5.0, 700);
    writeAudio("audio/zod2.wav", 3.0, 900);
    Project setup;
    setup.exportSettings.folder = path("zod");
    for (const char* name : { "zod1", "zod2", "terran" }) {
        Line line;
        line.fileName = name;
        line.species = line.fileName == "terran" ? "Terran" : "Vasudan";
        line.audioPath = path(line.fileName == "zod2" ? "audio/zod2.wav" : "audio/zod1.wav");
        setup.lines.push_back(line);
    }
    QVERIFY(setup.save(path("zod.qtvox")));

    MainWindow window;
    window.resize(1100, 750);
    window.show();
    QSignalSpy ready(&window, &MainWindow::previewReady);
    window.openProject(path("zod.qtvox"));
    auto* table = window.findChild<QTableView*>("lineTable");
    auto* model = window.findChild<LineListModel*>();
    auto* timeline = window.findChild<TimelineView*>();
    const auto button = [&window](const char* name) { return window.findChild<QAbstractButton*>(name); };
    const auto action = [&window](const QString& text) {
        for (QAction* a : window.findChild<QMenu*>("menuEdit")->actions())
            if (a->text().startsWith(text))
                a->trigger();
    };
    const auto saved = [&](int row = 0) {
        window.findChild<QAction*>("actionSave")->trigger();
        Project project;
        project.load(path("zod.qtvox"));
        return project.lines[size_t(row)];
    };
    const auto settle = [&] { return ready.wait(5000); };

    table->selectRow(0);
    QVERIFY(settle());
    QVERIFY(timeline->isVisible());
    QTest::qWait(400);
    QVERIFY(ready.count() <= 2);    // Filling the line does not start another preview
    const Line filled = saved();
    QVERIFY(filled.snippets.size() >= 2);
    QVERIFY(!filled.snippetsEdited);
    screenshot(window, "alien");

    // Drag the first snippet right
    const QPoint first(8, int(timeline->height() * 0.42 + timeline->height() * 0.58 / 2 - 6));
    const QPoint target = first + QPoint(timeline->width() / 5, 0);
    QTest::mousePress(timeline, Qt::LeftButton, {}, first);
    QTest::mouseMove(timeline, target);
    QTest::mouseRelease(timeline, Qt::LeftButton, {}, target);
    QVERIFY(settle());
    QVERIFY(timeline->selected() >= 0);
    Line line = saved();
    QVERIFY(line.snippetsEdited);
    QVERIFY(line.snippets != filled.snippets);
    screenshot(window, "alien_moved");
    action("&Undo");
    QVERIFY(settle());
    line = saved();
    QVERIFY(line.snippets == filled.snippets && !line.snippetsEdited);
    action("&Redo");
    action("&Undo");
    QVERIFY(settle());

    // Lock the first, set its volume, then reroll: only the others change
    timeline->setSelected(0);
    button("lockButton")->click();
    QVERIFY(!button("rerollButton")->isEnabled());
    window.findChild<QDoubleSpinBox*>("gainSpin")->setValue(-6);
    button("rerollLineButton")->click();
    QVERIFY(settle());
    line = saved();
    QCOMPARE(line.snippets[0].snippet, filled.snippets[0].snippet);
    QCOMPARE(line.snippets[0].gainDb, -6.0);
    QVERIFY(line.snippets[0].locked && line.snippetsEdited);

    // Delete removes the snippet, not the line
    timeline->setSelected(1);
    timeline->setFocus();
    const size_t before = line.snippets.size();
    QTest::keyClick(timeline, Qt::Key_Delete);
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(saved().snippets.size(), before - 1);

    // Add and swap from the library
    auto* library = window.findChild<QListWidget*>("library");
    window.findChild<QLineEdit*>("filterEdit")->setText("KRAX");
    int shown = 0;
    for (int i = 0; i < library->count(); ++i)
        if (!library->item(i)->isHidden()) {
            library->setCurrentRow(i);
            ++shown;
        }
    QCOMPARE(shown, 1);
    button("addButton")->click();
    line = saved();
    QCOMPARE(line.snippets.size(), before);
    QVERIFY(std::any_of(line.snippets.begin(), line.snippets.end(),
        [](const SnippetPlacement& p) { return p.snippet == "krax-nif"; }));
    timeline->setSelected(int(before) - 1);
    button("swapButton")->click();
    QCOMPARE(saved().snippets.back().snippet, "krax-nif");
    QVERIFY(settle());
    window.findChild<QLineEdit*>("filterEdit")->clear();
    screenshot(window, "alien_edited");
    const Line edited = saved();

    // Switching back to a species without a track brings back the plain waveform
    table->selectRow(2);
    QVERIFY(settle());
    QVERIFY(!timeline->isVisible());

    // Batch export fills the line nobody opened, and leaves the edited one alone
    QSignalSpy finished(&window, &MainWindow::exportFinished);
    window.exportRows({ 0, 1, 2 }, LineExport::Existing::Replace);
    QVERIFY(finished.wait(20000));
    for (int row = 0; row < 3; ++row)
        QCOMPARE(cell(window, row, LineListModel::Status), "Exported");
    QVERIFY(saved().snippets == edited.snippets);
    const Line batch = saved(1);
    QVERIFY(!batch.snippets.empty() && !batch.snippetsEdited);

    // Opening it shows what was exported
    table->selectRow(1);
    QVERIFY(settle());
    QCOMPARE(cell(window, 1, LineListModel::Status), "Exported");
    QVERIFY(saved(1).snippets == batch.snippets);

    // Rerolling lines with hand edits asks first
    table->selectAll();
    const auto answer = [](QMessageBox::StandardButton choice) {
        QTimer::singleShot(200, qApp, [choice] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                box->button(choice)->click();
        });
    };
    answer(QMessageBox::No);
    window.findChild<QAction*>("actionReroll")->trigger();
    QVERIFY(saved(1).snippets == batch.snippets);
    answer(QMessageBox::Yes);
    window.findChild<QAction*>("actionReroll")->trigger();
    QVERIFY(saved(1).snippets != batch.snippets);
    QCOMPARE(cell(window, 1, LineListModel::Status), "Changed since export");
    QCOMPARE(saved().snippets[0].snippet, filled.snippets[0].snippet);  // Still locked
    action("&Undo");
    QVERIFY(saved(1).snippets == batch.snippets);
    QVERIFY(saved().snippets == edited.snippets);
    QCOMPARE(cell(window, 1, LineListModel::Status), "Exported");
}

void QtVoxTests::speaksWithPiper()
{
    const QString source = qEnvironmentVariable("QTVOX_TEST_VOICES");
    if (source.isEmpty())
        QSKIP("QTVOX_TEST_VOICES is not set");
    const QString folder = path(QString::fromUtf8("voix \xc3\xa9t\xc3\xa9"));
    QVERIFY(QDir().mkpath(folder));
    const QStringList models = QDir(source).entryList({ "*.onnx" });
    QVERIFY(models.size() >= 2);
    for (const QString& model : models.mid(0, 2)) {
        QVERIFY(QFile::copy(QDir(source).filePath(model), QDir(folder).filePath(model)));
        QVERIFY(QFile::copy(QDir(source).filePath(model + ".json"), QDir(folder).filePath(model + ".json")));
    }
    VoiceLibrary::setFolder(folder);
    const auto restore = qScopeGuard([] { VoiceLibrary::setFolder(QString()); SpeechEngine::replace(nullptr); });

    QCOMPARE(SpeechEngine::current().problem(), QString());
    const QString text = "Alpha 1, this is Command. Return to base.";
    const auto seconds = [&](const VoiceSettings& voice) {
        AudioBuffer audio;
        QString error;
        if (!LineSpeech::speak(text, voice, audio, &error))
            qWarning("%s", qPrintable(error));
        return double(audio.size()) / SampleRate;
    };
    VoiceSettings voice;
    voice.voice = QFileInfo(models[0]).completeBaseName();
    voice.variation = 0;
    const double normal = seconds(voice);
    QVERIFY2(normal > 1.5 && normal < 6.0, qPrintable(QString::number(normal)));
    for (const double pitch : { -4.0, 4.0 }) {
        voice.pitch = pitch;
        const double shifted = seconds(voice);
        QVERIFY2(std::abs(shifted / normal - 1) < 0.12, qPrintable(QString("%1 %2").arg(shifted).arg(normal)));
    }
    voice.pitch = 0;
    voice.speed = 0.5;
    QVERIFY(seconds(voice) > normal * 1.5);
    voice.speed = 1.0;
    voice.pause += 1.0;
    QVERIFY(std::abs(seconds(voice) - normal - 1.0) < 0.1);
    voice.voice = QFileInfo(models[1]).completeBaseName();
    QVERIFY(seconds(voice) > 1.5);
    AudioBuffer audio;
    QString error;
    // A damaged voice is an error, not a crash
    for (const char* suffix : { ".onnx", ".onnx.json" }) {
        QFile damaged(QDir(folder).filePath(QString("damaged") + suffix));
        QVERIFY(damaged.open(QIODevice::WriteOnly) && damaged.write("{\"nothing\":1}") > 0);
    }
    voice.voice = "damaged";
    QVERIFY(!LineSpeech::speak(text, voice, audio, &error));
    QVERIFY(error.contains("damaged"));
    // No Western code page can hold this name
    const QString other = path(QString::fromUtf8("\xe6\x97\xa5\xe6\x9c\xac"));
    QVERIFY(QDir().rename(folder, other) || QDir().mkpath(other));
    VoiceLibrary::setFolder(other);
    voice.voice = QFileInfo(models[0]).completeBaseName();
    error.clear();
    QVERIFY2(LineSpeech::speak(text, voice, audio, &error), qPrintable(error));
    voice.voice = "missing";
    QVERIFY(!LineSpeech::speak(text, voice, audio, &error));
    QVERIFY(error.contains("missing"));
}

void QtVoxTests::windowGeneratesSpeech()
{
    SpeechEngine::replace(std::make_unique<FakeEngine>());
    const auto restore = qScopeGuard([] { SpeechEngine::replace(nullptr); });
    // Two installed voices; the test mode folder starts empty
    const QDir voices(VoiceLibrary::folder());
    QVERIFY(voices.path().contains("qttest"));
    QVERIFY(QDir().mkpath(voices.path()));
    for (const char* name : { "fake-a", "fake-many" }) {
        QFile model(voices.filePath(QString(name) + ".onnx")), config(voices.filePath(QString(name) + ".onnx.json"));
        QVERIFY(model.open(QIODevice::WriteOnly) && config.open(QIODevice::WriteOnly));
        config.write(QByteArray(name) == "fake-many" ? R"({"num_speakers":2,"speaker_id_map":{"ann":0,"bob":1}})" : R"({"num_speakers":1})");
    }
    QCOMPARE(VoiceLibrary::installed().size(), 2);

    writeAudio("audio/actor.wav");
    Project setup;
    setup.exportSettings.folder = path("spoken_out");
    setup.speech.voices["Vasudan"].voice = "fake-a";
    setup.speech.voices["Terran"].voice = "fake-many";
    const struct { const char* name; const char* text; const char* species; } lines[] = {
        { "s1", "!html <span class='blue'>Title</span>\nGreetings from Vasuda, pilots.", "Vasudan" },
        { "s2", "Alpha 1, engage the GTD Orion.", "Terran" }, { "s3", "An unspeakable line.", "Terran" }, { "actor", "Recorded.", "Terran" } };
    for (const auto& l : lines) {
        Line line;
        line.fileName = l.name;
        line.text = l.text;
        line.species = l.species;
        if (line.fileName == "actor")
            line.audioPath = path("audio/actor.wav");
        setup.lines.push_back(line);
    }
    QVERIFY(setup.save(path("speech.qtvox")));

    MainWindow window;
    window.resize(1100, 700);
    window.show();
    window.openProject(path("speech.qtvox"));
    auto* table = window.findChild<QTableView*>("lineTable");
    auto* model = window.findChild<LineListModel*>();
    QSignalSpy ready(&window, &MainWindow::previewReady);
    QSignalSpy spoken(&window, &MainWindow::speechFinished);
    const auto trigger = [&window](const char* name) { window.findChild<QAction*>(name)->trigger(); };
    const auto status = [&window](int row) { return cell(window, row, LineListModel::Status); };
    const auto saved = [&](int row) {
        trigger("actionSave");
        Project project;
        project.load(path("speech.qtvox"));
        return project.lines[size_t(row)];
    };

    QString message;
    closeNextMessageBox(&message);
    window.generateSpeech({ 0, 1, 2, 3 }, LineSpeech::Existing::Needed);
    QVERIFY(spoken.wait(10000));
    QTRY_VERIFY(!message.isEmpty());
    QVERIFY(message.contains("s3") && message.contains("Cannot say that."));
    QCOMPARE(status(0), "Ready");
    QCOMPARE(status(1), "Ready");
    QCOMPARE(status(2), "Failed");
    QCOMPARE(cell(window, 3, LineListModel::Audio), "actor.wav");
    QVERIFY(FakeEngine::spoken.contains("Greetings from Vasuda, pilots."));
    QVERIFY(QFile::exists(path("speech/s1.wav")));
    AudioBuffer audio;
    QVERIFY(AudioFile::load(path("speech/s2.wav"), audio));
    QVERIFY(std::abs(Dsp::loudnessDb(audio) - -23.5) < 0.1);
    screenshot(window, "speech");

    // Generated Vasudan speech gets its snippets like any other line
    table->selectRow(0);
    QVERIFY(ready.wait(5000));
    QVERIFY(!saved(0).snippets.empty());

    // Another take refreshes the preview even though the file name is the same
    QTest::qWait(20);
    trigger("actionGenerate");
    QVERIFY(spoken.wait(10000));
    QVERIFY(ready.wait(5000));
    QVERIFY(QFile::exists(path("speech/s1.wav")) && !QFile::exists(path("speech/s1_2.wav")));

    // A pronunciation change marks only lines that use the word, and Keep Audio accepts it
    QTimer::singleShot(200, qApp, [&] {
        auto* dialog = qobject_cast<SpeechSettingsDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        dialog->findChild<QPushButton*>("addWordButton")->click();
        auto* words = dialog->findChild<QTableWidget*>("wordTable");
        words->item(0, 0)->setText("GTD");
        words->item(0, 1)->setText("G T D");
        screenshot(*dialog, "speech_settings");
        dialog->accept();
    });
    trigger("actionSpeechSettings");
    QCOMPARE(status(0), "Ready");
    QCOMPARE(status(1), "Speech out of date");
    model->acceptAudio({ 1 });
    QCOMPARE(status(1), "Ready");

    // Words and a voice of its own for one line
    table->selectRow(1);
    QTimer::singleShot(200, qApp, [&] {
        auto* dialog = qobject_cast<SpokenTextDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        QCOMPARE(dialog->spokenText(), QString());
        QVERIFY(!dialog->voice());
        dialog->findChild<QPlainTextEdit*>("spokenEdit")->setPlainText("Alpha One, engage that GTD.");
        dialog->findChild<QGroupBox*>("voiceBox")->setChecked(true);
        QSignalSpy heard(dialog, &SpokenTextDialog::auditionRequested);
        FakeEngine::spoken.clear();
        dialog->findChild<QPushButton*>("hearButton")->click();
        QVERIFY(heard.wait(5000));
        QCOMPARE(FakeEngine::spoken, QStringList("Alpha One, engage that G T D."));
        screenshot(*dialog, "spoken_text");
        dialog->accept();
    });
    trigger("actionSpokenText");
    QCOMPARE(status(1), "Speech out of date");
    const Line line = saved(1);
    QCOMPARE(line.spokenText, "Alpha One, engage that GTD.");
    QVERIFY(line.voice && line.voice->voice == "fake-many");

    // Asking about recordings: only what is needed leaves them alone
    table->selectAll();
    QString question;
    const auto choose = [&question](const QString& button) {
        QTimer::singleShot(200, qApp, [&question, button] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box)
                return;
            question = box->informativeText();
            closeNextMessageBox();  // The one about the line that fails
            for (QAbstractButton* b : box->buttons())
                if (b->text().remove('&') == button)
                    b->click();
        });
    };
    choose("Only What Is Needed");
    FakeEngine::spoken.clear();
    trigger("actionGenerate");
    QVERIFY(spoken.wait(10000));
    QVERIFY(question.contains("recording"));
    QCOMPARE(FakeEngine::spoken.size(), 2);     // The changed line and the failed one
    QCOMPARE(cell(window, 3, LineListModel::Audio), "actor.wav");
    QCOMPARE(status(1), "Ready");

    // From text to finished files in a batch
    QSignalSpy exported(&window, &MainWindow::exportFinished);
    window.exportRows({ 0, 1 }, LineExport::Existing::Replace);
    QVERIFY(exported.wait(10000));
    QCOMPARE(status(0), "Exported");
    QCOMPARE(status(1), "Exported");
    QVERIFY(model->index(0, LineListModel::Text).data(Qt::ToolTipRole).toString().contains("Headings were left out."));
    QVERIFY(QFile::exists(path("audio/actor.wav")));

    for (const char* name : { "fake-a", "fake-many" })
        for (const char* suffix : { ".onnx", ".onnx.json" })
            QFile::remove(voices.filePath(QString(name) + suffix));
}

void QtVoxTests::windowPlays()
{
    if (QMediaDevices::defaultAudioOutput().isNull())
        QSKIP("No audio device");
    writeAudio("audio/play.wav", 1.5);
    MainWindow window;
    window.show();
    QSignalSpy ready(&window, &MainWindow::previewReady);
    window.addAudioFiles({ path("audio/play.wav") });
    QVERIFY(ready.wait(5000));

    auto* play = window.findChild<QToolButton*>("playButton");
    play->click();
    auto* player = window.findChild<QMediaPlayer*>();
    window.findChild<QAudioOutput*>()->setMuted(true);
    QTRY_COMPARE(player->playbackState(), QMediaPlayer::PlayingState);
    QTRY_VERIFY(player->position() > 200);
    play->click();
    QCOMPARE(player->playbackState(), QMediaPlayer::PausedState);
    play->click();

    // Switching to the original stops, then plays the other version to its end
    window.findChild<QCheckBox*>("originalCheck")->setChecked(true);
    QCOMPARE(player->playbackState(), QMediaPlayer::StoppedState);
    play->click();
    QTRY_VERIFY(player->position() > 200);
    QTRY_VERIFY(std::abs(player->duration() - 1500) < 50);
    QTRY_COMPARE_WITH_TIMEOUT(player->playbackState(), QMediaPlayer::StoppedState, 8000);
    QCOMPARE(player->error(), QMediaPlayer::NoError);

    // And again after reaching the end
    play->click();
    QTRY_VERIFY(player->position() > 200);
}

void QtVoxTests::windowHandlesRecordings()
{
    const QString folder = qEnvironmentVariable("QTVOX_TEST_AUDIO");
    if (folder.isEmpty())
        QSKIP("QTVOX_TEST_AUDIO is not set");
    QStringList files;
    for (const QFileInfo& info : QDir(folder).entryInfoList({ "*.wav", "*.ogg", "*.mp3", "*.flac" }, QDir::Files))
        files.append(info.absoluteFilePath());
    QVERIFY(!files.isEmpty());

    Project setup;
    setup.exportSettings.folder = path("recordings");
    QVERIFY(setup.save(path("recordings.qtvox")));
    MainWindow window;
    window.resize(1100, 700);
    window.show();
    window.openProject(path("recordings.qtvox"));
    QSignalSpy ready(&window, &MainWindow::previewReady);
    QSignalSpy finished(&window, &MainWindow::exportFinished);
    window.addAudioFiles(files);
    QVERIFY(ready.wait(10000));

    QList<int> rows;
    for (int i = 0; i < files.size(); ++i)
        rows.append(i);
    window.exportRows(rows, LineExport::Existing::Replace);
    QVERIFY(finished.wait(50000));
    screenshot(window, "recordings");
    for (const int row : rows)
        QCOMPARE(cell(window, row, LineListModel::Status), "Exported");
}

void QtVoxTests::windowSavesAndOpens()
{
    writeAudio("audio/save.wav");
    Project setup;
    QVERIFY(setup.save(path("save.qtvox")));

    MainWindow window;
    window.show();
    window.openProject(path("save.qtvox"));
    window.addAudioFiles({ path("audio/save.wav") });
    auto* model = window.findChild<LineListModel*>();
    QVERIFY(model->setData(model->index(0, LineListModel::FileName), "renamed.ogg"));
    QCOMPARE(cell(window, 0, LineListModel::FileName), "renamed");
    QVERIFY(!model->setData(model->index(0, LineListModel::FileName), "../bad"));
    QVERIFY(model->setData(model->index(0, LineListModel::Text), "Hello, pilot."));
    QVERIFY(window.isWindowModified());
    window.findChild<QAction*>("actionSave")->trigger();
    QVERIFY(!window.isWindowModified());

    MainWindow second;
    second.openProject(path("save.qtvox"));
    QCOMPARE(cell(second, 0, LineListModel::FileName), "renamed");
    QCOMPARE(cell(second, 0, LineListModel::Text), "Hello, pilot.");
    QVERIFY(!second.isWindowModified());
}

void QtVoxTests::windowHandlesLargeBatch()
{
    writeAudio("audio/batch.wav", 2.0);
    Project setup;
    setup.exportSettings.folder = path("batch");
    for (int i = 0; i < 60; ++i) {
        Line line;
        line.fileName = QString("line_%1").arg(i);
        line.audioPath = path("audio/batch.wav");
        setup.lines.push_back(line);
    }
    QVERIFY(setup.save(path("batch.qtvox")));

    MainWindow window;
    window.show();
    window.openProject(path("batch.qtvox"));
    QSignalSpy finished(&window, &MainWindow::exportFinished);
    QList<int> rows;
    for (int i = 0; i < 60; ++i)
        rows.append(i);

    QElapsedTimer timer;
    timer.start();
    window.exportRows(rows, LineExport::Existing::Replace);
    QVERIFY(finished.wait(60000));
    qInfo("60 lines in %lld ms", timer.elapsed());
    for (int i = 0; i < 60; ++i)
        QCOMPARE(cell(window, i, LineListModel::Status), "Exported");
    QCOMPARE(QDir(path("batch")).entryList({ "*.ogg" }).size(), 60);
}

QTEST_MAIN(QtVoxTests)
#include "main.moc"
