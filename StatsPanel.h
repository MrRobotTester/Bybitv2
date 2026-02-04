#ifndef STATSPANEL_H
#define STATSPANEL_H

#include <QWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>

class StatsPanel : public QWidget
{
    Q_OBJECT

public:
    explicit StatsPanel(QWidget* parent = nullptr);
    void updateStats(double balance, double available, int positions, int orders, double drawdown);

private:
    void setupUI();

    // Labels
    QLabel* totalBalanceLabel;
    QLabel* availableBalanceLabel;
    QLabel* openPositionsLabel;
    QLabel* activeOrdersLabel;
    QLabel* maxDrawdownLabel;
    QLabel* dailyPnLLabel;
    QLabel* winRateLabel;
    QLabel* totalTradesLabel;
};

#endif // STATSPANEL_H