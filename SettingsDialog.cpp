#include "SettingsDialog.h"
#include "Config.h"
SettingsDialog::SettingsDialog(QWidget* parent) : QDialog(parent)
{
    setupUI();
    loadCurrentSettings();
}

void SettingsDialog::setupUI()
{
    setWindowTitle("Trading Bot Settings");
    setMinimumWidth(400);

    QFormLayout* layout = new QFormLayout(this);

    // API Settings
    apiKeyEdit = new QLineEdit();
    apiSecretEdit = new QLineEdit();
    apiSecretEdit->setEchoMode(QLineEdit::Password);
    testnetCheckbox = new QCheckBox("Use Testnet");

    layout->addRow("API Key:", apiKeyEdit);
    layout->addRow("API Secret:", apiSecretEdit);
    layout->addRow("", testnetCheckbox);

    layout->addItem(new QSpacerItem(10, 20));

    // Trading Settings
    riskPerTradeSpin = new QDoubleSpinBox();
    riskPerTradeSpin->setRange(0.1, 10.0);
    riskPerTradeSpin->setSuffix("%");
    riskPerTradeSpin->setSingleStep(0.1);

    stopLossSpin = new QDoubleSpinBox();
    stopLossSpin->setRange(0.1, 10.0);
    stopLossSpin->setSuffix("%");
    stopLossSpin->setSingleStep(0.1);

    takeProfitSpin = new QDoubleSpinBox();
    takeProfitSpin->setRange(0.1, 20.0);
    takeProfitSpin->setSuffix("%");
    takeProfitSpin->setSingleStep(0.1);

    maxPositionSizeSpin = new QDoubleSpinBox();
    maxPositionSizeSpin->setRange(10, 10000);
    maxPositionSizeSpin->setSuffix(" USDT");

    maxOpenOrdersSpin = new QSpinBox();
    maxOpenOrdersSpin->setRange(1, 20);

    maxDrawdownSpin = new QDoubleSpinBox();
    maxDrawdownSpin->setRange(1, 50);
    maxDrawdownSpin->setSuffix("%");

    layout->addRow("Risk per Trade:", riskPerTradeSpin);
    layout->addRow("Stop Loss:", stopLossSpin);
    layout->addRow("Take Profit:", takeProfitSpin);
    layout->addRow("Max Position Size:", maxPositionSizeSpin);
    layout->addRow("Max Open Orders:", maxOpenOrdersSpin);
    layout->addRow("Max Drawdown:", maxDrawdownSpin);

    // Buttons
    buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addRow(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &SettingsDialog::saveSettings);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
}

void SettingsDialog::loadCurrentSettings()
{
    // Load current config values
    riskPerTradeSpin->setValue(Config::RISK_PER_TRADE * 100);
    stopLossSpin->setValue(Config::STOP_LOSS_PERCENT);
    takeProfitSpin->setValue(Config::TAKE_PROFIT_PERCENT);
    maxPositionSizeSpin->setValue(Config::MAX_POSITION_SIZE);
    maxOpenOrdersSpin->setValue(Config::MAX_OPEN_ORDERS);
    maxDrawdownSpin->setValue(Config::MAX_DRAWDOWN_PERCENT);
    testnetCheckbox->setChecked(Config::USE_TESTNET);
}

void SettingsDialog::saveSettings()
{
    // Save to config
    Config::RISK_PER_TRADE = riskPerTradeSpin->value() / 100.0;
    Config::STOP_LOSS_PERCENT = stopLossSpin->value();
    Config::TAKE_PROFIT_PERCENT = takeProfitSpin->value();
    Config::MAX_POSITION_SIZE = maxPositionSizeSpin->value();
    Config::MAX_OPEN_ORDERS = maxOpenOrdersSpin->value();
    Config::MAX_DRAWDOWN_PERCENT = maxDrawdownSpin->value();
    Config::USE_TESTNET = testnetCheckbox->isChecked();
}