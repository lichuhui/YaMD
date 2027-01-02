<div align="center">

# YaMD

**C99 ネイティブのデスクトップ Markdown エディター · Typora を機能ベースラインに**

開いてすぐ書ける。マークアップは自動で隠れ、ファイルは常にプレーンな Markdown。

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · [繁體中文](README.zh-TW.md) · **日本語** · [한국어](README.ko.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **早期開発段階です（v0.3.23、2027-01-01 時点）。** Windows x64、macOS arm64、Linux x86_64 向けパッケージを提供しています。主要な編集、ワークスペース、エクスポート/インポート、環境設定は利用可能で、アプリ内自動更新は現在 Windows のみ対応しています。M7 の数式/図表のソース編集、参照レイアウトスナップショット、1 億回のファジング、目視照合承認はすべて完了しています。M9 の参照ソフトによる目視確認、1.0 の性能/安定性の受け入れ基準の検証は進行中です。機能や挙動は変わる可能性があります。

## ダウンロードとインストール

最新版は [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest) から：

| ファイル | 説明 |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Windows 10 1809+ / 11 x64 用インストーラー：`%LOCALAPPDATA%\Programs\YaMD` にインストール（管理者権限不要）、スタートメニュー ショートカット、任意のデスクトップ ショートカット、アンインストーラーを作成。`.md` 関連付けは登録しません |
| `YaMD-0.3.23-win64-portable.zip` | Windows ポータブル版：展開して `yamd.exe` を直接実行 |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64（Ubuntu 20.04+ など）用パッケージ：`sudo apt install ./yamd-0.3.23-Linux-x86_64.deb` で `/usr/bin/yamd`、`.desktop` エントリ、PNG/SVG アイコンを導入 |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Linux x86_64 ポータブル版：展開して `usr/bin/yamd` を実行。デスクトップ エントリ、アイコン、ドキュメント同梱 |
| `YaMD-0.3.23-macOS-arm64.dmg` | macOS 12+ Apple Silicon 用ディスク イメージ：マウントして `YaMD.app` をアプリケーションへドラッグ。ad-hoc 署名のため初回は右クリック → 開く |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | macOS 12+ Apple Silicon ポータブル版：展開して `bin/yamd` または `YaMD.app/Contents/MacOS/yamd` を実行 |

Windows パッケージには `vcruntime140.dll` を同梱しています。v0.1.0 には更新機能がないため 0.3.23 へは手動アップグレードが必要です。0.2.0 以降は Windows でアプリ内更新を確認・インストールできます。Linux / macOS は新版を手動でダウンロードして更新してください。全リリース資産に SHA-256 ダイジェストが付いています。

## YaMD とは

YaMD は [CUI](https://github.com/yappologistic/CUI) 上に C99 で書かれたデスクトップ Markdown エディターです。Typora 1.14.18 を機能ベースラインとし、「開いてすぐ書ける・マークアップが自動で隠れる・ファイルは普通のファイルのまま」という体験を保ちつつ、起動速度、メモリ使用量、安定性を厳しい要件としています。

ブラウザー エンジンを持たず、常駐プロセスもなく、テレメトリーも収集しません。文書が参照するリモート画像を、ローカル キャッシュにないときだけ一度取得する以外はネットワーク アクセスを行いません（手動の更新確認、または自動更新を有効にした場合を除く）。文書は常にディスク上のプレーン テキストで、レイアウト、カーソル、選択範囲はソースから導出されるため、保存で書式が失われることはありません。

**対象**：ローカル フォルダーで書籍原稿、論文、技術文書、ナレッジベースを書く人。Typora から移行し、ファイルやテーマを変換せずに使いたい人。起動速度と大きな文書での快適さを重視する人。

**対象外**：モバイル、Web 版、クラウド同期とアカウント、ネイティブ コードを読み込むプラグイン、文書内スクリプト、テレメトリー。

## 現在できること

| 分野 | 実装済みの能力 |
|---|---|
| 執筆体験 | WYSIWYG 編集（レンダリング / 展開 / 編集の 3 状態）、ソース ビュー、読み取り専用モード。プレビューはソースから導出。自動保存、10 秒ごとの復元スナップショット、外部変更の検出と保存前の競合通知、クラッシュ後の復元 |
| Markdown | CommonMark 0.31.2 の全 652 例に合格。GFM の表、タスク リスト、取り消し線、リンク自動認識、tagfilter。Front Matter、コールアウト、上下付き文字とハイライト、絵文字、脚注、目次などの Typora 拡張を解析 |
| 表とコード ブロック | 表の作成/編集、セル移動と行/列の追加削除、列幅ドラッグ、行/列のドラッグ並べ替え、ホバー ツールバーとドラッグ ハンドル。フェンス付きコードの構文ハイライト（内蔵 30+ 言語、行単位の増量セッションとバックグラウンド分割、行番号、折り返し、言語入力と補完、カスタム文法、テーマ配色） |
| 画像 | 挿入、サイズ変更、参照更新、破損プレースホルダーとゴミ箱連携。ローカルおよびキャッシュ済みリモート画像の表示。PNG（Wuffs）、JPEG（libjpeg-turbo）、WebP、AVIF（dav1d）、SVG（resvg）、GIF/BMP/TGA デコード。アップロード プリセットとキャンセル可能なアップロード |
| 数式と図表 | 数式（分数、根号、行列、番号付けと `\ref`）と図表（フローチャート、シーケンス図）の組版。読書ビュー、PDF、画像、HTML（インライン SVG）のエクスポートで描画。数式/図表の編集 UI は改善中 |
| ファイルとワークスペース | 複数タブとドラッグ並べ替え、未保存タブの閉じる確認、セッションとウィンドウ状態の復元、左ペインのファイル ツリー/ファイル一覧/アウトライン/検索/バックリンク、クイック オープン（`Ctrl+P`）、新規ウィンドウ、ファイル ツリー操作（新規/名前変更/複製/ゴミ箱へ/パスをコピー/エクスプローラーで表示）、コマンド ライン `--new` / `--reopen-file` / `--new-window` |
| エクスポートとインポート | HTML、PDF、PNG/JPEG 画像、DOCX、ODT、RTF、ePub、LaTeX、MediaWiki へのエクスポート。設定、バックグラウンド実行とキャンセル、選択範囲の切り抜き、カスタム エクスポート メニュー、外部コマンド エクスポート。HTML、LaTeX、DOCX、ePub、OPML、reStructuredText、Org、MediaWiki、DokuWiki、Textile の組み込みインポート |
| カスタマイズと多言語 | 環境設定 9 セクション（General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts）。カスタム キー バインド（`keybindings.jsonc`）と競合検出。括弧の自動補完とスマート パンクチュエーション。`themes/` テーマ ファイル（CSS サブセット、`<テーマ>.css` → `base.user.css` → `<テーマ>.user.css` のカスケードとホット リロード）。UI 内蔵の簡体字中国語と英語（693 文字列）、`<設定ディレクトリ>/lang/<id>.json` 言語パック、システム言語の自動選択 |
| 自動更新 | **Help > Check for Updates...** で GitHub Release を確認し、リリース ノート、ダウンロード進捗、キャンセルを表示。ダウンロード後にリリース資産の SHA-256 ダイジェストで検証しアトミックに保存。**Restart and Install** は終了後にサイレントで上書きインストールし再起動（Windows）。環境設定 General で起動時の自動確認を有効化可能（既定はオフ） |

## 自動更新

- 起動時の自動確認は既定でオフ。**Preferences > General > Check for updates automatically** で有効にできます。有効時は起動時に静かに確認し、新しいバージョンがある場合のみ通知します。最新・失敗時は表示しません。
- 手動確認：**Help > Check for Updates...**。確認中、最新済み、新バージョンあり（リリース ノート付き）、ダウンロード進捗とキャンセル、再起動でインストール、エラーと再試行の各状態をダイアログで表示します。
- 更新プログラムは Release の `*setup.exe` 資産を優先し、ポータブル zip は無視します。ダウンロード前に資産の SHA-256 ダイジェスト（GitHub の `digest`）を必須とし、ダウンロード後にサイズと SHA-256 を検証、失敗時は既存ファイルを上書きしません。ダイジェストのないリリースはダウンロードを拒否します。
- サイレント インストールは別プロセスの PowerShell ヘルパーが行います。現在のプロセスの終了を待ってから `/S` でインストールし、`%LOCALAPPDATA%\Programs\YaMD\yamd.exe` を再起動します。macOS/Linux ビルドでは対象外と表示します。

## プラットフォームと動作要件

| プラットフォーム | 状態 |
|---|---|
| Windows 10 1809+ / 11 x64 | インストーラーとポータブル版。編集、エクスポート、インポート、自動更新のすべて |
| macOS 12+（Apple Silicon） | `.dmg` / `.tar.gz` を提供（`.app` バンドルと icns アイコン）。編集・エクスポート・インポートは完全対応、自動更新は未対応 |
| Linux x86_64（Ubuntu 20.04+） | `.deb` / `.tar.gz` を提供（デスクトップ エントリとアイコン）。編集・エクスポート・インポートは完全対応、自動更新は未対応 |

## 品質と検証

- テスト スイート：ローカル `yamd_tests` **533 ケース / 44,012 チェック、すべて合格**（数は開発に伴い変化）。
- 解析：CommonMark 0.31.2 **652/652**、UAX #29 書記素クラスタ テスト、1000 万回のテキスト ファズ、100 万回の編集モデル ファズ、24 時間 ASan ソーク（累計 86,503.7 秒 / 1.63 億操作、アサーション失敗とサニタイザー報告なし）。
- 性能：ウォーム スタート、初回フレーム、大文書の編集/開く/保存、エクスポート、スクロールに数値ゲート。計測ツールと基準は `tools/bench/` と `tests/data/`。
- CI：Windows MSVC、Linux GCC/Clang、macOS Clang のビルドとテスト、サニタイザー ビルド、性能ゲート。リリース ワークフローが 3 プラットフォームのパッケージを検証して GitHub Releases へアップロードします。

これらは現在のワークスペースでの記録です。1.0 の基準と証拠は [docs/05-nfr.md](docs/05-nfr.md) と `docs/verification/` を参照してください。

## 設計原則

1. **ファイルがデータである。** 文書は常にディスク上のプレーン テキスト。独自データベースを持たず、依頼なく内容を書き換えません。
2. **ソースが唯一の真実。** レイアウト、カーソル、選択範囲はソース オフセットから導出。すべての操作は元に戻せるソース変更で、保存で書式は失われません。
3. **ユーザーのファイルを失わない、壊さない。** データ安全性 > 機能 > 性能 > 見た目。
4. **待たせない。** 文書が大きくなっても開く、入力、スクロール、検索が固まらない。終わらない処理は分割してバックグラウンドへ。
5. **システムに負担をかけない。** 常駐プロセスなし、システム設定の変更なし。必要なローカル I/O と明示的なネットワーク操作のみ。
6. **計測できて初めて完了。** 各機能に受け入れテスト、各非機能要件に数値基準。

## アーキテクチャ

```text
UI 層         shell · editor · render · ui_cui        （CUI を呼ぶ唯一の層）
   ↓
コア層        cmd · model · md · text · layout · font  （ウィンドウなしでテスト可能）
   ↓
サービス層    file · workspace · io · search · config
   ↓
プラットフォーム層  Win32 · Cocoa · X11 · フォント · クリップボード
```

| 設計 | 方法 | 重要な理由 |
|---|---|---|
| ソースが唯一の真実 | 文書モデルはソースのみ保持し、レイアウト、カーソル、選択をソース オフセットから導出 | 保存で書式が劣化しない。元に戻すはソース変更。Typora ファイルと直接互換 |
| ピース テーブル + 順序付き行インデックス | 原文と挿入部をピースで保持し、編集後にインデックスを遅延再構築 | 編集で全文を移動しない。大きな文書の行検索は対数時間 |
| ビューポート組版 | ビューポート付近のブロックだけ解析・組版・描画し、他は推定高さ | 1 フレームの処理が文書長と切り離される |
| 増量解析とハイライト | 変更範囲からダーティ ブロックだけ再解析。コード ハイライトはブロック単位で増量し背景で分割 | 入力遅延が文書サイズに比例して増えない |
| C99 + CUI | ウィンドウ、メニュー、タブは CUI。組版、エディター、パーサーは自作 | Chromium/Node なし。起動経路とクラッシュ面を制御 |
| アトミック保存 | 同一ディレクトリの一時ファイルを書き込み後、アトミックに置換。定期復元スナップショット | 中断しても元ファイルを壊さない |
| テスト可能なアーキテクチャ | コア層は CUI に依存しない。テストは入力を注入し、描画を読み取り、非表示ウィンドウを撮影 | 仕様テスト、ファズ、CI ゲートを自動実行可能 |

サードパーティ コンポーネントは `third_party/` に固定。バージョン、ライセンス、ビルド対象は [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)。

## ロードマップ

| マイルストーン | 状態 |
|---|---|
| M0 基盤 · M1 テキスト コア · M2 Markdown 解析 | 完了（M1 は機能と検証が完了、最終受け入れ待ち） |
| M3 組版と描画 · M4 WYSIWYG · M5 ファイルとワークスペース · M6 表/コード/画像/環境設定 | 主要部分が完了：テキスト組版と画像描画、編集状態機械、コマンド/IME コミット経路、ファイルとワークスペースのループ、表/コード ハイライト/画像操作、環境設定 9 セクションと i18n |
| M7 数式と図表 · M8 編集効率 | M7 の組版コア、ライブプレビュー付きソース編集、エラー位置表示、300/60 参照スナップショット、1 億回ファジング、目視照合承認はすべて完了。M8 の括弧自動補完とスマート パンクチュエーションは実装済み |
| M9 インポート/エクスポート · M10 カスタマイズ | 9 種類のエクスポート形式（画像含む）、10 種類の組み込みインポート、外部コマンド エクスポート、カスタム キー バインド、UI 言語と言語パックを実装。M9 の参照ソフト目視確認は進行中 |
| M11 強化とリリース | Windows インストーラー/ポータブル版、macOS `.app`/`.dmg`、Linux `.deb`/`.tar.gz`、アプリアイコン/About ダイアログ、Windows アプリ内自動更新を実装。Linux/macOS の自動更新とその他の強化は今後 |

## ビルドと実行

### 依存関係

- CMake 3.20 以上
- C99 コンパイラー：MSVC 2022、GCC または Clang
- Rust 1.89+ と Cargo：resvg の静的 C ABI（`third_party/resvg-capi`）をビルド
- Linux：iconv（glibc 付属）
- NASM/Meson/pkg-config 不要：dav1d は C ソースから、libjpeg-turbo は SIMD を無効化して ExternalProject でビルド
- テストには中国語フォントが必要：Windows は Microsoft YaHei、macOS は PingFang、最小 Linux は `fonts-wqy-microhei` または `fonts-noto-cjk`
- CUI と画像デコーダーは `third_party/` に固定。別途インストールやネットワーク接続は不要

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

### 実行

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Windows の Ninja では `build\bin\yamd.exe`、Visual Studio などのマルチ構成ジェネレーターでは `build\bin\RelWithDebInfo\yamd.exe` です。

クロックの揺れが大きい環境では `YAMD_TEST_TIMING=0` でフレーム時間を出力しつつ P99/フレーム落ち判定を無効化、`-DYAMD_BENCH_GATE=OFF` で性能ゲートを無効化、サニタイザー ビルドは `-DYAMD_SANITIZE=ON` を指定します。

## 設定の場所

- 設定：`%APPDATA%\YaMD\config.jsonc`（Linux/macOS は `$XDG_CONFIG_HOME/yamd/config.jsonc` または `~/.config/yamd/config.jsonc`、`YAMD_CONFIG` で上書き可能）
- 言語パック：`<設定ディレクトリ>/lang/<id>.json`
- テーマ：`<設定ディレクトリ>/themes/`
- 画像キャッシュ：既定は `<設定ディレクトリ>/cache/images/`、環境設定または設定ファイルの `image_cache_dir` で変更可能
- ダウンロードした更新インストーラー：`<設定ディレクトリ>/updates/`

## プロジェクト構成

```text
src/
  core/       テキスト コア、文書モデル、Markdown パーサー、コマンド テーブル、組版、フォント、数式と図表
  service/    ファイル入出力、設定、テーマ、構文ハイライト、画像デコードとキャッシュ、インポート/エクスポート、更新と SHA-256
  shell/      UI：ウィンドウ シェル、キャンバス エディター、更新ダイアログ、環境設定
  app/        アプリ ライフサイクル、タブ、ワークスペース、バックグラウンド タスク
  support/    メモリ プール、時計、ログ、パスとプラットフォーム補助
tests/        単体、統合、仕様、インタラクション テストとフィクスチャ
  data/       CommonMark 0.31.2、UAX #29、性能ベースライン
tools/        ベンチマーク、データセット、ファズ、リリース パッケージング（NSIS）、変異テスト
third_party/  CUI 1.6.0 と画像デコーダー（固定バージョン）
docs/         製品、機能マトリクス、インタラクション、アーキテクチャ、NFR、TDD、リスク、検証レポート
```

## ドキュメント

| ドキュメント | 内容 |
|---|---|
| [01 製品スコープ](docs/01-product-scope.md) | 対象、範囲、非目標、Typora との明示的な差異 |
| [02 機能マトリクス](docs/02-feature-matrix.md) | 159 機能の項目別比較、優先度、マイルストーン |
| [03 インタラクションとレイアウト](docs/03-interaction-layout.md) | ウィンドウ構造、表示状態、メニューとショートカット |
| [04 アーキテクチャとデータ モデル](docs/04-architecture.md) | 層、データ モデル、スレッド、CUI の不足、テーマと拡張 |
| [05 非機能要件](docs/05-nfr.md) | 起動、遅延、メモリ、安定性、安全の数値基準 |
| [06 TDD 計画](docs/06-tdd-plan.md) | マイルストーンごとのレッド-グリーン-リファクタリング手順と受け入れ基準 |
| [07 リスクと優先度](docs/07-risks-and-priorities.md) | 優先度判定、削減順序、リスクと対策 |
| [検証レポート](docs/verification/) | M0–M7 の進捗、カバレッジ、性能、受け入れ記録 |

機能 ID は `FR-領域-番号`、非機能 ID は `NFR-領域-番号`、テスト ケース ID は `TC-領域-番号`、マイルストーンは M0–M11。番号規則とテスト レベルは [06 §6.3](docs/06-tdd-plan.md) を参照。

## 開発への参加

プロジェクトは早期で、インターフェースとドキュメントは急速に変化しています。送信前に [04 §4.1](docs/04-architecture.md) と [06 §6.2](docs/06-tdd-plan.md) を読み、次を確認してください：

- ローカルで `ctest` が通る；
- バグ修正には、先に失敗し修正後に通るテストを添える；
- コア層は CUI を呼ばない。新しい UI の CUI 呼び出しは `ui_cui` アダプター層に置く。

## ライセンス

YaMD は [MIT ライセンス](LICENSE) で公開されています。Copyright (c) 2026 YaMD contributors。著作権とライセンスの表示を複製物に保持すれば、商用を含めて自由に使用、変更、再配布できます。`third_party/cui/` は CUI 1.6.0（固定コミット `29d34e4`、同じく MIT）。その他のサードパーティの出典、バージョン、ライセンスは [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md) に記載しています。

## 参考

- [CUI](https://github.com/yappologistic/CUI)：ウィンドウ、ウィジェット、自描画キャンバス、テスト インターフェース
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/)：Markdown 解析の受け入れ基準
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0：書記素クラスタ分割
- [Typora ドキュメント](https://support.typora.io/)：機能ベースライン
