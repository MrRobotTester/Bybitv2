#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <map>
#include <curl/curl.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include <nlohmann/json.hpp>
#include <iomanip>
#include <sstream>
#include <queue>
#include <algorithm>
#include <random>
#include <cmath>
#include <fstream>
#include <cstddef>
#include <ctime>
#include <memory>
#include <csignal>
#include "WsClient.hpp"
#include <condition_variable>
#include "Config.h"
using json = nlohmann::json;
using namespace std;
using std::queue;

// ============================ DĖL APRIBOJIMŲ VALDYMAS ============================
class RateLimiter {
private:
    mutex mtx;
    int max_requests;
    int time_window_ms;
    queue<chrono::steady_clock::time_point> requests;

public:
    RateLimiter(int max_req, int window_ms) : max_requests(max_req), time_window_ms(window_ms) {}

    void acquire() {
        unique_lock<mutex> lock(mtx);
        auto now = chrono::steady_clock::now();

        // Išvalyti senus užklausų įrašus
        while (!requests.empty() &&
            chrono::duration_cast<chrono::milliseconds>(now - requests.front()).count() > time_window_ms) {
            requests.pop();
        }

        // Patikrinti ar neviršytas limitas - pakeisti į size_t palyginimą
        if (requests.size() >= static_cast<size_t>(max_requests)) {
            auto oldest = requests.front();
            auto sleep_time = chrono::milliseconds(time_window_ms) -
                chrono::duration_cast<chrono::milliseconds>(now - oldest);
            this_thread::sleep_for(sleep_time);
            requests.pop();
        }

        requests.push(chrono::steady_clock::now());
    }
};

// Globalus Bybit API limitų valdiklis
RateLimiter bybit_limiter(50, 1000); // 50 užklausų per sekundę

// ============================ SAUGUMAS IR ŠIFRAVIMAS ============================
class SecurityManager {
private:
    string api_key;
    string api_secret;
    mutex key_mutex;

public:
    SecurityManager(const string& key, const string& secret) : api_key(key), api_secret(secret) {}

    void updateCredentials(const string& key, const string& secret) {
        lock_guard<mutex> lock(key_mutex);
        api_key = key;
        api_secret = secret;
    }

    string generateSignature(const string& body, const string& timestamp, const string& recv_window = "5000") {
        string pre_sign = timestamp + api_key + recv_window + body;

        unsigned char* digest = HMAC(EVP_sha256(),
            api_secret.c_str(), (int)api_secret.length(),
            reinterpret_cast<const unsigned char*>(pre_sign.c_str()), pre_sign.length(),
            nullptr, nullptr);

        stringstream ss;
        ss << hex << nouppercase;
        for (int i = 0; i < 32; ++i)
            ss << setw(2) << setfill('0') << (int)digest[i];

        return ss.str();
    }

    string getApiKey() {
        lock_guard<mutex> lock(key_mutex);
        return api_key;
    }
    string getApiSecret() {
        lock_guard<mutex> lock(key_mutex);
        return api_secret;
    }
};

// ============================ HTTP KLIENTAS ============================
class HttpClient {
private:
    string base_url;
    SecurityManager& security;

    static size_t WriteCallback(void* contents, size_t size, size_t nmemb, string* response) {
        size_t totalSize = size * nmemb;
        response->append((char*)contents, totalSize);
        return totalSize;
    }

public:
    HttpClient(SecurityManager& sec_mgr) : security(sec_mgr) {
        base_url = Config::getBaseUrl(); // Use the new method
    }

    json sendPublicRequest(const string& endpoint, const map<string, string>& params = {}) {
        bybit_limiter.acquire();

        string url = base_url + endpoint;
        if (!params.empty()) {
            url += "?";
            for (const auto& [key, value] : params) {
                url += key + "=" + value + "&";
            }
            url.pop_back(); // Pašalinti paskutinį &
        }

        CURL* curl = curl_easy_init();
        string response_string;

        if (curl) {
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_string);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

            CURLcode res = curl_easy_perform(curl);
            curl_easy_cleanup(curl);

            if (res != CURLE_OK) {
                throw runtime_error("HTTP klaida: " + string(curl_easy_strerror(res)));
            }
            if (response_string.empty()) {
                throw runtime_error("Bybit API grąžino tuščią atsakymą (" + endpoint + ")");
            }
            return json::parse(response_string);
        }
        throw runtime_error("Nepavyko inicijuoti CURL");
    }
    json sendPrivateRequest(const string& endpoint, const map<string, string>& params = {},
        const string& method = "GET") {
        bybit_limiter.acquire();

        string query_string;
        for (const auto& [key, value] : params) {
            query_string += key + "=" + value + "&";
        }
        if (!query_string.empty()) query_string.pop_back();

        auto timestamp = chrono::duration_cast<chrono::milliseconds>(
            chrono::system_clock::now().time_since_epoch()).count();

        string recv_window = "5000";
        string body;

        if (method == "GET") {
            body = "";
        }
        else if (method == "POST" && !params.empty()) {
            json post_data = params;
            body = post_data.dump();
        }
        else {
            body = "";
        }

        // ✅ FIX: sign query string for GET
        string payload_to_sign = (method == "GET") ? query_string : body;
        string signature = security.generateSignature(payload_to_sign, to_string(timestamp), recv_window);

        string url = base_url + endpoint;
        if (method == "GET" && !query_string.empty()) {
            url += "?" + query_string;
        }

        CURL* curl = curl_easy_init();
        string response_string;
        if (!curl) throw runtime_error("Nepavyko inicijuoti CURL");

        struct curl_slist* headers = NULL;
        headers = curl_slist_append(headers, ("X-BAPI-API-KEY: " + security.getApiKey()).c_str());
        headers = curl_slist_append(headers, ("X-BAPI-SIGN: " + signature).c_str());
        headers = curl_slist_append(headers, ("X-BAPI-TIMESTAMP: " + to_string(timestamp)).c_str());
        headers = curl_slist_append(headers, ("X-BAPI-RECV-WINDOW: " + recv_window).c_str());
        headers = curl_slist_append(headers, "Content-Type: application/json");

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_string);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

        if (method == "POST") {
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            if (!body.empty())
                curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        }

        CURLcode res = curl_easy_perform(curl);
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (res != CURLE_OK)
            throw runtime_error("HTTP klaida: " + string(curl_easy_strerror(res)));

        // ✅ Debug HTTP kodą ir tuščią body
        if (response_string.empty()) {
            string dbg = "Bybit API grąžino tuščią atsakymą (" + endpoint + ") HTTP_CODE: " + to_string(http_code);
            cerr << dbg << endl;
            throw runtime_error(dbg);
        }

        return json::parse(response_string);
    }
};

// ============================ RINKOS DUOMENYS ============================
struct MarketData {
    string symbol;
    double bid_price;
    double ask_price;
    double last_price;
    double volume_24h;
    double price_change_24h;
    double funding_rate;
    time_t timestamp;
};

// ============================ STRUCT APIBRĖŽIMAI ============================
struct Position {
    string symbol;
    double size;
    double entry_price;
    double leverage;
    string side; // "Buy" arba "Sell"
    double unrealized_pnl;
    double liquidation_price;
};

struct Order {
    string order_id;
    string symbol;
    string side; // "Buy" / "Sell"
    string order_type; // "Market" / "Limit"
    double price;
    double quantity;
    double filled_quantity;
    string status; // "New", "Filled", "Canceled", "Rejected"
    time_t created_time;
};
class MarketDataManager {
private:
    HttpClient& http_client;
    map<string, MarketData> market_data_cache;
    mutex cache_mutex;
    map<string, MarketData> realtime_data_cache;
    mutex realtime_mutex;

public:
    MarketDataManager(HttpClient& client) : http_client(client) {}
    //bool hasRealtimeData(const std::string& symbol) {
      //  std::lock_guard<std::mutex> lock(cache_mutex);
        //return market_data_cache.find(symbol) != market_data_cache.end();
    //}
    MarketData getMarketData(const string& symbol) {
        if (hasRealtimeData(symbol)) {
            std::lock_guard<std::mutex> lock(cache_mutex);
            return market_data_cache[symbol];
        }
        {
            lock_guard<mutex> lock(cache_mutex);
            auto it = market_data_cache.find(symbol);
            if (it != market_data_cache.end() &&
                time(nullptr) - it->second.timestamp < 1) { // 1 sekundės cache
                return it->second;
            }
        }

        try {
            auto response = http_client.sendPublicRequest("/v5/market/tickers", { {"category", "linear"}, {"symbol", symbol} });

            if (response["retCode"] == 0 && response["result"]["list"].size() > 0) {
                auto data = response["result"]["list"][0];
                MarketData md;
                md.symbol = symbol;
                md.bid_price = stod(string(data["bid1Price"]));
                md.ask_price = stod(string(data["ask1Price"]));
                md.last_price = stod(string(data["lastPrice"]));
                md.volume_24h = stod(string(data["volume24h"]));
                md.price_change_24h = stod(string(data["price24hPcnt"]));
                md.timestamp = time(nullptr);

                {
                    lock_guard<mutex> lock(cache_mutex);
                    market_data_cache[symbol] = md;
                }

                return md;
            }
        }
        catch (const exception& e) {
            cerr << "Klaida gaunant rinkos duomenis: " << e.what() << endl;
        }

        throw runtime_error("Nepavyko gauti rinkos duomenų simboliui: " + symbol);
    }

    double getFundingRate(const string& symbol) {
        try {
            auto response = http_client.sendPublicRequest("/v5/market/funding/history",
                { {"category", "linear"}, {"symbol", symbol}, {"limit", "1"} });

            if (response["retCode"] == 0 && response["result"]["list"].size() > 0) {
                return stod(string(response["result"]["list"][0]["fundingRate"]));
            }
        }
        catch (const exception& e) {
            cerr << "Klaida gaunant funding rate: " << e.what() << endl;
        }
        return 0.0;
    }
    void updateLivePrice(const string& symbol, double price, double volume = 0.0) {
        lock_guard<mutex> lock(realtime_mutex);
        if (realtime_data_cache.find(symbol) == realtime_data_cache.end()) {
            realtime_data_cache[symbol] = MarketData();
        }
        realtime_data_cache[symbol].symbol = symbol;
        realtime_data_cache[symbol].last_price = price;
        realtime_data_cache[symbol].volume_24h = volume;
        realtime_data_cache[symbol].timestamp = time(nullptr);
    }

