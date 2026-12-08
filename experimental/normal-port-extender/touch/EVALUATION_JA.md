# Touch Port Extender 評価手順

> **実験版・実機未検証 / Experimental, hardware unverified.**
> ビルド・ソフトウェア検証の成功は実機評価済みを意味しません。main への統合後も、
> 書き込み・電気特性・実測タイミング・Touch 調整の評価が終わるまでは実験用です。

[通常 GPIO/PWM/ADC 版の入口](../START_HERE_JA.md)

通常 Port Extender に Touch を追加する別ファームウェアです。CK/AK の内蔵 Touch は
公式 Microchip Touch 4.4.0 の取得・校正・キー・スライダー／ホイール処理をリンクします。
MTCH2120 は独立した実 I²C ドライバを使用します。IIR ファームウェアとは併用しません。

## 評価する構成と順序

| 構成 | MCUボード | 電極ボード | ビルド名 |
|---|---|---|---|
| CK 内蔵 | DM330030 Rev2.0 / dsPIC33CK256MP508 | ATQT7-XPRO、最後に ATQT1-XPRO SC | `ck-touch-buttons` → `ck-touch-slider` → `ck-touch-wheel` |
| AK 内蔵 | EV17P63A Rev2 / dsPIC33AK512MPS506 | 同上 | `ak512-touch-buttons` → `ak512-touch-slider` → `ak512-touch-wheel` |
| 外付け | DM330030 + EV64Z42A MTCH2120評価キット | EV64Z42A上のボタン | `ck-mtch2120` |

内蔵版は2ボタン → 2ボタン＋3電極スライダー → さらに3電極ホイールを追加します。
ATQT7-XPRO に実装される独立ボタンは2個です。最終構成は合計8測定チャネルです。
スライダーとホイールの出力は0〜255ですが、これは数値形式の分解能で、実測した位置精度ではありません。

ATQT1-XPRO は同梱の **Self Capacitance PCB A09-2061/03** のホイールだけを使います。
Mutual Capacitance PCB と取り違えないでください。QT1 の古い自容量スライダーは
現行モジュラーライブラリ非互換との公式注意があるため、スライダーには QT7 を選びます。
MTCH2120 はボタンのみを広告し、スライダー／ホイール能力を広告しません。

PIC32CM1216MC00048 と dsPIC33AK128MC105/106 に内蔵 Touch を追加した構成ではありません。
前の3ボード用 GPIO/PWM/ADC 評価イメージは引き続き別ターゲットです。

## 電極の結線

まず全ボードを無通電にし、QT7、QT1、MCU の GND を共通にします。
電極ボードの ID、VCC、LED 配線はこの初期評価では接続しません。受動電極に別電源は不要です。
MCU とホストの電源出力や USB VBUS 同士をつながないでください。
すべて3.3Vロジックです。CK の mikroBUS ソケットは両方とも空にします。
短いジャンパ線を使い、USB・PWM・SPI線と電極線を束ねない構成から開始します。

QT7 の EXT1 は回路図上 J1、QT1 SC の EXT1 は J100 です。
コネクタのピン1印字を基準に数えます。メスコネクタの相手側から見ると左右が反転します。

| 論理機能 | 電極側 | CK DM330030 | AK EV17P63A |
|---|---|---|---|
| ボタン0 | QT7 J1-4 / Y-LINE-1 | J1-5 / RC0 / AN12 | J100-50 / RB7 / CVDAN23 |
| ボタン1 | QT7 J1-10 / Y-LINE-0 | J1-12 / RC6 / AN17 | J100-49 / RA2 / CVDAN2 |
| スライダー0 | QT7 J1-7 / Y-LINE-2 | J1-17 / RC3 / AN15 | J100-47 / RA8 / CVDAN8 |
| スライダー1 | QT7 J1-8 / Y-LINE-3 | J1-19 / RD10 / AN18 | J100-46 / RA11 / CVDAN11 |
| スライダー2 | QT7 J1-9 / Y-LINE-4 | J1-28 / RD11 / AN19 | J100-45 / RA1 / CVDAN1 |
| ホイール0 | QT1 SC J100-6 / Y_4 | J1-22 / RB1 / AN6 | J100-34 / RA3 / CVDAN3 |
| ホイール1 | QT1 SC J100-9 / Y_5 | J1-24 / RB9 / AN11 | J100-35 / RA4 / CVDAN4 |
| ホイール2 | QT1 SC J100-10 / Y_6 | J1-20 / RA3 / AN3 | J100-36 / RA5 / CVDAN5 |
| 専用シールド | QT7 J1-3 / Y-LINE-5 | J1-13 / RB7 / AN2 | J100-48 / RB6 / CVDTX6 |
| GND | QT7 J1-2/19、QT1 SC J100-2/19 | J1-49/50 / GND_D | J100-15/42/24/33 |

