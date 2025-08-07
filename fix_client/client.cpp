#include "quickfix/Application.h"
#include "quickfix/SessionSettings.h"
#include "quickfix/SocketInitiator.h"
#include "quickfix/Session.h"
#include "quickfix/FileStore.h"
#include "quickfix/FileLog.h"
#include "quickfix/fix42/MarketDataIncrementalRefresh.h"
#include <iostream>
#include <thread>
#include <chrono>

class MarketDataClient : public FIX::Application {
public:
    void onCreate(const FIX::SessionID& s) override {
        sessionID = s;
        std::cout << "[FIX Client] 🟢 Created session: " << s << std::endl;
    }

    void onLogon(const FIX::SessionID& s) override {
        std::cout << "[FIX Client] ✅ Logged in to server: " << s << std::endl;
    }

    void onLogout(const FIX::SessionID& s) override {
        std::cout << "[FIX Client] ❌ Logged out: " << s << std::endl;
    }

    void toAdmin(FIX::Message&, const FIX::SessionID&) override {}
    void toApp(FIX::Message&, const FIX::SessionID&) throw(FIX::DoNotSend) override {}
    void fromAdmin(const FIX::Message&, const FIX::SessionID&)
        throw(FIX::FieldNotFound, FIX::IncorrectDataFormat, FIX::IncorrectTagValue, FIX::RejectLogon) override {}

    // ✅ 解析 Market Data Incremental Refresh (35=X)
    void fromApp(const FIX::Message& message, const FIX::SessionID&)
        throw(FIX::FieldNotFound, FIX::IncorrectDataFormat, FIX::IncorrectTagValue, FIX::UnsupportedMessageType) override
    {
        try {
            FIX::MsgType msgType;
            message.getHeader().getField(msgType);

            if (msgType.getValue() == "X") { // 35=X Market Data
                // int groupCount = 0;
                // message.getField(FIX::NoMDEntries(groupCount));
                int groupCount = message.groupCount(268);
                std::cout << "[FIX Client] 📥 Received MarketDataIncrementalRefresh, NoMDEntries=" << groupCount << std::endl;

                for (int i = 1; i <= groupCount; ++i) {
                    FIX::Group group(268, 279);
                    message.getGroup(i, group);

                    // ✅ 欄位定義
                    FIX::MDEntryID entryID;
                    FIX::MDUpdateAction action;
                    FIX::Symbol symbol;
                    FIX::MDEntryType type;
                    FIX::MDEntryPx price;
                    FIX::MDEntrySize size;

                    // ✅ Debug function
                    auto safeGet = [&](auto& field, const char* name) {
                        try {
                            group.getField(field);
                            std::cout << " ✅ " << name << "=" << field.getValue();
                        } catch (const std::exception& e) {
                            std::cerr << " ❌ Field not found: " << name << " (" << e.what() << ")";
                        }
                    };

                    std::cout << "[FIX Client] 🟢 Parsing Entry " << i << ":";
                    // ✅ 依序解析（跟 Server encode 順序一致）
                    safeGet(action, "279(MDUpdateAction)");
                    safeGet(symbol, "55(Symbol)");
                    safeGet(type, "269(MDEntryType)");
                    safeGet(price, "270(MDEntryPx)");
                    safeGet(size, "271(MDEntrySize)");

                    // ✅ 278 在最後 → 用 isSetField 檢查
                    if (group.isSetField(entryID)) {
                        safeGet(entryID, "278(MDEntryID)");
                    } else {
                        std::cout << " ⚠️ 278(MDEntryID) not set";
                    }
                    std::cout << std::endl;
                }
            }
        } catch (std::exception& e) {
            std::cerr << "[FIX Client] ⚠️ Error parsing message: " << e.what() << std::endl;
        }
    }

private:
    FIX::SessionID sessionID;
};

int main(int argc, char** argv) {
    std::string cfg = (argc > 1) ? argv[1] : "client1.cfg";
    try {
        FIX::SessionSettings settings(cfg);
        MarketDataClient app;
        FIX::FileStoreFactory store(settings);
        FIX::FileLogFactory log(settings);
        FIX::SocketInitiator initiator(app, store, settings, log);

        std::cout << "===================================" << std::endl;
        std::cout << " 🚀 FIX Market Data Client Started " << std::endl;
        std::cout << " ✅ Using config: " << cfg << std::endl;
        std::cout << "===================================" << std::endl;

        initiator.start();
        while (true) { std::this_thread::sleep_for(std::chrono::seconds(1)); }
        initiator.stop();
    } catch (std::exception& e) {
        std::cerr << "[ERROR] " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
