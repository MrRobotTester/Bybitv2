#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QFormLayout>
#include <QDialogButtonBox>

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget* parent = nullptr);

private:
    void setupUI();
    void loadCurrentSettings();
    void saveSettings();

    // API Settings
    QLineEdit* apiKeyEdit;
    QLineEdit* apiSecretEdit;
    QCheckBox* testnetCheckbox;

    // Trading Settings
    QDoubleSpinBox* riskPerTradeSpin;
    QDoubleSpinBox* stopLossSpin;
    QDoubleSpinBox* takeProfitSpin;
    QDoubleSpinBox* maxPositionSizeSpin;
    QSpinBox* maxOpenOrdersSpin;
    QDoubleSpinBox* maxDrawdownSpin;

    QDialogButtonBox* buttonBox;
};

#endif // SETTINGSDIALOG_H