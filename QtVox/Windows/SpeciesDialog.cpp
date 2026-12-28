#include "Windows/SpeciesDialog.h"
#include "ui_SpeciesDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QMessageBox>
#include <QSettings>

#include <algorithm>

#include "Project/Project.h"
#include "Project/SoundBundle.h"

namespace {

const QString BuiltInPack = QStringLiteral(":/Snippets/Vasudan");

enum SnippetColumn { NameColumn, LengthColumn, VolumeColumn };

} // namespace

SpeciesDialog::SpeciesDialog(const SoundSetup& setup, const QSet<QString>& inUse, const QString& projectFolder,
    QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::SpeciesDialog)
    , m_setup(setup)
    , m_originalNames(setup.speciesNames())
    , m_inUse(inUse)
    , m_projectFolder(projectFolder)
{
    ui->setupUi(this);
    ui->splitter->setSizes({ 220, 600 });
    ui->snippetTable->horizontalHeader()->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    ui->snippetTable->verticalHeader()->hide();
    ui->snippetNote->setText(tr("Checked snippets are used to fill lines. The others can still be placed by hand. "
                                "Click a name to hear it."));

    connect(ui->speciesList, &QListWidget::currentRowChanged, this, &SpeciesDialog::showSpecies);
    connect(ui->newButton, &QPushButton::clicked, this, [this] {
        SpeciesProfile profile = SoundSetup::builtInSpecies().first();
        profile.name = tr("New Species");
        addSpecies(profile);
    });
    connect(ui->duplicateButton, &QPushButton::clicked, this, [this] {
        SpeciesProfile copy = *current();
        copy.importWords.clear();   // Two species cannot share them
        addSpecies(copy);
    });
    connect(ui->removeButton, &QPushButton::clicked, this, &SpeciesDialog::removeSpecies);
    connect(ui->importButton, &QPushButton::clicked, this, &SpeciesDialog::onImport);
    connect(ui->exportButton, &QPushButton::clicked, this, &SpeciesDialog::onExport);
    connect(ui->nameEdit, &QLineEdit::editingFinished, this, &SpeciesDialog::rename);
    connect(ui->resetButton, &QPushButton::clicked, this, [this] {
        for (const SpeciesProfile& original : SoundSetup::builtInSpecies())
            if (original.name == current()->name)
                *current() = original;
        showSpecies();
    });

    const auto read = [this] { readSpecies(); };
    connect(ui->wordsEdit, &QLineEdit::textChanged, this, read);
    for (QComboBox* combo : { ui->mixRadio, ui->mixStandard, ui->voiceRadio, ui->voiceStandard, ui->snippetsRadio,
             ui->snippetsStandard })
        connect(combo, &QComboBox::currentIndexChanged, this, read);
    for (QDoubleSpinBox* spin : { ui->leadSpin, ui->earlyEndSpin, ui->shortBreakSpin, ui->longBreakSpin, ui->balanceSpin })
        connect(spin, &QDoubleSpinBox::valueChanged, this, read);
    connect(ui->alienCheck, &QCheckBox::toggled, this, [this] {
        readSpecies();
        showPacks();
    });

    connect(ui->addPackButton, &QPushButton::clicked, this, [this] {
        QSettings settings;
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Add Snippet Pack"),
            settings.value("paths/lastPackDir").toString());
        if (folder.isEmpty())
            return;
        settings.setValue("paths/lastPackDir", folder);
        addPack(QDir::cleanPath(folder));
    });
    connect(ui->addBuiltInButton, &QPushButton::clicked, this, [this] { addPack(BuiltInPack); });
    connect(ui->removePackButton, &QPushButton::clicked, this, [this] {
        const int row = ui->packList->currentRow();
        if (row >= 0) {
            current()->packs.removeAt(row);
            showPacks();
        }
    });
    connect(ui->packList, &QListWidget::currentRowChanged, this,
        [this](int row) { ui->removePackButton->setEnabled(row >= 0); });

    connect(ui->filterEdit, &QLineEdit::textChanged, this, &SpeciesDialog::filterSnippets);
    connect(ui->snippetTable, &QTableWidget::itemChanged, this, &SpeciesDialog::onSnippetChanged);
    connect(ui->snippetTable, &QTableWidget::itemClicked, this, [this](QTableWidgetItem* item) {
        const Snippet* snippet = m_pack && item->column() == NameColumn ? m_pack->find(item->text()) : nullptr;
        if (!snippet)
            return;
        AudioBuffer audio = snippet->audio;
        Dsp::applyGain(audio, snippet->gainDb + current()->snippetSettings.value(snippet->name).gainDb);
        emit auditionRequested(audio);
    });

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, [this] {
        rename();
        accept();
    });
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &SpeciesDialog::reject);
    showList(0);
}

