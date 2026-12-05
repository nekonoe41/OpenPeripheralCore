# dsPIC33CK / DM330030 評価手順

対象は **Microchip DM330030、dsPIC33CK Curiosity Development Board Rev.2.0、
実装 MCU dsPIC33CK256MP508（80 pin）**。`ck-eval` はこの基板専用の
normal Port Extender SPI slave ファームウェア。汎用 `ck` は従来どおり
未配線・停止状態であり、評価用 HEX と取り違えないこと。

基板側の配線表とproviderを含む実験用ソースです。実機書込み・電気計測・
外部SPI hostとの接続試験・HIL・Windows USB実行は **NOT_RUN**。
現在のVendorビルドは対象ソースのbuild-evidenceで確認します。hostには3.3 V
SPI mode0、独立したCS制御、READY入力が必要です。利用者が選ぶhostの回路図・
APIに下表の信号を対応付け、端子とtimingを別に検証してください。

## 用意するもの

- DM330030、本体電源・書込み用 USB Micro-B データケーブル、Windows PC
- 3.3 V SPI master、READY を読み取るデジタル入力、共通 GND
- ジャンパ線、SS 用 10 kΩ pull-up、READY 用 10 kΩ pull-down
- PWM/電圧確認用の高入力インピーダンス・プローブ

mikroBUS A/B（J5/J6）は両方とも空にする。モーター、パワー段、リレーなどは
接続せず、まず低負荷の机上評価を行う。このソフトウェアの lease は
ハードウェアの独立した安全停止回路を代替しない。

## 給電とジャンパ

1. 全機器の電源を切って配線する。DM330030 は J7 の USB から給電する
2. J11 は **2–3（+5V_USB 側）**をショート。Rev.2.0 の既定位置
3. J9/NT1 の電流測定用パターンは切断せず、既定状態のままにする
4. SPI master の電源と基板の 3.3 V/5 V 電源端子は直結しない。両者の GND は接続する
5. SS に J1-2（基板 +3.3 V）への 10 kΩ、READY に GND への 10 kΩを付ける
   これにより、host/target のリセット中も SS 非選択、READY 非準備を保つ

信号は 3.3 V。5 V ロジックを入れない。片側だけ給電した状態で信号を駆動しない。
J1-2はpull-upの基準電源にのみ使い、外部hostやUSB adapterの給電には使わない。

## SPI 配線（基板上面の J2）

| host側の信号 | 方向（基板から見て） | DM330030 上面端子 | MCU / PPS | MCU package pin |
| --- | --- | --- | --- | --- |
| SCK | 入力 | **J2-33** | RD8 / RP72 → SCK1 | 49 |
| MOSI | 入力 | **J2-37** | RD6 / RP70 → SDI1 | 53 |
| MISO | 出力 | **J2-35** | RD7 / RP71 ← SDO1 | 52 |
| CS / SS（active low） | 入力 | **J2-45** | RD2 / RP66 → SS1 | 72 |
| READY（active high） | 出力 | **J2-31** | RD9 / RP73 | 48 |
| GND | 共通 | **J2-49 または J2-50** | GND_D | — |

`J2-33` は「J2 コネクタの 33 番ピン」の意味。MCU package pin と混同しない。
J1/J2 は上面、J3/J4 は下面のミラー配列なので、下面を見たまま数えない。
公式 Figure A-4（p.23）と基板の pin 1 印を照合する。

MOSI/MISO は本書の **host から見た方向**を使う。既存 master HAL の RD6 SDO / RD7 SDI
割当をそのまま流用しない。本評価 image は RD6 を入力、RD7 を出力として PPS を設定する。
J2-43/RD3 と J2-41/RD4 は USB-UART に接続済みなので使わない。

## 評価する GPIO / PWM / ADC

