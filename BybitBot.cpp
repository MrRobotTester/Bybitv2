#include "BybitBot.h"
#include "Bybit.cpp"
#include <thread>
#include <chrono>
#include <iostream>

BybitBot::BybitBot(const std::string& key, const std::string& secret)
    : api_key(key), api_secret(secret), running(false)
{
    // Čia galima būtų paleisti išankstinę validaciją, bet kol kas nieko nereikia
}

BybitBot::~BybitBot() {
    stop();
}

void BybitBot::start() {
    if (running) return;
    running = true;

    std::cout << "🚀 Starting integrated Bybit bot..." << std::endl;

    trading_thread = std::thread(&BybitBot::runTradingLoop, this);
}

void BybitBot::stop() {
    if (!running) return;
    running = false;

    if (trading_thread.joinable()) {
        trading_thread.join();
    }

    std::cout << "🧹 Stopping bot..." << std::endl;
}

void BybitBot::runTradingLoop() {
    // Naudojame dabar saugomus narius:
    SecurityManager security(api_key, api_secret);
    HttpClient http_client(security);
    MarketDataManager market_data(http_client);
    PortfolioManager portfolio(http_client, security);
    OrderManager order_manager(http_client, security);
    RiskManager risk_manager(portfolio, order_manager);
    EnhancedScalpingStrategy strategy(market_data, portfolio, order_manager, risk_manager, http_client);

    std::vector<std::string> symbols = { "BTCUSDT", "ETHUSDT", "SOLUSDT" };
    std::cout << "📈 Trading loop started for " << symbols.size() << " symbols" << std::endl;

    while (running) {
        try {
            portfolio.updateBalance();
            portfolio.updatePositions();

            for (const auto& symbol : symbols) {
                if (!running) break;
                strategy.analyzeAndTrade(symbol);
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }

            static time_t last_status = 0;
            time_t now = time(nullptr);
            if (now - last_status >= 30) {
                std::cout << "🤖 Bot is running... Active orders: "
                    << order_manager.getActiveOrderCount()
                    << ", Balance: " << portfolio.getTotalBalance() << std::endl;
                last_status = now;
            }

            std::this_thread::sleep_for(std::chrono::seconds(2));

        }
        catch (const std::exception& e) {
            std::cerr << "❌ Error in trading loop: " << e.what() << std::endl;
            std::this_thread::sleep_for(std::chrono::seconds(5));
        }
    }
}

void BybitBot::printReport() {
    std::cout << "📊 Bot report generated (placeholder)." << std::endl;
}
