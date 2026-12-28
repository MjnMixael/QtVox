#include "Windows/PresetsDialog.h"
#include "ui_PresetsDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QtConcurrentRun>

#include "Project/SoundBundle.h"

PresetsDialog::PresetsDialog(const SoundSetup& setup, const std::optional<Line>& line, const QString& projectFolder,
    QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::PresetsDialog)
    , m_setup(setup)
    , m_line(line)
    , m_projectFolder(projectFolder)
{
    ui->setupUi(this);
    ui->splitter->setSizes({ 260, 620 });

    auto* stages = new QMenu(this);
    for (const Stage& stage : StageEditor::newStages())
        stages->addAction(StageEditor::stageName(stage), this, [this, stage] { addStage(stage); });
    ui->addStageButton->setMenu(stages);

    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(200);
    connect(&m_previewTimer, &QTimer::timeout, this, &PresetsDialog::startPreview);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &PresetsDialog::onPreview);

    connect(ui->presetList, &QListWidget::currentItemChanged, this, &PresetsDialog::showPreset);
    connect(ui->newButton, &QPushButton::clicked, this, [this] { addPreset({ tr("New Preset"), {} }); });
    connect(ui->duplicateButton, &QPushButton::clicked, this, [this] {
        if (const Preset* preset = selected())
            addPreset(*preset);
    });
    connect(ui->removeButton, &QPushButton::clicked, this, &PresetsDialog::removePreset);
    connect(ui->importButton, &QPushButton::clicked, this, &PresetsDialog::onImport);
    connect(ui->exportButton, &QPushButton::clicked, this, &PresetsDialog::onExport);
    connect(ui->nameEdit, &QLineEdit::editingFinished, this, &PresetsDialog::rename);

    connect(ui->stageList, &QListWidget::currentRowChanged, this, &PresetsDialog::showStage);
    connect(ui->stageList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (Preset* preset = editable()) {
            preset->stages[size_t(ui->stageList->row(item))].enabled = item->checkState() == Qt::Checked;
            m_previewTimer.start();
        }
    });
    connect(ui->removeStageButton, &QPushButton::clicked, this, [this] {
        const int row = ui->stageList->currentRow();
        if (Preset* preset = editable(); preset && row >= 0) {
            preset->stages.erase(preset->stages.begin() + row);
            showStages(std::min(row, int(preset->stages.size()) - 1));
        }
    });
    connect(ui->upButton, &QPushButton::clicked, this, [this] { moveStage(-1); });
    connect(ui->downButton, &QPushButton::clicked, this, [this] { moveStage(1); });
    connect(ui->stageEditor, &StageEditor::edited, this, [this] {
        const int row = ui->stageList->currentRow();
        if (Preset* preset = editable(); preset && row >= 0) {
            preset->stages[size_t(row)].settings = ui->stageEditor->stage().settings;
            m_previewTimer.start();
        }
    });

    connect(ui->playButton, &QPushButton::clicked, this, [this] {
        // A change is still being worked in
        if (m_previewTimer.isActive() || m_watcher.isRunning())
            m_playWhenReady = true;
        else
            emit auditionRequested(ui->originalCheck->isChecked() ? m_rendered.render.original : m_rendered.render.processed);
    });
    connect(ui->stopButton, &QPushButton::clicked, this, &PresetsDialog::stopRequested);
    connect(ui->originalCheck, &QCheckBox::toggled, this, &PresetsDialog::showPreview);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, [this] {
        rename();   // Enter in the name box gets here first
        accept();
    });
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &PresetsDialog::reject);

    // Start with what the line uses
    const SpeciesProfile* profile = line ? m_setup.profile(line->species) : nullptr;
    showPresets(profile ? profile->treatment(line->treatment).mix : QString());
}

PresetsDialog::~PresetsDialog()
{
    m_watcher.disconnect(this);
    m_watcher.waitForFinished();
    delete ui;
}

void PresetsDialog::reject()
{
    // Folders made by imports that are now being cancelled
    m_watcher.waitForFinished();
    for (const QString& folder : std::as_const(m_importedFolders))
        QDir(folder).removeRecursively();
    QDialog::reject();
}

Preset* PresetsDialog::editable()
{
    const QListWidgetItem* item = ui->presetList->currentItem();
    const QString name = item ? item->data(Qt::UserRole).toString() : QString();
    for (Preset& preset : m_setup.presets)
        if (preset.name == name)
            return &preset;
    return nullptr;
}

const Preset* PresetsDialog::selected() const
{
    const QListWidgetItem* item = ui->presetList->currentItem();
    return item ? m_setup.preset(item->data(Qt::UserRole).toString()) : nullptr;
}

