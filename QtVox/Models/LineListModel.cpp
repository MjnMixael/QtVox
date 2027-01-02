#include "Models/LineListModel.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <functional>

LineListModel::LineListModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void LineListModel::setProject(Project* project)
{
    beginResetModel();
    m_project = project;
    m_status.clear();
    if (m_project)
        for (const Line& line : m_project->lines)
            m_status.push_back(m_project->status(line));
    endResetModel();
}

void LineListModel::addLines(std::vector<Line> lines)
{
    if (!m_project || lines.empty())
        return;
    const int first = rowCount();
    beginInsertRows(QModelIndex(), first, first + int(lines.size()) - 1);
    for (Line& line : lines) {
        line.id = Project::nextLineId();
        m_status.push_back(m_project->status(line));
        m_project->lines.push_back(std::move(line));
    }
    endInsertRows();
    emit edited();
}

void LineListModel::removeRows(QList<int> rows)
{
    if (rows.isEmpty())
        return;
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (const int row : rows) {
        beginRemoveRows(QModelIndex(), row, row);
        m_project->lines.erase(m_project->lines.begin() + row);
        m_status.erase(m_status.begin() + row);
        endRemoveRows();
    }
    emit edited();
}

void LineListModel::setFolder(const QList<int>& rows, const QString& folder)
{
    for (const int row : rows) {
        Line& line = m_project->lines[size_t(row)];
        if (line.folder == folder)
            continue;
        line.folder = folder;
        lineEdited(row);
    }
}

void LineListModel::setTreatment(const QList<int>& rows, Treatment treatment)
{
    for (const int row : rows) {
        Line& line = m_project->lines[size_t(row)];
        if (line.treatment == treatment)
            continue;
        line.treatment = treatment;
        lineEdited(row);
    }
}

void LineListModel::setAudio(int row, const QString& path, const QString& speechKey)
{
    Line& line = m_project->lines[size_t(row)];
    line.audioPath = path;
    line.speechKey = speechKey;
    line.audioOutdated = false;
    // Snippets picked for the old audio would not fit; they are picked again when needed
    if (!line.snippetsEdited)
        line.snippets.clear();
    lineEdited(row);
}

void LineListModel::moveAudio(const QHash<QString, QString>& paths)
{
    for (int row = 0; row < rowCount(); ++row) {
        Line& line = m_project->lines[size_t(row)];
        const auto it = paths.constFind(line.audioPath);
        if (it == paths.constEnd())
            continue;
        line.audioPath = it.value();
        updateRow(row);
    }
}

void LineListModel::setSpeech(int row, const QString& spokenText, const std::optional<VoiceSettings>& voice)
{
    Line& line = m_project->lines[size_t(row)];
    if (line.spokenText == spokenText && line.voice == voice)
        return;
    line.spokenText = spokenText;
    line.voice = voice;
    lineEdited(row);
}

void LineListModel::applySpeech(const SpeechResult& result)
{
    const int row = rowOf(result.lineId);
    if (row < 0 || result.outcome == SpeechResult::Outcome::Cancelled)
        return;
    if (result.outcome == SpeechResult::Outcome::Done) {
        setAudio(row, result.path, result.key);
        return;
    }
    m_project->lines[size_t(row)].error = result.error;
    updateRow(row);
}

void LineListModel::acceptAudio(const QList<int>& rows)
{
    for (const int row : rows) {
        Line& line = m_project->lines[size_t(row)];
        const QString key = line.speechKey.isEmpty() ? QString() : m_project->speechKeyFor(line);
        if (!line.audioOutdated && line.speechKey == key)
            continue;
        line.audioOutdated = false;
        line.speechKey = key;
        lineEdited(row);
    }
}

