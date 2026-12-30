# Baloo 與 Konsole 測試

在 dolphin-hybrid 目錄使用已備妥的 Dolphin 建置環境。另需 Ubuntu 26.10 amd64 的 Baloo 6.29.0 執行庫、balooctl6、baloosearch6、liblmdb-dev、Qt 6、curl 和 xclip。

```sh
bash integration/prepare.sh
bash integration/test-index.sh
bash verify.sh
```

prepare.sh 依 debs/uris 的版本與 SHA-512，把 Baloo 開發檔及 Konsole KPart 解到 integration/deps。初始化測試資料庫用的標頭來自 [KDE Baloo v6.29.0](https://github.com/KDE/baloo/tree/v6.29.0/src/engine)，用 headers.sha256 核對。Baloo Engine 採私有 API，更新版本需重新檢查。未安裝套件或啟用背景服務。

gui.sh 在隔離的 Xvfb 內驗證內容查詢、Ctrl+F 產生的 baloosearch URL、F4 載入 konsolepart.so，以及內嵌 shell 回傳的目前目錄。verify.sh 另需要原有 phase2 測試資料和 Rust Core 靜態庫。

本機深色入口為 bash open-dark.sh，需要 OpalFruitsDark、WhiteSur、KDE 工具列設定及 X11 或 XWayland。每次建立新的 dark-* 測試家目錄，只為 files 裡的範例建立索引。若要測新檔案，可在該目錄按 F4 執行以下指令。

```sh
printf 'more text\n' > sample.txt
balooctl6 index "$PWD/sample.txt"
baloosearch6 -d "$PWD" sample
```

測試不會自動更新其他檔案的索引。工作目錄以外的主機檔案可供讀取，請只在 files 內操作。這不是執行不受信任程式的安全沙箱。