CK の partner は J1-15 / RB8 / AN10 を予約し、**何も接続しません**。
シールドは取得ライブラリが駆動します。固定GPIO出力に置き換えないでください。
QT7には電極／シールド経路に各1kΩ抵抗が実装されています。
QT1 SC の旧スライダー、ボタン、LED、EXT2/J101 はこの構成では未接続です。
水滴対応やノイズ耐性は実測するまで未認定です。

EV17P63A J100 は一般的な2列ヘッダではありません。部品面を上、USBを上にして
左辺1→28、右辺56→29の番号を使い、ポート名の印字も併せて確認します。

## SPIホスト SPI、GPIO、PWM

SPIホスト 側の実コネクタ番号／APIは未提示のため、以下は信号名で対応させます。
既存の `EvalClient(exchange(frame))` 境界を使えます。FT232H は任意の代替ホストです。

| 信号 | CK DM330030 | AK EV17P63A J100 |
|---|---|---|
| SCK | J2-33 / RD8 | 13 / RD6 |
| MOSI | J2-37 / RD6 | 11 / RC6 |
| MISO | J2-35 / RD7 | 12 / RC7 |
| SS / CS | J2-45 / RD2 | 14 / RA10 |
| READY | J2-31 / RD9 | 16 / RD7 |
| GPIO0 | J2-39 / RD5 | 18 / RC8 |
| PWM0 | J2-2 / RB14 / PG1 PWM1H | 38 / RD2 / SCCP1 OCM1 |
| GND | J2-49/50 | 15/42/24/33 |

SSに対象MCUの3.3Vへの10kΩプルアップ、READYにGNDへの10kΩプルダウンを使用します。
モード0、MSB-first、SCK 1kHz、1 CSあたり48バイト。READYを確認してからCSを下げ、
CS setupとCS highをそれぞれ最低2ms確保します。応答は直前の要求に対するものです。
48バイトの転送自体は384msかかります。Touch取得はCS中も協調的に進みますが、
ホスト表示の更新速度と20msの内部スキャン周期は同じではありません。

起動時は出力safe、SESSION未設定です。ホストが一意SESSIONを予約して採用させます。
Touch読取りにARMは不要です。Touch読取り・再送は出力leaseを延長しません。
GPIO/PWMを評価するときだけARMし、従来手順のKEEPALIVE/DISARMを使用します。
5秒leaseは協調的ソフトウェア処理であり、独立した安全監視回路ではありません。

CK内蔵版はADC共通設定・PTG・DMA1〜3・SCCP3/4をTouchが所有します。
AK内蔵版はPLL1・CLKGEN6・ADC5・ITCを所有します。両内蔵版とも普通のADC能力は無効です。
外付けMTCH版では既存のGPIO/PWM/ADCを維持します。外付けMTCHとCK内蔵Touchを同時に
接続するイメージではありません。RB8/RB9を両構成で別の用途に使用しています。

## ビルドとライセンス

