#pragma once

#include <QWidget>

#include "Audio/Preset.h"

class QComboBox;
namespace Ui { class StageEditor; }

// The settings of one preset stage
class StageEditor : public QWidget
{
    Q_OBJECT

public:
    explicit StageEditor(QWidget* parent = nullptr);
    ~StageEditor() override;

    void setStage(const Stage& stage);
    void clear();
    Stage stage() const { return m_stage; }

    // One of each kind, with starting settings, in the order of the variant
    static QList<Stage> newStages();
    static QString stageName(const Stage& stage);

signals:
    void edited();

private:
    void read();
    void addBand(const EqBand& band);
    void addPoint(const CurvePoint& point);
    void showClip(QComboBox* combo, const QString& path);
    void browseClip(QComboBox* combo);

    Ui::StageEditor* ui;
    Stage m_stage;
    bool m_loading = false;
};