    // PRIDĖTI IR ŠITĄ:
    bool hasRealtimeData(const string& symbol) {
        lock_guard<mutex> lock(realtime_mutex);
        return realtime_data_cache.find(symbol) != realtime_data_cache.end();
    }
};
// ============================ STATE MANAGER ============================

class StateManager {
private:
    string state_file;
    mutex state_mutex;

public:
    StateManager(const string& filename = "bot_state.json") : state_file(filename) {}

    struct BotState {
        double total_balance;
        double available_balance;
        map<string, Position> positions;
        vector<Order> active_orders;
        time_t last_save_time;
        double total_pnl;
        int total_trades;
    };

    void saveState(const BotState& state) {
        lock_guard<mutex> lock(state_mutex);

        try {
            json state_json;
            state_json["total_balance"] = state.total_balance;
            state_json["available_balance"] = state.available_balance;
            state_json["last_save_time"] = state.last_save_time;
            state_json["total_pnl"] = state.total_pnl;
            state_json["total_trades"] = state.total_trades;

            // Išsaugoti pozicijas
            json positions_json = json::object();
            for (const auto& [symbol, position] : state.positions) {
                json pos_json;
                pos_json["symbol"] = position.symbol;
                pos_json["size"] = position.size;
                pos_json["entry_price"] = position.entry_price;
                pos_json["leverage"] = position.leverage;
                pos_json["side"] = position.side;
                pos_json["unrealized_pnl"] = position.unrealized_pnl;
                pos_json["liquidation_price"] = position.liquidation_price;
                positions_json[symbol] = pos_json;
            }
            state_json["positions"] = positions_json;

            // Išsaugoti orderius
            json orders_json = json::array();
            for (const auto& order : state.active_orders) {
                json order_json;
                order_json["order_id"] = order.order_id;
                order_json["symbol"] = order.symbol;
                order_json["side"] = order.side;
                order_json["order_type"] = order.order_type;
                order_json["price"] = order.price;
                order_json["quantity"] = order.quantity;
                order_json["filled_quantity"] = order.filled_quantity;
                order_json["status"] = order.status;
                order_json["created_time"] = order.created_time;
                orders_json.push_back(order_json);
            }
            state_json["active_orders"] = orders_json;

            ofstream file(state_file);
            file << state_json.dump(4);
            file.close();

            cout << "State saved successfully at " << state.last_save_time << endl;

        }
        catch (const exception& e) {
            cerr << "Error saving state: " << e.what() << endl;
        }
    }

    BotState loadState() {
        lock_guard<mutex> lock(state_mutex);
        BotState state;

        try {
            ifstream file(state_file);
            if (!file.is_open()) {
                cout << "No previous state found, starting fresh" << endl;
                return state;
            }

            json state_json;
            file >> state_json;
            file.close();

            state.total_balance = state_json.value("total_balance", 0.0);
            state.available_balance = state_json.value("available_balance", 0.0);
            state.last_save_time = state_json.value("last_save_time", time(nullptr));
            state.total_pnl = state_json.value("total_pnl", 0.0);
            state.total_trades = state_json.value("total_trades", 0);

            // Load positions
            if (state_json.contains("positions")) {
                for (const auto& [symbol, pos_json] : state_json["positions"].items()) {
                    Position pos;
                    pos.symbol = pos_json["symbol"];
                    pos.size = pos_json["size"];
                    pos.entry_price = pos_json["entry_price"];
                    pos.leverage = pos_json["leverage"];
                    pos.side = pos_json["side"];
                    pos.unrealized_pnl = pos_json["unrealized_pnl"];
                    pos.liquidation_price = pos_json["liquidation_price"];
                    state.positions[symbol] = pos;
                }
            }

            cout << "State loaded successfully: " << state.positions.size()
                << " positions, " << state.total_balance << " balance" << endl;

        }
        catch (const exception& e) {
            cerr << "Error loading state: " << e.what() << endl;
        }

        return state;
    }

    bool stateExists() const {
        ifstream file(state_file);
        return file.good();
    }
};

// ============================ TECHNICAL ANALYSIS MANAGER ============================
class TechnicalAnalysisManager {
private:
    HttpClient& http_client;
    map<string, vector<double>> price_history_detailed;
    map<string, vector<double>> volume_history;
    mutex data_mutex;
    size_t max_history_size;

public:
    TechnicalAnalysisManager(HttpClient& client, int history_size = 500)
        : http_client(client), max_history_size(history_size) {
    }

    void loadHistoricalData(const string& symbol, int minutes_back = 60) {
        try {
            auto response = http_client.sendPublicRequest("/v5/market/kline",
                { {"category", "linear"}, {"symbol", symbol},
                  {"interval", "1"}, {"limit", to_string(minutes_back)} });

            if (response["retCode"] == 0) {
                lock_guard<mutex> lock(data_mutex);
                price_history_detailed[symbol].clear();
                volume_history[symbol].clear();

                for (const auto& candle : response["result"]["list"]) {
                    double close_price = stod(string(candle[4])); // close price
                    double volume = stod(string(candle[5])); // volume

                    price_history_detailed[symbol].push_back(close_price);
                    volume_history[symbol].push_back(volume);
                }

                // Išlaikyti max dydį
                if (price_history_detailed[symbol].size() > max_history_size) {
                    price_history_detailed[symbol].erase(
                        price_history_detailed[symbol].begin(),
                        price_history_detailed[symbol].end() - max_history_size
                    );
                }

                cout << "Loaded " << price_history_detailed[symbol].size()
                    << " historical candles for " << symbol << endl;
            }
        }
        catch (const exception& e) {
            cerr << "Error loading historical data: " << e.what() << endl;
        }
    }

    double calculateAccurateRSI(const string& symbol, int period = 14) {
        lock_guard<mutex> lock(data_mutex);
        auto& prices = price_history_detailed[symbol];

        if (prices.size() < period + 1) {
            return 50.0;
        }

        vector<double> gains, losses;
        for (size_t i = 1; i < prices.size(); i++) {
            double change = prices[i] - prices[i - 1];
            if (change > 0) {
                gains.push_back(change);
                losses.push_back(0.0);
            }
            else {
                gains.push_back(0.0);
                losses.push_back(abs(change));
            }
        }

        // SMA pirmiems period
        double avg_gain = 0.0, avg_loss = 0.0;
        for (int i = 0; i < period; i++) {
            avg_gain += gains[i];
            avg_loss += losses[i];
        }
        avg_gain /= period;
        avg_loss /= period;

        // Wilder's Smoothing likusiems
        for (size_t i = period; i < gains.size(); i++) {
            avg_gain = (avg_gain * (period - 1) + gains[i]) / period;
            avg_loss = (avg_loss * (period - 1) + losses[i]) / period;
        }

        if (avg_loss == 0.0) return 100.0;

        double rs = avg_gain / avg_loss;
        return 100.0 - (100.0 / (1.0 + rs));
    }

    double calculateAccurateEMA(const string& symbol, int period) {
        lock_guard<mutex> lock(data_mutex);
        auto& prices = price_history_detailed[symbol];

        if (prices.size() < period) {
            return prices.empty() ? 0.0 : prices.back();
        }

        double multiplier = 2.0 / (period + 1);
        double ema = prices[prices.size() - period]; // SMA pradžiai

        for (size_t i = prices.size() - period + 1; i < prices.size(); i++) {
            ema = (prices[i] * multiplier) + (ema * (1 - multiplier));
        }

        return ema;
    }

    void updateLivePrice(const string& symbol, double price, double volume = 0.0) {
        lock_guard<mutex> lock(data_mutex);
        price_history_detailed[symbol].push_back(price);
        if (volume > 0.0) {
            volume_history[symbol].push_back(volume);
        }

        // Išlaikyti max dydį
        if (price_history_detailed[symbol].size() > max_history_size) {
            price_history_detailed[symbol].erase(price_history_detailed[symbol].begin());
        }
        if (volume_history[symbol].size() > max_history_size) {
            volume_history[symbol].erase(volume_history[symbol].begin());
        }
    }
};

// ============================ PORFELIO VALDYMAS ============================

class PortfolioManager {
private:
    HttpClient& http_client;
    SecurityManager& security;
    map<string, Position> positions;
    mutex positions_mutex;
    map<string, json> symbol_info_cache;
    mutex symbol_info_mutex;
    double total_balance;
    double available_balance;
public:
    PortfolioManager(HttpClient& client, SecurityManager& sec_mgr)
        : http_client(client), security(sec_mgr), total_balance(0), available_balance(0) {
    }
    double calculateAdvancedPositionSize(const string& symbol, double price, double stop_loss_price) {
        try {
            json symbol_info = getSymbolInfo(symbol);
            if (symbol_info.empty()) {
                throw runtime_error("Failed to get symbol info");
            }

            if (price <= 0.0) {
                cerr << "Warning: Invalid price for " << symbol << endl;
                return 0.0;
            }

            double price_diff = abs(price - stop_loss_price);
            if (price_diff == 0.0) {
                cerr << "Warning: price_diff is zero for " << symbol << endl;
                return 0.0;
            }

            double risk_amount = total_balance * Config::RISK_PER_TRADE;
            double risk_per_unit = price_diff / price;
            double raw_position_size = risk_amount / risk_per_unit;

            // Gauti reikiamus parametrus
            // double tick_size = stod(string(symbol_info["priceFilter"]["tickSize"])); // PAŠALINTI NENAUDOJAMĄ
            double min_order_qty = stod(string(symbol_info["lotSizeFilter"]["minOrderQty"]));
            double qty_step = stod(string(symbol_info["lotSizeFilter"]["qtyStep"]));

            double leverage = 10.0;
            double leveraged_size = raw_position_size * leverage;
            double adjusted_size = round(leveraged_size / qty_step) * qty_step;

            adjusted_size = max(adjusted_size, min_order_qty);
            adjusted_size = min(adjusted_size, Config::MAX_POSITION_SIZE);

            if (adjusted_size * price > total_balance * 0.5) {
                adjusted_size = (total_balance * 0.5) / price;
                adjusted_size = round(adjusted_size / qty_step) * qty_step;
            }

            cout << "Position size calculation for " << symbol << ": "
                << "Raw: " << raw_position_size << " -> Adjusted: " << adjusted_size
                << " (Step: " << qty_step << ")"
                << " Risk: " << (risk_amount / total_balance * 100) << "%" << endl;

            return adjusted_size;
        }
        catch (const exception& e) {
            cerr << "Advanced position size calculation error: " << e.what() << endl;
            return calculatePositionSize(price, stop_loss_price);
        }
    }

