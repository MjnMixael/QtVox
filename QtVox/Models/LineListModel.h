#pragma once

#include <QAbstractTableModel>
#include <QHash>
#include <QList>
#include <QStringList>

#include <vector>

#include "Project/LineExport.h"
#include "Project/Project.h"
#include "Script/ScriptImport.h"
#include "Speech/LineSpeech.h"

// The project's lines as a table. All edits to lines go through here.
class LineListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { FileName, Text, Speaker, Species, TreatmentColumn, Folder, Audio, Status, ColumnCount };

    // The choices for a combo box editor, as a QStringList
    static constexpr int ChoicesRole = Qt::UserRole;

    explicit LineListModel(QObject* parent = nullptr);

    // The project must outlive the model. Call again after replacing its contents.
    void setProject(Project* project);

    void addLines(std::vector<Line> lines);
    void removeRows(QList<int> rows);
    void setTreatment(const QList<int>& rows, Treatment treatment);
    void setFolder(const QList<int>& rows, const QString& folder);
    // The key is for generated speech; see Line::speechKey
    void setAudio(int row, const QString& path, const QString& speechKey = QString());
    // The same audio in another place
    void moveAudio(const QHash<QString, QString>& paths);
    void setSpeech(int row, const QString& spokenText, const std::optional<VoiceSettings>& voice);
    void applySpeech(const SpeechResult& result);
    // The audio is right for the current text after all
    void acceptAudio(const QList<int>& rows);
    // Adds and updates the included rows. Existing lines keep everything but their text.
    void importRows(const QList<ImportRow>& rows);
    void applyResult(const ExportResult& result);

    // Old names to new ones
    void renameSpecies(const QHash<QString, QString>& names);

    // -1 if the line is gone
    int rowOf(quint64 lineId) const;
    // Replaces the alien track
    void setTrack(quint64 lineId, const std::vector<SnippetPlacement>& snippets, double voiceStart, bool edited);

    // Looks at the files again; call when they or the export settings may have changed
    void refreshStatus();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;

    static QString treatmentName(Treatment treatment);

signals:
    // The project has something new to save
    void edited();

private:
    // Clears a stale failure, updates the row, and reports the edit
    void lineEdited(int row);
    void updateRow(int row);

    Project* m_project = nullptr;
    std::vector<LineStatus> m_status;   // Cached: working it out touches the disk
};