void PresetsDialog::showPresets(const QString& select)
{
    {
        const QSignalBlocker blocker(ui->presetList);
        ui->presetList->clear();
        const QStringList names = m_setup.presetNames();
        for (const QString& name : names) {
            const bool own = std::any_of(m_setup.presets.begin(), m_setup.presets.end(),
                [&name](const Preset& p) { return p.name == name; });
            auto* item = new QListWidgetItem(own ? name : tr("%1 (built in)").arg(name), ui->presetList);
            item->setData(Qt::UserRole, name);
            if (name == select)
                ui->presetList->setCurrentItem(item);
        }
        if (!ui->presetList->currentItem())
            ui->presetList->setCurrentRow(0);
    }
    showPreset();
}

void PresetsDialog::showPreset()
{
    const Preset* preset = selected();
    ui->nameEdit->setText(preset ? preset->name : QString());
    QString note;
    if (preset) {
        const QStringList users = m_setup.usersOf(preset->name);
        note = users.isEmpty() ? tr("No species uses this preset. Choose it in Tools > Species.")
                               : tr("Used by %1.").arg(users.join(", "));
        if (!editable())
            note = tr("Built-in presets cannot be changed. Duplicate one and change the copy.") + ' ' + note;
    }
    ui->presetNote->setText(note);
    showStages(0);
}

void PresetsDialog::showStages(int select)
{
    const Preset* preset = selected();
    const bool own = editable() != nullptr;
    {
        const QSignalBlocker blocker(ui->stageList);
        ui->stageList->clear();
        if (preset) {
            for (const Stage& stage : preset->stages) {
                auto* item = new QListWidgetItem(StageEditor::stageName(stage), ui->stageList);
                item->setCheckState(stage.enabled ? Qt::Checked : Qt::Unchecked);
                if (!own)
                    item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
            }
        }
        ui->stageList->setCurrentRow(select);
    }
    showStage();
    m_previewTimer.start();
}

void PresetsDialog::showStage()
{
    const Preset* preset = selected();
    const int row = ui->stageList->currentRow();
    if (preset && row >= 0 && row < int(preset->stages.size()))
        ui->stageEditor->setStage(preset->stages[size_t(row)]);
    else
        ui->stageEditor->clear();
    updateButtons();
}

void PresetsDialog::updateButtons()
{
    const Preset* own = editable();
    const int row = ui->stageList->currentRow();
    ui->duplicateButton->setEnabled(selected());
    ui->removeButton->setEnabled(own);
    ui->exportButton->setEnabled(own);
    ui->nameEdit->setEnabled(own);
    ui->stageEditor->setEnabled(own);
    ui->addStageButton->setEnabled(own);
    ui->removeStageButton->setEnabled(own && row >= 0);
    ui->upButton->setEnabled(own && row > 0);
    ui->downButton->setEnabled(own && row >= 0 && row + 1 < ui->stageList->count());
}

void PresetsDialog::addPreset(Preset preset)
{
    preset.name = m_setup.freePresetName(preset.name);
    m_setup.presets.append(preset);
    showPresets(preset.name);
    ui->nameEdit->setFocus();
    ui->nameEdit->selectAll();
}

void PresetsDialog::removePreset()
{
    const Preset* preset = editable();
    if (!preset)
        return;
    const QString name = preset->name;
    if (const QStringList users = m_setup.usersOf(name); !users.isEmpty()) {
        QMessageBox::information(this, tr("Remove Preset"),
            tr("%1 uses this preset. Choose another for it in Tools > Species first.").arg(users.join(", ")));
        return;
    }
    if (QMessageBox::question(this, tr("Remove Preset"), tr("Remove %1?").arg(name)) != QMessageBox::Yes)
        return;
    m_setup.presets.removeIf([&name](const Preset& p) { return p.name == name; });
    showPresets(QString());
}

void PresetsDialog::rename()
{
    Preset* preset = editable();
    const QString wanted = ui->nameEdit->text().trimmed();
    if (!preset || wanted == preset->name)
        return;
    const QString old = preset->name;
    if (!wanted.isEmpty()) {
        preset->name.clear();   // Its own name is not taken
        const QString name = m_setup.freePresetName(wanted);
        preset->name = name;
        for (SpeciesProfile& profile : m_setup.species)
            for (SpeciesTreatment* t : { &profile.radio, &profile.standard })
                for (QString* used : { &t->mix, &t->voice, &t->snippets })
                    if (*used == old)
                        *used = name;
    }
    QListWidgetItem* item = ui->presetList->currentItem();
    item->setData(Qt::UserRole, preset->name);
    item->setText(preset->name);
    ui->nameEdit->setText(preset->name);
}

void PresetsDialog::addStage(const Stage& stage)
{
    Preset* preset = editable();
    if (!preset)
        return;
    // Goes after the selected one, but a limiter belongs before the beeps
    size_t at = size_t(ui->stageList->currentRow() + 1);
    if (std::holds_alternative<LimiterStage>(stage.settings)) {
        at = preset->stages.size();
        while (at > 0 && std::holds_alternative<ClipsStage>(preset->stages[at - 1].settings))
            --at;
    }
    preset->stages.insert(preset->stages.begin() + std::ptrdiff_t(at), stage);
    showStages(int(at));
}