| 論理リソース | 端子 | 評価方法 | 起動・DISARM・lease 失効時 |
| --- | --- | --- | --- |
| GPIO 0（native token `CK_GPIO_STATUS`） | **J2-39、RD5/RP69、MCU pin 54** | 電圧測定。任意で J2-42（RE6/LED1）へ jumper を追加すると基板 LED1 でも確認可能 | low |
| PWM 0/0 | **J2-2、RB14/RP46/PWM1H、MCU pin 1** | 高インピーダンス probe。基板上に直列 75 Ω | high impedance、generator stopped |
| ADC 0/0 | **J1-6、RA0/AN0、MCU pin 16** | **J1-32 → J1-6** の jumper で基板の R17 potentiometer を読む | 読み取りのみ |

GPIO の旧 RD3 は MCP2221A の UART TX と 330 Ωを介して接続されているため、
DM330030 専用 image では **RD5 に変更**した。既存 master image は変更していない。
GPIO→LED1 jumper を使う場合は RE6 をほかの信号源につながない。

ADC jumper の J1-32 は RE3/AN23 の potentiometer 出力（330 Ω / 0.1 µF filter）。
これを AN0 の J1-6（MCU との間に 56 Ω）に接続する。
firmware は `AMPCON1L=0` で internal op amp を無効化する。基板上の既定の
feedback/bias 抵抗は残るので、R17 の位置と電圧は完全な直線・完全な 0/4095 にはならない。
最初は **つまみで ADC raw が連続的に変化すること**を確認する。
電圧精度を評価する場合は J1-6 の実測値と比較し、基準の AVDD を実測する。
descriptor の 3,300,000 µV は公称値であり、校正値ではない。

PWM は公称 1 kHz、起動時 duty 50%、`PWM_START` まで出力しない。
実測前の nominal 値であり、FRC の誤差を含む。ADC は 12 bit / full scale 4095。
ADC warm-up は 32768 / 4 MHz = 公称 8.192 ms のため、operation timeout は
100 ms とした。旧 fixture の 5 ms は本基板設定に流用しない。

## Windows での書込み

1. 配布物の `ck-eval_normal_extender.hex` と対応する `build-evidence.json` の
   SHA-256 を確認。device が `33CK256MP508`、board が `DM330030`、
   `default_board_binding=CONCRETE_EVALUATION_SAFE_BOOT` であることを確認する
