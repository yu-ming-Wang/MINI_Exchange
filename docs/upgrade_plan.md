# MINI_Exchange 升級計畫

狀態：規劃草案，尚未開始實作。此文件依目前工作目錄的程式碼盤點與已重現問題制定；不代表所有功能已完成。

## 1. 專案定位與目標

將專案完善成「中頻系統化股票策略的研究與模擬交易平台」：Python 負責資料研究與結果驗證，C++ 負責事件處理、增量特徵、訊號、目標持倉、訂單狀態與風控。

對應使用者提供的 Millennium REQ-29606：

| JD 能力 | 專案證據 |
| --- | --- |
| C++ real-time feature / signal engine | 每股票獨立狀態、增量更新、版本化參數與可重現訊號 |
| Python / Polars research layer | 研究版特徵、策略參考實作、資料檢查與分析 |
| Arrow 跨語言互通 | 明確 schema、批次交換與 C++ / Python round-trip 驗證 |
| Shared execution integration | ExecutionAdapter、訂單與成交事件、錯誤情境模擬 |
| Position tracking / risk monitoring | 實際與未成交曝險、帳務對帳、拒單原因與 kill switch |
| Market data / networking | 行情 adapter、重播、後續 UDP feed handler 與恢復測試 |
| Performance / engineering | 正確性測試、sanitizers、profiling、可重跑 benchmark 與 CI |

JD 沒有指定 HFT、持倉週期或底層行情協定。本專案選擇中頻是實作定位，不宣稱代表該團隊的實際策略。

第一個策略以分鐘 OHLCV 產生訊號，持倉可跨多根 bar；訊號週期與持倉週期分開設定。第一版採 long-only，限制範圍以確保帳務可驗證。

## 2. 已知現況與優先問題

| 現況 | 調整 |
| --- | --- |
| 8 個 Gateway worker 與 MarketFeed 共用只適合 SPSC 的 RingBuffer | 先建立正確的 bounded queue；保留單一狀態擁有者，再以證據決定是否換成多條 SPSC |
| OrderBook 撮合迴圈可能跳過剩餘價位，MARKET 語意未實作 | 修價格／時間優先與部分成交；未支援的類型明確拒絕 |
| 成交記錄與 ZMQ 廣播呼叫目前被註解 | 以明確事件路徑恢復，慢速輸出移到背景 |
| 回測 broker 建構參數與策略 on_bar 介面不相容 | 統一介面與參數，不靠零散例外繞過 |
| 多股票資料逐檔處理、共用策略狀態、缺價格持倉估值為 0 | 統一時間順序、分商品狀態與持續更新的估值快取 |
| breakout 將當前價格納入突破區間 | 用先前完成的窗口比較，再更新窗口 |
| C++ PnL 實際記錄成交金額 | 改為持倉成本、現金、已實現／未實現損益 |
| FastAPI async handler 直接同步 ZMQ recv / queue.get | 改非阻塞橋接、明確 request correlation 與任務生命週期 |
| 回測結果欄位與前端讀取不一致 | 統一結果 schema 與顯示單位 |
| 現有 benchmark 大部分呼叫沒有可成交對手單 | 依路徑建立成功處理與空路徑分開的測試 |
| 有硬編碼憑證與已追蹤的 DB 密碼設定 | 改環境設定與無秘密的範例；有效憑證由擁有者輪替，歷史清理另行處理 |

保留現有未提交變更。實作前後比對差異，不直接覆寫整個工作目錄，也不把舊二進位檔當成目前原始碼已通過驗證的證據。

## 3. 目標架構

```text
歷史 CSV / Parquet ─→ ReplayAdapter ─┐
即時行情來源 ───────→ LiveAdapter ───┤
                                   ↓
                       標準化事件 / 順序與有效性檢查
                                   ↓
                     C++ 單一狀態擁有者的事件迴圈
                     Features → Signals → TargetPosition
                                   ↓
                         Portfolio / OMS / PreTradeRisk
                                   ↓
                            ExecutionAdapter
                          ↙                  ↘
              BarExecutionSimulator    OrderBookSimulator
                          ↘                  ↙
                         OrderUpdate / Fill → 帳務更新
                                   ↓
                           有界背景結果／監控通道
                       ↙                        ↘
             Python / Polars / Arrow          FastAPI / React
```