    void updateBalance() {
        try {
            auto response = http_client.sendPrivateRequest("/v5/account/wallet-balance",
                { {"accountType", "UNIFIED"}, {"coin", "USDT"} });

            if (response.contains("retCode") && response["retCode"] == 0) {
                auto balance_list = response["result"]["list"];
                if (balance_list.size() > 0) {
                    double total_wallet = 0.0;
                    double total_avail = 0.0;

                    // --- totalWalletBalance ---
                    try {
                        if (balance_list[0].contains("totalWalletBalance") &&
                            !balance_list[0]["totalWalletBalance"].is_null()) {
                            auto val = balance_list[0]["totalWalletBalance"];
                            if (val.is_string()) {
                                string s = val.get<string>();
                                if (!s.empty() && s != "None")
                                    total_wallet = stod(s);
                            }
                            else if (val.is_number()) {
                                total_wallet = val.get<double>();
                            }
                        }
                    }
                    catch (const std::exception& e) {
                        cerr << "[WARN] totalWalletBalance parse failed: " << e.what() << endl;
                    }

                    // --- totalAvailableBalance ---
                    try {
                        if (balance_list[0].contains("totalAvailableBalance") &&
                            !balance_list[0]["totalAvailableBalance"].is_null()) {
                            auto val = balance_list[0]["totalAvailableBalance"];
                            if (val.is_string()) {
                                string s = val.get<string>();
                                if (!s.empty() && s != "None")
                                    total_avail = stod(s);
                                else {
                                    cerr << "[WARN] totalAvailableBalance empty/None, fallback to totalEquity" << endl;
                                    if (balance_list[0].contains("totalEquity"))
                                        total_avail = stod(balance_list[0]["totalEquity"].get<string>());
                                    else
                                        total_avail = total_wallet;
                                }
                            }
                            else if (val.is_number()) {
                                total_avail = val.get<double>();
                            }
                            else {
                                cerr << "[WARN] totalAvailableBalance invalid type, fallback to totalEquity" << endl;
                                if (balance_list[0].contains("totalEquity"))
                                    total_avail = stod(balance_list[0]["totalEquity"].get<string>());
                                else
                                    total_avail = total_wallet;
                            }
                        }
                        else {
                            cerr << "[WARN] totalAvailableBalance missing, fallback to totalEquity" << endl;
                            if (balance_list[0].contains("totalEquity"))
                                total_avail = stod(balance_list[0]["totalEquity"].get<string>());
                            else
                                total_avail = total_wallet;
                        }
                    }
                    catch (const std::exception& e) {
                        cerr << "[WARN] totalAvailableBalance parse failed (" << e.what()
                            << "), fallback to totalEquity" << endl;
                        if (balance_list[0].contains("totalEquity"))
                            total_avail = stod(balance_list[0]["totalEquity"].get<string>());
                        else
                            total_avail = total_wallet;
                    }

                    // --- Jei abu vis dar 0 – pabandom naudoti usdValue ---
                    if (total_wallet == 0.0 && total_avail == 0.0) {
                        for (const auto& item : balance_list) {
                            if (item.contains("usdValue") && !item["usdValue"].is_null()) {
                                try {
                                    double usd = stod(item["usdValue"].get<string>());
                                    total_wallet += usd;
                                    total_avail += usd;
                                }
                                catch (...) {}
                            }
                        }
                    }

                    total_balance = total_wallet;
                    available_balance = total_avail;

                    cout << "[DEBUG] Atnaujintas balansas: Total=" << total_balance
                        << " Available=" << available_balance << endl;
                }
                else {
                    cerr << "[WARN] Wallet balance: empty list from API" << endl;
                    total_balance = 0.0;
                    available_balance = 0.0;
                }
            }
            else {
                cerr << "Failed to get wallet balance: "
                    << (response.contains("retMsg") ? string(response["retMsg"]) : "no message") << endl;
            }
        }
        catch (const exception& e) {
            cerr << "Klaida atnaujinant balansą: " << e.what() << endl;
        }
    }


    void updatePositions() {
        try {
            // PRIDĖTI settleCoin parametrą
            auto response = http_client.sendPrivateRequest("/v5/position/list",
                { {"category", "linear"}, {"settleCoin", "USDT"} });

            lock_guard<mutex> lock(positions_mutex);
            positions.clear();

            if (response.contains("retCode") && response["retCode"] == 0) {
                for (const auto& pos_data : response["result"]["list"]) {
                    try {
                        string size_str = pos_data.value("size", "0");
                        if (size_str == "0" || size_str.empty()) continue;

                        Position pos;
                        pos.symbol = pos_data.value("symbol", "");
                        pos.size = stod(size_str);

                        string avg_price_str = pos_data.value("avgPrice", "0");
                        pos.entry_price = avg_price_str.empty() ? 0.0 : stod(avg_price_str);

                        string lev_str = pos_data.value("leverage", "1");
                        pos.leverage = lev_str.empty() ? 1.0 : stod(lev_str);

                        pos.side = pos_data.value("side", "None");

                        string pnl_str = pos_data.value("unrealisedPnl", "0");
                        pos.unrealized_pnl = pnl_str.empty() ? 0.0 : stod(pnl_str);

                        string liq_str = pos_data.value("liqPrice", "0");
                        pos.liquidation_price = liq_str.empty() ? 0.0 : stod(liq_str);

                        positions[pos.symbol] = pos;
                    }
                    catch (...) {
                        cerr << "[WARN] Skipping malformed position entry" << endl;
                    }
                }
            }
            else {
                cerr << "[WARN] position/list returned error: "
                    << (response.contains("retMsg") ? string(response["retMsg"]) : "no message") << endl;
            }
        }
        catch (const exception& e) {
            cerr << "Klaida atnaujinant pozicijas: " << e.what() << endl;
        }
    }

    double getTotalBalance() const { return total_balance; }
    double getAvailableBalance() const { return available_balance; }

    map<string, Position> getPositions() {
        lock_guard<mutex> lock(positions_mutex);
        return positions;
    }

    bool hasPosition(const string& symbol) {
        lock_guard<mutex> lock(positions_mutex);
        return positions.find(symbol) != positions.end() && positions[symbol].size > 0;
    }

    double calculatePositionSize(double price, double stop_loss_price) {
        double risk_amount = total_balance * Config::RISK_PER_TRADE;
        double price_diff = abs(price - stop_loss_price);
        double risk_per_unit = price_diff / price;

        double position_size = risk_amount / risk_per_unit;
        return min(position_size, Config::MAX_POSITION_SIZE);
    }
private:
    json getSymbolInfo(const string& symbol) {
        {
            lock_guard<mutex> lock(symbol_info_mutex);
            auto it = symbol_info_cache.find(symbol);
            if (it != symbol_info_cache.end()) {
                return it->second;
            }
        }

        try {
            auto response = http_client.sendPublicRequest("/v5/market/instruments-info",
                { {"category", "linear"}, {"symbol", symbol} });

            if (response["retCode"] == 0 && response["result"]["list"].size() > 0) {
                json symbol_info = response["result"]["list"][0];

                {
                    lock_guard<mutex> lock(symbol_info_mutex);
                    symbol_info_cache[symbol] = symbol_info;
                }

                return symbol_info;
            }
        }
        catch (const exception& e) {
            cerr << "Error getting symbol info: " << e.what() << endl;
        }

        return json();
    }
};

// ============================ ĮSAKYMŲ VALDYMAS ============================


class OrderManager {
private:
    HttpClient& http_client;
    SecurityManager& security;
    map<string, Order> active_orders;
    mutex orders_mutex;

public:
    OrderManager(HttpClient& client, SecurityManager& sec_mgr) : http_client(client), security(sec_mgr) {}
    string getOrderStatus(const string& symbol, const string& order_id) {
        try {
            auto response = http_client.sendPrivateRequest(
                "/v5/order/history",
                { {"category", "linear"}, {"orderId", order_id} });

            if (response.contains("retCode") && response["retCode"] == 0 &&
                response["result"].contains("list") &&
                response["result"]["list"].size() > 0) {

                return response["result"]["list"][0].value("orderStatus", "");
            }
        }
        catch (const exception& e) {
            cerr << "[getOrderStatus klaida] " << e.what() << endl;
        }
        return "Unknown";
    }

    void placeStopLossOrder(const string& symbol, const string& position_side,
        double quantity, double trigger_price) {
        try {
            // Nustatome tinkamą kryptį pagal pozicijos tipą
            string trigger_dir;
            string closing_side;

            if (position_side == "Buy") {
                // LONG pozicijos SL aktyvuojamas kai kaina krenta
                trigger_dir = "2";  // Falling
                closing_side = "Sell";
            }
            else {
                // SHORT pozicijos SL aktyvuojamas kai kaina kyla
                trigger_dir = "1";  // Rising
                closing_side = "Buy";
            }

            map<string, string> params = {
                {"category", "linear"},
                {"symbol", symbol},
                {"side", closing_side},
                {"orderType", "Market"},
                {"qty", to_string(quantity)},
                {"timeInForce", "GoodTillCancel"},
                {"triggerBy", "MarkPrice"},
                {"triggerPrice", to_string(trigger_price)},
                {"triggerDirection", trigger_dir},
                {"reduceOnly", "true"},
                {"orderFilter", "StopOrder"},
                {"stopOrderType", "StopLoss"}
            };

            auto response = http_client.sendPrivateRequest("/v5/order/create", params, "POST");
            if (response["retCode"] == 0)
                cout << "✅ StopLoss užsakymas pateiktas (" << symbol << ")" << endl;
            else
                cerr << "[SL klaida] " << response.dump(2) << endl;
        }
        catch (const exception& e) {
            cerr << "Klaida StopLoss pateikiant: " << e.what() << endl;
        }
    }


