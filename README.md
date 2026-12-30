# Rusty Dolphin

Dolphin 26.08.1 混合版實驗：保留 KDE Dolphin 的 Qt 介面與事件流程，把部分核心工作交給 Rust，並附上連結 Rust Core 的 `rftools` 外掛副本。

## 內容

- [`dolphin-hybrid/`](dolphin-hybrid/)：KDE Dolphin 26.08.1 原始碼（取自 [KDE 發行檔](https://download.kde.org/stable/release-service/26.08.1/src/dolphin-26.08.1.tar.xz)）與混合版修改。
  - `filter.rs`：純文字模式的名稱過濾（`matchesPattern`），Qt 提供 UTF-16 與原本的大小寫轉換。
  - `engine.rs`、`walk.rs`、`sort.rs`、`index.rs`：目錄遍歷、排序與鍵盤跳檔索引。
  - `plugin/`：連結 `rust-core` 的 `rftools` 外掛副本，只接受混合版 Dolphin。
  - Graphify 導覽圖在 `dolphin-hybrid/map/graphify-out/graph.html`。
- [`rust-core/`](rust-core/)：Rust 靜態庫 `rfcore`（C ABI：檔案比對、重複檔分組、目錄掃描、封面讀取、索引）與 `qt/` 內使用它的外掛原始碼。

## 效能比較

[1 萬與 10 萬筆實測](dolphin-hybrid/bench/results.md) · [重跑方法與範圍](dolphin-hybrid/bench/README.md) · [逐輪數據](dolphin-hybrid/bench/samples.jsonl)

## 建置與測試

需要 Dolphin 26.08.1 對應的 Qt 6、KF6 開發套件、Rust 與 CMake/Ninja。`dolphin-hybrid/debs/uris` 記錄使用的 Ubuntu 套件版本與雜湊；`dolphin-hybrid/fetch.py` 會下載並解開到 `deps/`。

```sh
cd rusty-dolphin/dolphin-hybrid
bash verify.sh
```

`verify.sh` 沿用工作目錄的 `deps/`、Qt 與 `rust-core/target/release/librfcore.a`；請先建置 `rust-core`（`cargo build --release --locked`）。測試在 bwrap、Xvfb 及獨立 D-Bus 下執行，使用暫存家目錄與 Breeze Light，截圖和日誌會寫入新增的 `gui-*` 資料夾。已加入 [Baloo、BalooWidgets 和 Konsole KPart](dolphin-hybrid/integration/README.md)，建置前請先在 dolphin-hybrid 下執行 `bash integration/prepare.sh`。尚未編入 PackageKitQt6。

- `phase2/count.sh` 可對照原版與新版 worker；測試資料、產物與日誌未納入版控。
- 原版字串排序可用多執行緒，混合版也改變了演算法與索引策略。測試結果只適用於指定的檔案模型操作。
- 新模型變更 Dolphin 私有類別布局，測試時必須使用同次編譯的程式與私有庫，不要覆蓋系統函式庫。

## 授權

- 本專案整體以 **GPL-2.0-or-later** 釋出，見 [LICENSE](LICENSE) 與 [LICENSES/](LICENSES/)。
- `dolphin-hybrid/source/` 為 KDE Dolphin 26.08.1 的修改版，原始的 `COPYING` 與 `LICENSES/` 已保留；修改部分與 Rust 程式碼同樣以 GPL-2.0-or-later 釋出。依 GPL，散布修改版 Dolphin 二進位檔時須同時提供完整對應原始碼與授權條款。
- 功能設計參照 [RustyFiles](https://github.com/gelenmedya/rustyfiles) v1.3.4（MIT License，Copyright (c) 2026 Özer Güzel (gelenmedya)）；本專案未複製其 Rust 原始碼，僅保留致謝。
- `rust-core` 使用的 Rust crates（`sha2`、`symphonia`、`image` 等）依各自授權散布，版本鎖在 `Cargo.lock`。

## 未納入版控

建置輸出（`build/`、`target/`、`plugin-build/`）、`deps/`、`.deb`、下載的原始碼壓縮檔、日誌、截圖、Graphify 快取、測試暫存目錄與 `phase2/data` 測試資料皆未上傳。
