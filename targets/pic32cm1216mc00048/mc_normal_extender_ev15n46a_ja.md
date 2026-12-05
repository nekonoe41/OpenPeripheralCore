# PIC32CM MC00 Curiosity Pro（EV15N46A）評価手順

対象は **PIC32CM1216MC00048 搭載 EV15N46A**。書き込むイメージは
`mc-eval_normal_extender.hex`。`mc_normal_extender.hex` は未設定時に停止する
汎用ビルドであり、この手順では使わない。既存の master/smoke イメージとは別物。

基板の配線表はMicrochip DS70005440Aを根拠にしたソース内の設計記録です。
手元の実装MCUと基板revisionを照合してから接続してください。
**実基板での書込み・波形・通信・ADC精度は未測定（HIL NOT_RUN）**。
1 kHz は初回評価用の設定で、実測済みの通信速度保証ではない。
host側には3.3 VのSPI mode0、独立したCS制御、READY入力が必要です。
利用者が選んだhostの回路図とAPIへ下表の信号を対応付けてください。
現在のVendorビルドは対象ソースのbuild-evidenceで確認します。Windows USB実行はNOT_RUNです。

## 用意するものと電源

- EV15N46A、データ通信対応 USB Micro-B ケーブル、MPLAB X IDE/IPE
- 3.3 VロジックのSPI host と READY 入力、共通 GND、短い配線
- 初回は無負荷測定用のオシロスコープ/ロジックアナライザと電圧計
- CS を target 3.3 V に保持する外付け 10 kΩ、READY を GND に保持する
  外付け 100 kΩ。電源投入・reset 中の未駆動期間にも既知の状態にする

電源を切ってから **J102/VCC_SEL の 2–3 を短絡して 3.3 V** にする。
1–2 は 5 V なので、このイメージと 3.3 V host では使わない。
**J101/MCU current measurement の短絡を維持する**。
DEBUG USBから基板を給電し、SPI hostはその機器の仕様に従って個別に給電する。
hostの電源出力と基板の3.3 V/5 V出力は接続しない。
VCC_TARGET（EXT1 pin20）を測定し、約 3.3 V を確認してから SPI を駆動する。
基板無電源時に host から信号を入れない。

Arduino shield、EXT 拡張基板、PDEC エンコーダをすべて外す。
Data Visualizer/DGI の SPI/GPIO 機能を停止し、基板を電源再投入する。
オンボード EDBG は SWD 書込みだけに使う。DGI は信号を共有するため併用しない。
LIN J502 は出荷時の未装着のまま、LIN 外部電源も未接続でよい。
この配線では LIN/CDC の PA04～PA11 をリンクに使わず、抵抗取り外しは不要。

## SPI hostとEV15N46Aの配線

EXT1 は **J200**、EXT2 は **J201**。ピン1の基板表示を起点に数え、
ヘッダを見た左右の印象で判断しない。回路図 p.32 の奇数/偶数列を参照。

| host側の信号 | EV15N46A の接続点 | MCU / 役割 | 方向（基板基準） |
|---|---|---|---|
| SCK | EXT1/J200 pin18 | PA19 / SERCOM1 PAD3 | 入力 |
| MOSI | EXT1/J200 pin16 | PA18 / SERCOM1 PAD2 | 入力 |
| MISO | EXT1/J200 pin17 | PA16 / SERCOM1 PAD0 | 出力、CS high時は高インピーダンス |
| CS（active low） | EXT1/J200 pin15 | PA17 / SERCOM1 PAD1 | 入力 |
| READY input | EXT1/J200 pin6 | PA21 / active high | 出力 |
| GND | EXT1/J200 pin19（またはpin2） | 共通GND | — |

CS の 10 kΩ pull-up の上端だけを EXT1 pin20（target 3.3 V）へ接続する。
READY の 100 kΩ pull-down は pin6 と GND 間に接続する。
**EXT2 pin15 は PA15 なので、CS をそこにつながない。**
Arduino の D10/SPI-SS も PA27 なので今回の CS ではない。

| 評価するリソース | 接続点 | 初期/安全状態 |
|---|---|---|
| GPIO channel0 | EXT1/J200 pin5 = PA20（Arduino D2/J804 pin3と共通） | push-pull Low |
| PWM instance0/channel0 | EXT2/J201 pin3 = PA08（J803 pin5/ADC4と共通） | 停止時high-Z、1 kHz、active high |
| ADC instance0/channel0 | J700/DAC-OUT pin1 = PA02、pin2=GND | ADC0 AIN0、12 bit |

J700 はシルクに DAC とあるが、このイメージでは **ADC入力** として使う。
初回 ADC は pin1 を pin2/GND に接続し、0付近を確認する。
その後 0～3.3 V 内の既知電圧を加える。出力・電源線を直接短絡しない。
ADC の INTVCC2 参照は実際には VDDANA。本イメージの換算値は公称
3,300,000 µV で、独立した精密基準ではない。精度評価時は VDDANA を測定し、
provider の `adc_vddana_uv` を実測値に更新して再ビルドする。
J701/VREF はこの内部 VDDANA 参照の選択には使わない。
PWM 停止時に測定点を0 Vへ保持したい場合は、PA08とGND間に10 kΩを付ける。
GPIO/PWM は初回は高インピーダンスの測定器だけにつなぐ。

