#pragma once
#define ASIO_STANDALONE
#define _WEBSOCKETPP_CPP11_THREAD_
#define _WEBSOCKETPP_CPP11_FUNCTIONAL_
#define _WEBSOCKETPP_CPP11_SYSTEM_ERROR_
#define _WEBSOCKETPP_CPP11_RANDOM_DEVICE_
#define _WEBSOCKETPP_CPP11_MEMORY_

#include <websocketpp/config/asio_client.hpp>
#include <websocketpp/client.hpp>
#include <nlohmann/json.hpp>
#include <functional>
#include <iostream>
#include <chrono>
#include <thread>
#include <atomic>
#include <openssl/hmac.h>
#include "Config.h"
using json = nlohmann::json;
typedef websocketpp::client<websocketpp::config::asio_tls_client> ws_client;

class WsClient {
private:
    std::string apiKey;
    std::string apiSecret;
    bool useTestnet;
    ws_client client;
    websocketpp::connection_hdl public_hdl;
    websocketpp::connection_hdl private_hdl;
    std::thread wsThread;
    std::atomic<bool> running;
    std::atomic<bool> reconnecting;
    std::function<void(const json&)> onPublicMsg;
    std::function<void(const json&)> onPrivateMsg;

    std::string hmac_sha256(const std::string& key, const std::string& data) {
        unsigned char digest[32];
        HMAC(EVP_sha256(), key.c_str(), (int)key.size(),
            (const unsigned char*)data.c_str(), data.size(),
            digest, nullptr);
        char mdString[65];
        for (int i = 0; i < 32; i++)
            sprintf(&mdString[i * 2], "%02x", (unsigned int)digest[i]);
        mdString[64] = '\0';
        return std::string(mdString);
    }

    void connectEndpoints() {
        websocketpp::lib::error_code ec;

        std::string pubUrl = useTestnet
            ? Config::WS_TESTNET_PUBLIC_URL
            : Config::WS_PUBLIC_URL;

        std::string privUrl = useTestnet
            ? Config::WS_TESTNET_PRIVATE_URL
            : Config::WS_PRIVATE_URL;

        // PUBLIC connection
        auto pubCon = client.get_connection(pubUrl, ec);
        if (ec) {
            std::cerr << "[WS] Public connection error: " << ec.message() << std::endl;
            return;
        }
        public_hdl = pubCon->get_handle();
        client.connect(pubCon);

        // PRIVATE connection
        auto privCon = client.get_connection(privUrl, ec);
        if (ec) {
            std::cerr << "[WS] Private connection error: " << ec.message() << std::endl;
            return;
        }
        private_hdl = privCon->get_handle();
        client.connect(privCon);
    }

