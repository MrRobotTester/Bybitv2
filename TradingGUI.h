#ifndef TRADINGGUI_H
#define TRADINGGUI_H

#include <QMainWindow>
#include <QSplitter>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTimer>
#include <QStatusBar>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include "LogDisplay.h"
#include "TradesTable.h"
#include "StatsPanel.h"
#include "PriceChart.h"
#include "SettingsDialog.h"

class ScalpingBot;

class TradingGUI : public QMainWindow
{
    Q_OBJECT

public:
    TradingGUI(QWidget* parent = nullptr);
    ~TradingGUI();

    void setBot(ScalpingBot* bot);
    void addLog(const QString& message, const QString& level = "INFO");
    void addTrade(const TradeRecord& trade);
    void updateStats(double balance, double available, int positions, int orders, double drawdown);

public slots:
    void onStartClicked();
    void onStopClicked();
    void onSettingsClicked();
    void updateRealtimeData();

private:
    void setupUI();
    void setupConnections();

    // Central widgets
    QSplitter* mainSplitter;
    QTabWidget* leftTabWidget;
    QTabWidget* rightTabWidget;

    // Components
    LogDisplay* logDisplay;
    TradesTable* tradesTable;
    StatsPanel* statsPanel;
    PriceChart* priceChart;

    // Control buttons
    QPushButton* startButton;
    QPushButton* stopButton;
    QPushButton* settingsButton;

    // Status bar
    QLabel* statusLabel;
    QLabel* connectionLabel;

    // Bot reference
    ScalpingBot* tradingBot;

    // Update timer
    QTimer* updateTimer;
};

#endif // TRADINGGUI_H