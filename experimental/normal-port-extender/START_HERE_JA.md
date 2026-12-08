# 評価ボードで始める Port Extender

**v0.1.0 Development Preview・実験版です。** 現在の公開候補に対するVendor
compile/linkの結果は、そのソースから作った`build-evidence.json`で確認します。
実機書込み・電気特性・タイミング・HIL・Windows USB実行は **NOT_RUN** です。

[英語の仕様・通信契約](README.md)を正本とし、このページからボード別の
ビルド、配線、プログラミング、最初の通信試験へ進めます。

## 1. ボードと完全なMCU型番を選ぶ

| 評価ボード | 搭載MCU | ビルド名 | 配線・電源・書込み手順 |
|---|---|---|---|
| EV15N46A | PIC32CM1216MC00048 | `mc-eval` | [MCガイド](../../targets/pic32cm1216mc00048/mc_normal_extender_ev15n46a_ja.md) |
| DM330030 | dsPIC33CK256MP508 | `ck-eval` | [CKガイド](../../targets/dspic33ck256mp508/ck_dm330030_eval_ja.md) |
| EV74H48A + EV02G02A DIM | dsPIC33AK128MC106 | `ak106` | [AK評価ボードガイド](../../docs/evaluation/AK_EV74H48A_EV02G02A_JA.md) |

汎用`mc`／`ck`／`ak`は未設定providerのコンパイル検証用です。上表の評価では
専用ビルドを使います。MC105とMC106は別デバイスなので、MC105向けの`ak`を
MC106搭載ボードへ書き込まないでください。MC106での測定はMC105のHILを代替しません。

## 2. 現在のソースからビルドする

ソースsnapshotにHEXは同梱しません。各ボードガイドに指定したCompiler／DFPを
用意し、環境を設定して、リポジトリルートから対象の1コマンドを実行します。

```bash
python3 tools/build_normal_port_extender.py mc-eval
python3 tools/build_normal_port_extender.py ck-eval
python3 tools/build_normal_port_extender.py ak106
```

WindowsでPythonの実行名が`python`の場合は読み替えてください。Vendorビルドは
利用するCompilerのホストOS対応と設定に従います。出力は
`build/normal-port-extender/<ビルド名>/<ビルド名>_normal_extender.hex`と
同じディレクトリの`build-evidence.json`です。ビルド失敗、型番・ソース・DFPの
不一致、証拠不足があれば書き込みへ進みません。古いCI結果で代用しないでください。

評価ZIPを生成した場合は、対応する`firmware/<ビルド名>/`と`SHA256SUMS`を
確認します。HEXのハッシュ、完全なdevice名、board binding、ソースの一致を
確かめます。プログラミングは利用者が接続したボードで行う別工程です。

## 3. 通電から最初の通信へ

1. ボードガイドのrevision、ジャンパ、端子番号を実物と照合し、電源OFFで配線します。
   SPI hostは3.3 Vロジック、READY用入力、CS制御を備えるものを選びます。
   共通GNDを接続し、独立した電源出力どうしは直結しません。
2. ボードガイドに従いMPLAB IPEで完全なMCU型番とprogrammerを選び、対象HEXの
   Program／Verifyを確認します。既存firmwareが必要なら先に保管してください。
3. resetを解除して通常実行にし、READYとGPIO／PWMの初期状態を測定します。
   初回は測定器・基板LEDで評価し、外部の負荷やパワー段は接続しません。
4. SPI hostの転送adapterを[共通評価手順](EVALUATION_JA.md)の
   `exchange(frame) -> bytes`契約へ接続します。信号方向、READY、CS境界、
   mode0、48 byte固定、timeoutを実装し、実機の波形で確認します。
5. HELLO → fresh SESSIONの永続予約・採用確認 → ARMの順に進め、
   GPIO／PWM／ADCを個別に確認します。結果のCRC・session・sequence・phaseを照合します。
   leaseを更新するのは新しいARM／KEEPALIVEの成功時だけです。
6. DISARMと通信断後のlease失効を測定し、出力が各ボードの安全状態に戻ることを確認します。

任意のUSB–SPIホストとしてFT232H実装を同梱しています。独自SPI hostも同じ
転送契約で接続できます。特定製品のコネクタやGPIO APIへの割り当ては、利用者が
自分のhost仕様と照合してください。Windows USB通信の実機検証は未実施です。

## 4. 異常時と記録

READYが上がらない場合はhostを停止し、電源、型番、専用HEX、ジャンパ、共有回路を
確認します。CRC不一致では配線、mode、CS区間長、SCKを確認します。異常なまま
sequenceを増やして送信せず、端子状態を測定してからresetしてください。

ボード型番・revision、HEX SHA-256、programmerのProgram／Verifyログ、配線、
READY／CS／SCK／GPIO／PWMの波形、ADC基準と測定値、session／lease／reset時の
挙動を記録します。Hostテストやコンパイルの成功は、この実機記録を代替しません。

## Touch を追加して評価する場合

[CK / AK の内蔵 Touch と外付け MTCH2120 の評価手順](touch/EVALUATION_JA.md)を使います。
内蔵 Touch は別途取得する Microchip Touch 4.4.0 の利用条件を確認し、対応 MCU 専用に
ローカルビルドします。公開ソースと通常 3 構成の評価パックに Touch のベンダー資産や
完成バイナリは含めません。各プロファイルの取得資源・配線・期限を混在させないでください。
