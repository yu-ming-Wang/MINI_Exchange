#include "quickfix/Application.h"
#include "quickfix/SessionSettings.h"
#include "quickfix/SocketAcceptor.h"
#include "quickfix/Session.h"
#include "quickfix/FileStore.h"
#include "quickfix/FileLog.h"
#include "quickfix/fix42/MarketDataIncrementalRefresh.h"

#include <pqxx/pqxx>         // ✅ PostgreSQL C++ client
#include <iostream>
#include <thread>
#include <chrono>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <cstring>
#include <nlohmann/json.hpp>
#include <fstream>

const std::string DB_CONFIG_PATH = "/home/yw8988/MINI_Exchange/database/db_config.json";

class MarketDataServer : public FIX::Application {
public:
    MarketDataServer(const std::string& connStr) : dbConnStr(connStr) {}

    void onCreate(const FIX::SessionID&) override {}

    void onLogon(const FIX::SessionID& s) override {
        std::cout << "[FIX Server] ✅ Client logged in: " << s << std::endl;
        if (std::find(sessions.begin(), sessions.end(), s) == sessions.end()) {
            sessions.push_back(s);
        }
    }

    void onLogout(const FIX::SessionID& s) override {
        std::cout << "[FIX Server] ❌ Client logged out: " << s << std::endl;
        sessions.erase(std::remove(sessions.begin(), sessions.end(), s), sessions.end());
    }

    void toAdmin(FIX::Message&, const FIX::SessionID&) override {}
    void toApp(FIX::Message&, const FIX::SessionID&) throw(FIX::DoNotSend) override {}
    void fromAdmin(const FIX::Message&, const FIX::SessionID&)
        throw(FIX::FieldNotFound, FIX::IncorrectDataFormat, FIX::IncorrectTagValue, FIX::RejectLogon) override {}
    void fromApp(const FIX::Message&, const FIX::SessionID&)
        throw(FIX::FieldNotFound, FIX::IncorrectDataFormat, FIX::IncorrectTagValue, FIX::UnsupportedMessageType) override {}

    void startFeed() {
        double price = 150.0;
        int idleCounter = 0;

        while (true) {
            if (!sessions.empty()) {
                price += ((rand() % 200) - 100) * 0.01;
                double volume = 50 + (rand() % 100);

                FIX42::MarketDataIncrementalRefresh msg;
                msg.setField(FIX::MDReqID("MD1"));
                msg.setField(FIX::NoMDEntries(1));

                FIX::Group group(268, 279);
                group.setField(FIX::MDUpdateAction('0'));
                group.setField(FIX::MDEntryID("E1"));
                group.setField(FIX::Symbol("AAPL"));
                group.setField(FIX::MDEntryType('2'));
                group.setField(FIX::MDEntryPx(price));
                group.setField(FIX::MDEntrySize(volume));
                msg.addGroup(group);

                for (const auto& s : sessions) {
                    try {
                        FIX::Session::sendToTarget(msg, s);
                    } catch (const FIX::SessionNotFound&) {
                        std::cerr << "[FIX Server] ⚠️ Session not found: " << s << std::endl;
                    }
                }

                std::cout << "[FIX Server] 📡 Sent AAPL @" << price
                          << " vol=" << volume << " to " << sessions.size() << " clients" << std::endl;

                insertToDB("AAPL", price, volume, '0', "E1");

            } else {
                if (idleCounter % 50 == 0) {
                    std::cout << "[FIX Server] ⏳ Waiting for client connection..." << std::endl;
                }
                idleCounter++;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

private:
    std::vector<FIX::SessionID> sessions;
    std::string dbConnStr;

    void insertToDB(const std::string& symbol, double price, int volume, char action, const std::string& entryID) {
        try {
            pqxx::connection c(dbConnStr);
            pqxx::work txn(c);
            txn.exec_params(
                "INSERT INTO market_data(symbol, price, volume, md_update_action, entry_id) VALUES ($1, $2, $3, $4, $5)",
                symbol, price, volume, std::string(1, action), entryID);
            txn.commit();
            std::cout << "[DB] ✅ Inserted: " << symbol << " " << price << " vol=" << volume << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "[DB] ❌ Insert failed: " << e.what() << std::endl;
        }
    }
};

std::string loadDBConfig(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) {
        throw std::runtime_error("❌ Cannot open config file: " + path);
    }
    nlohmann::json j;
    f >> j;
    std::ostringstream connStr;
    connStr << "host=" << j["host"].get<std::string>()
            << " dbname=" << j["dbname"].get<std::string>()
            << " user=" << j["user"].get<std::string>()
            << " password=" << j["password"].get<std::string>()
            << " port=" << j["port"].get<int>();
    return connStr.str();
}

int main() {
    try {
        std::string connStr = loadDBConfig(DB_CONFIG_PATH);
        FIX::SessionSettings settings("server.cfg");

        MarketDataServer app(connStr);
        FIX::FileStoreFactory store(settings);
        FIX::FileLogFactory log(settings);
        FIX::SocketAcceptor acceptor(app, store, settings, log);

        std::cout << "===================================" << std::endl;
        std::cout << " 🚀 FIX Market Data Server Started " << std::endl;
        std::cout << " ✅ Listening on port 5001..." << std::endl;
        std::cout << "===================================" << std::endl;

        acceptor.start();
        std::thread feedThread([&]() { app.startFeed(); });
        feedThread.join();
        acceptor.stop();
    } catch (std::exception& e) {
        std::cerr << "[ERROR] " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