兩種模擬器共用訂單／回報介面，但成交假設分開：分鐘 K 線模擬器用明確的 bar 成交規則；現有委託簿模擬器測試訂單互動與撮合。不能用 OHLCV 還原真實逐筆委託簿。

Python 不進入逐事件決策熱路徑。Arrow 用於研究資料與批次結果交換；第一版不要求每筆行情或訂單都轉成 Arrow。

## 4. 共通設計規則

- 商品使用 SymbolId 與對照表；價格使用整數 tick，數量與金額運算檢查範圍與四捨五入規則。
- 事件至少包含 schema version、event type、source、symbol、event time 與 source sequence；執行期間另記單調時鐘的接收／處理時間。
- 回測時間與效能計時分開。不可把跨機器單調時鐘相減，也不可把掛單等候對手單的時間當核心計算耗時。
- 每個商品有獨立特徵與策略狀態；單一事件迴圈持有 OMS、持倉與風控狀態，避免多處同時修改。
- 相同時間戳使用固定的階段與排序規則；資料亂序、重複、缺失與未知商品有明確政策。
- 決策輸出為版本化 Signal / TargetPosition，再由組合與執行邏輯決定訂單。
- 目標差額需考慮實際持倉與有效未成交委託；相同目標不應反覆送出重複訂單。
- 每個有界佇列定義滿載政策：訂單不可默默丟棄；行情遺失需要使狀態失效並觸發恢復；監控可限流但必須計數。
- 所有績效結果附帶資料來源、期間、參數、費用、滑價、成交模型與版本，避免把工程測試當策略獲利證據。

## 5. 七個實作階段

### 階段 1：核心正確性與建置基礎

工作：

- 修復 queue 並行問題、撮合 iterator、價格時間優先與部分成交。
- 驗證商品、數量、價格、訂單類型與重複 ID；定義 accepted 的精確意義。
- 修 MarketFeed 的 detached thread 與安全關閉；停止接單、喚醒等待、處理或明確標記剩餘事件、join 後釋放資源。
- 建立 CMake / CTest，Python pytest 與基本 CI；依環境執行 ASan / UBSan / TSan。
- 清除程式對硬編碼憑證的依賴，提供設定範例。

驗收：

- 單價位、多價位、部分成交、不可成交與 FIFO 案例符合預期。
- 每張訂單滿足「原始量 = 成交量 + 有效剩餘量 + 已取消／失效量」。
- 並行入隊測試能驗證已接受 ID 完整且唯一；並行提交順序另依序列化規則驗證。
- 啟停、滿佇列與空佇列情境在測試時限內退出。

### 階段 2：統一事件與確定性行情重播

工作：

- 定義 MarketBar、Signal、TargetPosition、OrderRequest、OrderUpdate、Fill 與 RiskEvent。
- 載入現有 CSV，檢查欄位、時間單位、商品名稱、重複資料與缺失值。
- 多股票按事件時間合併，固定同時刻事件順序；交易所時區與 UTC 轉換明確。
- 支援加速重播與模擬即時重播，兩者使用同一份核心邏輯。

驗收：固定輸入、參數與版本的重播結果一致；順序錯誤與無效資料有明確診斷。

### 階段 3：C++ Feature / Signal Engine

工作：

- 第一版實作每商品獨立的 rolling mean / return；其他特徵依需要增加。
- 實作一個均線交叉參考策略，將短期／長期窗口與目標股數設為參數。
- 定義 warm-up、缺 bar、交易時段與策略停用行為。
- 用狀態轉換產生目標持倉，避免每根 bar 無條件加碼。
- 紀錄特徵、訊號、目標與參數版本以便追溯。