    void placeTakeProfitOrder(const string& symbol, const string& position_side,
        double quantity, double trigger_price) {
        try {
            string trigger_dir;
            string closing_side;

            if (position_side == "Buy") {
                // LONG TP aktyvuojamas kai kaina kyla
                trigger_dir = "1";  // Rising
                closing_side = "Sell";
            }
            else {
                // SHORT TP aktyvuojamas kai kaina krenta
                trigger_dir = "2";  // Falling
                closing_side = "Buy";
            }

            map<string, string> params = {
                {"category", "linear"},
                {"symbol", symbol},
                {"side", closing_side},
                {"orderType", "Market"},
                {"qty", to_string(quantity)},
                {"timeInForce", "GoodTillCancel"},
                {"triggerBy", "MarkPrice"},
                {"triggerPrice", to_string(trigger_price)},
                {"triggerDirection", trigger_dir},
                {"reduceOnly", "true"},
                {"orderFilter", "StopOrder"},
                {"stopOrderType", "TakeProfit"}
            };

            auto response = http_client.sendPrivateRequest("/v5/order/create", params, "POST");
            if (response["retCode"] == 0)
                cout << "✅ TakeProfit užsakymas pateiktas (" << symbol << ")" << endl;
            else
                cerr << "[TP klaida] " << response.dump(2) << endl;
        }
        catch (const exception& e) {
            cerr << "Klaida TakeProfit pateikiant: " << e.what() << endl;
        }
    }

    string placeMarketOrder(const string& symbol, const string& side, double quantity) {
        try {
            map<string, string> params = {
                {"category", "linear"},
                {"symbol", symbol},
                {"side", side},
                {"orderType", "Market"},
                {"qty", to_string(quantity)},
                {"timeInForce", "ImmediateOrCancel"}
            };

            auto response = http_client.sendPrivateRequest("/v5/order/create", params, "POST");

            if (response["retCode"] == 0) {
                string order_id = response["result"]["orderId"];

                Order order;
                order.order_id = order_id;
                order.symbol = symbol;
                order.side = side;
                order.order_type = "Market";
                order.quantity = quantity;
                order.status = "New";
                order.created_time = time(nullptr);

                {
                    lock_guard<mutex> lock(orders_mutex);
                    active_orders[order_id] = order;
                }

                return order_id;
            }
            else {
                // ✅ Log pilną atsakymą prieš mesti klaidą
                cerr << "[Order Error] " << response.dump(4) << endl;
                throw runtime_error("Įsakymo klaida: " + string(response["retMsg"]));
            }
        }
        catch (const exception& e) {
            cerr << "Klaida pateikiant įsakymą: " << e.what() << endl;
            return "";
        }
    }


    string placeLimitOrder(const string& symbol, const string& side, double quantity, double price) {
        try {
            map<string, string> params = {
                {"category", "linear"},
                {"symbol", symbol},
                {"side", side},
                {"orderType", "Limit"},
                {"qty", to_string(quantity)},
                {"price", to_string(price)},
                {"timeInForce", "PostOnly"}
            };

            auto response = http_client.sendPrivateRequest("/v5/order/create", params, "POST");

            if (response["retCode"] == 0) {
                string order_id = response["result"]["orderId"];

                Order order;
                order.order_id = order_id;
                order.symbol = symbol;
                order.side = side;
                order.order_type = "Limit";
                order.quantity = quantity;
                order.price = price;
                order.status = "New";
                order.created_time = time(nullptr);

                {
                    lock_guard<mutex> lock(orders_mutex);
                    active_orders[order_id] = order;
                }

                return order_id;
            }
            else {
                throw runtime_error("Įsakymo klaida: " + string(response["retMsg"]));
            }
        }
        catch (const exception& e) {
            cerr << "Klaida pateikiant įsakymą: " << e.what() << endl;
            return "";
        }
    }

    bool cancelOrder(const string& order_id) {
        try {
            map<string, string> params = {
                {"category", "linear"},
                {"orderId", order_id}
            };

            auto response = http_client.sendPrivateRequest("/v5/order/cancel", params, "POST");

            if (response["retCode"] == 0) {
                lock_guard<mutex> lock(orders_mutex);
                if (active_orders.find(order_id) != active_orders.end()) {
                    active_orders[order_id].status = "Canceled";
                }
                return true;
            }
            return false;
        }
        catch (const exception& e) {
            cerr << "Klaida atšaukiant įsakymą: " << e.what() << endl;
            return false;
        }
    }

    void updateOrderStatus() {
        lock_guard<mutex> lock(orders_mutex);
        vector<string> to_remove;

        for (auto& [order_id, order] : active_orders) {
            try {
                auto response = http_client.sendPrivateRequest("/v5/order/history",
                    { {"category", "linear"}, {"orderId", order_id} });

                if (response["retCode"] == 0 && response["result"]["list"].size() > 0) {
                    auto order_data = response["result"]["list"][0];
                    order.status = order_data["orderStatus"];
                    order.filled_quantity = stod(string(order_data["cumExecQty"]));

                    if (order.status == "Filled" || order.status == "Canceled" || order.status == "Rejected") {
                        to_remove.push_back(order_id);
                    }
                }
            }
            catch (const exception& e) {
                cerr << "Klaida atnaujinant įsakymo statusą: " << e.what() << endl;
            }
        }

        for (const auto& order_id : to_remove) {
            active_orders.erase(order_id);
        }
    }

    int getActiveOrderCount() {
        lock_guard<mutex> lock(orders_mutex);
        return active_orders.size();
    }

    vector<Order> getActiveOrders() {
        lock_guard<mutex> lock(orders_mutex);
        vector<Order> orders;
        for (const auto& [_, order] : active_orders) {
            orders.push_back(order);
        }
        return orders;
    }
    string placeBracketOrder(const string& symbol, const string& side, double quantity,
        double price, double stop_loss_in, double take_profit_in)
    {
        double stop_loss = stop_loss_in;  // ✅ vietinis kintamasis – dabar galima keisti
        double take_profit = take_profit_in;

        try {
            // 1️⃣ Pirmiausia – pagrindinis market order
            string main_order_id = placeMarketOrder(symbol, side, quantity);
            if (main_order_id.empty()) {
                throw runtime_error("Nepavyko pateikti pagrindinio orderio");
            }

            cout << "[BRACKET] " << side << " " << symbol
                << " | Qty=" << quantity
                << " | SL=" << stop_loss
                << " | TP=" << take_profit << endl;

            // 2️⃣ Atskiras thread'as laukia, kol main order bus filled
            thread([this, main_order_id, symbol, side, quantity, stop_loss, take_profit]() mutable {
                try {
                    for (int i = 0; i < 30; ++i) {
                        auto status = getOrderStatus(symbol, main_order_id);
                        if (status == "Filled" || status == "filled") {
                            cout << "[BRACKET] Main order filled: " << symbol << endl;

                            // ✅ Gauti likvidacijos kainą
                            double liq_price = 0.0;
                            try {
                                auto resp = http_client.sendPrivateRequest(
                                    "/v5/position/list",
                                    { {"category", "linear"}, {"symbol", symbol} });
                                if (resp["retCode"] == 0 &&
                                    resp["result"]["list"].size() > 0 &&
                                    resp["result"]["list"][0].contains("liqPrice"))
                                {
                                    liq_price = stod((string)resp["result"]["list"][0]["liqPrice"]);
                                }
                            }
                            catch (const std::exception& e) {
                                cerr << "[WARN] Nepavyko gauti likvidacijos: " << e.what() << endl;
                            }

                            // ✅ Pataisyti SL pagal likvidacijos kainą
                            if (liq_price > 0.0) {
                                double buffer = 0.003;
                                double original_sl = stop_loss;

                                if (side == "Buy") {
                                    double min_safe = liq_price * (1.0 + buffer);
                                    if (stop_loss < min_safe && fabs(min_safe - stop_loss) / stop_loss < 0.02) // max 2% korekcija
                                        stop_loss = min_safe;
                                }
                                else {
                                    double max_safe = liq_price * (1.0 - buffer);
                                    if (stop_loss > max_safe && fabs(stop_loss - max_safe) / stop_loss < 0.02)
                                        stop_loss = max_safe;
                                }
                                cout << "[ADJ] SL adjusted from " << original_sl << " to " << stop_loss
                                    << " (" << ((stop_loss - original_sl) / original_sl * 100.0) << "%)" << endl;
                            }


                            // ✅ Užtikrinam kad nebūtų duplikatų
                            cancelAllOrdersForSymbol(symbol);

                            // ✅ Pateikiam SL ir TP
                            placeStopLossOrder(symbol, side, quantity, stop_loss);
                            placeTakeProfitOrder(symbol, side, quantity, take_profit);

                            cout << "[BRACKET] SL/TP uždėti sėkmingai ("
                                << symbol << " @ SL=" << stop_loss
                                << ", TP=" << take_profit << ")" << endl;
                            return;
                        }
                        this_thread::sleep_for(chrono::seconds(3));
                    }
                    cerr << "[WARN] Order " << main_order_id << " nebuvo filled per timeout" << endl;
                }
                catch (const exception& e) {
                    cerr << "[ERROR] Bracket thread: " << e.what() << endl;
                }
                }).detach();

            return main_order_id;
        }
        catch (const exception& e) {
            cerr << "[ERROR] Bracket order: " << e.what() << endl;
            cancelAllOrdersForSymbol(symbol);
            return "";
        }
    }

private:
    void monitorOrderFill(const string& order_id, const string& symbol,
        const string& side, double quantity,
        double stop_loss, double take_profit) {

        thread([this, order_id, symbol, side, quantity, stop_loss, take_profit]() {
            bool filled = false;
            int attempts = 0;
            const int MAX_ATTEMPTS = 15;
            int sleep_seconds = 2;

            while (!filled && attempts < MAX_ATTEMPTS) {
                this_thread::sleep_for(chrono::seconds(sleep_seconds));

                try {
                    auto response = http_client.sendPrivateRequest(
                        "/v5/order/history",
                        { {"category", "linear"}, {"orderId", order_id} });

                    if (response.contains("retCode") && response["retCode"] == 0 &&
                        response["result"].contains("list") &&
                        response["result"]["list"].size() > 0) {

                        auto order_data = response["result"]["list"][0];
                        string status = order_data.value("orderStatus", "");

                        if (status == "Filled" || status == "filled") {
                            filled = true;
                            cout << "Main order filled for " << symbol << endl;

                            placeStopLossOrder(symbol, side, quantity, stop_loss);
                            placeTakeProfitOrder(symbol, side, quantity, take_profit);
                            return;
                        }
                        else if (status == "Canceled" || status == "Rejected") {
                            cerr << "Main order failed (" << status << ") for " << symbol << endl;
                            cancelAllOrdersForSymbol(symbol);
                            break;
                        }
                    }
                }
                catch (const exception& e) {
                    cerr << "Monitor order error for " << symbol << ": " << e.what() << endl;
                }

                attempts++;
                sleep_seconds = min(10, sleep_seconds + 1);
            }

            if (!filled) {
                cerr << "Main order not filled within timeout for " << symbol
                    << " (orderId=" << order_id << ")" << endl;
                cancelAllOrdersForSymbol(symbol);
            }

            }).detach();
    }