SpeciesDialog::~SpeciesDialog()
{
    delete ui;
}

void SpeciesDialog::reject()
{
    // Folders made by imports that are now being cancelled
    for (const QString& folder : std::as_const(m_importedFolders))
        QDir(folder).removeRecursively();
    QDialog::reject();
}

QHash<QString, QString> SpeciesDialog::renamed() const
{
    QHash<QString, QString> names;
    for (int i = 0; i < m_originalNames.size(); ++i)
        if (!m_originalNames[i].isEmpty() && m_originalNames[i] != m_setup.species[i].name)
            names.insert(m_originalNames[i], m_setup.species[i].name);
    return names;
}

SpeciesProfile* SpeciesDialog::current()
{
    // One is always selected: the built-in ones cannot be removed
    return &m_setup.species[std::max(0, ui->speciesList->currentRow())];
}

void SpeciesDialog::showList(int select)
{
    {
        const QSignalBlocker blocker(ui->speciesList);
        ui->speciesList->clear();
        ui->speciesList->addItems(m_setup.speciesNames());
        ui->speciesList->setCurrentRow(select);
    }
    showSpecies();
}

void SpeciesDialog::showSpecies()
{
    const SpeciesProfile& profile = *current();
    const bool builtIn = SoundSetup::isBuiltInSpecies(profile.name);
    m_loading = true;
    ui->nameEdit->setText(profile.name);
    // Lines, scripts, and new projects count on these two
    ui->nameEdit->setEnabled(!builtIn);
    ui->removeButton->setEnabled(!builtIn);
    ui->resetButton->setVisible(builtIn);
    ui->wordsEdit->setText(profile.importWords.join(", "));

    const auto choose = [this](QComboBox* combo, const QString& preset) {
        combo->clear();
        combo->addItem(tr("None"), QString());
        const QStringList names = m_setup.presetNames();
        for (const QString& name : names)
            combo->addItem(name, name);
        if (combo->findData(preset) < 0)
            combo->addItem(tr("%1 (missing)").arg(preset), preset);
        combo->setCurrentIndex(combo->findData(preset));
    };
    choose(ui->mixRadio, profile.radio.mix);
    choose(ui->voiceRadio, profile.radio.voice);
    choose(ui->snippetsRadio, profile.radio.snippets);
    choose(ui->mixStandard, profile.standard.mix);
    choose(ui->voiceStandard, profile.standard.voice);
    choose(ui->snippetsStandard, profile.standard.snippets);

    ui->alienCheck->setChecked(profile.hasAlienTrack);
    ui->leadSpin->setValue(profile.placement.lead);
    ui->earlyEndSpin->setValue(profile.placement.earlyEnd);
    ui->shortBreakSpin->setValue(profile.placement.shortestBreak);
    ui->longBreakSpin->setValue(profile.placement.longestBreak);
    ui->balanceSpin->setValue(profile.placement.alienGainDb);
    m_loading = false;
    showPacks();
}

