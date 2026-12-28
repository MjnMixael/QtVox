#pragma once

#include <QDialog>

#include "Project/Project.h"

namespace Ui { class ProjectSettingsDialog; }

class ProjectSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ProjectSettingsDialog(const ExportSettings& settings, QWidget* parent = nullptr);
    ~ProjectSettingsDialog() override;

    ExportSettings settings() const;

private:
    void browse();

    Ui::ProjectSettingsDialog* ui;
};
