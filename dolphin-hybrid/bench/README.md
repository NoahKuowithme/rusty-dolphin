# Dolphin 1 萬與 10 萬筆檔案測試

[實測表](results.md) · [原始數據](samples.jsonl) · [產生表格](report.py)

測量對象是 Dolphin 自己的檔案模型與容量計算元件。這些時間涵蓋本機 KIO 列舉和 Qt 模型更新，未包含整個應用程式啟動、縮圖、畫面繪製、RustyFiles 外掛或 Baloo 全文搜尋。

## 比較條件

- 原版取自 [KDE 26.08.1 發行檔](https://download.kde.org/stable/release-service/26.08.1/src/dolphin-26.08.1.tar.xz)。build.sh 先驗 SHA-256。混合版以相同來源套入本倉庫 214c5b1 的模型、篩選器、容量 worker 與 Rust 程式碼。兩版在獨立目錄編譯，僅替換測試入口，drivers.sh 核對各自的 libdolphinprivate 路徑。
- Ubuntu 26.10、Intel Core Ultra 5 125H、18 邏輯 CPU、ext4、Qt 6.11.2、GCC 15.3、Rust 1.101。兩版 C++ 皆為 Release、-O2、-DNDEBUG，皆啟用 Baloo 編譯選項。混合版 Rust 使用專案原有 -O。未調整電源策略或清除核心快取。
- 兩個平面目錄各有 10,000 和 100,000 個真實一般檔案。每檔 64 bytes，檔名為輪替的 a 到 z、六位序號和 .txt，以固定亂數種子打亂建立順序。兩版共用唯讀資料。無子目錄、圖片、大檔案、網路儲存或多語系檔名。
- 每筆獨立啟動 bwrap、暫存 HOME 和私有 D-Bus，Qt 使用 offscreen。每個規模每版先暖身一次（pair 0，不計入），再量 6 組，每組各跑一次。奇數組原版先，偶數組混合版先。屬暖快取比較，桌面背景工作與 CPU 調度會造成波動。

## 計時與正確性

1. 先讓各版 KDirectoryContentsCounterWorker 完整掃描一次，計時含同步回傳。核對檔案數和邏輯容量，再用另一個程序測模型。
2. KFileItemModel 從 loadDirectory 到 directoryLoadingCompleted，包含依檔名升序排列。切換降序另計，包含資料列與索引更新。每次都在計時外逐筆比對完整順序。
3. 從第 0 列開始，用中間列的完整檔名做首次鍵盤跳檔。再從第 0 列開始，各查一次均勻分布的 100 個完整檔名，逐筆核對位置。這是資料未變動時的重複查找，未模擬使用者逐字輸入。
4. 套用純文字篩選 42，接著清除篩選。各自計時並逐筆核對結果。還原涉及重新插入和排序。峰值 RSS 取自模型測試程序 getrusage，包含驗證清單與 Qt 記憶體，不包含其他程序。
5. Graphify 用於追蹤 [模型](../source/src/kitemviews/kfileitemmodel.cpp)、[容量 worker](../source/src/kitemviews/private/kdirectorycontentscounterworker.cpp) 和 Rust 入口。實際連結以 ldd 及 nm 核對。原版的大型字串排序可用多執行緒，混合版在超過 100 筆時採 Rust 單執行緒穩定合併排序，沿用 Qt 比較規則。演算法與索引策略同時改變，無法將差距單獨歸因於語言。

## 重跑

在 dolphin-hybrid 下執行，需先備妥專案的 KDE 開發依賴（deps/usr 和 integration/deps/usr）、上列發行檔 dolphin.tar.xz、CMake、Ninja、Qt6、Rust、Python 3、bubblewrap 和 dbus-run-session。腳本不會安裝元件。

```bash
bash bench/build.sh
bash bench/drivers.sh
python3 bench/fixtures.py
python3 bench/run.py
python3 bench/report.py bench/work/samples.jsonl
```

bench/work 只放本機建置、測試資料及量測輸出。重測前請先將已有的 bench/work/samples.jsonl 改名保留，腳本不覆寫它。若只想重算已發布的統計，執行 `python3 bench/report.py bench/samples.jsonl`。

## 本次觀察

兩種規模下，載入、切換降序、連續跳檔和清除篩選均為混合版 6 組用時較低。10 萬筆的載入時間波動明顯，原版介於 1.80 至 4.16 秒，混合版介於 1.56 至 3.19 秒，不能將中位數當作每次使用的保證。

首次鍵盤查找需要建索引，兩種規模均為混合版 6 組用時較高。最值得保留的是反覆跳檔和排序的改善。若要改善只查一次的情境，可另測延後建立索引的策略。容量掃描在不同規模下的變化方向相反，這組結果不足以證明穩定加速。