void SpeciesDialog::showPacks()
{
    const SpeciesProfile& profile = *current();
    ui->alienBody->setEnabled(profile.hasAlienTrack);
    ui->tabs->setTabEnabled(ui->tabs->indexOf(ui->snippetTab), profile.hasAlienTrack);
    for (QWidget* widget : std::initializer_list<QWidget*>{ ui->voiceLabel, ui->voiceRadio, ui->voiceStandard,
             ui->snippetsLabel, ui->snippetsRadio, ui->snippetsStandard })
        widget->setEnabled(profile.hasAlienTrack);

    ui->packList->clear();
    for (const QString& folder : profile.packs) {
        const auto pack = SnippetPack::get(folder);
        const QString name = pack ? pack->name : QDir(folder).dirName();
        QString label = pack ? tr("%1 (%n snippet(s))", nullptr, int(pack->snippets.size())).arg(name)
                             : tr("%1 (nothing in it can be read)").arg(name);
        if (pack && !pack->author.isEmpty())
            label += tr(", by %1").arg(pack->author);
        auto* item = new QListWidgetItem(label, ui->packList);
        item->setToolTip(folder == BuiltInPack ? tr("Built in") : QDir::toNativeSeparators(folder));
    }
    ui->removePackButton->setEnabled(false);
    ui->addBuiltInButton->setEnabled(!profile.packs.contains(BuiltInPack));
    showSnippets();
}

