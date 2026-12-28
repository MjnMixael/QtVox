#include "Widgets/SnippetEditor.h"
#include "ui_SnippetEditor.h"

#include <QMenu>
#include <QMimeData>
#include <QRandomGenerator>
#include <QSignalBlocker>

#include <algorithm>

QMimeData* SnippetList::mimeData(const QList<QListWidgetItem*>& items) const
{
    auto* mime = new QMimeData;
    if (!items.isEmpty())
        mime->setData(TimelineView::SnippetMimeType, items.first()->data(Qt::UserRole).toString().toUtf8());
    return mime;
}

SnippetEditor::SnippetEditor(QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::SnippetEditor)
{
    ui->setupUi(this);
    ui->editorSplitter->setStretchFactor(0, 1);
    ui->editorSplitter->setStretchFactor(1, 0);
    ui->editorSplitter->setSizes({ 800, 220 });

    connect(ui->timeline, &TimelineView::selectionChanged, this, &SnippetEditor::updateButtons);
    connect(ui->timeline, &TimelineView::seekRequested, this, &SnippetEditor::seekRequested);
    connect(ui->timeline, &TimelineView::deleteRequested, this, &SnippetEditor::deleteSnippet);
    connect(ui->timeline, &TimelineView::snippetDropped, this, &SnippetEditor::addSnippet);
    connect(ui->timeline, &QWidget::customContextMenuRequested, this, &SnippetEditor::onMenu);
    connect(ui->timeline, &TimelineView::snippetMoved, this, [this](int index, double start) {
        Line line = m_line;
        line.snippets[size_t(index)].start = start;
        const SnippetPlacement moved = line.snippets[size_t(index)];
        commit(line, tr("Move Snippet"), &moved);
    });
    connect(ui->timeline, &TimelineView::voiceMoved, this, [this](double start) {
        Line line = m_line;
        line.voiceStart = start;
        commit(line, tr("Move Voice"));
    });

    connect(ui->rerollLineButton, &QToolButton::clicked, this, &SnippetEditor::rerollLine);
    connect(ui->rerollButton, &QToolButton::clicked, this, &SnippetEditor::rerollSnippet);
    connect(ui->lockButton, &QToolButton::clicked, this, &SnippetEditor::toggleLock);
    connect(ui->deleteButton, &QToolButton::clicked, this, &SnippetEditor::deleteSnippet);
    connect(ui->gainSpin, &QDoubleSpinBox::valueChanged, this, &SnippetEditor::setGain);
    ui->gainSpin->setKeyboardTracking(false);

    connect(ui->filterEdit, &QLineEdit::textChanged, this, &SnippetEditor::filterLibrary);
    connect(ui->library, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (const Snippet* snippet = m_pack ? m_pack->find(item->data(Qt::UserRole).toString()) : nullptr) {
            AudioBuffer audio = snippet->audio;
            Dsp::applyGain(audio, snippet->gainDb);
            emit auditionRequested(audio);
        }
    });
    connect(ui->library, &QListWidget::currentItemChanged, this, &SnippetEditor::updateButtons);
    connect(ui->addButton, &QPushButton::clicked, this, [this] { addSnippet(libraryChoice(), m_position); });
    connect(ui->swapButton, &QPushButton::clicked, this, &SnippetEditor::swapSnippet);
    updateButtons();
}

SnippetEditor::~SnippetEditor()
{
    delete ui;
}

void SnippetEditor::setLine(const Line& line, const AudioBuffer& voice, std::shared_ptr<const SnippetPack> pack,
    const PlacementSettings& settings)
{
    // The same line after an edit: keep the selection, and any drag already under way
    if (line.id == m_line.id && pack == m_pack && voice == m_voice) {
        setTrack(line, settings);
        return;
    }
    m_voice = voice;
    m_position = 0.0;
    if (pack != m_pack) {
        m_pack = std::move(pack);
        ui->library->clear();
        for (const Snippet& snippet : m_pack->snippets) {
            auto* item = new QListWidgetItem(tr("%1  (%2 s)").arg(snippet.name).arg(snippet.seconds(), 0, 'f', 1), ui->library);
            item->setData(Qt::UserRole, snippet.name);
        }
        filterLibrary();
    }
    ui->timeline->setVoice(voice, m_pack);
    m_line = Line();
    setTrack(line, settings);
}

void SnippetEditor::setTrack(const Line& line, const PlacementSettings& settings)
{
    const bool same = line.id == m_line.id && line.snippets == m_line.snippets && line.voiceStart == m_line.voiceStart;
    m_line = line;
    m_settings = settings;
    if (same)
        return;
    ui->timeline->setTrack(line.snippets, line.voiceStart);
    updateButtons();
}

void SnippetEditor::setPosition(double seconds)
{
    m_position = std::max(0.0, seconds);
    ui->timeline->setPosition(m_position);
}

void SnippetEditor::updateButtons()
{
    const int index = ui->timeline->selected();
    const bool any = index >= 0 && index < int(m_line.snippets.size());
    const bool choice = !libraryChoice().isEmpty();
    ui->rerollButton->setEnabled(any && !m_line.snippets[size_t(index)].locked);
    ui->lockButton->setEnabled(any);
    ui->lockButton->setChecked(any && m_line.snippets[size_t(index)].locked);
    ui->deleteButton->setEnabled(any);
    ui->gainSpin->setEnabled(any);
    const QSignalBlocker blocker(ui->gainSpin);
    ui->gainSpin->setValue(any ? m_line.snippets[size_t(index)].gainDb : 0.0);
    ui->addButton->setEnabled(choice);
    ui->swapButton->setEnabled(choice && any);
}