void PresetsDialog::moveStage(int step)
{
    Preset* preset = editable();
    const int row = ui->stageList->currentRow();
    if (!preset || row < 0 || row + step < 0 || row + step >= int(preset->stages.size()))
        return;
    std::swap(preset->stages[size_t(row)], preset->stages[size_t(row + step)]);
    showStages(row + step);
}

bool PresetsDialog::importFile(const QString& path)
{
    SoundBundle::Imported imported;
    QString error;
    if (!SoundBundle::import(path, m_projectFolder, m_setup, imported, &error)) {
        QMessageBox::warning(this, tr("Import"), error);
        return false;
    }
    if (!imported.folder.isEmpty())
        m_importedFolders.append(imported.folder);
    showPresets(imported.presets.value(0));
    if (imported.presets.isEmpty())
        QMessageBox::information(this, tr("Import"), tr("This project already has everything in that file."));
    return true;
}

void PresetsDialog::onImport()
{
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Preset"),
        settings.value("paths/lastSoundDir").toString(), tr("QtVox presets and species (*.qtvoxpreset *.qtvoxspecies)"));
    if (path.isEmpty())
        return;
    settings.setValue("paths/lastSoundDir", QFileInfo(path).absolutePath());
    importFile(path);
}

void PresetsDialog::onExport()
{
    rename();
    const Preset* preset = editable();
    if (!preset)
        return;
    QSettings settings;
    QString path = QFileDialog::getSaveFileName(this, tr("Export Preset"),
        QDir(settings.value("paths/lastSoundDir").toString()).filePath(
            Project::fileNameProblem(preset->name).isEmpty() ? preset->name + ".qtvoxpreset" : QString()),
        tr("QtVox presets (*.qtvoxpreset)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".qtvoxpreset", Qt::CaseInsensitive))
        path += ".qtvoxpreset";
    settings.setValue("paths/lastSoundDir", QFileInfo(path).absolutePath());
    QString error;
    if (!SoundBundle::save(path, m_setup, {}, { preset->name }, &error))
        QMessageBox::warning(this, tr("Export Preset"), error);
}

void PresetsDialog::startPreview()
{
    const Preset* preset = selected();
    if (!m_line || m_line->audioPath.isEmpty() || !preset) {
        ui->waveform->setMessage(tr("To hear a preset, select a line with audio before opening this window"));
        for (QWidget* widget : { static_cast<QWidget*>(ui->playButton), static_cast<QWidget*>(ui->stopButton),
                 static_cast<QWidget*>(ui->originalCheck) })
            widget->setEnabled(false);
        return;
    }
    if (m_watcher.isRunning()) {
        m_previewQueued = true;
        return;
    }
    LineSound sound = m_setup.sound(m_line->species, m_line->treatment);
    const SpeciesProfile* profile = m_setup.profile(m_line->species);
    const bool used = [&] {
        if (!profile)
            return false;
        const SpeciesTreatment& t = profile->treatment(m_line->treatment);
        return t.mix == preset->name
            || (profile->hasAlienTrack && (t.voice == preset->name || t.snippets == preset->name));
    }();
    if (!used) {
        sound = LineSound();
        sound.mix = *preset;
    }
    ui->previewBox->setTitle(used ? tr("Preview: %1 as it will be exported").arg(m_line->fileName)
                                  : tr("Preview: this preset alone on %1").arg(m_line->fileName));
    m_watcher.setFuture(QtConcurrent::run([line = *m_line, sound] {
        Rendered result;
        LineRender::render(line, sound, result.render, &result.error);
        return result;
    }));
}

void PresetsDialog::onPreview()
{
    m_rendered = m_watcher.result();
    // Later previews must have the same snippets, or changes could not be compared
    if (m_rendered.render.filled)
        m_line = m_rendered.render.line;
    if (m_previewQueued) {
        m_previewQueued = false;
        startPreview();
        return;
    }
    showPreview();
    if (m_playWhenReady) {
        m_playWhenReady = false;
        if (ui->playButton->isEnabled())
            ui->playButton->click();
    }
    emit previewReady();
}

void PresetsDialog::showPreview()
{
    const AudioBuffer& audio = ui->originalCheck->isChecked() ? m_rendered.render.original : m_rendered.render.processed;
    ui->playButton->setEnabled(!audio.empty());
    ui->stopButton->setEnabled(!audio.empty());
    if (audio.empty()) {
        ui->waveform->setMessage(m_rendered.error);
        ui->previewInfo->clear();
        return;
    }
    ui->waveform->setAudio(audio);
    const double peak = Dsp::peakDb(audio);
    ui->previewInfo->setText(tr("%1 s, peak %2 dB").arg(double(audio.size()) / SampleRate, 0, 'f', 2).arg(peak, 0, 'f', 1)
        + (peak > 0.05 ? tr(" (clips in game; a limiter prevents it)") : QString()));
}
