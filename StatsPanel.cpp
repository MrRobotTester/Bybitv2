#include "StatsPanel.h"
#include <QFont>

StatsPanel::StatsPanel(QWidget* parent) : QWidget(parent)
{
    setupUI();
}

void StatsPanel::setupUI()
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);

    // Account stats group
    QGroupBox* accountGroup = new QGroupBox("Account Statistics");
    QGridLayout* accountLayout = new QGridLayout(accountGroup);

    accountLayout->addWidget(new QLabel("Total Balance:"), 0, 0);
    totalBalanceLabel = new QLabel("0.00 USDT");
    accountLayout->addWidget(totalBalanceLabel, 0, 1);

    accountLayout->addWidget(new QLabel("Available Balance:"), 1, 0);
    availableBalanceLabel = new QLabel("0.00 USDT");
    accountLayout->addWidget(availableBalanceLabel, 1, 1);

    accountLayout->addWidget(new QLabel("Open Positions:"), 2, 0);
    openPositionsLabel = new QLabel("0");
    accountLayout->addWidget(openPositionsLabel, 2, 1);

    accountLayout->addWidget(new QLabel("Active Orders:"), 3, 0);
    activeOrdersLabel = new QLabel("0");
    accountLayout->addWidget(activeOrdersLabel, 3, 1);

    accountLayout->addWidget(new QLabel("Max Drawdown:"), 4, 0);
    maxDrawdownLabel = new QLabel("0.00%");
    accountLayout->addWidget(maxDrawdownLabel, 4, 1);

    // Trading stats group
    QGroupBox* tradingGroup = new QGroupBox("Trading Statistics");
    QGridLayout* tradingLayout = new QGridLayout(tradingGroup);

    tradingLayout->addWidget(new QLabel("Daily PnL:"), 0, 0);
    dailyPnLLabel = new QLabel("0.00 USDT");
    dailyPnLLabel->setStyleSheet("color: #CCCCCC;");
    tradingLayout->addWidget(dailyPnLLabel, 0, 1);

    tradingLayout->addWidget(new QLabel("Win Rate:"), 1, 0);
    winRateLabel = new QLabel("0.00%");
    winRateLabel->setStyleSheet("color: #CCCCCC;");
    tradingLayout->addWidget(winRateLabel, 1, 1);

    tradingLayout->addWidget(new QLabel("Total Trades:"), 2, 0);
    totalTradesLabel = new QLabel("0");
    totalTradesLabel->setStyleSheet("color: #CCCCCC;");
    tradingLayout->addWidget(totalTradesLabel, 2, 1);

    mainLayout->addWidget(accountGroup);
    mainLayout->addWidget(tradingGroup);
    mainLayout->addStretch();
}

void StatsPanel::updateStats(double balance, double available, int positions, int orders, double drawdown)
{
    totalBalanceLabel->setText(QString("%1 USDT").arg(balance, 0, 'f', 2));
    availableBalanceLabel->setText(QString("%1 USDT").arg(available, 0, 'f', 2));
    openPositionsLabel->setText(QString::number(positions));
    activeOrdersLabel->setText(QString::number(orders));
    maxDrawdownLabel->setText(QString("%1%").arg(drawdown, 0, 'f', 2));

    // Update colors based on values
    if (drawdown > 5.0) {
        maxDrawdownLabel->setStyleSheet("color: #FF4444; font-weight: bold;");
    }
    else {
        maxDrawdownLabel->setStyleSheet("color: #CCCCCC;");
    }
}