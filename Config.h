#ifndef CONFIG_H
#define CONFIG_H

#include <string>

class Config {
public:
    // Static configuration variables
    static const std::string BASE_URL;
    static const std::string TESTNET_BASE_URL;
    static bool USE_TESTNET;
    static double MAX_POSITION_SIZE;
    static double RISK_PER_TRADE;
    static double STOP_LOSS_PERCENT;
    static double TAKE_PROFIT_PERCENT;
    static int MAX_OPEN_ORDERS;
    static double MAX_DRAWDOWN_PERCENT;

    // Trading symbols
    static const char* TRADING_SYMBOLS[];
    static int NUM_TRADING_SYMBOLS;

    // WebSocket URLs
    static const std::string WS_PUBLIC_URL;
    static const std::string WS_PRIVATE_URL;
    static const std::string WS_TESTNET_PUBLIC_URL;
    static const std::string WS_TESTNET_PRIVATE_URL;

    // API endpoints
    static const std::string ENDPOINT_TICKERS;
    static const std::string ENDPOINT_ORDERBOOK;
    static const std::string ENDPOINT_KLINE;
    static const std::string ENDPOINT_BALANCE;
    static const std::string ENDPOINT_POSITIONS;
    static const std::string ENDPOINT_ORDER_CREATE;
    static const std::string ENDPOINT_ORDER_CANCEL;

    // Initialization method
    static void init();

    // Validation methods
    static bool validateSettings();
    static std::string getBaseUrl();
    static std::string getWsPublicUrl();
    static std::string getWsPrivateUrl();

    // Risk management settings
    static double getMaxRiskPerTrade();
    static double getMaxDailyLoss();
    static int getMaxLeverage();
};

#endif // CONFIG_H