    void cancelAllOrdersForSymbol(const string& symbol) {
        try {
            map<string, string> params = {
                {"category", "linear"},
                {"symbol", symbol},
                {"settleCoin", "USDT"}
            };

            auto response = http_client.sendPrivateRequest(
                "/v5/order/cancel-all",
                params,
                "POST"
            );

            if (response.contains("retCode") && response["retCode"] == 0) {
                cout << "[CANCEL] Visi orderiai atšaukti: " << symbol << endl;
            }
            else {
                cout << "[CANCEL WARN] " << response.dump(2) << endl;
            }
        }
        catch (const exception& e) {
            cerr << "[CANCEL ERROR] " << e.what() << endl;
        }
    }
};

// ============================ RIZIKOS VALDYMAS ============================
class RiskManager {
private:
    PortfolioManager& portfolio;
    OrderManager& order_manager;
    double max_drawdown;
    double initial_balance;
    double current_max_balance;

public:
    RiskManager(PortfolioManager& port_mgr, OrderManager& ord_mgr)
        : portfolio(port_mgr), order_manager(ord_mgr), max_drawdown(0), initial_balance(0), current_max_balance(0) {
    }

    void initialize(double start_balance) {
        initial_balance = start_balance;
        current_max_balance = start_balance;
    }

    bool checkDrawdown() {
        double current_balance = portfolio.getTotalBalance();
        current_max_balance = max(current_max_balance, current_balance);

        double drawdown = (current_max_balance - current_balance) / current_max_balance * 100;
        max_drawdown = max(max_drawdown, drawdown);

        if (drawdown >= Config::MAX_DRAWDOWN_PERCENT) {
            cerr << "Pasiektas maksimalus drawdownas: " << drawdown << "%" << endl;
            return false;
        }

        return true;
    }

    bool checkPositionLimit() {
        auto positions = portfolio.getPositions();
        if (positions.size() >= static_cast<size_t>(Config::MAX_OPEN_ORDERS)) {
            cerr << "Pasiektas maksimalus atvirų pozicijų skaičius" << endl;
            return false;
        }
        return true;
    }
    time_t last_order_limit_log_time = 0;
    int order_limit_log_cooldown_seconds = 30;
    bool checkOrderLimit() {
        int active = order_manager.getActiveOrderCount();
        if (active >= Config::MAX_OPEN_ORDERS) {
            time_t now = time(nullptr);
            if (now - last_order_limit_log_time >= order_limit_log_cooldown_seconds) {
                cerr << "Pasiektas maksimalus aktyvių įsakymų skaičius" << endl;
                last_order_limit_log_time = now;
            }
            return false;
        }
        return true;
    }

    bool canTrade() {
        return checkDrawdown() && checkPositionLimit() && checkOrderLimit();
    }

    double getMaxDrawdown() const { return max_drawdown; }
};

// ============================ ASINCHRONINIS EVENT SYSTEM ============================
class AsyncEventSystem {
private:
    queue<function<void()>> event_queue;
    mutex queue_mutex;
    condition_variable cv;
    atomic<bool> running;
    thread worker_thread;

public:
    AsyncEventSystem() : running(false) {}

    ~AsyncEventSystem() { stop(); }

    void start() {
        running = true;
        worker_thread = thread([this]() {
            while (running) {
                function<void()> task;
                {
                    unique_lock<mutex> lock(queue_mutex);
                    cv.wait(lock, [this]() { return !event_queue.empty() || !running; });

                    if (!running && event_queue.empty()) break;

                    if (!event_queue.empty()) {
                        task = move(event_queue.front());
                        event_queue.pop();
                    }
                }

                if (task) {
                    try {
                        task();
                    }
                    catch (const exception& e) {
                        cerr << "Event execution error: " << e.what() << endl;
                    }
                }
            }
            });
    }

    void stop() {
        running = false;
        cv.notify_all();
        if (worker_thread.joinable()) {
            worker_thread.join();
        }
    }

    void push_event(function<void()> event) {
        {
            lock_guard<mutex> lock(queue_mutex);
            event_queue.push(move(event));
        }
        cv.notify_one();
    }

    size_t queue_size() const {
        lock_guard<mutex> lock(const_cast<mutex&>(queue_mutex));
        return event_queue.size();
    }
};

// ============================ PATOBULINTA SCALPINIMO STRATEGIJA ============================
class EnhancedScalpingStrategy {
private:
    MarketDataManager& market_data;
    PortfolioManager& portfolio;
    OrderManager& order_manager;
    RiskManager& risk_manager;
    HttpClient& http_client; // PRIDĖTA

    // Strategijos parametrai
    double spread_threshold;
    double volume_threshold;
    double min_volume_ratio;

    // Techninės analizės parametrai
    int ema_short_period;
    int ema_long_period;
    int rsi_period;
    double rsi_overbought;
    double rsi_oversold;
    double volume_spike_threshold;
    std::unordered_map<std::string, time_t> last_trade_time;
    int min_trade_interval_seconds = 3;

    // history requirement
    int min_history_bars_required = 5;
    // Kainų lygių analizė
    map<string, vector<double>> support_levels;
    map<string, vector<double>> resistance_levels;
    map<string, queue<double>> price_history;
    int price_history_size;

    // Order book analizė
    map<string, double> order_book_imbalance_cache;
    double ob_imbalance_threshold;
    struct TradeRecord {
        string symbol;
        string direction;
        double entry_price;
        double exit_price;
        double quantity;
        double pnl;
        double pnl_percent;
        time_t entry_time;
        time_t exit_time;
        string reason;
        string status; // "WIN" arba "LOSS"
    };

    struct PerformanceReport {
        time_t start_time;
        time_t end_time;
        int total_trades;
        int winning_trades;
        int losing_trades;
        double win_rate;
        double total_pnl;
        double total_pnl_percent;
        double best_trade;
        double worst_trade;
        double avg_winning_trade;
        double avg_losing_trade;
        double profit_factor;
        vector<TradeRecord> trade_history;
    };

    vector<TradeRecord> trade_history;
    PerformanceReport current_report;
    double initial_balance;
    int total_trades;
    int winning_trades;

public:
    EnhancedScalpingStrategy(MarketDataManager& md_mgr, PortfolioManager& port_mgr,
        OrderManager& ord_mgr, RiskManager& risk_mgr, HttpClient& client) // PAKEISTA - pridėtas HttpClient
        : market_data(md_mgr), portfolio(port_mgr), order_manager(ord_mgr),
        risk_manager(risk_mgr), http_client(client), // PRIDĖTA
        spread_threshold(0.2),         // buvo 0.02 → 0.2 kad leistų normalų spread
        volume_threshold(10000),       // buvo 500000 → 10000 (testnet/realiems micro poroms)
        min_volume_ratio(1.0),         // buvo 1.2 → 1.0 kad neprimestų papildomo filtro
        ema_short_period(3),           // buvo 9 → 3 greitesni signalai
        ema_long_period(6),            // buvo 21 → 6 greitesnis trend aptikimas
        rsi_period(7),                 // buvo 14 → 7 greitesnė reakcija
        rsi_overbought(70),            // paliekam kaip yra
        rsi_oversold(30),              // paliekam kaip yra
        volume_spike_threshold(1.2),   // buvo 2.0 → 1.2, kad dažniau fiksuotų volume spike
        price_history_size(100),       // galima palikti
        ob_imbalance_threshold(0.5) {
    }
    size_t getPriceHistorySize(const std::string& symbol) const {
        auto it = price_history.find(symbol);
        if (it == price_history.end()) return 0;
        return it->second.size();
    }
    void cleanupClosedPositions(HttpClient& http_client) {
        try {
            auto posResp = http_client.sendPrivateRequest("/v5/position/list", { {"category", "linear"} });
            if (posResp["retCode"] != 0) return;
            if (!posResp["result"]["list"].is_array()) return;

            for (auto& pos : posResp["result"]["list"]) {
                string symbol = pos["symbol"];
                double size = stod((string)pos["size"]);

                // Jei pozicija uždaryta
                if (size == 0.0) {
                    auto ordersResp = http_client.sendPrivateRequest(
                        "/v5/order/realtime", { {"category", "linear"}, {"symbol", symbol} });

                    if (ordersResp["retCode"] == 0 && ordersResp["result"]["list"].is_array()) {
                        for (auto& ord : ordersResp["result"]["list"]) {
                            string orderId = ord["orderId"];
                            string status = ord.value("orderStatus", "");
                            string side = ord.value("side", "");
                            string orderType = ord.value("orderType", "");
                            bool reduceOnly = ord.contains("reduceOnly") ? ord["reduceOnly"].get<bool>() : false;

                            // Lieka "Close Long" orderiai: SELL, reduceOnly, Untriggered
                            bool isCloseLong = (side == "Sell" && reduceOnly &&
                                (status == "Untriggered" || status == "New"));

                            if (isCloseLong) {
                                cout << "[CLEANUP] Trinu užsilikusį Close Long: " << symbol
                                    << " (orderId=" << orderId << ")" << endl;

                                http_client.sendPrivateRequest(
                                    "/v5/order/cancel",
                                    { {"category", "linear"}, {"symbol", symbol}, {"orderId", orderId} },
                                    "POST"
                                );
                            }
                        }
                    }
                }
            }
        }
        catch (const std::exception& e) {
            cerr << "[CLEANUP ERROR] " << e.what() << endl;
        }
    }

