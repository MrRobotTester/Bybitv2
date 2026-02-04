#include "Config.h"
#include <stdexcept>

// Static member definitions
const std::string Config::BASE_URL = "https://api.bybit.com";
const std::string Config::TESTNET_BASE_URL = "https://api-demo.bybit.com";

bool Config::USE_TESTNET = true;
double Config::MAX_POSITION_SIZE = 100.0;
double Config::RISK_PER_TRADE = 0.02; // 2%
double Config::STOP_LOSS_PERCENT = 0.3;
double Config::TAKE_PROFIT_PERCENT = 1;
int Config::MAX_OPEN_ORDERS = 3;
double Config::MAX_DRAWDOWN_PERCENT = 5.0;

// Trading symbols
const char* Config::TRADING_SYMBOLS[] = {
    "BTCUSDT", "ETHUSDT", "ADAUSDT", "DOTUSDT", "LINKUSDT", "SOLUSDT"
};
int Config::NUM_TRADING_SYMBOLS = 6;

// WebSocket URLs
const std::string Config::WS_PUBLIC_URL = "wss://stream.bybit.com/v5/public/linear";
const std::string Config::WS_PRIVATE_URL = "wss://stream.bybit.com/v5/private";
const std::string Config::WS_TESTNET_PUBLIC_URL = "wss://stream-testnet.bybit.com/v5/public/linear";
const std::string Config::WS_TESTNET_PRIVATE_URL = "wss://stream-testnet.bybit.com/v5/private";

// API endpoints
const std::string Config::ENDPOINT_TICKERS = "/v5/market/tickers";
const std::string Config::ENDPOINT_ORDERBOOK = "/v5/market/orderbook";
const std::string Config::ENDPOINT_KLINE = "/v5/market/kline";
const std::string Config::ENDPOINT_BALANCE = "/v5/account/wallet-balance";
const std::string Config::ENDPOINT_POSITIONS = "/v5/position/list";
const std::string Config::ENDPOINT_ORDER_CREATE = "/v5/order/create";
const std::string Config::ENDPOINT_ORDER_CANCEL = "/v5/order/cancel";

void Config::init() {
    // Validate initial settings
    if (!validateSettings()) {
        throw std::runtime_error("Invalid configuration settings");
    }
}

bool Config::validateSettings() {
    if (RISK_PER_TRADE <= 0 || RISK_PER_TRADE > 0.1) { // Max 10% risk per trade
        return false;
    }
    if (STOP_LOSS_PERCENT <= 0 || STOP_LOSS_PERCENT > 50) {
        return false;
    }
    if (TAKE_PROFIT_PERCENT <= 0 || TAKE_PROFIT_PERCENT > 100) {
        return false;
    }
    if (MAX_POSITION_SIZE <= 0) {
        return false;
    }
    if (MAX_OPEN_ORDERS <= 0 || MAX_OPEN_ORDERS > 20) {
        return false;
    }
    if (MAX_DRAWDOWN_PERCENT <= 0 || MAX_DRAWDOWN_PERCENT > 100) {
        return false;
    }
    return true;
}

std::string Config::getBaseUrl() {
    return USE_TESTNET ? TESTNET_BASE_URL : BASE_URL;
}

std::string Config::getWsPublicUrl() {
    return USE_TESTNET ? WS_TESTNET_PUBLIC_URL : WS_PUBLIC_URL;
}

std::string Config::getWsPrivateUrl() {
    return USE_TESTNET ? WS_TESTNET_PRIVATE_URL : WS_PRIVATE_URL;
}

double Config::getMaxRiskPerTrade() {
    return RISK_PER_TRADE;
}

double Config::getMaxDailyLoss() {
    return 0.1; // 10% max daily loss
}

int Config::getMaxLeverage() {
    return 10; // Maximum leverage
}