驗收：人工可計算的小資料案例正確；跨商品沒有狀態污染；未完成 warm-up 不產生交易。

### 階段 4：OMS、持倉、帳務與風控

工作：

- 建立本地訂單狀態與合法轉移：pending、accepted、partially filled、filled、cancel pending、canceled、rejected 等。
- 使用 client order ID、execution ID 做對應與成交去重；cancel pending 期間保留曝險，接受可能先到的成交。
- 更新現金、數量、平均成本、已實現／未實現損益與費用。
- 建立最新價格快取；缺價不以 0 估值，採拒絕交易或標記估值不完整的明確政策。
- 加入單筆數量／金額、單商品持倉、總曝險、現金與行情過期限制。
- 第一版採 long-only；未成交買單保留資金／曝險，未成交賣單保留可賣數量。
- kill switch 停止新風險並提出撤單；實際撤單完成前持續追蹤委託與成交。

驗收：正常成交、部分成交、拒單、取消競態與重複成交回報都有測試；每次事件後可對帳，預期違規被阻擋並留下原因。

### 階段 5：研究橋接與可信回測

工作：

- 修 Python 回測介面、資料路徑、多商品時間排序與帳務問題。
- 建立 Polars 參考實作，明確指定窗口邊界、warm-up、null、時區與數值誤差。
- 制定 Arrow schema，加入 CSV → Parquet 轉換與批次輸出。
- 先做 Arrow IPC 的 C++ / Python round-trip；若加入同程序 binding，再評估 C Data Interface 與 buffer lifetime，不預設全程 zero-copy。
- 收盤後才能使用該 bar 的完整資料；由此產生的訂單最早在下一根該商品可用 bar 的 open 模擬成交。
- 以明確的時間階段處理多商品開盤成交、收盤估值與新訊號；未到達的 open / close 不可讀取。
- 第一版以整股 market order、可設定費用／滑價與容量假設開始；沒有下一根 bar 的訂單不虛構成交。
- 輸出 final equity、total return、drawdown、trade count 與有效估值狀態；Sharpe 只有在報酬取樣頻率與年化規則明確時才報告。

驗收：Python 與 C++ 逐事件／逐 bar 比對；帳務以明確單位精確比對，浮點特徵用定義的容差；下一根 bar 成交、最後一根 bar、多商品與缺價案例通過。

### 階段 6：即時 networking 與執行恢復

工作：

- 行情接入可替換 ReplayAdapter / UDP adapter；UDP simulator 使用版本化 binary message，明確 endian、長度與邊界檢查。
- 每個來源／channel 追蹤 sequence、重複、亂序與 gap，區分來源 epoch／session。
- 定義重傳／snapshot 恢復流程與恢復期間的 buffering 政策；重新一致前阻擋依賴該行情的新風險。
- 訂單通道延續現有 ZeroMQ over TCP；測試 framing、request correlation、逾時、backpressure 與重連。
- 逾時視為狀態不確定，先查詢／對帳，不直接當成拒單並重送。
- 模擬執行平台提供訂單與成交 snapshot，讓 OMS 能在重連後同步。
- 修復 FastAPI 阻塞、API import 與任務清理；補 UI 錯誤處理和正確 ACK 判讀。

驗收：故障注入可重現漏包、重複、亂序、斷線及回報延遲；恢復前後資料與訂單狀態可核對。

限制：UDP simulator 證明自訂協定與恢復設計，不宣稱已接入真實交易所或 Millennium 平台。

### 階段 7：效能、可觀察性與求職交付

工作：

- 分開測量行情解析、特徵更新、訊號、風控決策、queue wait、ACK RTT 與端到端路徑。
- 分開報告可成交／不可成交、成功／拒絕、正常／高負載場景。
- 提供固定速率與 burst 的負載，記錄 queue depth、drop / reject / timeout；補 open-loop 測試，避免只用等待 ACK 後才送下一筆的負載隱藏排隊。
- 報告 throughput、p50 / p95 / p99、CPU、記憶體與分配行為，附硬體、OS、編譯參數、樣本量與 warm-up。
- 用 profiling 證據決定是否做預配置、cache layout、CPU affinity 或 queue 替換，保留前後同條件比較。
- React 展示訊號、持倉、訂單、風控與狀態；背景輸出不阻塞決策迴圈。
- 完善 CI、架構文件、操作指令、資料來源與限制、benchmark 報告與履歷描述。

