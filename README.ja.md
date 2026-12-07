# OpenPeripheralCore

![OpenPeripheralCore — MCU共通HAL・移行・CPU-less研究](docs/assets/peripheral-core-logo-core-bridge.svg)

[![Host checks](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml) [![Exact vendor compilers](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml)

**v0.1.0 Development Preview** · [English（正本）](README.md) · [ドキュメント一覧](docs/README.md) · [対応・検証状況](SUPPORT_MATRIX.md) · [dsPIC33AK FOC + LAN9253 + Lean 4](docs/AK512_FOC_LAN9253_LEAN4.md)

OpenPeripheralCore は、C の共通ペリフェラル契約、Microchip MCU の exact-device
バックエンド、STM32 HAL／CMSIS-Driver のソース移行アダプター、オフラインの技術的な
移行評価をまとめたプロジェクトです。通常の Port Extender、**dsPIC33AK512MPS506
3相 FOC ＋ LAN9253 EtherCAT スレーブ（Lean 4 バイナリ形式検証付き）**、および Q35 の
ランタイム CPU-less 動作研究モデル・参照 RTL を含みます。

初回版は設計・評価・開発参加のための Preview です。**実機検証は
`HIL_NOT_RUN`**。Host テスト、ベンダーコンパイル、形式検証、実機動作を区別して記録します。
各 MCU と評価ボードの制約は [SUPPORT_MATRIX](SUPPORT_MATRIX.md) を確認してください。

## できること

| 領域 | 内容 | 入口 |
| --- | --- | --- |
| Native HAL | GPIO／SPI／I2C／ADC／PWM／FOC／EtherCAT／watchdog／単調増加時刻の契約 | [HAL contract](docs/contracts/HAL_CONTRACT.md) |
| dsPIC33AK FOC + LAN9253 + Lean 4 | `dsPIC33AK512MPS506`（Touch プロファイル準拠）3相 Q15 FOC ＋ LAN9253 EtherCAT ＋ バイナリ直接パッチによる Lean 4.36.0 安全性証明 | [構成・差分・証明結果](docs/AK512_FOC_LAN9253_LEAN4.md) |
| ソース移行 | Native HAL を呼ぶ STM32 HAL／CMSIS-Driver アダプター | [移行アーキテクチャ](docs/migration/ARM_MIGRATION.md) |
| 技術的な移行評価 | オフライン解析、移行上の不足・適合性の評価、レポート生成 | [日本語ガイド](docs/MIGRATION_ACCELERATOR.ja.md) |
| Normal Port Extender | GPIO／PWM／ADC の実験用サービスと評価ボード用の接続 | [構成・ビルド](experimental/normal-port-extender/README.md) |
| Q35 CPU-less 研究 | 動作モデル、参照 RTL、検証、未完成イメージの拒否 | [日本語 README](experimental/q35-cpu-less/README.ja.md) |

レジスタ、クロック、pin mapping、startup は対象 MCU のコードで定義します。
移行アダプターで別のドライバースタックを作らず、共通契約に処理を集約します。

## dsPIC33AK512MPS506 FOC ＋ LAN9253 EtherCAT & Lean 4 バイナリ形式検証

EV17P63A の `dsPIC33AK512MPS506` Touch プロファイル（Touch 専用 `ADC5`/`ITC` を温存）をベースに、
3相相補センタアライン HRPWM（`PG1..PG3`, 20 kHz, デッドタイム 500 ns）、`ADC1` 電流・Vbus 計測、
および `SPI1` Master 経由の **LAN9253** EtherCAT スレーブ制御を `MCU_HAL` 上に実装しています。

さらに、XC-DSC v4.00 で生成した通常 ELF バイナリを **C 再コンパイルなしで直接パッチ**
（`tools/foc_lean4/patch_binary_for_lean4.py`）し、両バイナリから抽出した実 dsPIC33A 機械語に対して
**Lean 4.36.0**（`verification/lean4/ak512_foc_ethercat/DsPIC33AKVerify.lean`、`0 sorry`・標準公理のみ）で安全性証明を行いました。

以下は逆クラーク修正**前**の固定ELFの結果です。証明対象はモデル内のPWMレジスタ終状態と、別に定義したESM遷移です。実ピンの非重複・電力段の貫通電流、または修正後のELFを証明したものではありません。

| 比較項目 | 通常バイナリ (`normal`) | 形式検証済み (`verified`) | 差分 |
| --- | ---: | ---: | ---: |
| ELF / Intel HEX サイズ | `161,072 B` / `32,184 B` | `162,888 B` / `32,788 B` | `+1,816 B` / `+604 B` |
| `0x0080191c` (`_mcu_hal_foc_hw_apply_pwm`) | 無検査 `PGxDC` 書込 | `bra 0x802cf0` ＋ `neop` スクラブ | `115 / 118 B` 変更 |
| `.lean_gate` (`0x00802cf0`) | なし | `208 B` Flash 安全ゲート | `+208 B` |
| OP 実行パス命令数 | 19 命令 | 44 命令 | `+25 命令`（200 MHz 時 約 `+125 ns`） |
| Lean 4 バイナリ安全性検証 | **FAIL**（反例を構成的に証明） | **PASS**（固定ELFのPWMレジスタ終状態とESM遷移モデルのフェイルクローズ） | `0 sorry` |

詳細は [docs/AK512_FOC_LAN9253_LEAN4.md](docs/AK512_FOC_LAN9253_LEAN4.md) を参照してください。実機モータ／EtherCAT バス検証は `HIL_NOT_RUN` です。

## Snapshot から試す

ソース ZIP を展開するかリポジトリを clone して、ルートディレクトリで実行します。
**Python 3.10 以降**と、`PATH` 上の **C11 対応 GCC／Clang** が必要です。
Host テストに Git 履歴、ベンダー SDK、実機は不要です。
Windows で `python3` がない場合は `python` に読み替えます。

```sh
python3 tools/mcu.py smoke
python3 tools/migration_accelerator.py self-test
python3 -m unittest discover -s tests/migration_accelerator -v
python3 tools/verify_normal_port_extender.py
```

出力は `build/` に生成します。別の C コンパイラを選ぶ場合は `CC` を設定します。
各コマンドの検証範囲とベンダービルドは [verification](docs/verification.md) を参照してください。

Host 開発環境は Linux／Windows を対象とします。ベンダーツールの自動取得用 Bash
スクリプトは Linux／WSL 用です。Windows ネイティブのベンダーツール実行や実機への
アクセスは別途検証が必要で、Linux の結果をそのまま引き継ぎません。

## 実験用の検証パッケージ

FOCの逆クラーク変換と互換HALの12件は修正・回帰確認済みです。旧ELFのLean 4証明は修正後のバイナリを対象としません。

[検証一覧](contrib/gemini/README.md)に、LeRobot・FOC、ODRI、基板、キャプチャ、互換検証、Q35、Lean・CI証拠、通信比較の10件を追加しました。再現できた結果と未検証項目を分けています。対応機種や実機検証ステータス（`HIL_NOT_RUN`）は変更していません。

## 既存プロジェクトをオフライン評価する

```sh
python3 tools/migration_accelerator.py customer-report PATH_TO_PROJECT --out build/migration-report
```

既存名の `customer-report` は、共有用に情報を絞った技術レポートを生成します。
処理はローカルで完結し、入力ソースをアップロード・自動書換えしません。
検出できた API、必要な適応作業、不足している根拠を確認できます。

評価結果だけで実機互換性は確定しません。クロック、ボードの資源所有、割り込み、
DMA、メモリ、時間・電気特性は別途確認します。空の入力や根拠不足を、移行可能という
結果に昇格させません。詳細な出力とパス情報の明示的な含め方は
[日本語ガイド](docs/MIGRATION_ACCELERATOR.ja.md) にまとめています。

実際の移行例は、STM32F446RET6／STM32L476RGT6 から PIC32CM1216MC00048、
STM32G474RET6 から dsPIC33CK256MP508 の 3 構成です。
評価ツールの予測と exact-device のコンパイル結果は分けて扱います。

## Native HAL の 6 対象

| CLI key | 完全な MCU 型番 | コンパイラ |
| --- | --- | --- |
| `q35` | PIC18F56Q35 | XC8 |
| `ck` | dsPIC33CK256MP508 | XC-DSC |
| `ak` | dsPIC33AK128MC105 | XC-DSC |
| `jh` | PIC32CM2532JH01048 | XC32 |
| `mc` | PIC32CM1216MC00048 | XC32 |
| `gc` | PIC32CM5112GC00064 | XC32 |

コンパイラと対応 DFP を別途導入し、環境を設定した上で、例えば次を実行します。

```sh
python3 tools/mcu.py gate q35
```

固定バージョン、実行結果、評価ボードは [SUPPORT_MATRIX](SUPPORT_MATRIX.md) に記載します。
追加の MC106 Port Extender ボード構成および AK512MPS506 FOC ＋ LAN9253 EtherCAT イメージは実験用の別構成で、
Native HAL の 6 機種への追加や実機検証済みを意味しません。

## CPU-less の現在地

Q35 R3 は、**起動初期化後に CPU を動かさない**構成の研究です。起動には CPU を使います。
Python tests、engine／raw SPI の RTL testbench、XC8 による統合境界の
compile/link は合格しています。

一方、Yosys の汎用リソース判定は**不合格**です。engine は 4 入力 LUT 229 個・
FF 111 個で、比較基準の 128 要素を超えます。top 全体は LUT 237 個・FF 164 個です。
旧設計の RB0 から CLB 入力への直結経路は使用できず、代替経路も未確定です。
公式 CLB fit／routing と検証済み生成イメージは未成立で、書き込み可能性の検査は
この Snapshot を拒否します。再現方法と残課題は
[実験の日本語 README](experimental/q35-cpu-less/README.ja.md) を参照してください。

## 保持する契約

同期処理の timeout は、単調増加時刻に基づく処理全体の期限です。
Native I2C は unshifted 7-bit address と repeated START を使います。
Software CS の管理は失敗経路でも復帰させ、未対応の動作は明示的なエラーにします。

STM32 の `_IT` は service-driven queue、DMA は審査された対象固有 executor が必要です。
GPIO の複数 pin 操作で atomic port 更新を暗黙に保証せず、逐次操作は明示的な opt-in にします。

## 開発参加・公開

[Issues](https://github.com/nekonoe41/OpenPeripheralCore/issues) で、バグ報告、
機能提案、追加 MCU の要望を受け付けます。Pull Request は merge 前の maintainer review
を必須とし、再現コマンドと検証した範囲を添えてください。
[CONTRIBUTING](CONTRIBUTING.md)／[SECURITY](SECURITY.md) を確認できます。

更新は手動審査した Snapshot を公開し、Semantic Versioning、
[CHANGELOG](CHANGELOG.md)、GitHub Release で管理します。
[ROADMAP](ROADMAP.md) と [公開手順](docs/PUBLICATION.md) も参照してください。

## ライセンス

Copyright 2026 nekonoe41。独自コード・文書は [Apache License 2.0](LICENSE) です。
[NOTICE](NOTICE) と [第三者由来コードの表示](docs/THIRD_PARTY.md) を保持してください。
ベンダーツールは別途導入します。MCU ベンダーによる推奨・認定を表すものではありません。
