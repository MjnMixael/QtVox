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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <functional>

#include "Alien/AutoPlace.h"
#include "Audio/AudioFile.h"
#include "Audio/Dsp.h"
#include "Models/ImportModel.h"
#include "Models/LineListModel.h"
#include "Project/LineExport.h"
#include "Project/LineRender.h"
#include "Project/Project.h"
#include "Script/ScriptFile.h"
#include "Script/ScriptImport.h"
#include "Theme.h"
#include "Windows/ImportDialog.h"
#include "Windows/MainWindow.h"
#include "Windows/ProjectSettingsDialog.h"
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

// Answers the next message box, which would otherwise block the test
void closeNextMessageBox(QString* text = nullptr)
{
    QTimer::singleShot(200, qApp, [text] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (text)
                *text = box->text() + '\n' + box->informativeText();
            box->close();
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
    void windowImports();
    void windowExports();
    void windowPreviews();
    void windowEditsSnippets();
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
    line.snippetsEdited = true;
    project.placement.lead = 0.3;
    project.placement.alienGainDb = -4.5;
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
    QVERIFY(loaded.lines[0].snippetsEdited && !loaded.lines[1].snippetsEdited);
    QVERIFY(loaded.placement == project.placement);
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
    const auto made = ScriptImport::makeRows(read.lines, {});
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
    ScriptImport::Rows made = ScriptImport::makeRows(read.lines, ScriptImport::defaultVasudanWords());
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
    QVERIFY2(LineRender::render(line, {}, radio, &error), qPrintable(error));
    QVERIFY(radio.filled && !radio.line.snippets.empty());
    QVERIFY(std::abs(Dsp::loudnessDb(radio.processed) - -10.6) < 1.5);

    // Once filled, a line comes out the same every time
    QVERIFY(LineRender::render(radio.line, {}, again));
    QVERIFY(!again.filled);
    QVERIFY(again.processed == radio.processed);

    // Standard has no beeps
    line = radio.line;
    line.treatment = Treatment::Standard;
    QVERIFY(LineRender::render(line, {}, standard));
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
    QVERIFY(LineRender::render(line, {}, again));
    QVERIFY(!again.filled && again.line.snippets.empty());
    line.snippets = { { "not in the pack", 0.0, 0.0, false } };
    QVERIFY(!LineRender::render(line, {}, again, &error));
    QVERIFY(error.contains("not in the pack"));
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

    ProjectSettingsDialog dialog({ path("x"), ExportSettings::Format::Ogg, 10 }, PlacementSettings(), &window);
    dialog.show();
    screenshot(dialog, "settings");
    QCOMPARE(dialog.settings().folder, QDir::cleanPath(path("x")));
    QCOMPARE(dialog.settings().quality, 10);
    QVERIFY(dialog.placement() == PlacementSettings());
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