    void analyzeAndTrade(const string& symbol) {
        static time_t last_debug = 0;
        time_t now = time(nullptr);
        if (now - last_debug >= 5) { // kas 5 sekundes parodyk info
            cout << "[DEBUG] Tikrina " << symbol << " ... "
                << "PriceHistory=" << getPriceHistorySize(symbol)
                << "  Balance=" << portfolio.getTotalBalance()
                << "  Available=" << portfolio.getAvailableBalance()
                << "  ActiveOrders=" << order_manager.getActiveOrderCount()
                << endl;
            last_debug = now;
        }

        if (!risk_manager.canTrade()) {
            cout << "[DEBUG] Neprekiauja: RiskManager blokavo (drawdown/order/balance limit)" << endl;
            return;
        }

        try {
            MarketData md = market_data.getMarketData(symbol);
            updatePriceHistory(symbol, md.last_price);

            if (portfolio.hasPosition(symbol)) {
                cout << "[DEBUG] Praleidžia " << symbol << ": jau turi poziciją" << endl;
                manageExistingPosition(symbol, md);
                return;
            }

            int histSize = 0;
            try {
                histSize = price_history[symbol].size();
            }
            catch (...) {
                histSize = 0;
            }

            if (histSize > 0 && histSize < min_history_bars_required) {
                cout << "[DEBUG] Nepakanka istorijos (" << histSize << "/" << min_history_bars_required << ")" << endl;
                return;
            }

            AnalysisResult analysis = analyzeMarketConditions(symbol, md);
            if (!analysis.is_valid) {
                cout << "[DEBUG] Analizė atmesta (" << symbol << "): spread/volume/EMA/RSI neatitinka" << endl;
                return;
            }

            TradingSignal signal = generateEnhancedSignal(symbol, md, analysis);
            cout << "[DEBUG] Signalas: " << symbol
                << " Dir=" << signal.direction
                << " Conf=" << fixed << setprecision(3) << signal.confidence
                << endl;

            const double CONFIDENCE_THRESHOLD = 0.75;
            if (signal.confidence < CONFIDENCE_THRESHOLD) {
                cout << "[DEBUG] Per žemas confidence (" << signal.confidence
                    << " < " << CONFIDENCE_THRESHOLD << ")" << endl;
                return;
            }

            bool placed = false;
            if (signal.direction == "BUY") {
                cout << "[DEBUG] → Bando BUY: " << symbol << endl;
                executeBuy(symbol, md.ask_price, signal);
                placed = true;
            }
            else if (signal.direction == "SELL") {
                cout << "[DEBUG] → Bando SELL: " << symbol << endl;
                executeSell(symbol, md.bid_price, signal);
                placed = true;
            }
            else {
                cout << "[DEBUG] → HOLD: nėra aiškaus signalo" << endl;
            }

            if (placed) {
                cout << "[DEBUG] ✅ Trade įvykdytas: " << symbol << endl;
                last_trade_time[symbol] = time(nullptr);
            }

        }
        catch (const exception& e) {
            cerr << "Klaida analizuojant simbolį " << symbol << ": " << string(e.what()) << endl;
        }
        catch (...) {
            cerr << "Nežinoma klaida analizuojant simbolį " << symbol << endl;
        }
        cleanupClosedPositions(http_client);
    }

    PerformanceReport generatePerformanceReport() {
        PerformanceReport report;
        report.start_time = current_report.start_time;
        report.end_time = time(nullptr);
        report.total_trades = total_trades;
        report.winning_trades = winning_trades;
        report.losing_trades = total_trades - winning_trades;
        report.win_rate = (total_trades > 0) ? (winning_trades * 100.0 / total_trades) : 0.0;

        double total_profit = 0.0, total_loss = 0.0;
        report.best_trade = 0.0;
        report.worst_trade = 0.0;

        for (const auto& trade : trade_history) {
            report.total_pnl += trade.pnl;
            report.total_pnl_percent += trade.pnl_percent;

            if (trade.pnl > 0) {
                total_profit += trade.pnl;
                report.best_trade = max(report.best_trade, trade.pnl_percent);
            }
            else {
                total_loss += abs(trade.pnl);
                report.worst_trade = min(report.worst_trade, trade.pnl_percent);
            }
        }

        report.avg_winning_trade = (winning_trades > 0) ? total_profit / winning_trades : 0.0;
        report.avg_losing_trade = (report.losing_trades > 0) ? total_loss / report.losing_trades : 0.0;
        report.profit_factor = (total_loss > 0) ? total_profit / total_loss : (total_profit > 0) ? 999.0 : 0.0;
        report.trade_history = trade_history;

        return report;
    }
    void savePerformanceReportToFile(const std::string& filename) {
        std::ofstream file(filename, std::ios::app);
        if (!file.is_open()) return;

        PerformanceReport report = generatePerformanceReport();

        file << "\n═══════════════════════════════════════════════════════════\n";
        file << "              BYBIT SCALPING BOT REPORT\n";
        file << "═══════════════════════════════════════════════════════════\n";
        file << "Laikas: " << std::time(nullptr) << "\n";
        file << "Viso prekybų: " << report.total_trades
            << " | WinRate: " << report.win_rate << "%\n";
        file << "Bendras PnL: " << report.total_pnl
            << " USD (" << report.total_pnl_percent << "%)\n";
        file << "Profit Factor: " << report.profit_factor << "\n";
        file << "═══════════════════════════════════════════════════════════\n";
        file.close();
    }

    void printPerformanceReport() {
        PerformanceReport report = generatePerformanceReport();

        cout << "\n═══════════════════════════════════════════════════════════" << endl;
        cout << "                PREKYBOS ATASKAITA" << endl;
        cout << "═══════════════════════════════════════════════════════════" << endl;

        // Laiko informacija
        char start_time[80], end_time[80];
        strftime(start_time, sizeof(start_time), "%Y-%m-%d %H:%M:%S", localtime(&report.start_time));
        strftime(end_time, sizeof(end_time), "%Y-%m-%d %H:%M:%S", localtime(&report.end_time));

        cout << "Pradžios laikas: " << start_time << endl;
        cout << "Pabaigos laikas: " << end_time << endl;
        cout << "Veikimo trukmė: " << (report.end_time - report.start_time) / 60 << " min." << endl;
        cout << endl;

        // Bendri rezultatai
        cout << "▬▬▬▬▬▬▬▬▬▬▬ BENDRI REZULTATAI ▬▬▬▬▬▬▬▬▬▬▬" << endl;
        cout << "Viso prekybų: " << report.total_trades << endl;
        cout << "Pelningų: " << report.winning_trades << " | Nuostolingų: " << report.losing_trades << endl;
        cout << "Win Rate: " << fixed << setprecision(2) << report.win_rate << "%" << endl;
        cout << "Bendras PnL: " << report.total_pnl << " USD (" << report.total_pnl_percent << "%)" << endl;
        cout << "Profit Factor: " << report.profit_factor << endl;
        cout << endl;

        // Trade statistika
        cout << "▬▬▬▬▬▬▬▬▬▬▬ TRADE STATISTIKA ▬▬▬▬▬▬▬▬▬▬▬" << endl;
        cout << "Geriausias trade: " << report.best_trade << "%" << endl;
        cout << "Blogiausias trade: " << report.worst_trade << "%" << endl;
        cout << "Vid. pelningas trade: " << report.avg_winning_trade << " USD" << endl;
        cout << "Vid. nuostolingas trade: " << report.avg_losing_trade << " USD" << endl;
        cout << endl;

        // Paskutiniai trade'ai
        cout << "▬▬▬▬▬▬▬▬▬▬▬ PASKUTINIAI 10 TRADE'Ų ▬▬▬▬▬▬▬▬▬▬▬" << endl;
        int show_count = min(10, (int)trade_history.size());
        for (int i = trade_history.size() - show_count; i < (int)trade_history.size(); i++) {
            const auto& trade = trade_history[i];
            char time_buf[80];
            strftime(time_buf, sizeof(time_buf), "%H:%M:%S", localtime(&trade.exit_time));

            cout << time_buf << " " << trade.symbol << " " << trade.direction
                << " | PnL: " << trade.pnl_percent << "% | " << trade.status
                << " | " << trade.reason << endl;
        }
        cout << "═══════════════════════════════════════════════════════════" << endl;
    }

    void initializeReporting(double start_balance) {
        initial_balance = start_balance;
        total_trades = 0;
        winning_trades = 0;
        current_report.start_time = time(nullptr);
        trade_history.clear();
    }

    void recordTrade(const string& symbol, const string& direction, double entry_price,
        double exit_price, double quantity, const string& reason) {
        TradeRecord trade;
        trade.symbol = symbol;
        trade.direction = direction;
        trade.entry_price = entry_price;
        trade.exit_price = exit_price;
        trade.quantity = quantity;
        trade.entry_time = time(nullptr);
        trade.exit_time = time(nullptr);
        trade.reason = reason;

        trade.pnl = (exit_price - entry_price) * quantity * ((direction == "BUY") ? 1 : -1);
        trade.pnl_percent = (trade.pnl / (entry_price * quantity)) * 100;

        if (trade.pnl > 0) {
            trade.status = "WIN";
            winning_trades++;
        }
        else {
            trade.status = "LOSS";
        }

        total_trades++;
        trade_history.push_back(trade);

        // Spausdinti realiu laiku
        cout << "📊 TRADE: " << symbol << " " << direction << " | PnL: "
            << fixed << setprecision(2) << trade.pnl_percent << "% | " << trade.status << endl;
    }
private:
    struct AnalysisResult {
        bool is_valid;
        double ema_short;
        double ema_long;
        double rsi;
        double volume_ratio;
        double order_book_imbalance;
        double price_momentum;
        double volatility;
        bool near_support;
        bool near_resistance;
        double funding_rate_impact;
    };

    struct TradingSignal {
        string direction; // "BUY" arba "SELL"
        double confidence; // 0-1
        double suggested_stop_loss;
        double suggested_take_profit;
        string reason;
    };
    double normalizeConfidence(double raw_score) {
        // Sigmoid normalizacija į 0-1 skalę
        return 1.0 / (1.0 + exp(-raw_score * 3.0)); // *3.0 padaro kreivę statesnę
    }