驗收：乾淨環境可依文件建置、測試與示範；效能結論與實際測量邊界一致；只描述已完成且可驗證的功能。

## 6. 兩天版本：範圍與時間盒

兩天目標是可驗證的小型垂直切片，不是完成上述所有階段。以下以兩個專注工作日為規劃假設；實際速度取決於依賴、編譯與測試結果，不預先保證完成。

| 時段 | 必做 | 驗收門檻 |
| --- | --- | --- |
| Day 1 上午 | 階段 1 關鍵撮合與 queue 修復、建置和測試 | 關鍵正確性測試通過；未通過就縮減後續功能 |
| Day 1 下午 | 最小事件模型、CSV 重播、一個 C++ 策略 | 固定輸入能重現訊號；架構支援多商品，先用單商品驗收 |
| Day 2 上午 | 基本 OMS、long-only 風控、下一根 bar 成交與帳務 | 訂單到成交到持倉可對帳；另加小型雙商品案例 |
| Day 2 下午 | Python 參考比對、基本 benchmark、文件與示範 | 一條指令跑示範與測試，輸出有明確假設 |

兩天版必做：

- 一個策略、一套已說明假設的 bar 成交模型。
- 實際／未成交曝險、正確資金與持倉、基本風控與拒單原因。
- 小型固定資料 fixture、可重現結果、C++ / Python 比對。
- CLI 結果與簡明報告，保留已知限制。

時間允許才做：

- 將 Python 參考計算改為 Polars，加入 Parquet 輸出。
- 最小 CI workflow 與簡單結果頁；建置和測試指令本身仍為必做。

後續版本：

- C++ / Python Arrow 完整互通與 ownership 測試。
- UDP feed handler、漏包恢復、執行重連與完整 OMS 競態。
- 進階 profiling、長時間壓測與豐富前端。

若時間不足，依序縮減 UI、策略數量、效能調校與資料格式整合；保留訂單／帳務正確性、無前視偏誤與明確限制。

## 7. 建議檔案組織

以下為目標責任分組，不要求第一天大量搬移既有檔案。

```text
engine/
  include/          # event types / features / signals / OMS / risk / execution
  src/              # C++ implementations、adapter 與入口
  tests/            # CTest：撮合、帳務、風控、事件排序
  benchmarks/       # 固定負載與 benchmark runner
research/           # 後續加入 Polars reference、資料轉換與結果比對
backtest/           # 整理現有 Python 模擬與分析，避免重複策略定義
services/           # 工作排程與 API bridge
tests/fixtures/     # 小型合成資料與預期結果，可納入 Git
docs/               # 架構、操作、schema、benchmark 與限制
frontend/           # 狀態與結果觀察介面
```

## 8. 最終交付與驗收清單

- [ ] 建置／測試／示範各有一條明確指令，缺依賴有說明。
- [ ] 撮合、queue、訂單、風控、帳務與回測時間語意有實質測試。
- [ ] Python / C++ 參考結果可核對，差異可定位到商品與時間。
- [ ] 異常資料與網路故障不會默默產生看似有效的交易結果。
- [ ] 資料與策略參數版本、費用、滑價與成交假設寫入輸出。
- [ ] 效能報告沒有混合不同路徑、空撮合與成功成交，沒有把掛單等待稱為計算耗時。
- [ ] 原始碼不含有效秘密；示範不依賴個人絕對路徑或舊二進位檔。
- [ ] README 說明已完成範圍與限制，區分模擬、真實接入與未實作項目。

下一個具體行動：從階段 1 的現有撮合與 queue 問題開始，先提交可審閱的修正與驗證結果；本文件不代表已開始執行程式碼改造。