PA16/17/18 は基板の PDEC 抵抗回路、PA16/17/18/19 は DGI SPI、
PA20/21 は DGI GPIO と共有される。未接続PDECにも受動抵抗負荷が残る。
回路図 pp.35–36 の入力負荷を含め、実測時に Low/High電圧と立上りを確認する。

## ビルドと書込み

再ビルドする場合はリポジトリ root で実行する。

```sh
python3 tools/build_normal_port_extender.py mc-eval
```

必須ツールは **XC32 6.00 / PIC32CM-MC_DFP 1.5.244**。
生成物は `build/normal-port-extender/mc-eval/mc-eval_normal_extender.hex` と
同ディレクトリの `build-evidence.json`。配布ZIPのチェックサムとdevice名も確認する。
`MC_NORMAL_EXTENDER_EV15N46A` 定義と concrete provider、
`mc_normal_extender_platform.c` を使用する専用ビルド。
元の `mc_platform.c` を同時にリンクしない。

1. hostのCSをHigh、SCKをLowにし、データ転送を停止する
2. DEBUG USB を PC に接続する。基板内 EDBG により外部プログラマは不要
3. MPLAB IPE で Device=`PIC32CM1216MC00048`、Tool=接続されたEDBGを選ぶ
4. 上記HEXを読み込み、Program→Verifyを実行する。ファームウェアは置き換わる
5. debuggerのhalt状態を解除し、reset後に実行させる。CS Lowの間はREADY Lowで
   安全状態を保持し、CSがHighになったら通信準備を再開する
6. READY Highを確認する。debuggerで `mc_normal_extender_boot_status` が
   `MCU_HAL_OK` であることも確認できる

本作業で実際の書込みは行っていない。ここは利用者が接続した実基板で行う手順。

## 最初のプロトコル試験

SPI hostを **mode0、MSB first、8bit、SCK=1000 Hz** に設定する。
READY High確認後にCSをLowにし、初回クロックまで **2 ms以上** 待つ。
1回のCS内で48 byteを全二重転送し、最後のbit後にCSをHighに戻す。
CS Highは **2 ms以上** 保ち、次の転送もREADY Highを待つ。
48 byteで384 msかかる。受信するのは要求送信前に準備されたreplyなので、
同じrequestを変更せず再送し、CRC・session・opcode・sequence・phaseを照合して
APPLIEDを確認する。HELLOはdiscovery応答へ切り替えるため、命令結果のpollには使わない。
READYは高いSCKを許可する指標ではない。

起動直後はsession0、unarmed、安全状態。HELLOで能力とNEEDS_SESSIONを確認し、
hostが再利用しない非ゼロsession番号を保存してから SESSION(opcode11, seq0, arg0)
を送り、採用されたsessionをreplyで確認する。それからARMを行う。
通電ごとに新しいsessionを予約する。実行中のsession差替えは認めない。
この評価方式は悪意ある完全リプレイへの認証ではなく、MCU側の永続epochも実装しない。

ARM → GPIO_WRITE(1/0) → PWM_DUTY(250000) → PWM_START →
ADC_READ → PWM_STOP → DISARM の順で、各replyの完了を確かめる。
leaseを更新するのは **新しいsequenceのARMまたはKEEPALIVEの成功時だけ**。
GPIO/PWM/ADC命令、HELLO/STATUS、同一requestの再送では更新しない。
手動評価では通常命令の完了確認ごとにKEEPALIVEを挟み、成功間隔を概ね2秒以内に
保って **5秒のleaseが切れる前に** 更新する。最後に意図的に通信を停止してlease失効後の
GPIO Low/PWM high-Zを測定する。MCU処理が停止した場合の独立した安全回路ではない。

USB–SPIを使う場合は任意のFT232H adapterを利用できる。独自hostでは
READY待ち、CS制御、48 byte全二重転送、timeoutを`exchange(frame)`へ実装する。
[共通評価手順](../../experimental/normal-port-extender/EVALUATION_JA.md)を参照し、
hostの端子・APIと実機波形を別に検証する。

## 検証範囲と一次資料

- source/register-modelでSERCOM1選択、PA16–19 mux C、DOPO3/DIPO2、
  PA20 GPIO、PA21 READY、CS境界・overflow・timeout・停止処理を検査対象とする
- vendor compile/link は対応する `build-evidence.json` の結果を参照
- HIL未実施項目: MISO三態、READY/CS境界、実速度、lease実波形、
  電源断/reset時replay、ADC基準精度、外部SPI hostとの実機統合

[製品ページ](https://www.microchip.com/en-us/development-tool/ev15n46a)、
[DS70005440A ユーザーガイド](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU32/ProductDocuments/UserGuides/PIC32CM-MC00-Curiosity-Pro-User-Guide-DS70005440A.pdf)
の表4-1/4-2（pp.10–11）、表4-5/4-6/4-8（pp.12–13）、
表4-10（p.14）、DGI説明（p.23）、回路図（pp.30–32、35–37）が設計記録の根拠。
SERCOM muxの根拠は
[Microchip PIC32CM-MC DFP 1.5.244](https://packs.download.microchip.com/Microchip.PIC32CM-MC_DFP.1.5.244.atpack)
のexact-device PIO header。
取得日・PDFハッシュ・信号表は隣の `mc_normal_extender_ev15n46a_authority.json`。