この構成の外部 API 互換性は Touch **4.4.0** に固定します。自動更新は行いません。
[同梱LICENSE](https://unpkg.com/@mchp-mcc/touch-library@4.4.0/LICENSE.txt) を確認して同意した環境で
以下を実行します。ライブラリ本体、ヘッダ、テンプレートはGitに追加されません。

```powershell
python tools/prepare_touch_vendor.py --download --accept-microchip-license
$env:TOUCH_VENDOR_ROOT = "$PWD/build/vendor/touch-4.4.0/package"
# インストールしたXC-DSC4.00とDFPの実際のフォルダを指定する
$env:XCDSC_ROOT = "C:/Program Files/Microchip/xc-dsc/v4.00"
$env:DSPIC33CK_MP_DFP_ROOT = "<dsPIC33CK-MP_DFP 1.16.521の展開ルート>"
$env:DSPIC33AK_MP_DFP_ROOT = "<dsPIC33AK-MP_DFP 1.6.273の展開ルート>"
python tools/build_normal_port_extender.py ck-touch-buttons
python tools/build_normal_port_extender.py ck-touch-slider
python tools/build_normal_port_extender.py ck-touch-wheel
python tools/build_normal_port_extender.py ak512-touch-buttons
python tools/build_normal_port_extender.py ak512-touch-slider
python tools/build_normal_port_extender.py ak512-touch-wheel
```

`XCDSC_ROOT/bin/xc-dsc-gcc`またはWindowsの同実行ファイルを解決できる環境が必要です。
exact-device build の結果はコンパイラ・DFP・入力ハッシュと共に記録してください。
公開側での native Touch vendor build と Windows vendor 実行は、別途の実行記録が必要です。
出力は `build/normal-port-extender/<ビルド名>/<ビルド名>_normal_extender.hex` です。
通常サービス、HAL、Touchライブラリを実リンクしたイメージで、偽のTouchアルゴリズムは使いません。

native Touch の HEX/ELF は上記のローカルビルドで生成します。この公開ソースと
通常 GPIO/PWM/ADC 評価パックに、Touch のベンダー資産や完成バイナリは含めません。
[外部入力と利用条件の境界](NOTICE_MICROCHIP_TOUCH_JA.md)を確認してください。
生成物の公開・再配布を本プロジェクトが許可するものではありません。
外付けMTCH2120版はこのライブラリを使わず、次のターゲットでビルドします。

```powershell
python tools/build_normal_port_extender.py ck-mtch2120
```

## Windowsでの書込みと読取り

1. 内蔵 Touch は `ck-touch-buttons` または `ak512-touch-buttons`、外付け MTCH2120 は
   `ck-mtch2120` の HEX を上記のローカルビルドで生成します。
   外付け版は先に [EV64Z42A の改修・抵抗・配線](../../../targets/dspic33ck256mp508/ck_mtch2120_image.md)を確認し、MCUボードをUSB接続します
2. MPLAB IPEで正しいデバイスとオンボードデバッガを選び、対応HEXをLoadします
3. 電源・配線・電極の未接触を確認してProgramし、Verifyを確認します
4. リセット後は指を離して校正を待ちます。READYが上がらない場合は出力をARMせず、
   デバイス選択・電源・PLL／ADC初期化状態を確認します
5. ホストではSESSIONを開始し、`touch-caps`、`touch-sample`、`touch-masks`を読みます
6. 内蔵 Touch はボタンが確認できたら電源を切り、slider、最後にwheelの配線・イメージへ進みます。
   MTCH2120 はボタン評価のみです

これは利用者が実機で行う手順です。この作業では書込みや購入は行っていません。
AK512用HEXをAK128のDIMに書かないでください。

任意のFT232Hホストは従来のWindowsセットアップ後に次を実行できます。

```powershell
.\.venv\Scripts\python.exe .\tools\normal_port_extender_eval.py touch --samples 5
```

リポジトリのルートで実行します。このモードは出力をARMしません。
SPIホストでは同じ `EvalClient.touch_capabilities()` / `touch_snapshot(caps)` を呼び出します。
`valid_sensors`の立っていないボタンを「離した」と判定しないでください。
スライダー／ホイールは`valid`と`detected`が両方trueのときだけ`position`を使います。

## 評価の記録

- 未接触の校正完了、各ボタンの押下／離上、長押し、同時押しを記録する
- スライダーの全長を往復し、位置の向き、端点、離した直後のdetected=falseを確認する
- ホイールを一周して0↔255の周回と離上を確認する。向きは配線順に依存する
- SPI通信中、GPIO/PWM使用中にも取得が継続するかを測定する
- ホスト停止、CRC不正、同一フレーム再送、CS保持、I²C NACKを与え、
  出力leaseとTouchの無効化／エラーが混同されないことを確認する
- CSD、しきい値、オーバーサンプリング、ノイズ、シールド波形を実機で調整する

このSPI版は時点の状態スナップショットです。短いタップや複数回の移動を全部記録する
イベントFIFOはありません。高速な操作の取りこぼしを評価するときは、ホスト周期も記録します。

取得中の全体deadline、校正、チャンネル障害、古いデータを区別します。
再送は同じ結果を返し、後続detail要求は同じgenerationの保存済みsnapshotを返します。
実際の取得時刻ではなく、foregroundで公開した時刻を返すことにも注意してください。

公式CK/AK取得ライブラリの起動処理にはADC/ITC readyの無期限待ちがあり、
その内部待ちを独自ソフトウェアdeadlineで包めるとは主張しません。起動不成立時はREADY低・未ARMです。
通常実行中のvendor呼出しとISRの最大時間、500µs foreground予算、電気特性、
Windows USB実行、物理HILは未測定です。

## 出典と詳細

- [QT7製品](https://www.microchip.com/en-us/development-tool/atqt7-xpro)、[QT1製品](https://www.microchip.com/en-us/development-tool/atqt1-xpro)
- [QT7ガイド DS50002725A](https://ww1.microchip.com/downloads/aemDocuments/documents/OTH/ProductDocuments/UserGuides/QT7XplainedProUserGuide50002725A.pdf)
- [QT1ガイド Atmel42193D](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU32/ProductDocuments/LegacyCollaterals/Atmel-42193-QT1-Xplained-Pro_User-Guide.pdf)
- [CKボード DS50002859A](https://ww1.microchip.com/downloads/en/DeviceDoc/dsPIC33CK-Curiosity-Development-Board-Users-Guide-DS50002859A.pdf)
- [AKボード DS70005634A](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/UserGuides/dsPIC33AK512MPS506-Curiosity-Nano-User-Guide-DS70005634.pdf)
- [CK実装／資源制約](../../../targets/dspic33ck256mp508/ck_touch.md)
- [AK実装／資源制約](../../../targets/dspic33ak512mps506/ak_touch_extender.md)
- [外付けMTCH2120配線・起動手順](../../../targets/dspic33ck256mp508/ck_mtch2120_image.md)
- [Touch wire拡張](PROTOCOL.md)
