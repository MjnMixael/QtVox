#pragma once

#include <QAbstractTableModel>
#include <QList>
#include <QStringList>

#include <vector>

#include "Project/LineExport.h"
#include "Project/Project.h"

// The project's lines as a table. All edits to lines go through here.
class LineListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { FileName, Text, Species, TreatmentColumn, Audio, Status, ColumnCount };

    // The choices for a combo box editor, as a QStringList
    static constexpr int ChoicesRole = Qt::UserRole;

    explicit LineListModel(QObject* parent = nullptr);

    // The project must outlive the model. Call again after replacing its contents.
    void setProject(Project* project);

    void addLines(std::vector<Line> lines);
    void removeRows(QList<int> rows);
    void setTreatment(const QList<int>& rows, Treatment treatment);
    void setAudio(int row, const QString& path);
    void applyResult(const ExportResult& result);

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