void SnippetEditor::filterLibrary()
{
    const QString text = ui->filterEdit->text().trimmed();
    for (int i = 0; i < ui->library->count(); ++i) {
        QListWidgetItem* item = ui->library->item(i);
        item->setHidden(!item->data(Qt::UserRole).toString().contains(text, Qt::CaseInsensitive));
    }
}

void SnippetEditor::onMenu(const QPoint& position)
{
    const double time = ui->timeline->timeAt(position);
    QMenu menu(this);
    if (ui->timeline->selected() >= 0) {
        const bool locked = m_line.snippets[size_t(ui->timeline->selected())].locked;
        menu.addAction(tr("&Reroll Snippet"), this, &SnippetEditor::rerollSnippet)->setEnabled(!locked);
        menu.addAction(locked ? tr("Un&lock") : tr("&Lock"), this, &SnippetEditor::toggleLock);
        menu.addAction(tr("&Delete"), this, &SnippetEditor::deleteSnippet);
        menu.addSeparator();
    }
    if (const QString choice = libraryChoice(); !choice.isEmpty())
        menu.addAction(tr("&Add %1 Here").arg(choice), this, [this, choice, time] { addSnippet(choice, time); });
    menu.addAction(tr("Reroll &Phrase"), this, [this, time] { rerollPhrase(time); });
    menu.addAction(tr("Reroll Li&ne"), this, &SnippetEditor::rerollLine);
    menu.exec(ui->timeline->mapToGlobal(position));
}

void SnippetEditor::rerollLine()
{
    if (!m_pack)
        return;
    Line line = m_line;
    AlienTrack::rerollLine(line, m_voice, *m_pack, m_settings);
    // Nothing in it was made by hand any more, unless something is locked
    line.snippetsEdited = std::any_of(line.snippets.begin(), line.snippets.end(),
        [](const SnippetPlacement& p) { return p.locked; });
    ui->timeline->setSelected(-1);
    emit lineEdited(line, tr("Reroll Line"));
}

void SnippetEditor::rerollPhrase(double time)
{
    Line line = m_line;
    AlienTrack::rerollPhrase(line, time, m_voice, *m_pack, m_settings);
    ui->timeline->setSelected(-1);
    commit(line, tr("Reroll Phrase"));
}

void SnippetEditor::rerollSnippet()
{
    const int index = ui->timeline->selected();
    if (index < 0)
        return;
    Line line = m_line;
    AutoPlace::Random random(QRandomGenerator::global()->generate());
    AutoPlace::reroll(line.snippets, size_t(index), *m_pack, random);
    commit(line, tr("Reroll Snippet"));
}

void SnippetEditor::toggleLock()
{
    const int index = ui->timeline->selected();
    if (index < 0)
        return;
    Line line = m_line;
    SnippetPlacement& placement = line.snippets[size_t(index)];
    placement.locked = !placement.locked;
    commit(line, placement.locked ? tr("Lock Snippet") : tr("Unlock Snippet"));
}

void SnippetEditor::deleteSnippet()
{
    const int index = ui->timeline->selected();
    if (index < 0)
        return;
    Line line = m_line;
    line.snippets.erase(line.snippets.begin() + index);
    ui->timeline->setSelected(-1);
    commit(line, tr("Delete Snippet"));
}

void SnippetEditor::setGain(double gainDb)
{
    const int index = ui->timeline->selected();
    if (index < 0 || m_line.snippets[size_t(index)].gainDb == gainDb)
        return;
    Line line = m_line;
    line.snippets[size_t(index)].gainDb = gainDb;
    commit(line, tr("Change Snippet Volume"));
}

void SnippetEditor::addSnippet(const QString& name, double start)
{
    if (!m_pack || !m_pack->find(name))
        return;
    Line line = m_line;
    const SnippetPlacement added{ name, start, 0.0, false };
    line.snippets.push_back(added);
    commit(line, tr("Add Snippet"), &added);
}

void SnippetEditor::swapSnippet()
{
    const int index = ui->timeline->selected();
    const QString name = libraryChoice();
    if (index < 0 || name.isEmpty())
        return;
    Line line = m_line;
    line.snippets[size_t(index)].snippet = name;
    commit(line, tr("Swap Snippet"));
}

QString SnippetEditor::libraryChoice() const
{
    const QListWidgetItem* item = ui->library->currentItem();
    return item && !item->isHidden() ? item->data(Qt::UserRole).toString() : QString();
}

void SnippetEditor::commit(Line line, const QString& description, const SnippetPlacement* select)
{
    line.snippetsEdited = true;
    std::stable_sort(line.snippets.begin(), line.snippets.end(),
        [](const SnippetPlacement& a, const SnippetPlacement& b) { return a.start < b.start; });
    emit lineEdited(line, description);
    if (!select)
        return;
    const auto found = std::find(m_line.snippets.begin(), m_line.snippets.end(), *select);
    if (found != m_line.snippets.end())
        ui->timeline->setSelected(int(found - m_line.snippets.begin()));
}
