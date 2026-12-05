# dsPIC33AK 評価手順: EV74H48A + EV02G02A

## 使用するボードとファームウェア

- ベースボード: Microchip **EV74H48A** dsPIC33 Curiosity Platform
- DIM: **EV02G02A** dsPIC33AK128MC106 General Purpose DIM
- MCU: **dsPIC33AK128MC106、64ピン**。回路図確認対象はベース Rev 5 / DIM Rev 4
- この組合せに焼くのは **ak106 / ak106_normal_extender.hex**
- `ak` / `ak_normal_extender.hex` は48ピン MC105 用の未結線ビルドであり、このDIMに焼かない
- 元のmasterイメージとは別の評価イメージ

MC105とMC106は別デバイスです。このボードで測定してもMC105の実機検証完了にはなりません。
MC106のヘッダ、リンカ、64ピンのRP/PPSとADC配線を明示的に選ぶ別ターゲットを追加しています。

購入先は [EV74H48A公式ページ](https://www.microchip.com/en-us/development-tool/ev74h48a) と
[EV02G02A公式ページ](https://www.microchip.com/en-us/development-tool/ev02g02a) です。
DIMは別売りです。在庫・価格・手元の基板revisionは購入時に確認してください。

## 外部SPI hostとの結線

hostには3.3 VのSPI mode0、独立したCS制御、READY入力が必要です。
AKボードはSPIクライアントとして動作します。hostの端子とAPIは利用者が
自分の回路図・SPI/GPIO仕様へ対応付け、電圧・信号方向・reset時状態を
確認してから接続してください。現在のVendorビルドは対象ソースの
build-evidenceで確認します。実機HIL・Windows USB実行はNOT_RUNです。
本体USBは電源/書込み/debug用であり、SPIプロトコルのUSB変換口ではありません。

| host信号 / 用途 | EV74H48A端子 | MC106信号 | RP | MCU物理pin | DIM pin |
|---|---|---|---:|---:|---:|
| CS_N → SS1 | **J17-8** | RB2 | 19 | 22 | 3 |
| SCK → SCK1 | **J17-3** | RB3 | 20 | 27 | 13 |
| MOSI → SDI1 | **J17-4** | RB9 | 26 | 24 | 11 |
| MISO ← SDO1 | **J17-7** | RB8 | 25 | 23 | 5 |
| READY ← 出力 | **J17-9** | RB1 | 18 | 21 | 1 |
| GND ↔ GND | **J17-2** または **J17-19** | VSS | — | — | — |
| GPIO出力の観測 | **J17-17**、基板LED0 | RC3 | 36 | 43 | 16/28 |
| PWM出力の観測 | **J17-18**、基板LED1 | RC4 | 37 | 44 | 18/30 |
| ADC入力 | 基板上のpotentiometer **R14** | RA7 / AD1AN6 | 8 | 2 | 66 |

J17は**XPRO1**です。XPRO2/J18ではありません。pin 1の印と基板シルクで番号を確認します。
GPIO/PWMはオンボードLEDへもつながるため、LEDで目視しつつオシロで測定できます。
ADCは内蔵potを使うので外部のアナログ配線は不要です。
mikroBUSのSPI印字とは異なるPPS配線を使い、QSPI flashやI²Cのpull-upを避けています。

電源OFFで接続し、短い配線と共通GNDを使います。信号は**3.3 V**です。
5 V信号を入れず、hostの電源出力とJ17-20のBoard_VDDを接続しないでください。
電圧が異なるhostを使う場合は、入力閾値・電源OFF時の挙動も含めて
適合するレベル変換回路を選び、評価前に確認してください。
CS_Nに10 kΩでBoard_VDDへpull-up、READYに10 kΩでGNDへpull-downを付けると、
ホスト/ターゲットreset中の浮遊入力を避けられます。J17-20はこのCS pull-upの参照用にだけ使います。
初回はモータ・リレー・電力段を接続せず、LEDと測定器で評価します。

## 電源・ジャンパ

1. 電源OFFでDIMをJ1へ正しい向きで差し込みます
2. **J2をshort**し、DIM_VDDの電流測定経路をつなぎます
3. ベースRev 5の**J25 pin 2–3をshort**してUSB給電を選びます。pin 1側の外部電源/PoDLは選びません
4. **J28はopen**のままにし、PKOB4をreset状態にしません
5. USBデータケーブルを**J24（USB Type-C）**からWindows PCへ接続します
6. J17-20とGND間でBoard_VDDが約3.3 Vであることを確認します

DIMの電圧選択pinは未接続で3.3 Vを選びます。5 Vへ変更しません。
別revisionではJ25の構造が異なることがあるため、購入したrevisionの回路図とUSB位置を照合します。

## Windowsでの書込み

1. dsPIC33AK128MC106とPKOB4をサポートするMicrochip公式 **MPLAB X IPE** をインストールします
2. IPEでdeviceを **dsPIC33AK128MC106**、toolを認識された **PKOB4** にしてConnectします
3. `ak106_normal_extender.hex`を選び、Program、Verifyの成功を確認します
4. resetを解除して実行します。書込み中はhostのCS_Nをhighに保ちます

この基板にはPKOB4が載っています。外付けPICkitは通常不要です。
書込み用PGD2/PGC2（RA0/RA1）はこの評価配線では使いません。
Verifyに失敗した場合はHEXの対象MCU・J2/J25/J28・USBデータケーブルを確認します。
debuggerで停止すると通信とlease処理も停止するので、timing測定は通常実行で行います。

ソースから再ビルドする場合は **XC-DSC 4.00** と
**Microchip.dsPIC33AK-MC_DFP 1.6.272** を用い、
`python tools/build_normal_port_extender.py ak106` を実行します。
出力は `build/normal-port-extender/ak106/` です。
共有実装をincludeするため、配布ソースのMC105ディレクトリも削除しないでください。
MC106のcompile/link結果は、その成果物に添付されたbuild-evidence.jsonで確認します。

## 最初の通信と観測

- SPI mode **0**、8 bit、MSB first。1回のCS区間は**48 byte固定**
- 実機調整の開始値は **SCK 1 kHz**、CSを下げてから最初のclockまで**2 ms**、CS-high gap **2 ms**（最後のclock後のCS-low保持も2 msを開始値にできます）
- これらは測定開始条件であり、保証された最大SCK/最小gapではありません
- READYがhighになるまでCSを下げず、次のframeもREADY highを確認して送ります
- 返信は**前に準備されたsnapshot**です。同じframe内で送った命令の結果とは限りません

電源投入後はGPIO/LED0=low、PWM/LED1=low、session=0で待機します。
CS_Nがlowのまま起動してもREADYをlowに保って待ち、CS_Nをhighへ戻すと通信準備を再開します。
この待機中にperipheralやclockの初期化を繰り返しません。
ホストはfreshな非zero sessionを永続的に予約し、HELLO → SESSION → ARMの順に進めます。
SESSION自身は出力をARMしません。boot中のsession再設定はできません。
以降はsequenceを増やし、結果のsession/sequence/phase/CRCを確認してください。
host adapterは「READY待ち→CS-low→48byte全二重交換→CS-high→受信48byte返却」を
共通評価クライアントの`exchange(frame)`へ実装します。各段階にtimeoutを設け、
転送失敗時もCSをhighへ戻します。hostの実ピン/APIと波形は別に検証します。

1. HELLOでcapabilities **GPIO|PWM|ADC = 7**、NEEDS_SESSIONを確認します
2. SESSION/ARM後、GPIO_WRITE(1/0)でLED0の点灯/消灯を確認します
3. PWM_DUTY(250000)、PWM_STARTでLED1とJ17-18の**約1 kHz / 25% duty**を確認します
4. ADC_READでR14を回し、rawが公称約1638～2457の間で連続的に変化することを確認します
5. PWM_STOPとDISARMで両出力lowを確認します
6. ARMして出力を再度動かし、ホスト通信を止めると**5秒のcooperative lease**後にlowへ戻ることを測定します
7. reset後はsession=0へ戻ること、ホストが以前と異なるsessionを割り当てることを確認します

leaseを更新するのは、新しいsequenceのARMまたはKEEPALIVEが成功したときだけです。
GPIO/PWM/ADC命令、HELLO/STATUS、同じrequestの再送では更新しません。
手動評価では各命令の完了確認後にKEEPALIVEを挟み、その成功間隔を概ね2秒以内に保ちます。
手順6のlease測定時だけKEEPALIVEも停止します。

ADCの論理channel 0は物理**ADC1 AN6**です。AN0ではありません。
AVDD基準12bitで、ファームウェアの電圧換算値は公称3,300,000 µVです。
正確な電圧評価には実測Board_VDDで補正します。R14には330 Ω/0.1 µFのfilterがあり、
つまみを動かした後はsettlingを待って読みます。Rev 5回路図のR13=20 kΩ、R14=10 kΩ、
R16=20 kΩによって、公称入力範囲はBoard_VDDの**0.4～0.6倍**、3.3 V給電なら
**約1.32～1.98 V（12bit raw約1638～2457）**です。0～4095全域には達しません。
実際の端点は抵抗・potentiometerの公差、ADC誤差と入力負荷でも変わるため、
この公称値は厳密な合否閾値ではありません。
PWMはSCCP1/OCM1です。ピンのPWM3Lという兼用機能名は、このイメージがmotor-control PWM3を使う意味ではありません。

## 証拠と残っている実機確認

配線表の根拠は下記の公式資料で、MC106用providerとregister/transport testに対応します。
現在のテスト結果は公開候補の実行ログ、Vendor compile/linkは対象ソースの
build-evidenceで確認します。host mockとVendor buildは物理HILではありません。
実物での書込み・配線確認・波形測定は未実施です。
主な確認項目は、SS/MISOの非選択時動作、READY境界、FIFO余裕、SPI mode/CRC、
GPIO/PWM電圧・周波数、ADC精度、reset/lease、連続運転とエラー回復です。

CPUはreset時のFRC8 MHzのままで、Timer1は2 µs/tickです。FRC誤差は物理時間/周波数にも反映されます。
leaseは処理が回っていることが前提で、独立watchdogや安全interlockではありません。
host選択sessionはターゲットflash書込みを不要にしますが、reset後に捕捉済みSESSION+ARMを再送する攻撃は防げません。
認証・production向けのreset跨ぎreplay防止・安全用途の保証はありません。

## 一次資料

- [DIM Information Sheet DS70005556B](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/InformationSheet/dsPIC33AK128MC106-General-Purpose-DIM-Info-Sheet-DS70005556.pdf): pp.2–3 Table 1、pp.5–6 Table 2、p.7 Rev 4回路図
- [Platform User Guide DS70005562D](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/UserGuides/dsPIC33-Curiosity-Platform-Development-Board-User-Guide-DS70005562.pdf): pp.22–23 Rev 5回路図（DIM/LED/pot/J17）、p.25電源、p.29 revision履歴、p.30配置図
- [dsPIC33AK128MC106 Family Data Sheet DS70005539](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/DataSheets/dsPIC33AK128MC106-Family-Data-Sheet-DS70005539.pdf): 64-pin MC106、PPS、ADC、SPI client、Timer1、SCCP
- [Microchip DFP 1.6.272](https://packs.download.microchip.com/Microchip.dsPIC33AK-MC_DFP.1.6.272.atpack): p33AK128MC106.h / p33AK128MC106.gld / MC106 ATDF

ソース内の資料取得記録日: 2026-10-03。以下は依存資料のfingerprintであり、
公開候補firmwareのビルド証拠ではありません。header SHA-256:
`5634068d3225c5940af185622a1c2c5dac90a725d4c88c649925036c68d481e8`。
DFP SHA-256: `78ebe13293e5ad17c8ed4fbc7680bcc9f02e1981bc44272bafd307e8f14c32c5`。
