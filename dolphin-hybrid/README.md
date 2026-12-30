# Dolphin 26.08.1 混合版實驗

原始碼取自 [KDE 發行檔](https://download.kde.org/stable/release-service/26.08.1/src/dolphin-26.08.1.tar.xz)，本機 SHA-256 為 f5635feff84e7070d35342d6defb46e9b42ff1c44e3896635f4bd9f43da947c1。debs/uris 保存 Ubuntu 開發套件版本與雜湊，僅解開到 deps，連結現有系統函式庫。

## 功能界線

- source/src/kitemviews/private/kfileitemmodelfilter.cpp 的 matchesPattern 在純文字模式直接呼叫 filter.rs。Qt 提供 UTF-16 與原有小寫轉換。保留預設 Glob、Regex、MIME、Ctrl+F、KIO。測試設定才預選純文字。
- source/src/CMakeLists.txt 將 PIC Rust 物件連入 dolphinprivate。Graphify 的 map/graphify-out/graph.html 供導覽，跨語言連結另以 nm、objdump 與 KDE 測試驗證。
- plugin 是另外編譯的 Rust Core 外掛副本，只接受 /hybrid/bin/dolphin。使用工作目錄既有 rust-core/target/release/librfcore.a。已加入 [Baloo 和 Konsole KPart](integration/README.md)，仍未編入 PackageKitQt6。
- [效能測試](bench/README.md)分開量測載入、排序、鍵盤跳檔、篩選還原與容量掃描。Rust 的逐窗比對在高度重複的長字串可能較慢。

## 在目前工作目錄重測

```bash
cd dolphin-hybrid
bash verify.sh
```

沿用此機的 deps、Qt 與 Rust Core。測試在 bwrap、Xvfb 及獨立 D-Bus 下執行，使用暫存家目錄與 Breeze Light。截圖和日誌在每次新增的 gui-* 資料夾。比較視窗直接擷取視窗本身，避免 Xvfb 根視窗截圖顯示黑塊。測試結束後隔離視窗自動消失，無須還原桌面設定。

本目錄的程式碼與修改以 GPL-2.0-or-later 釋出；Dolphin 原始授權見 `source/COPYING` 與 `source/LICENSES/`。測試資料、建置輸出與日誌未納入版控。

## 第二階段

- walk.rs 控制遍歷、深度、隱藏項目、取消、進度和統計。C++ 使用原本 FTS 取得目錄資料及檔案系統邊界。容量沿用 Dolphin 對有配置區塊之一般檔案加總邏輯大小的做法，硬連結每個名稱各算一次。
- sort.rs 對超過 100 筆的排序區間執行單執行緒穩定合併排序。Qt 負責比較規則及原有預排序。暫存配置失敗時回原演算法。舊版字串排序可用多執行緒，[降序實測](bench/results.md)包含模型更新時間。
- index.rs 對目前顯示清單延遲建立鍵盤跳檔索引。Qt 去除重音並摺疊大小寫，Rust 依首個 UTF-16 單元分桶、二分定位起始列並回繞。Qt 核對完整前綴。增刪、重排及資料改變時重建索引。沒有寫入磁碟索引，Ctrl+F 仍由 KIO 處理。
- phase2/count.sh 將原版與新版 worker 對照，phase2/verify.log 包含測試結果。新模型變更私有類別布局，測試時須將同次編譯的程式及私有庫一起使用。不要覆蓋系統函式庫。