void LineListModel::importRows(const QList<ImportRow>& rows)
{
    QHash<QString, int> existing;
    for (int i = 0; i < rowCount(); ++i)
        existing.insert(m_project->lines[size_t(i)].fileName.toLower(), i);

    std::vector<Line> added;
    for (const ImportRow& row : rows) {
        if (!row.include)
            continue;
        if (row.action == ImportRow::Action::Add) {
            Line line;
            line.fileName = row.fileName;
            line.text = row.text;
            line.speaker = row.speaker;
            line.species = row.species;
            line.treatment = row.treatment;
            line.folder = ScriptImport::voiceFolder(row.section);
            added.push_back(line);
        } else if (row.action == ImportRow::Action::UpdateText) {
            const int index = existing.value(row.fileName.toLower());
            Line& line = m_project->lines[size_t(index)];
            // Audio added before its script had no text to disagree with
            if (!line.audioPath.isEmpty() && !line.text.isEmpty())
                line.audioOutdated = true;
            line.text = row.text;
            if (line.speaker.isEmpty())
                line.speaker = row.speaker;
            if (line.folder.isEmpty())
                line.folder = ScriptImport::voiceFolder(row.section);
            lineEdited(index);
        }
    }
    addLines(std::move(added));
}

void LineListModel::applyResult(const ExportResult& result)
{
    if (result.outcome == ExportResult::Outcome::Cancelled)
        return;
    const int row = rowOf(result.lineId);
    if (row < 0)
        return;
    Line* line = &m_project->lines[size_t(row)];
    // The preview may have filled the line first, in which case the export is out of date
    if (result.filled && line->snippets.empty() && !line->snippetsEdited) {
        line->snippets = result.snippets;
        line->voiceStart = result.voiceStart;
    }

    line->error = result.error;
    if (result.outcome == ExportResult::Outcome::Done) {
        line->error.clear();
        line->exportKey = result.key;
        emit edited();
    }
    updateRow(row);
}

void LineListModel::renameSpecies(const QHash<QString, QString>& names)
{
    for (Line& line : m_project->lines)
        line.species = names.value(line.species, line.species);
    refreshStatus();
}

int LineListModel::rowOf(quint64 lineId) const
{
    const auto line = std::find_if(m_project->lines.begin(), m_project->lines.end(),
        [lineId](const Line& l) { return l.id == lineId; });
    return line == m_project->lines.end() ? -1 : int(line - m_project->lines.begin());
}

void LineListModel::setTrack(quint64 lineId, const std::vector<SnippetPlacement>& snippets, double voiceStart, bool edited)
{
    const int row = rowOf(lineId);
    if (row < 0)
        return;
    Line& line = m_project->lines[size_t(row)];
    line.snippets = snippets;
    line.voiceStart = voiceStart;
    line.snippetsEdited = edited;
    lineEdited(row);
}

void LineListModel::refreshStatus()
{
    for (int row = 0; row < rowCount(); ++row)
        if (m_project->status(m_project->lines[size_t(row)]) != m_status[size_t(row)])
            updateRow(row);
}

int LineListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() || !m_project ? 0 : int(m_project->lines.size());
}

int LineListModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant LineListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !m_project)
        return QVariant();
    const Line& line = m_project->lines[size_t(index.row())];
    const LineStatus status = m_status[size_t(index.row())];

    if (role == ChoicesRole) {
        if (index.column() == TreatmentColumn)
            return QStringList{ treatmentName(Treatment::Radio), treatmentName(Treatment::Standard) };
        if (index.column() == Folder)
            return QStringList{ QString() } + Project::voiceFolders();
        if (index.column() == Species) {
            return m_project->sounds.speciesNames();
        }
        return QVariant();
    }

    if (role == Qt::ToolTipRole) {
        if (index.column() == Status)
            return status == LineStatus::SpeechChanged
                ? tr("The text, voice, or pronunciation changed after this was generated. Generate it again, or use Keep Audio.")
                : status == LineStatus::TextChanged
                ? tr("The text changed after this audio was made. Choose new audio, or use Keep Audio.") : line.error;
        if (index.column() == Audio)
            return QDir::toNativeSeparators(line.audioPath);
        if (index.column() == Text) {
            // What to check in generated speech
            const QStringList notes = line.speechKey.isEmpty() ? QStringList() : m_project->spokenTextFor(line).notes;
            return notes.isEmpty() ? line.text : line.text + "\n\n" + notes.join('\n');
        }
        return QVariant();
    }

    if (role == Qt::ForegroundRole && index.column() == Status) {
        // Readable on both light and dark
        if (status == LineStatus::Failed || status == LineStatus::AudioMissing)
            return QColor(214, 84, 84);
        if (status == LineStatus::Exported)
            return QColor(64, 160, 96);
        if (status == LineStatus::Changed || status == LineStatus::TextChanged || status == LineStatus::SpeechChanged)
            return QColor(200, 134, 40);
        return QVariant();
    }

    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return QVariant();
    switch (index.column()) {
    case FileName:
        return line.fileName;
    case Text:
        return role == Qt::DisplayRole ? line.text.simplified() : line.text;
    case Speaker:
        return line.speaker;
    case Species:
        return line.species;
    case TreatmentColumn:
        return treatmentName(line.treatment);
    case Folder:
        return line.folder;
    case Audio:
        return QFileInfo(line.audioPath).fileName();
    case Status:
        switch (status) {
        case LineStatus::NeedsAudio: return tr("Needs audio");
        case LineStatus::AudioMissing: return tr("Audio missing");
        case LineStatus::TextChanged: return tr("Text changed");
        case LineStatus::SpeechChanged: return tr("Speech out of date");
        case LineStatus::Ready: return tr("Ready");
        case LineStatus::Exported: return tr("Exported");
        case LineStatus::Changed: return tr("Changed since export");
        case LineStatus::Failed: return tr("Failed");
        }
    }
    return QVariant();
}

QVariant LineListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return QVariant();
    if (orientation == Qt::Vertical)
        return section + 1;
    switch (section) {
    case FileName: return tr("File Name");
    case Text: return tr("Text");
    case Speaker: return tr("Speaker");
    case Species: return tr("Species");
    case TreatmentColumn: return tr("Treatment");
    case Folder: return tr("Folder");
    case Audio: return tr("Audio");
    case Status: return tr("Status");
    }
    return QVariant();
}

Qt::ItemFlags LineListModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags flags = QAbstractTableModel::flags(index);
    if (index.isValid() && index.column() <= Folder)
        flags |= Qt::ItemIsEditable;
    return flags;
}

bool LineListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!index.isValid() || role != Qt::EditRole)
        return false;
    Line& line = m_project->lines[size_t(index.row())];
    const QString text = value.toString();

    switch (index.column()) {
    case FileName: {
        const QString name = Project::withoutAudioExtension(text);
        if (name == line.fileName || !Project::fileNameProblem(name).isEmpty())
            return false;
        line.fileName = name;
        break;
    }
    case Text:
        if (text == line.text)
            return false;
        line.text = text;
        break;
    case Speaker:
        if (text == line.speaker)
            return false;
        line.speaker = text;
        break;
    case Species:
        if (text == line.species)
            return false;
        line.species = text;
        break;
    case TreatmentColumn: {
        const Treatment treatment = text == treatmentName(Treatment::Standard) ? Treatment::Standard : Treatment::Radio;
        if (treatment == line.treatment)
            return false;
        line.treatment = treatment;
        break;
    }
    case Folder:
        if (text == line.folder || (!text.isEmpty() && !Project::voiceFolders().contains(text)))
            return false;
        line.folder = text;
        break;
    default:
        return false;
    }
    lineEdited(index.row());
    return true;
}

QString LineListModel::treatmentName(Treatment treatment)
{
    return treatment == Treatment::Radio ? tr("Radio") : tr("Standard");
}

void LineListModel::lineEdited(int row)
{
    m_project->lines[size_t(row)].error.clear();
    updateRow(row);
    emit edited();
}

void LineListModel::updateRow(int row)
{
    m_status[size_t(row)] = m_project->status(m_project->lines[size_t(row)]);
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
}
