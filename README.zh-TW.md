<div align="center">

# YaMD

**原生 C99 桌面 Markdown 編輯器 · 以 Typora 為功能基線**

開啟即寫，標記自動隱藏，檔案始終是普通 Markdown。

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · **繁體中文** · [日本語](README.ja.md) · [한국어](README.ko.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **專案處於早期開發階段（v0.3.23，狀態截至 2027-01-01）。** Windows x64、macOS arm64 與 Linux x86_64 均已提供安裝套件，主要編輯、工作區、匯出/匯入、偏好設定功能已可用，應用內自動更新目前僅支援 Windows；M7 公式/圖表原始碼編輯互動、對照快照、1 億次模糊測試與人工對照簽核均已通過，M9 參考軟體人工抽檢等收尾工作與 1.0 效能/穩定性門檻驗收仍在進行。功能與行為可能變化。

## 下載與安裝

從 [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest) 下載最新版本：

| 檔案 | 說明 |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Windows 10 1809+ / 11 x64 安裝程式：安裝到 `%LOCALAPPDATA%\Programs\YaMD`（免管理員權限），建立開始功能表捷徑、可選桌面捷徑與解除安裝程式；不註冊 `.md` 檔案關聯 |
| `YaMD-0.3.23-win64-portable.zip` | Windows 免安裝版：解壓縮後直接執行 `yamd.exe` |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64（Ubuntu 20.04+ 等）安裝套件：`sudo apt install ./yamd-0.3.23-Linux-x86_64.deb`，安裝 `/usr/bin/yamd`、`.desktop` 桌面入口與 PNG/SVG 圖示 |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Linux x86_64 免安裝版：解壓縮後執行 `usr/bin/yamd`，同樣含桌面入口、圖示與文件 |
| `YaMD-0.3.23-macOS-arm64.dmg` | macOS 12+ Apple Silicon 磁碟映像：掛載後將 `YaMD.app` 拖到「應用程式」；ad-hoc 簽章，首次開啟需右鍵 → 開啟 |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | macOS 12+ Apple Silicon 免安裝版：解壓縮後可執行 `bin/yamd` 或 `YaMD.app/Contents/MacOS/yamd` |

兩個 Windows 套件都內建 `vcruntime140.dll`，無需另裝 VC 執行階段。v0.1.0 不含更新器，需手動升級到 0.3.23；從 0.2.0 起可在 Windows 應用程式內檢查並安裝後續更新。Linux / macOS 需手動下載新版本升級；所有發佈資產均在 Release 中附 SHA-256 摘要可供核對。

## YaMD 是什麼

YaMD 是一款用 C99 撰寫、基於 [CUI](https://github.com/yappologistic/CUI) 的桌面 Markdown 編輯器。它以 Typora 1.14.18 為功能基線，目標是在保留「開啟即寫、標記自動隱藏、檔案就是普通檔案」的寫作體驗的同時，把啟動速度、記憶體佔用與穩定性作為硬指標。

它不攜帶瀏覽器引擎、不常駐背景、不收集遙測；除文件引用的遠端圖片可在缺失時下載一次到本機快取外，不主動發起網路請求（手動檢查更新或開啟自動更新除外）。文件始終是磁碟上的普通文字檔；排版、游標與選取範圍都由原始碼推導，儲存時沒有「匯出回 Markdown」的格式損耗。

**適合**：用本機資料夾寫書稿、論文、技術文件與知識庫的人；從 Typora 遷移、希望檔案與主題無需轉換的人；在意啟動速度與大文件流暢度的人。

**不做**：行動版、網頁版、雲端同步與帳號系統、可載入原生程式碼的外掛、文件內嵌指令碼、遙測。

## 現在能做什麼

| 領域 | 已交付能力 |
|---|---|
| 寫作體驗 | 所見即所得編輯（渲染態 / 展開態 / 編輯態）、原始碼檢視、唯讀模式，即時預覽由原始碼推導；自動儲存、每 10 秒恢復快照、外部修改偵測與儲存前衝突提示、崩潰後恢復 |
| Markdown | CommonMark 0.31.2 全部 652 個範例通過；GFM 表格、工作清單、刪除線、裸連結、tagfilter；Front Matter、提示區塊、上下標與高亮、Emoji、註腳、目錄等 Typora 擴充解析 |
| 表格與程式碼區塊 | 表格建立/編輯、儲存格導覽與增刪行列、拖曳欄寬與行列排序、懸浮工具列與滑鼠拖曳手柄；圍欄程式碼語法高亮（內建 30+ 常用語言，逐行增量工作階段與背景分片高亮、行號、自動換行、語言輸入與補全、自訂語法與主題配色） |
| 圖片 | 插入、縮放、引用更新、損壞佔位與移至資源回收筒聯動；本機與快取遠端圖片閱讀；PNG（Wuffs）、JPEG（libjpeg-turbo）、WebP、AVIF（dav1d）、SVG（resvg）、GIF/BMP/TGA 解碼；上傳預設與可取消上傳 |
| 公式與圖表 | 公式（分式、根式、矩陣、編號與 `\ref`）與圖表（流程圖、時序圖）排版，在閱讀檢視、PDF 匯出、圖片匯出與 HTML（內嵌 SVG）匯出中渲染；公式/圖表的編輯互動仍在完善 |
| 檔案與工作區 | 多分頁與拖曳排序、分頁關閉前未儲存詢問、工作階段與視窗狀態恢復、左欄檔案樹/檔案清單/大綱/搜尋/反向連結五個面板、快速開啟（`Ctrl+P`）、新視窗、檔案樹操作（新增/重新命名/複製/移至資源回收筒/複製路徑/在檔案管理員顯示）、命令列 `--new` / `--reopen-file` / `--new-window` |
| 匯出與匯入 | 匯出 HTML、PDF、PNG/JPEG 圖片、DOCX、ODT、RTF、ePub、LaTeX、MediaWiki，支援匯出設定、背景匯出與取消、選取範圍裁剪、自訂匯出選單與外部命令匯出；內建匯入 HTML、LaTeX、DOCX、ePub、OPML、reStructuredText、Org、MediaWiki、DokuWiki、Textile |
| 自訂與在地化 | 偏好設定九個分區（General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts）；自訂鍵位（`keybindings.jsonc`）與衝突偵測；自動配對、智慧標點；`themes/` 主題檔案（CSS 子集、`<主題>.css` → `base.user.css` → `<主題>.user.css` 級聯與熱重載）；介面內建簡體中文與英文（693 條文案），支援 `<設定目錄>/lang/<id>.json` 語言包與系統語言自動選擇 |
| 自動更新 | **Help > Check for Updates...** 手動檢查 GitHub Release，彈窗顯示版本說明、下載進度與取消；安裝程式下載完成後依發行資產 SHA-256 摘要校驗並原子寫入；**Restart and Install** 結束後靜默覆蓋安裝並重啟（Windows）。偏好設定 General 頁可開啟啟動時自動檢查（預設關閉） |

## 自動更新

- 預設關閉自動檢查；可在 **Preferences > General > Check for updates automatically** 開啟。開啟後啟動時靜默檢查，只有發現新版本才提示，已是最新或檢查失敗時不打擾。
- 手動檢查：**Help > Check for Updates...**。以視窗彈窗展示檢查中、已是最新、發現新版本（Release Notes）、下載進度與取消、已就緒重啟安裝、失敗重試。
- 更新器優先選擇 Release 中 `*setup.exe` 資產，忽略可攜式 zip；下載前要求發行資產帶 SHA-256 摘要（GitHub Release 資產 `digest`），下載後校驗大小與 SHA-256，校驗失敗不覆蓋舊檔案。缺少摘要的發行會被拒絕下載。
- 靜默安裝由獨立 PowerShell 輔助指令碼完成：等待目前處理程序結束後以 `/S` 安裝並重啟 `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`。macOS/Linux 建置會提示該平台暫不可用。

## 平台與執行需求

| 平台 | 狀態 |
|---|---|
| Windows 10 1809+ / 11 x64 | 提供安裝程式與可攜式套件；完整編輯、匯出、匯入與自動更新 |
| macOS 12+（Apple Silicon） | 提供 `.dmg` 與 `.tar.gz`（含 `.app` bundle 與 icns 圖示）；完整編輯、匯出、匯入；自動更新暫不可用 |
| Linux x86_64（Ubuntu 20.04+） | 提供 `.deb` 與 `.tar.gz`（含桌面入口與圖示）；完整編輯、匯出、匯入；自動更新暫不可用 |

## 品質與驗證

- 測試套件：本機 `yamd_tests` **533 個案例 / 44,012 項檢查全部通過**（測試數隨開發變化）。
- 解析：CommonMark 0.31.2 規範測試 **652/652** 通過；UAX #29 字素叢測試；1000 萬次文字模糊測試與 100 萬次編輯模型模糊測試；24 小時 ASan 浸泡（累計 86,503.7 秒 / 1.63 億次操作，無斷言失敗、無消毒器報告）。
- 效能：熱啟動、首幀、大文件編輯/開啟/儲存、匯出、捲動等帶數值門檻；量測工具與基線位於 `tools/bench/` 與 `tests/data/`。
- CI：Windows MSVC、Linux GCC/Clang、macOS Clang 三平台建置與測試，另含消毒器建置與效能門檻；發佈工作流會建置、驗證並上傳三平台桌面套件至 GitHub Release。

這些是目前工作區紀錄；1.0 驗收門檻與完整證據見 [docs/05-nfr.md](docs/05-nfr.md) 與 `docs/verification/`。

## 設計原則

1. **檔案就是資料。** 文件始終是磁碟上的普通文字檔；不維護私有資料庫，不改使用者沒有要求修改的內容。
2. **原始碼是唯一事實。** 排版、游標、選取範圍都由原始碼推導；任何操作都是一次可復原的原始碼修改，儲存沒有格式損耗。
3. **絕不弄丟或弄壞使用者檔案。** 資料安全優先於功能，功能優先於效能，效能優先於外觀。
4. **不等待。** 開啟、輸入、捲動、搜尋都不因文件變大而卡住；做不完的工作切片放到背景。
5. **不增加系統負擔。** 不常駐背景處理程序，不修改系統設定；只做文件必要的本機檔案與明確網路操作。
6. **可量測才算完成。** 每項功能有驗收案例，每項非功能需求有數值門檻。

## 技術架構

```text
介面層  shell · editor · render · ui_cui        （唯一呼叫 CUI）
   ↓
核心層  cmd · model · md · text · layout · font  （無視窗可測試）
   ↓
服務層  file · workspace · io · search · config
   ↓
平台層  Win32 · Cocoa · X11 · 字型 · 剪貼簿
```

| 設計 | 做法 | 為什麼重要 |
|---|---|---|
| 原始碼唯一事實 | 文件模型只存原始碼；排版、游標、選取由原始碼位移推導 | 儲存無格式損耗；復原就是原始碼事務；與 Typora 檔案直接互通 |
| 片段表 + 有序行索引 | 原文與新增段分片儲存，編輯後惰性重建行索引 | 編輯不搬移全文；大文件行定位為對數時間 |
| 視口排版 | 只解析、排版、繪製視口附近的區塊，其餘區塊按估算高度 | 每幀工作量與文件長度解耦 |
| 增量解析與高亮 | 按修改範圍重解析髒區塊；程式碼高亮按區塊增量並在背景分片計算 | 輸入延遲不隨文件變大 |
| 原生 C99 + CUI | 視窗、選單、分頁使用 CUI；排版、編輯器、解析器自研 | 不帶 Chromium/Node；啟動路徑與崩潰面可控 |
| 原子儲存 | 同目錄暫存檔寫入後原子替換；定時恢復快照 | 中斷不損壞原檔案 |
| 可測試架構 | 核心層不依賴 CUI；測試可注入輸入、讀回繪製、用隱藏視窗截圖 | 規範測試、模糊測試與 CI 門檻可自動執行 |

第三方元件固定在 `third_party/`，版本、授權與建置目標見 [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)。

## 路線圖

| 里程碑 | 狀態 |
|---|---|
| M0 工程基線 · M1 文字核心 · M2 Markdown 解析 | 完成（M1 功能與驗證完成，待最終驗收） |
| M3 排版與渲染 · M4 所見即所得 · M5 檔案與工作區 · M6 表格/程式碼/圖片/偏好設定 | 主體完成：文字排版與圖片渲染、編輯狀態機、命令/輸入法提交、檔案與工作區循環、表格/程式碼高亮/圖片互動、偏好設定九個分區與 i18n 已落地 |
| M7 公式與圖表 · M8 編輯效率 | M7 排版核心、原始碼編輯與即時預覽、錯誤位置提示、300/60 對照快照、1 億次模糊測試與人工對照簽核均已完成；M8 自動配對與智慧標點已落地 |
| M9 匯入匯出 · M10 自訂 | 匯出九類格式（含圖片）與內建十種格式匯入、外部命令匯出、自訂鍵位、介面語言與語言包已落地；M9 參考軟體人工抽檢進行中 |
| M11 加固與發佈 | Windows 安裝程式/可攜式套件、macOS `.app`/`.dmg`、Linux `.deb`/`.tar.gz`、應用圖示/關於彈窗、Windows 應用內自動更新已落地；Linux/macOS 自動更新與其餘加固項待做 |

## 建置與執行

### 相依套件

- CMake 3.20 以上
- C99 編譯器：MSVC 2022、GCC 或 Clang
- Rust 1.89+ 與 Cargo：建置 resvg 的靜態 C ABI（`third_party/resvg-capi`）
- Linux：iconv（glibc 內建）
- 不需要 NASM/Meson/pkg-config：dav1d 以 C 原始碼編譯，libjpeg-turbo 關閉 SIMD 並用其 ExternalProject 建置
- 測試需要中文字型：Windows 用微軟正黑體/雅黑，macOS 用蘋方；最小 Linux 環境安裝 `fonts-wqy-microhei` 或 `fonts-noto-cjk`
- CUI 與全部圖片解碼器已固定在 `third_party/`，無需單獨安裝，也不需要網路

### Windows（MSVC + Ninja）

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### 執行

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Windows 使用 Ninja 時程式在 `build\bin\yamd.exe`；多組態產生器（如 Visual Studio）在 `build\bin\RelWithDebInfo\yamd.exe`。

時鐘雜訊較大的機器可用 `YAMD_TEST_TIMING=0` 保留幀時間輸出但不判 P99/掉幀門檻；或用 `-DYAMD_BENCH_GATE=OFF` 關閉效能門檻；消毒器建置用 `-DYAMD_SANITIZE=ON`。

## 設定位置

- 設定：`%APPDATA%\YaMD\config.jsonc`（Linux/macOS 為 `$XDG_CONFIG_HOME/yamd/config.jsonc` 或 `~/.config/yamd/config.jsonc`，可用 `YAMD_CONFIG` 覆蓋）
- 語言包：`<設定目錄>/lang/<id>.json`
- 主題：`<設定目錄>/themes/`
- 圖片快取：預設 `<設定目錄>/cache/images/`，可在偏好設定或設定檔的 `image_cache_dir` 修改
- 下載的更新安裝程式：`<設定目錄>/updates/`

## 專案結構

```text
src/
  core/       文字核心、文件模型、Markdown 解析、命令表、排版、字型、公式與圖表
  service/    檔案讀寫、設定、主題、語法高亮、圖片解碼與快取、匯入匯出、更新與 SHA-256
  shell/      介面：外殼、畫布編輯、更新彈窗、偏好設定
  app/        應用程式生命週期、多分頁、工作區與背景任務
  support/    記憶體池、時鐘、日誌、路徑與平台輔助
tests/        單元、整合、規範、互動測試與測試資料
  data/       CommonMark 0.31.2、UAX #29、效能基線
tools/        基準、資料集、模糊測試、發佈封裝（NSIS）與變異測試
third_party/  CUI 1.6.0 與圖片解碼器（固定版本）
docs/         產品、功能矩陣、互動、架構、NFR、TDD、風險與驗證報告
```

## 文件

| 文件 | 內容 |
|---|---|
| [01 產品定位與範圍](docs/01-product-scope.md) | 為誰做、做到什麼程度、明確不做什麼、與 Typora 的約定差異 |
| [02 功能清單與對標矩陣](docs/02-feature-matrix.md) | 159 項功能的逐項對照、優先級與里程碑 |
| [03 互動與版面](docs/03-interaction-layout.md) | 視窗結構、顯示狀態、選單與快速鍵 |
| [04 架構與資料模型](docs/04-architecture.md) | 分層、資料模型、執行緒、CUI 缺口、主題與擴充 |
| [05 非功能需求](docs/05-nfr.md) | 啟動、延遲、記憶體、穩定性、安全的數值門檻 |
| [06 TDD 開發計畫](docs/06-tdd-plan.md) | 里程碑紅-綠-重構序列與驗收標準 |
| [07 風險與優先級](docs/07-risks-and-priorities.md) | 優先級判定、裁剪順序、風險與應對 |
| [驗證報告目錄](docs/verification/) | M0–M7 進展、覆蓋率、效能與驗收紀錄 |

功能編號為 `FR-域-序號`，非功能編號為 `NFR-域-序號`，測試案例編號為 `TC-域-序號`，里程碑為 M0–M11。編號規則與測試層級見 [06 的 6.3 節](docs/06-tdd-plan.md)。

## 參與開發

專案處於早期，介面與文件仍在快速變化。提交前請先讀 [04 的 4.1 節](docs/04-architecture.md) 與 [06 的 6.2 節](docs/06-tdd-plan.md)，並確保：

- `ctest` 在本機通過；
- 缺陷修復附帶一個先失敗、後通過的測試；
- 核心層不呼叫 CUI；新增介面 CUI 呼叫放在 `ui_cui` 適配層。

## 授權

YaMD 以 [MIT 授權](LICENSE) 發布，Copyright (c) 2026 YaMD contributors。你可以自由使用、修改與再散布，包含商業用途，只需在副本中保留版權聲明與授權聲明。`third_party/cui/` 是 CUI 1.6.0（固定提交 `29d34e4`），同為 MIT 授權；其餘第三方元件的來源、版本與授權見 [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)。

## 參考

- [CUI](https://github.com/yappologistic/CUI)：視窗、控制項、自繪畫布與測試介面
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/)：Markdown 解析驗收依據
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0：字素叢分段
- [Typora 文件](https://support.typora.io/)：功能對標基線
