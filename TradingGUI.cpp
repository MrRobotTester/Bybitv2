#include "TradingGUI.h"
#include "ScalpingBot.h"

TradingGUI::TradingGUI(QWidget* parent)
    : QMainWindow(parent), tradingBot(nullptr)
{
    setupUI();
    setupConnections();

    // Setup update timer (every 2 seconds)
    updateTimer = new QTimer(this);
    connect(updateTimer, &QTimer::timeout, this, &TradingGUI::updateRealtimeData);
    updateTimer->start(2000);
}

TradingGUI::~TradingGUI()
{
    if (updateTimer->isActive()) {
        updateTimer->stop();
    }
}

void TradingGUI::setupUI()
{
    setWindowTitle("Bybit Scalping Bot GUI");
    setMinimumSize(1400, 900);

    // Create central widget and main layout
    QWidget* centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    mainSplitter = new QSplitter(Qt::Horizontal, centralWidget);

    // Left side - Logs and Trades
    leftTabWidget = new QTabWidget(mainSplitter);

    logDisplay = new LogDisplay();
    tradesTable = new TradesTable();

    leftTabWidget->addTab(logDisplay, "Logs");
    leftTabWidget->addTab(tradesTable, "Trades");

    // Right side - Stats and Charts
    rightTabWidget = new QTabWidget(mainSplitter);

    statsPanel = new StatsPanel();
    priceChart = new PriceChart();

    rightTabWidget->addTab(statsPanel, "Statistics");
    rightTabWidget->addTab(priceChart, "Price Chart");

    // Add to main splitter
    mainSplitter->addWidget(leftTabWidget);
    mainSplitter->addWidget(rightTabWidget);
    mainSplitter->setStretchFactor(0, 2);
    mainSplitter->setStretchFactor(1, 1);

    // Main layout
    QVBoxLayout* mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->addWidget(mainSplitter);

    // Create control buttons
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    startButton = new QPushButton("Start Bot");
    stopButton = new QPushButton("Stop Bot");
    settingsButton = new QPushButton("Settings");

    stopButton->setEnabled(false);

    buttonLayout->addWidget(startButton);
    buttonLayout->addWidget(stopButton);
    buttonLayout->addWidget(settingsButton);
    buttonLayout->addStretch();

    mainLayout->addLayout(buttonLayout);

    // Setup status bar
    statusLabel = new QLabel("Ready to start");
    connectionLabel = new QLabel("Disconnected");

    statusBar()->addWidget(statusLabel);
    statusBar()->addPermanentWidget(connectionLabel);

    // Add initial log
    addLog("Trading GUI initialized", "INFO");
}

void TradingGUI::setupConnections()
{
    connect(startButton, &QPushButton::clicked, this, &TradingGUI::onStartClicked);
    connect(stopButton, &QPushButton::clicked, this, &TradingGUI::onStopClicked);
    connect(settingsButton, &QPushButton::clicked, this, &TradingGUI::onSettingsClicked);
}

void TradingGUI::setBot(ScalpingBot* bot)
{
    tradingBot = bot;
    addLog("Trading bot connected to GUI", "INFO");
}

void TradingGUI::addLog(const QString& message, const QString& level)
{
    logDisplay->addLog(message, level);
}

void TradingGUI::addTrade(const TradeRecord& trade)
{
    tradesTable->addTrade(trade);

    // Update chart if needed
    if (trade.status == "WIN" || trade.status == "LOSS") {
        priceChart->addTradeMarker(trade);
    }
}

void TradingGUI::updateStats(double balance, double available, int positions, int orders, double drawdown)
{
    statsPanel->updateStats(balance, available, positions, orders, drawdown);
}

void TradingGUI::onStartClicked()
{
    if (!tradingBot) {
        addLog("ERROR: No trading bot connected!", "ERROR");
        return;
    }

    try {
        tradingBot->start();
        startButton->setEnabled(false);
        stopButton->setEnabled(true);
        statusLabel->setText("Bot running");
        connectionLabel->setText("Connected");
        addLog("Trading bot started successfully", "SUCCESS");
    }
    catch (const std::exception& e) {
        addLog(QString("Failed to start bot: %1").arg(e.what()), "ERROR");
    }
}

void TradingGUI::onStopClicked()
{
    if (!tradingBot) {
        addLog("ERROR: No trading bot connected!", "ERROR");
        return;
    }

    try {
        tradingBot->stop();
        startButton->setEnabled(true);
        stopButton->setEnabled(false);
        statusLabel->setText("Bot stopped");
        connectionLabel->setText("Disconnected");
        addLog("Trading bot stopped", "INFO");
    }
    catch (const std::exception& e) {
        addLog(QString("Failed to stop bot: %1").arg(e.what()), "ERROR");
    }
}

void TradingGUI::onSettingsClicked()
{
    SettingsDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted) {
        // Apply settings to bot
        addLog("Settings updated", "INFO");
    }
}

void TradingGUI::updateRealtimeData()
{
    if (tradingBot) {

    }
}