2. [Microchip の MPLAB X / IPE](https://www.microchip.com/en-us/tools-resources/develop/mplab-x-ide)
   を用意し、J7 の USB データケーブルで接続する
3. MPLAB IPE で device **dsPIC33CK256MP508**、tool **Curiosity/Starter Kits (PKOB4)**
   を選ぶ。基板は USB 給電なので programmer からの target power は使わない
4. 上記 HEX を読み込み、Program と Verify を実行する。書込み中は host を停止し、SS high にする
5. programmer が reset を保持していないことを確認し、必要なら S4（MCLR）で reset する
6. 起動後 READY high、GPIO low、PWM high-Z を確認してから host を起動する

PKOB4 は本基板のオンボード programmer。USB-UART の COM ポートは本 SPI 実装の
通信口ではない。PKOB4 が表示されない場合は、まず充電専用ではない USB cable と
対応する Microchip tool/DFP の導入を確認する。外部 debugger は J8/PGx3 に対応するが、
標準評価では不要。IDE/IPE の表示名は版により異なることがある。

ソースから再生成する場合は repository root で:

```text
python tools/build_normal_port_extender.py ck-eval
```

XC-DSC **4.00**、dsPIC33CK-MP DFP **1.16.521**、device **33CK256MP508** を使う。
出力は `build/normal-port-extender/ck-eval/ck-eval_normal_extender.hex`。
build runner が `CK_NORMAL_EXTENDER_DM330030` を付け、`ck_hal.c` の代わりに
`ck_normal_extender_hal.c` を compile する。汎用 `ck`、既存 master の HEX は使わない。

## SPI hostの契約と確認順

- SPI mode 0、MSB first、8 bit、**1,000 Hz 以下**、1 SS 区間 **48 byte の full-duplex**
- SS high は **2 ms 以上**。READY high を読んでから SS low、最初の clock まで **2 ms 以上**
- 48 byte を最後まで送受信して SS high。次の READY を確認して次フレームへ進む
- 返信は要求送信前に準備されたsnapshot。CRC/session/sequence/phase/statusを照合し、同じ要求を再送して完了を確認する
- lease は公称 **5 s**。正常な更新が途切れると GPIO low / PWM high-Z に戻る

初期 endpoint は session 0、unarmed、NEEDS_SESSION。
host が永続 journal へ新しい非 zero token を保存してから `SESSION`（opcode 11、
sequence 0、argument 0）を送り、その成功を確認して `ARM` する。
毎回 target を reset して開始し、journal を削除・巻き戻し・複数 host 間で使い回さない。
target flash は書かない。この方式は信頼する単一 host 向けの評価用で、reset 後の
古い SESSION + ARM 一式の悪意ある再送に耐える認証方式ではない。

共通の `tools/normal_port_extender_eval.py` にある `EvalClient` は、
`exchange(frame) -> 48-byte reply`を満たすSPI adapterから利用できる。
adapterはREADY待ち、CS制御、48 byte全二重転送、timeoutを担当する。
host側のconnector/APIと実機波形は、利用するhostの仕様に従って検証する。
FT232H は任意の代替 host であり、必須部品ではない。
利用する場合の D0/D1/D2/D3/D4 は、それぞれ SCK/MOSI/MISO/CS/READY に対応する。
共通の [評価ガイド](../../experimental/normal-port-extender/EVALUATION_JA.md) も参照する。

推奨確認順は HELLO → SESSION → ARM → GPIO 0/1 → PWM duty 25%/50% → PWM START/STOP
→ ADC read → DISARM。最後に ARM / PWM START 後、通信を止め、約 5 s 後の安全状態を
実測する。1 kHz SCK では 48 byte だけで約 384 ms かかるので、USB 待ち時間も含めて
timeout を設定する。READY を無視した連続送信はしない。

## 検証対象と未実施の範囲

- 配線表の根拠は下記の公式図面とpin table。RD3/RD4のUART配線を避ける設計
- generic / DM330030のregister fixtureでdriver/providerの実コードを検証する
- mockの対象はSESSION前のARM拒否、SPI PPS、RD3/RD4入力保持、GPIO/PWM/ADC dispatch、
  47/49 byte拒否、overflow復旧、lease失効、stop時MISO high-Z。現在の実行ログで結果を確認する
- vendor compile/link は同梱 evidence の当該 HEX の hash と結果を確認する
- 実機 programming、SPI waveform、MISO tri-state、FRC/WCET、ADC精度、PWM波形、
  reset/power loss、外部hostとの実機統合は **NOT_RUN**。`evaluation_timing=true` は
  評価開始用の仮定であり、`timing_reviewed` は false のまま

## 一次資料

ソース内の設計記録が参照する資料（記録日: 2026-10-03）:

- [DM330030 official product page](https://www.microchip.com/en-us/development-tool/dm330030)
- [DM330030 User's Guide DS50002859A](https://ww1.microchip.com/downloads/en/DeviceDoc/dsPIC33CK-Curiosity-Development-Board-Users-Guide-DS50002859A.pdf)
  p.9: exact MCU/PKOB4、pp.13–15: power/programmer、pp.17–19: Table A-1/A-2、
  p.20 Figure A-1: J11/UART、p.21 Figure A-2: MCU/LED/pot、p.22 Figure A-3: analog loading、
  p.23 Figure A-4: 上面/下面headerとmikroBUS。手元のrevisionと照合する
- [dsPIC33CK256MP508 data sheet DS70005349J](https://www.microchip.com/content/dam/mchp/documents/MCU16/ProductDocuments/DataSheets/dsPIC33CK256MP508-Family-Data-Sheet-DS70005349J.pdf)
  PPS tables 8-4/8-6/8-7、ADC registers 13-6/13-10、op amp register 27-1

基板 revision または実装 MCU が異なる場合、この配線表の適合を再確認する。