    double calculateWeightedScore(const vector<pair<double, double>>& factors) {
        // factors: pair<score, weight>
        double total_score = 0.0;
        double total_weight = 0.0;

        for (const auto& [score, weight] : factors) {
            total_score += score * weight;
            total_weight += weight;
        }

        return total_weight > 0 ? total_score / total_weight : 0.0;
    }

    TradingSignal generateEnhancedSignal(const string& symbol, const MarketData& md, const AnalysisResult& analysis) {
        (void)symbol;
        TradingSignal signal;
        signal.confidence = 0.0;
        signal.direction = "HOLD";

        vector<pair<double, double>> bullish_factors;
        vector<pair<double, double>> bearish_factors;

        // 1. Trend analizė (EMA) - svoris 2.0
        if (analysis.ema_short > analysis.ema_long) {
            bullish_factors.push_back({ 1.0, 2.0 });
        }
        else {
            bearish_factors.push_back({ 1.0, 2.0 });
        }

        // 2. RSI analizė - svoris 1.5
        if (analysis.rsi < rsi_oversold) {
            bullish_factors.push_back({ 1.0, 1.5 });
        }
        else if (analysis.rsi > rsi_overbought) {
            bearish_factors.push_back({ 1.0, 1.5 });
        }
        else if (analysis.rsi > 50) {
            bullish_factors.push_back({ 0.3, 0.5 });
        }
        else {
            bearish_factors.push_back({ 0.3, 0.5 });
        }

        // 3. Price momentum - svoris 1.2
        double momentum_strength = min(1.0, abs(analysis.price_momentum) / 2.0);
        if (analysis.price_momentum > 0) {
            bullish_factors.push_back({ momentum_strength, 1.2 });
        }
        else {
            bearish_factors.push_back({ momentum_strength, 1.2 });
        }

        // 4. Support/Resistance - svoris 1.8
        if (analysis.near_support) {
            bullish_factors.push_back({ 1.0, 1.8 });
        }
        if (analysis.near_resistance) {
            bearish_factors.push_back({ 1.0, 1.8 });
        }

        // 5. Order Book imbalance - svoris 1.3
        double ob_strength = min(1.0, ob_imbalance_threshold > 0 ? abs(analysis.order_book_imbalance) / ob_imbalance_threshold : 0.0);
        if (analysis.order_book_imbalance > 0) {
            bullish_factors.push_back({ ob_strength, 1.3 });
        }
        else {
            bearish_factors.push_back({ ob_strength, 1.3 });
        }

        // 6. Volume spike - svoris 1.4
        if (analysis.volume_ratio > volume_spike_threshold) {
            double volume_strength = min(1.0, (analysis.volume_ratio - volume_spike_threshold) / volume_spike_threshold);
            if (analysis.price_momentum > 0) {
                bullish_factors.push_back({ volume_strength, 1.4 });
            }
            else {
                bearish_factors.push_back({ volume_strength, 1.4 });
            }
        }

        // Apskaičiuoti bendrus score
        double total_bullish = calculateWeightedScore(bullish_factors);
        double total_bearish = calculateWeightedScore(bearish_factors);

        // Normalizuoti confidence - naudoti skirtumą ir skalę
        double confidence_raw = total_bullish - total_bearish; // gali būti neigiamas
        double absdiff = fabs(confidence_raw);
        // normalizacija į [0,1] priklausomai nuo galimo svorio skalės (čia paprastas clamp)
        double normalized = normalizeConfidence(absdiff);
        signal.confidence = normalized;

        // Nustatyti signalą
        double advantage_threshold = 0.1; // reikia aiškaus pranašumo (pakeista iš 0.15 į 0.20)
        const double CONFIDENCE_THRESHOLD = 0.75;

        if (total_bullish > total_bearish + advantage_threshold && signal.confidence >= CONFIDENCE_THRESHOLD) {
            signal.direction = "BUY";

            double volatility_factor = max(0.5, min(2.0, analysis.volatility * 10));
            signal.suggested_stop_loss = md.ask_price * (1 - (Config::STOP_LOSS_PERCENT * volatility_factor / 100));
            signal.suggested_take_profit = md.ask_price * (1 + (Config::TAKE_PROFIT_PERCENT * volatility_factor / 100));
        }
        else if (total_bearish > total_bullish + advantage_threshold && signal.confidence >= CONFIDENCE_THRESHOLD) {
            signal.direction = "SELL";

            double volatility_factor = max(0.5, min(2.0, analysis.volatility * 10));
            signal.suggested_stop_loss = md.bid_price * (1 + (Config::STOP_LOSS_PERCENT * volatility_factor / 100));
            signal.suggested_take_profit = md.bid_price * (1 - (Config::TAKE_PROFIT_PERCENT * volatility_factor / 100));
        }

        return signal;
    }

    AnalysisResult analyzeMarketConditions(const string& symbol, const MarketData& md) {
        AnalysisResult result;
        result.is_valid = true;

        // 1. Spread patikra
        double spread = 0.0;
        if (md.bid_price > 0) {
            spread = (md.ask_price - md.bid_price) / md.bid_price * 100;
        }
        if (spread > spread_threshold) {
            result.is_valid = false;
            return result;
        }

        // 2. Volume patikra
        if (md.volume_24h < volume_threshold) {
            result.is_valid = false;
            return result;
        }

        // 3. EMA skaičiavimas
        result.ema_short = calculateEMA(symbol, ema_short_period);
        result.ema_long = calculateEMA(symbol, ema_long_period);

        // Jei EMA grąžina 0 arba NaN (nepakankamai duomenų), atmesti
        if (!isfinite(result.ema_short) || !isfinite(result.ema_long) || result.ema_short == 0.0 || result.ema_long == 0.0) {
            result.is_valid = false;
            return result;
        }

        // 4. RSI skaičiavimas
        result.rsi = calculateRSI(symbol, rsi_period);
        if (!isfinite(result.rsi)) {
            result.is_valid = false;
            return result;
        }

        // 5. Volume analizė
        result.volume_ratio = calculateVolumeRatio(symbol, md.volume_24h);
        if (result.volume_ratio < min_volume_ratio) {
            result.is_valid = false;
            return result;
        }

        // 6. Order Book imbalance
        result.order_book_imbalance = calculateOrderBookImbalance(symbol);

        // 7. Price momentum
        result.price_momentum = calculatePriceMomentum(symbol);

        // 8. Volatility
        result.volatility = calculateVolatility(symbol);

        // 9. Support/Resistance
        result.near_support = isNearSupport(symbol, md.last_price);
        result.near_resistance = isNearResistance(symbol, md.last_price);

        // 10. Funding rate impact
        result.funding_rate_impact = calculateFundingRateImpact(symbol);

        return result;
    }


    // TECHNINĖS ANALIZĖS FUNKCIJOS
    double calculateEMA(const string& symbol, int period) {
        if (price_history[symbol].size() < static_cast<size_t>(period)) {
            return 0.0;
        }

        vector<double> prices;
        queue<double> history = price_history[symbol];
        while (!history.empty()) {
            prices.push_back(history.front());
            history.pop();
        }

        double multiplier = 2.0 / (period + 1);
        double ema = prices[0];

        for (size_t i = 1; i < prices.size(); i++) {
            ema = (prices[i] * multiplier) + (ema * (1 - multiplier));
        }

        return ema;
    }

    double calculateRSI(const string& symbol, int period) {
        if (price_history[symbol].size() < static_cast<size_t>(period + 1)) {
            return 50.0; // Neutrali reikšmė jei nepakanka duomenų
        }

        vector<double> prices;
        queue<double> history = price_history[symbol];
        while (!history.empty()) {
            prices.push_back(history.front());
            history.pop();
        }

        double gains = 0.0, losses = 0.0;
        for (size_t i = 1; i < prices.size(); i++) {
            double change = prices[i] - prices[i - 1];
            if (change > 0) {
                gains += change;
            }
            else {
                losses -= change;
            }
        }

        if (losses == 0.0) return 100.0;
        if (gains == 0.0) return 0.0;

        double rs = gains / losses;
        return 100.0 - (100.0 / (1.0 + rs));
    }

    double calculateVolumeRatio(const string& symbol, double current_volume) {
        // Čia reikėtų turėti volume istoriją, dabar naudojam paprastą versiją
        (void)symbol;
        return current_volume / volume_threshold;
    }

    double calculateOrderBookImbalance(const string& symbol) {
        // Paprasta order book imbabalance simulacija
        try {
            auto response = http_client.sendPublicRequest("/v5/market/orderbook",
                { {"category", "linear"}, {"symbol", symbol}, {"limit", "25"} });

            if (response["retCode"] == 0) {
                auto bids = response["result"]["b"];
                auto asks = response["result"]["a"];

                double bid_volume = 0.0, ask_volume = 0.0;

                for (const auto& bid : bids) {
                    bid_volume += stod(string(bid[1])); // quantity
                }
                for (const auto& ask : asks) {
                    ask_volume += stod(string(ask[1])); // quantity
                }

                if (bid_volume + ask_volume == 0) return 0.0;

                return (bid_volume - ask_volume) / (bid_volume + ask_volume);
            }
        }
        catch (const exception& e) {
            cerr << "Klaida skaičiuojant order book imbalance: " << string(e.what()) << endl;
        }

        return 0.0;
    }

    double calculatePriceMomentum(const string& symbol) {
        if (price_history[symbol].size() < 5) return 0.0;

        vector<double> recent_prices;
        queue<double> history = price_history[symbol];
        int count = 0;
        while (!history.empty() && count < 5) {
            recent_prices.push_back(history.front());
            history.pop();
            count++;
        }

        if (recent_prices.size() < 2) return 0.0;

        return (recent_prices.back() - recent_prices.front()) / recent_prices.front() * 100;
    }

    double calculateVolatility(const string& symbol) {
        if (price_history[symbol].size() < 10) return 0.0;

        vector<double> prices;
        queue<double> history = price_history[symbol];
        while (!history.empty()) {
            prices.push_back(history.front());
            history.pop();
        }

        double sum = 0.0, mean, standard_deviation = 0.0;
        for (double price : prices) {
            sum += price;
        }
        mean = sum / prices.size();

        for (double price : prices) {
            standard_deviation += pow(price - mean, 2);
        }

        return sqrt(standard_deviation / prices.size()) / mean * 100;
    }