    void setupHandlers() {
        // Message handler
// Message handler
        client.set_message_handler([this](websocketpp::connection_hdl hdl, ws_client::message_ptr msg) {
            try {
                std::string payload = msg->get_payload();

                // 👇 Saugus JSON parsing
                auto j = json::parse(payload, nullptr, false);
                if (j.is_discarded()) {
                    std::cerr << "[WS] Gauta neteisinga JSON žinutė: " << payload << std::endl;
                    return;
                }

                // 👇 Patikrinti ar tai objektas
                if (!j.is_object()) {
                    return;
                }

                // 👇 Ignoruoti ping/pong ir auth žinutes
                if (j.contains("op")) {
                    std::string op = j["op"];
                    if (op == "ping" || op == "pong") return;
                }

                if (j.contains("success") && j.contains("ret_msg")) {
                    std::cout << "[WS] Auth response: " << j.dump() << std::endl;
                    return;
                }

                // 👇 Saugus topic patikrinimas
                if (j.contains("topic")) {
                    std::string topic = j["topic"];

                    // Tik ticker žinutės
                    if (topic.find("tickers.") == 0) {
                        // 👇 SAUGUS data access
                        if (j.contains("data") && j["data"].is_object()) {
                            auto& data = j["data"];

                            // 👇 SAUGUS field access su .value()
                            std::string symbol = data.value("symbol", "");
                            std::string lastPriceStr = data.value("lastPrice", "");

                            if (!symbol.empty() && !lastPriceStr.empty()) {
                                try {
                                    double last = std::stod(lastPriceStr);
                                    double volume = 0.0;

                                    // Saugus volume gavimas
                                    if (data.contains("volume24h") && !data["volume24h"].is_null()) {
                                        std::string volumeStr = data["volume24h"];
                                        if (!volumeStr.empty()) {
                                            volume = std::stod(volumeStr);
                                        }
                                    }

                                    // Atnaujinti kainas
                                    // market_data.updateLivePrice(symbol, last, volume);
                                    // tech_analysis.updateLivePrice(symbol, last, volume);

                                    std::cout << "[WS] " << symbol << " price: " << last << std::endl;

                                }
                                catch (const std::exception& e) {
                                    std::cerr << "[WS] Klaida konvertuojant kainą: " << e.what() << std::endl;
                                }
                            }
                        }
                    }
                }

            }
            catch (const std::exception& e) {
                std::cerr << "[WS] Message parse error: " << e.what() << std::endl;
            }
            });

        // Open handler
        client.set_open_handler([this](websocketpp::connection_hdl hdl) {
            auto con = client.get_con_from_hdl(hdl);
            std::string uri = con->get_uri()->str();
            std::cout << "[WS] Connected: " << uri << std::endl;

            if (uri.find("private") != std::string::npos) {
                long expires = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count() + 10000;
                std::string sig = hmac_sha256(apiSecret, apiKey + std::to_string(expires));

                json auth = { {"op", "auth"}, {"args", {apiKey, std::to_string(expires), sig}} };
                client.send(hdl, auth.dump(), websocketpp::frame::opcode::text);

                json sub = { {"op", "subscribe"}, {"args", {"order", "position"}} };
                client.send(hdl, sub.dump(), websocketpp::frame::opcode::text);
            }
            else {
                json sub = {
                    {"op", "subscribe"},
                    {"args", {
                        "tickers.BTCUSDT","tickers.ETHUSDT",
                        "tickers.ADAUSDT","tickers.DOTUSDT",
                        "tickers.LINKUSDT","tickers.SOLUSDT"
                    }}
                };
                client.send(hdl, sub.dump(), websocketpp::frame::opcode::text);
            }

            // Heartbeat
            std::thread([this, hdl]() {
                while (running) {
                    std::this_thread::sleep_for(std::chrono::seconds(20));
                    try {
                        client.send(hdl, R"({"op":"ping"})", websocketpp::frame::opcode::text);
                    }
                    catch (...) {
                        break;
                    }
                }
                }).detach();
            });

        // Fail / close handlers trigger reconnect
        client.set_fail_handler([this](websocketpp::connection_hdl) {
            std::cerr << "[WS] Connection failed, scheduling reconnect..." << std::endl;
            scheduleReconnect();
            });

        client.set_close_handler([this](websocketpp::connection_hdl) {
            std::cerr << "[WS] Connection closed, scheduling reconnect..." << std::endl;
            scheduleReconnect();
            });
    }

    void scheduleReconnect() {
        if (reconnecting.exchange(true)) return; // already reconnecting
        std::thread([this]() {
            int delay = 5;
            while (running) {
                std::this_thread::sleep_for(std::chrono::seconds(delay));
                std::cerr << "[WS] Attempting reconnect..." << std::endl;
                try {
                    client.stop_perpetual();
                    client.reset();
                    client.init_asio();
                    setupHandlers();
                    client.start_perpetual();
                    connectEndpoints();
                    reconnecting = false;
                    std::cerr << "[WS] Reconnect successful" << std::endl;
                    return;
                }
                catch (...) {
                    delay = std::min(delay + 5, 60);
                }
            }
            reconnecting = false;
            }).detach();
    }

    void run() {
        client.start_perpetual();
        setupHandlers();
        connectEndpoints();
        client.run();
    }

public:
    WsClient(const std::string& key, const std::string& secret, bool testnet)
        : apiKey(key), apiSecret(secret), useTestnet(testnet),
        running(false), reconnecting(false) {
        client.init_asio();
        client.set_access_channels(websocketpp::log::alevel::none);
        client.clear_access_channels(websocketpp::log::alevel::none);
        client.set_tls_init_handler([](websocketpp::connection_hdl) {
            namespace asio = websocketpp::lib::asio;
            auto ctx = std::make_shared<asio::ssl::context>(asio::ssl::context::tlsv12);
            ctx->set_default_verify_paths();
            ctx->set_verify_mode(asio::ssl::verify_none);
            return ctx;
            });
    }

    ~WsClient() { stop(); }

    void setOnPublicMessage(std::function<void(const json&)> cb) { onPublicMsg = cb; }
    void setOnPrivateMessage(std::function<void(const json&)> cb) { onPrivateMsg = cb; }

    void start() {
        if (running) return;
        running = true;
        wsThread = std::thread(&WsClient::run, this);
    }

    void stop() {
        running = false;
        try { client.stop_perpetual(); }
        catch (...) {}
        if (wsThread.joinable()) wsThread.join();
    }
};
