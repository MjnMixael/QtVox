// Developer tests, not shipped. The window tests run the real MainWindow; use
// QT_QPA_PLATFORM=offscreen to run them without a display.
// Set QTVOX_TEST_SCREENSHOTS to a folder to keep pictures of the window, and
// QTVOX_TEST_AUDIO to a folder of recordings to export those too.

#include <QtTest>

#include <QAction>
#include <QAudioDevice>
#include <QAudioOutput>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QSettings>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>

#include <cmath>

#include "Audio/AudioFile.h"
#include "Models/LineListModel.h"
#include "Project/LineExport.h"
#include "Project/Project.h"
#include "Theme.h"
#include "Windows/MainWindow.h"
#include "Windows/ProjectSettingsDialog.h"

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
    void windowExports();
    void windowPreviews();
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