    bool isNearSupport(const string& symbol, double price) {
        if (support_levels.find(symbol) == support_levels.end()) {
            calculateSupportResistance(symbol);
        }

        for (double level : support_levels[symbol]) {
            if (abs(price - level) / level < 0.005) { // 0.5% tolimumas
                return true;
            }
        }
        return false;
    }

    bool isNearResistance(const string& symbol, double price) {
        if (resistance_levels.find(symbol) == resistance_levels.end()) {
            calculateSupportResistance(symbol);
        }

        for (double level : resistance_levels[symbol]) {
            if (abs(price - level) / level < 0.005) { // 0.5% tolimumas
                return true;
            }
        }
        return false;
    }

    void calculateSupportResistance(const string& symbol) {
        // Supaprastinta support/resistance skaičiavimo logika
        if (price_history[symbol].size() < 20) return;

        vector<double> prices;
        queue<double> history = price_history[symbol];
        while (!history.empty()) {
            prices.push_back(history.front());
            history.pop();
        }

        // Rasti local highs ir lows
        vector<double> highs, lows;
        for (size_t i = 1; i < prices.size() - 1; i++) {
            if (prices[i] > prices[i - 1] && prices[i] > prices[i + 1]) {
                highs.push_back(prices[i]);
            }
            if (prices[i] < prices[i - 1] && prices[i] < prices[i + 1]) {
                lows.push_back(prices[i]);
            }
        }

        support_levels[symbol] = lows;
        resistance_levels[symbol] = highs;
    }

    double calculateFundingRateImpact(const string& symbol) {
        try {
            double funding_rate = market_data.getFundingRate(symbol);
            return funding_rate * 100; // Konvertuoti į procentus
        }
        catch (const exception& e) {
            cerr << "Klaida skaičiuojant funding rate impact: " << string(e.what()) << endl;
        }
        return 0.0;
    }

    void updatePriceHistory(const string& symbol, double price) {
        if (price_history[symbol].size() >= static_cast<size_t>(price_history_size)) {
            price_history[symbol].pop();
        }
        price_history[symbol].push(price);
    }

    // EXECUTION FUNKCIJOS su trailing stops
    void executeBuy(const string& symbol, double price, const TradingSignal& signal) {
        double position_size = portfolio.calculateAdvancedPositionSize(symbol, price, signal.suggested_stop_loss);
        double quantity = position_size; // ✅ FIX: nebedalink iš price

        if (quantity > 0) {
            string order_id = order_manager.placeBracketOrder(symbol, "Buy", quantity,
                price, signal.suggested_stop_loss,
                signal.suggested_take_profit);
            if (!order_id.empty()) {
                stringstream msg;
                msg << "BRACKET LONG: " << symbol << " Qty: " << quantity
                    << " Price: " << price << " SL: " << signal.suggested_stop_loss
                    << " TP: " << signal.suggested_take_profit
                    << " Confidence: " << (signal.confidence * 100) << "%";
                cout << msg.str() << endl;
            }
        }
    }


    // Tas pats executeSell funkcijai
    void executeSell(const string& symbol, double price, const TradingSignal& signal) {
        double position_size = portfolio.calculateAdvancedPositionSize(symbol, price, signal.suggested_stop_loss);
        double quantity = position_size; // ✅ FIX: nebedalink iš price

        if (quantity > 0) {
            string order_id = order_manager.placeBracketOrder(symbol, "Sell", quantity,
                price, signal.suggested_stop_loss,
                signal.suggested_take_profit);
            if (!order_id.empty()) {
                stringstream msg;
                msg << "BRACKET SHORT: " << symbol << " Qty: " << quantity
                    << " Price: " << price << " SL: " << signal.suggested_stop_loss
                    << " TP: " << signal.suggested_take_profit
                    << " Reason: " << signal.reason
                    << " Confidence: " << (signal.confidence * 100) << "%";
                cout << msg.str() << endl;
            }
        }
    }


    void placeStopLossOrder(const string& symbol, const string& side, double quantity, double price) {
        order_manager.placeLimitOrder(symbol, side, quantity, price);
    }

    void placeTakeProfitOrder(const string& symbol, const string& side, double quantity, double price) {
        order_manager.placeLimitOrder(symbol, side, quantity, price);
    }

    // TRAILING STOP MANAGEMENT
    void startTrailingStopManagement(const string& symbol, const string& position_type, double entry_price, double quantity) {
        thread([this, symbol, position_type, entry_price, quantity]() {
            double highest_price = entry_price;
            double lowest_price = entry_price;
            double current_stop_loss = (position_type == "LONG") ?
                entry_price * (1 - Config::STOP_LOSS_PERCENT / 100) :
                entry_price * (1 + Config::STOP_LOSS_PERCENT / 100);

            while (portfolio.hasPosition(symbol)) {
                try {
                    this_thread::sleep_for(chrono::seconds(2)); // Tikrinti kas 2 sekundes

                    MarketData md = market_data.getMarketData(symbol);
                    double current_price = md.last_price;

                    if (position_type == "LONG") {
                        // Atnaujinti aukščiausią kainą
                        if (current_price > highest_price) {
                            highest_price = current_price;
                        }

                        // Trailing stop logika
                        double unrealized_pnl = (current_price - entry_price) / entry_price * 100;

                        if (unrealized_pnl >= 1.0 && current_stop_loss < entry_price) {
                            // Perstumti SL į breakeven + 0.3%
                            current_stop_loss = entry_price * 1.003;
                            updateStopLoss(symbol, "Sell", quantity, current_stop_loss);
                            cout << "Trailing stop updated to breakeven+ for " << symbol << endl;
                        }
                        else if (unrealized_pnl >= 0.5 && current_stop_loss < entry_price * 0.998) {
                            // Perstumti SL į breakeven
                            current_stop_loss = entry_price;
                            updateStopLoss(symbol, "Sell", quantity, current_stop_loss);
                            cout << "Trailing stop updated to breakeven for " << symbol << endl;
                        }

                    }
                    else { // SHORT
                        // Atnaujinti žemiausią kainą
                        if (current_price < lowest_price) {
                            lowest_price = current_price;
                        }

                        double unrealized_pnl = (entry_price - current_price) / entry_price * 100;

                        if (unrealized_pnl >= 1.0 && current_stop_loss > entry_price) {
                            current_stop_loss = entry_price * 0.997;
                            updateStopLoss(symbol, "Buy", quantity, current_stop_loss);
                            cout << "Trailing stop updated to breakeven- for " << symbol << endl;
                        }
                        else if (unrealized_pnl >= 0.5 && current_stop_loss > entry_price * 1.002) {
                            current_stop_loss = entry_price;
                            updateStopLoss(symbol, "Buy", quantity, current_stop_loss);
                            cout << "Trailing stop updated to breakeven for " << symbol << endl;
                        }
                    }

                }
                catch (const exception& e) {
                    cerr << "Klaida trailing stop management: " << string(e.what()) << endl;
                    this_thread::sleep_for(chrono::seconds(5));
                }
            }
            }).detach();
    }

    void updateStopLoss(const string& symbol, const string& side, double quantity, double new_stop_price) {
        // Atšaukti senus stop loss įsakymus
        auto active_orders = order_manager.getActiveOrders();
        for (const auto& order : active_orders) {
            if (order.symbol == symbol && order.order_type == "Limit" &&
                ((side == "Sell" && order.side == "Sell") || (side == "Buy" && order.side == "Buy"))) {
                order_manager.cancelOrder(order.order_id);
            }
        }

        // Pateikti naują stop loss įsakymą
        placeStopLossOrder(symbol, side, quantity, new_stop_price);
    }

    void manageExistingPosition(const string& symbol, const MarketData& md) {
        (void)md; // Pašalinti unused parameter warning

        auto positions = portfolio.getPositions();
        if (positions.find(symbol) != positions.end()) {
            auto position = positions[symbol];
            double current_pnl = position.unrealized_pnl;

            // Papildoma pozicijų valdymo logika
            if (current_pnl > 20) { // Jei pelnas > 20%
                // Uždaryti 50% pozicijos
                double close_quantity = position.size * 0.5;
                string close_side = (position.side == "Buy") ? "Sell" : "Buy";
                order_manager.placeMarketOrder(symbol, close_side, close_quantity);

                stringstream msg;
                msg << "Dalinis uždarymas: " << symbol << " Kiekis: " << close_quantity
                    << " PnL: " << current_pnl << "%";
                cout << msg.str() << endl;
            }

            // Force close jei PnL labai neigiamas
            if (current_pnl < -25) {
                string close_side = (position.side == "Buy") ? "Sell" : "Buy";
                order_manager.placeMarketOrder(symbol, close_side, position.size);

                stringstream msg;
                msg << "FORCE CLOSE: " << symbol << " PnL: " << current_pnl << "%";
                cout << msg.str() << endl;
            }
        }
    }
};

// ============================ LOGGING SYSTEM ============================
class Logger {
private:
    mutex log_mutex;
    string log_file;

public:
    Logger(const string& filename = "scalping_bot.log") : log_file(filename) {}

    void log(const string& message, const string& level = "INFO") {
        lock_guard<mutex> lock(log_mutex);

        auto now = chrono::system_clock::now();
        auto time_t = chrono::system_clock::to_time_t(now);
        auto ms = chrono::duration_cast<chrono::milliseconds>(now.time_since_epoch()) % 1000;

        tm timeinfo;
#ifdef _WIN32
        localtime_s(&timeinfo, &time_t);
#else
        localtime_r(&time_t, &timeinfo);
#endif

        stringstream ss;
        ss << put_time(&timeinfo, "%Y-%m-%d %H:%M:%S");
        ss << "." << setw(3) << setfill('0') << ms.count();

        string log_entry = "[" + ss.str() + "] [" + level + "] " + message;

        cout << log_entry << endl;

        ofstream file(log_file, ios::app);
        if (file.is_open()) {
            file << log_entry << endl;
        }
    }
};

bool g_running = true;

void signalHandler(int signum) {
    cout << "\n🛑 Caught Ctrl+C (signal " << signum << "). Stopping bot safely...\n";
    g_running = false;
}