void SpeciesDialog::showSnippets()
{
    const SpeciesProfile& profile = *current();
    m_pack = profile.hasAlienTrack && !profile.packs.isEmpty() ? SnippetPack::get(profile.packs, {}) : nullptr;
    m_loading = true;
    ui->snippetTable->setRowCount(m_pack ? int(m_pack->snippets.size()) : 0);
    for (int row = 0; row < ui->snippetTable->rowCount(); ++row) {
        const Snippet& snippet = m_pack->snippets[size_t(row)];
        const SnippetSettings settings = profile.snippetSettings.value(snippet.name);
        auto* name = new QTableWidgetItem(snippet.name);
        name->setFlags((name->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        name->setCheckState(settings.autoFill.value_or(snippet.autoFill) ? Qt::Checked : Qt::Unchecked);
        auto* length = new QTableWidgetItem(QString::number(snippet.seconds(), 'f', 2));
        length->setFlags(length->flags() & ~Qt::ItemIsEditable);
        auto* volume = new QTableWidgetItem;
        volume->setData(Qt::EditRole, settings.gainDb);
        ui->snippetTable->setItem(row, NameColumn, name);
        ui->snippetTable->setItem(row, LengthColumn, length);
        ui->snippetTable->setItem(row, VolumeColumn, volume);
    }
    m_loading = false;
    filterSnippets();
}

void SpeciesDialog::filterSnippets()
{
    const QString text = ui->filterEdit->text().trimmed();
    for (int row = 0; row < ui->snippetTable->rowCount(); ++row)
        ui->snippetTable->setRowHidden(row,
            !ui->snippetTable->item(row, NameColumn)->text().contains(text, Qt::CaseInsensitive));
}

void SpeciesDialog::onSnippetChanged(QTableWidgetItem* item)
{
    if (m_loading || !m_pack)
        return;
    const int row = item->row();
    const Snippet& snippet = m_pack->snippets[size_t(row)];
    SnippetSettings settings;
    const bool fill = ui->snippetTable->item(row, NameColumn)->checkState() == Qt::Checked;
    if (fill != snippet.autoFill)
        settings.autoFill = fill;
    settings.gainDb = std::clamp(ui->snippetTable->item(row, VolumeColumn)->data(Qt::EditRole).toDouble(), -60.0, 60.0);
    if (settings.isDefault())
        current()->snippetSettings.remove(snippet.name);
    else
        current()->snippetSettings.insert(snippet.name, settings);
}

void SpeciesDialog::readSpecies()
{
    if (m_loading)
        return;
    SpeciesProfile& profile = *current();
    profile.importWords.clear();
    const QStringList words = ui->wordsEdit->text().split(',', Qt::SkipEmptyParts);
    for (const QString& word : words)
        if (!word.trimmed().isEmpty())
            profile.importWords.append(word.trimmed());
    profile.radio = { ui->mixRadio->currentData().toString(), ui->voiceRadio->currentData().toString(),
        ui->snippetsRadio->currentData().toString() };
    profile.standard = { ui->mixStandard->currentData().toString(), ui->voiceStandard->currentData().toString(),
        ui->snippetsStandard->currentData().toString() };
    profile.hasAlienTrack = ui->alienCheck->isChecked();
    PlacementSettings& placement = profile.placement;
    placement.lead = ui->leadSpin->value();
    placement.earlyEnd = ui->earlyEndSpin->value();
    placement.shortestBreak = std::min(ui->shortBreakSpin->value(), ui->longBreakSpin->value());
    placement.longestBreak = std::max(ui->shortBreakSpin->value(), ui->longBreakSpin->value());
    placement.alienGainDb = ui->balanceSpin->value();
}

void SpeciesDialog::rename()
{
    SpeciesProfile& profile = *current();
    const QString wanted = ui->nameEdit->text().trimmed();
    if (wanted != profile.name && !wanted.isEmpty()) {
        profile.name.clear();   // Its own name is not taken
        profile.name = m_setup.freeSpeciesName(wanted);
        ui->speciesList->currentItem()->setText(profile.name);
    }
    ui->nameEdit->setText(profile.name);
}

void SpeciesDialog::addSpecies(SpeciesProfile profile)
{
    profile.name = m_setup.freeSpeciesName(profile.name);
    m_setup.species.append(profile);
    m_originalNames.append(QString());
    showList(int(m_setup.species.size()) - 1);
    ui->nameEdit->setFocus();
    ui->nameEdit->selectAll();
}

void SpeciesDialog::removeSpecies()
{
    const int row = ui->speciesList->currentRow();
    const QString name = current()->name;
    if (m_inUse.contains(m_originalNames[row])) {
        QMessageBox::information(this, tr("Remove Species"),
            tr("Some lines are %1. Change their species first.").arg(name));
        return;
    }
    if (QMessageBox::question(this, tr("Remove Species"), tr("Remove %1?").arg(name)) != QMessageBox::Yes)
        return;
    m_setup.species.removeAt(row);
    m_originalNames.removeAt(row);
    showList(row - 1);
}

void SpeciesDialog::addPack(const QString& folder)
{
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto pack = SnippetPack::get(folder, &error);
    QApplication::restoreOverrideCursor();
    if (!pack) {
        QMessageBox::warning(this, tr("Add Snippet Pack"), error);
        return;
    }
    if (!current()->packs.contains(folder))
        current()->packs.append(folder);
    showPacks();
}

bool SpeciesDialog::importFile(const QString& path)
{
    SoundBundle::Imported imported;
    QString error;
    if (!SoundBundle::import(path, m_projectFolder, m_setup, imported, &error)) {
        QMessageBox::warning(this, tr("Import"), error);
        return false;
    }
    if (!imported.folder.isEmpty())
        m_importedFolders.append(imported.folder);
    while (m_originalNames.size() < m_setup.species.size())
        m_originalNames.append(QString());
    if (imported.species.isEmpty()) {
        showSpecies();
        QMessageBox::information(this, tr("Import"),
            tr("There is no species in that file. Its presets were added and can be chosen here."));
    } else {
        showList(int(m_setup.species.size()) - 1);
    }
    return true;
}

void SpeciesDialog::onImport()
{
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Species"),
        settings.value("paths/lastSoundDir").toString(), tr("QtVox species and presets (*.qtvoxspecies *.qtvoxpreset)"));
    if (path.isEmpty())
        return;
    settings.setValue("paths/lastSoundDir", QFileInfo(path).absolutePath());
    importFile(path);
}

void SpeciesDialog::onExport()
{
    rename();
    const QString name = current()->name;
    QSettings settings;
    QString path = QFileDialog::getSaveFileName(this, tr("Export Species"),
        QDir(settings.value("paths/lastSoundDir").toString()).filePath(
            Project::fileNameProblem(name).isEmpty() ? name + ".qtvoxspecies" : QString()),
        tr("QtVox species (*.qtvoxspecies)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".qtvoxspecies", Qt::CaseInsensitive))
        path += ".qtvoxspecies";
    settings.setValue("paths/lastSoundDir", QFileInfo(path).absolutePath());
    QString error;
    if (!SoundBundle::save(path, m_setup, { name }, {}, &error))
        QMessageBox::warning(this, tr("Export Species"), error);
}
