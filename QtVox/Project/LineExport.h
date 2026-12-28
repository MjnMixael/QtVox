#pragma once

#include <QList>
#include <QString>

#include "Project/Project.h"

// Everything needed to export one line, so it can run on another thread
struct ExportJob {
    Line line;
    QString outputPath;
    ExportSettings settings;
    PlacementSettings placement;
};

struct ExportResult {
    enum class Outcome { Done, Failed, Cancelled };

    quint64 lineId = 0;
    Outcome outcome = Outcome::Cancelled;
    QString key;
    QString error;

    // Set when the line's alien track was empty and got filled
    bool filled = false;
    std::vector<SnippetPlacement> snippets;
    double voiceStart = 0.0;
};

namespace LineExport {

// What to do with lines whose output file exists
enum class Existing { Replace, ReplaceChanged, Skip };

struct Plan {
    QList<ExportJob> jobs;
    QList<ExportResult> failures;   // Lines that cannot be tried, with the reason
    int skipped = 0;
};

// Rows with an existing output file, to know whether to ask
int countExisting(const Project& project, const QList<int>& rows);

Plan plan(const Project& project, const QList<int>& rows, Existing existing);

ExportResult run(const ExportJob& job);

} // namespace LineExport
