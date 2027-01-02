# C++ OrderBook 核心正確性調整

## 資料型別

| 資料 | 調整後 | 規則 |
| --- | --- | --- |
| 價格 | `Price`，內含 `int64_t` | 每單位 0.0001；只能明確從整數單位或十進位文字建立 |
| 商品最小跳動 | 每個 book 的 `Price tick_size` | 預設 0.01；這是本模擬器設定，可逐商品設定，不宣稱涵蓋所有市場規則 |
| 訂單與成交數量 | `Quantity = int64_t` | 訂單必須 > 0；book 的 queued + pending + resting 總數量限制為 INT64_MAX |
| 訂單 ID | `OrderId = uint64_t` | 0 無效；網路 ID 限制為 1..INT64_MAX；上半範圍保留給內建模擬行情 |
| 方向 | `enum class Side` | Buy / Sell，拒絕未知 enum 值 |
| 類型 | `enum class OrderType` | 目前只接受 LIMIT；MARKET 明確拒絕 |
| ingress 時間 | `TimestampNs = uint64_t` | 單調時鐘奈秒；所有建構路徑初始化為 0 |

範例：`Price::from_decimal("150.50")` 的底層值為 1,505,000，但對外仍輸出 `150.5000`，不輸出內部縮放單位。

價格解析不經過 double，拒絕負數、NaN、Infinity、科學記號、尾隨垃圾、超過四位小數與超出範圍的數字。不會默默四捨五入 off-tick 訂單。

價格比較與深度加總均使用整數。現有 `PortfolioManager` 的舊報表仍明確轉為 double 記錄成交金額；它不是完整持倉成本／PnL 帳務，後續另行改造。

## 儲存結構與撮合語意

```text
OrderBook（商品名稱、tick size）
  bids: map<Price, PriceLevel, greater<Price>>
  asks: map<Price, PriceLevel, less<Price>>
  PriceLevel:
    total: Quantity
    orders: deque<RestingOrder {OrderId, Quantity remaining}>
```

保留價位排序與同價 FIFO。商品字串、方向與價格不再重複存在每張 resting order。

- `add_order()` 驗證、保留 ID 並排入 pending arrival queue。
- `match()` 按 arrival 順序，逐張將新訂單與已存在的對手單撮合，再將剩餘量掛簿。
- 成交價使用 resting maker 的價格；買賣方向對稱。
- Snapshot 只代表已處理的 resting book，不包含尚未 match 的 pending arrivals。
- 空 bid / ask 以 `std::optional<Price>` 表示；Gateway JSON 使用 `null`。
- 同一個 book 在其生命週期內不可重用已成交 ID；EngineManager 在所有商品間維護全域 ID 唯一性。
- ID、成交紀錄與時間戳目前保留到程序結束；session rollover、持久化與有界保留政策尚未加入。
- `OrderBookOptimized` 本身是單一擁有者模型，外部須序列化；`EngineManager` 提供 mutex 保護。

此結構尚未提供撤單索引、修改單、帳戶或 self-trade prevention；不是完整 OMS。

## 入隊、執行緒與停止流程

原本 RingBuffer 的索引雖然是 atomic，多 producer 仍可能同時寫入相同 slot。正式路徑改用 mutex 保護的 `BoundedQueue`，容量 65,536，作為正確性基準。

`lockfree_ringbuffer.hpp` 只保留舊名稱的來源相容 alias；其實作不是 lock-free，效能報告不可沿用舊結論。

`EngineManager::enqueue_order()` 在同一把鎖下驗證商品／tick／數量、保留全域 ID 與容量，再 push。滿載或已關閉時回傳 false，且撤回保留；caller 可重試。Matcher 只處理已入隊通知所對應的 admission-owned copy。

多個 worker 同時提交相同 ID，只有一筆可成功入隊。這個鎖定設計是安全基準，後續再用 profiling 決定分片或 SPSC 拆分。

Matcher 每批最多取 1,024 張後執行撮合，避免持續入流使撮合飢餓。關閉時先停止並 join producers，再關閉 queue，最後由 matcher drain 已入隊訂單。

