# OpenPeripheralCore

![OpenPeripheralCore — MCU周辺機能と移行のための共通基盤](docs/assets/peripheral-core-logo-core-bridge.svg)

**周辺機能をつなぐ。動作の契約を揃える。MCUの力をもっと引き出す。**

[![Host checks](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/host.yml)
[![Exact vendor compilers](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/vendor.yml)
[![Peripheral Fabric](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/peripheral-fabric.yml/badge.svg?branch=main)](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/peripheral-fabric.yml)

**Development Preview** · [English](README.md) · [ドキュメント](docs/README.md) · [対応・検証状況](SUPPORT_MATRIX.md) · [変更履歴](CHANGELOG.md)

OpenPeripheralCoreは、MCUの周辺機能、アプリケーション移行、分散I/Oの実験を支えるC言語の基盤です。
共通の動作契約を中心に、Microchipの正確な型番ごとの実装、STM32 HAL・CMSIS-Driverのソース移行アダプタ、
オフライン移行診断を組み合わせています。

**Peripheral Fabric** は、ローカルI/O、CAN FD通信、仮想デバイス、資源評価をまとめた実験的な機能群の呼び名です。
各部品には独立したプロトコルと検証範囲があり、自動発見・同期・分散実行環境が完成したという意味ではありません。

現時点ではソース評価・開発参加向けです。**物理実機での検証は `HIL_NOT_RUN`。**
Host試験、正確なコンパイラとDFPによるビルド、形式モデルの証明を分けて扱います。

## 目的から選ぶ

| やりたいこと | 入口 | 現在の範囲 |
| --- | --- | --- |
| MCU間で周辺処理を再利用する | [HAL契約](docs/contracts/HAL_CONTRACT.md) | 6型番のnative backend。対応する機能は型番ごとに確認 |
| STM32・CMSISのコードを移行する | [移行構造](docs/migration/ARM_MIGRATION.md)・[オフライン診断](docs/MIGRATION_ACCELERATOR.ja.md) | ソース互換の限定範囲。IRQ・DMA・時間・電気特性の同等性は別途確認 |
| GPIO・PWM・ADC・Touchを追加する | [Peripheral Fabric I/Oスタートガイド](experimental/normal-port-extender/START_HERE_JA.md)・[Touch評価](experimental/normal-port-extender/touch/EVALUATION_JA.md) | Host検証と型番別ビルド構成。Touch用ベンダー依存物は別途取得 |
| 既存RCPメッセージをCAN FDで運ぶ | [Peripheral Fabric CAN FD](experimental/peripheral-fabric/README.md)・[接続契約](experimental/peripheral-fabric/docs/RCP_OVER_CAN_FD.md) | TC18差分試験、MCC interface mock、Linux仮想CAN対向。実機imageと実busは未検証 |
| 周辺デバイスを模擬する | [仮想EEPROM](experimental/virtual-device/README.md) | 既存TC18モデルを無改変でHost実行。物理SPI/I2C slaveではない |
| 超音波の信号処理を検討する | [ToF整数相関](experimental/ultrasonic-tof/README.md) | 数値処理の参照実装。測距・取得回路・target firmwareは未完成 |
| 周期・RAM・通信量の成立条件を調べる | [資源スクリーニング](docs/PERIPHERAL_FABRIC_RESOURCES.md) | core別計算予算・明示RAM容量・伝送時間の下限。WCETや実測値ではない |
| モータ制御と形式検証を調べる | [AK512 FOC + LAN9253](docs/AK512_FOC_LAN9253_LEAN4.md) | 現行ソースの試験と、過去の固定ELFの証明を区別 |
| 初期化後のCPU介入を減らす | [Q35 CPU-less研究](experimental/q35-cpu-less/README.ja.md) | model・RTL。資源screenはFAIL、配線・完成imageはBLOCKED |

## まずHostで動かす

リポジトリをcloneするかsource ZIPを展開し、ルートで実行します。
必要なのは **Python 3.10以上とC11対応GCC/Clang**。Windowsで`python3`がなければ`python`を使ってください。

```sh
python3 tools/mcu.py smoke
python3 tools/verify_normal_port_extender.py
python3 tools/migration_accelerator.py self-test
python3 -m unittest discover -s tests/host -p test_fabric_budget.py -v
python3 -m unittest discover -s experimental/ultrasonic-tof -p 'test_*.py' -v
```

基本Host試験にはGit履歴やベンダーSDKは不要です。コンパイラは`CC`で選び、生成物は`build/`に置きます。
CAN FDの差分試験は固定版TC18・MCC sourceを別途参照します。Linux対向試験は隔離したvirtual CANが必要です。
ベンダー取得スクリプトはLinux/WSL向けで、Windows nativeのベンダービルドは別の検証対象です。

既存プロジェクトのオフライン診断は次のコマンドです。

```sh
python3 tools/migration_accelerator.py customer-report PATH_TO_PROJECT --out build/migration-report
```

入力ソースを送信・書換えせず、対応API、修正事項、証拠不足を技術レポートにします。
静的な適合判定だけで、RAM・時間・電気特性・安全性の成立を保証しません。

## 正確な型番を基準にする

| CLI key | native対象 | コンパイラ |
| --- | --- | --- |
| `q35` | PIC18F56Q35 | XC8 |
| `ck` | dsPIC33CK256MP508 | XC-DSC |
| `ak` | dsPIC33AK128MC105 | XC-DSC |
| `jh` | PIC32CM2532JH01048 | XC32 |
| `mc` | PIC32CM1216MC00048 | XC32 |
| `gc` | PIC32CM5112GC00064 | XC32 |

正しいコンパイラ・DFPを設定して`python3 tools/mcu.py gate KEY`を実行します。
MC106評価ボード構成とAK512MPS506のTouch/FOC構成は別の実験用imageです。
近い型番のボードで、別型番の実機検証を完了扱いにはしません。
[対応表](SUPPORT_MATRIX.md)に版数・ボード・検証境界をまとめています。

## Peripheral Fabricの内容

**ローカルI/O**：従来のNormal Port Extenderの48-byte SPIサービスでGPIO/PWM/ADCを扱います。
CK・AK512のbutton/slider/wheel、外付けMTCH2120のsource profileも含みます。
配線・取得調整・実機動作は未確認です。[Touch依存物の条件](experimental/normal-port-extender/touch/NOTICE_MICROCHIP_TOUCH_JA.md)を確認してください。

**CAN FD**：TC18 RCPのPDUを変えずに、下位portでISO-TP分割・再組立を行います。
固定した1対1、11/29-bit CAN ID、最大1500-byte PDUの限定構成です。
client coreとメッセージ生成は再利用しますが、client側の下位portも変更します。
自動発見、gPTPの代替、実driverの完了通知、物理busの時間保証は実装済みとしません。

**センシングと模擬**：仮想EEPROMとToFはHostで実行できる評価部品です。
資源評価も含め、MCU上の高速化やRAM削減を実証したという主張はありません。

## 制御・形式検証・研究の読み方

AK512MPS506の実験はQ15 FOCとLAN9253 EtherCAT処理を組み合わせています。
保存されたLean 4証明の対象は、**逆Clarke修正前の固定ELFから抽出した機械語のPWMレジスタ終状態**と、
別のEtherCAT状態遷移モデルです。現行修正版firmware、実ピンの非重複、電力段の安全性を証明したものではありません。
[詳細](docs/AK512_FOC_LAN9253_LEAN4.md)で対象と限界を確認できます。

[個別検証ラボ](contrib/gemini/README.md)と[Q35 R3](experimental/q35-cpu-less/README.ja.md)には、失敗・未実行の結果も残しています。
Q35 R3の資源不足と配線・完成imageの未解決状態は、Host試験の成功では解消されません。

## 構成・参加・ライセンス

[構成](docs/REPOSITORY_MAP.md) · [開発](docs/DEVELOPMENT.md) · [検証](docs/verification.md) ·
[貢献](CONTRIBUTING.md) · [ロードマップ](ROADMAP.md) · [セキュリティ](SECURITY.md)

独自のプロジェクト成果は[Apache License 2.0](LICENSE)で公開します。
既存のcomponent noticeと、別途取得するコンパイラ・DFP・ベンダーライブラリの条件は維持します。
[NOTICE](NOTICE)・[出典](docs/THIRD_PARTY.md)・[公開手順](docs/PUBLICATION.md)を参照してください。