MarketFeed 不再 detach；stop / destructor 會 join。資料源結束不再修改全域 running，使其他來源與 Gateway 能繼續運作。合成 ID 改為 atomic 單調遞增；不再用隨機 ID 或忽略 queue full。

MarketFeed 目前仍是合成訂單示範，不是無前視偏誤的策略回測成交模型。

## 協定與相容性

對外文字格式仍為：

```text
ORDER|123|AAPL|1|150.50|10|LIMIT
```

- 整數、方向、欄位數及類型使用嚴格解析；商品依已註冊的 instrument 設定驗證。
- 支援 ZeroMQ DEALER 與 REQ envelope；多餘 multipart frame 會完整 drain 並回錯誤，避免破壞下一則訊息。
- 入隊成功回 `status: "queued"`，表示驗證與 ID 保留完成，不代表已撮合或成交。
- ACK 的 best prices 與 depth 在同一把鎖下取得，但 snapshot 不保證包含本次剛入隊的訂單。
- 錯誤目前回 `status: "error", message: "bad_order"`；具體原因記錄在引擎 log，後續再提供穩定的拒單代碼。
- 空簿價格由 0 改為 null；JSON 價格仍為貨幣金額。
- C++ constructor 改為 `Order(id, symbol, Side::Buy, Price::from_decimal("150.50"), qty)`，不再接受 bool / double。
- JSON 大整數在 JavaScript 超過 2^53-1 時有精度限制；目前網頁產生的時間戳 ID 仍在範圍內，後續 schema 應以字串承載大型 ID。

## 建置與驗證

從專案根目錄執行，輸出放在 /tmp，避免覆寫原有 engine_main：

```bash
cmake -S engine -B /tmp/mini_exchange_core_build -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/mini_exchange_core_build -j 4
ctest --test-dir /tmp/mini_exchange_core_build --output-on-failure
python -B engine/tests/gateway_smoke.py /tmp/mini_exchange_core_build/engine_server
```

完整 server 需要 cppzmq、libzmq 與 librdkafka；獨立核心測試可設 `-DBUILD_EXCHANGE_SERVER=OFF`。Gateway smoke 額外需要 pyzmq、本機 socket 權限與可用的 8787 / 9999 port；只寫暫存目錄並關閉自己啟動的程序。

記憶體與未定義行為檢查：

```bash
cmake -S engine -B /tmp/mini_exchange_core_asan -DBUILD_EXCHANGE_SERVER=OFF -DENABLE_ASAN_UBSAN=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/mini_exchange_core_asan -j 4
ctest --test-dir /tmp/mini_exchange_core_asan --output-on-failure
```

ThreadSanitizer 請用另一個 build 目錄與 `-DENABLE_TSAN=ON`，不與 ASan 混用。本環境首次執行 TSan 在測試啟動前出現 `unexpected memory mapping`，因此不能宣稱 TSan 通過。

測試內容：

- 十進位價格解析、最大值、非法格式、tick 與 enum 驗證。
- 買賣雙向價格／時間優先、跨價位部分成交、maker price 與深度加總。
- 3 組 seed、共 12,000 張訂單對照獨立 flat-list 參考撮合器，批次檢查 fills 與整本深度。
- 全域重複 ID、queued ID 保留、滿載／關閉的 rollback 與容量回收。
- 8 producer / 4 consumer、80,000 筆事件，檢查恰好處理一次。
- Feed 缺檔、精確價格、唯一 ID、join、restart 與來源結束不關閉全程序。
- 真實 ZeroMQ 連線驗證 queued、拒單、深度、8 client 重複 ID 競爭、REQ / DEALER、multipart 恢復與 SIGINT 停機。

benchmark_matching 已改成每個 timed sell 都有可成交對手方，且包含 staging + match。此次工作不對外宣稱新的延遲數字；舊報告不可直接代表新實作。

本次實際驗證：完整 server 建置與兩項 CTest 通過；核心與 feed 測試在 ASan / UBSan（包含 leak 檢查）下通過。Sandbox 內的 LeakSanitizer 因 ptrace 限制無法結束，取得授權後在 sandbox 外重跑通過。TSan 則因前述 memory mapping 錯誤未能完成驗證。
