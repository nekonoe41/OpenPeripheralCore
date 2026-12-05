# 通常 Port Extender 評価手順（Windows / SPIホスト）

> **Development Preview・実験版・実機未検証。**
> 現在のVendorビルドは対象ソースのbuild-evidenceで別途確認します。
> 実機書込み・電気特性・タイミング・HIL・Windows USB実行はNOT_RUNです。

[構成選択・現在のソースからのビルド手順](START_HERE_JA.md)

評価パック生成ツールは、下記の評価ボード用にビルドした専用HEXと、
そのソース・コンパイラ・DFPを確認する証拠をまとめます。ソースsnapshotに
ビルド済みHEXは含まれません。起動すると GPIO は
安全側、PWM は停止し、SPI の HELLO と SESSION を受け付けます。ARM を
受けるまで出力変更は実行しません。実機への書き込み、配線、電圧・波形測定は
まだ行っていません。HEX のビルド成功と実機動作確認は別の結果です。

## 使用するボードとファイル

| 系統 | 評価ボード | 実装 MCU | ビルド名 |
|---|---|---|---|
| MC | [Microchip EV15N46A](../../targets/pic32cm1216mc00048/mc_normal_extender_ev15n46a_ja.md) | PIC32CM1216MC00048 | `mc-eval` |
| CK | [Microchip DM330030](../../targets/dspic33ck256mp508/ck_dm330030_eval_ja.md) | dsPIC33CK256MP508 | `ck-eval` |
| AK | [Microchip EV74H48A ベース + EV02G02A DIM](../../docs/evaluation/AK_EV74H48A_EV02G02A_JA.md) | dsPIC33AK128MC106 | `ak106` |

ボードごとの日本語ガイドを先に確認してください。ジャンパ、コネクタ番号、
オンボード回路との共有、書き込みツールは各ガイドに記載します。
通常の `mc` / `ck` / `ak` HEX は未設定プロバイダのコンパイル検証用です。
評価には上表の専用 HEX を使います。AK128MC105 用 HEX を MC106 のボードに
書き込まないでください。MC106の実機結果はMC105の検証を代替しません。

## SPIホストとの接続

SPI mode0の全二重通信、独立したCS制御、READY入力を備える3.3 V hostを
用意します。MCU側の実ピンは各ボードガイドに従い、host側の端子とAPIは
利用者が自分の回路図・SPI/GPIO仕様へ対応付けます。接続前に電圧、方向、
reset中の信号状態を確認してください。USBデバッガはSPI bridgeではありません。

- host SCK → ボード SCK
- host MOSI → ボード MOSI / SDI
- host MISO ← ボード MISO / SDO
- host CS → ボード SS（Low 選択）
- host GPIO 入力 ← ボード READY（High で新しい転送を開始可能）
- GND ↔ GND

信号は3.3 Vの評価配線とします。各機器はその仕様に従って個別に給電し、電源出力どうしは
接続しません。電源を切って配線し、共通 GND と信号方向を確認します。外部
モーター、パワー段、リレー等は接続せず、最初は基板 LED、テスター、
オシロスコープ等で評価します。RESET 中や電源投入時はファームウェアによる
出力保証がありません。

### host側の転送adapterの責任

`tools/normal_port_extender_eval.py` の `EvalClient` は
`exchange(frame: bytes) -> bytes` を持つオブジェクトを受け取ります。
adapterは以下のCS／READY／SPI処理とtimeoutを実装します。EvalClientは
コーデック、リトライ、SESSION、評価シーケンスを担当します。adapterの単体
検証と実機波形の確認はhost実装側の責任です。

1. CS を High に保ち、前回の終了から最低 2 ms 待つ
2. READY が High になるまで待つ。3 秒を超えたらタイムアウト扱い
3. CS を Low にして、クロック開始前に最低 2 ms 待つ
4. SPI mode 0、MSB first、SCK 1 kHz、8 bit 単位で **48 byte 全二重転送**
5. 成否にかかわらず CS を High に戻す。受信 48 byte を返す

この低速設定は初期評価用です。48 byte の転送は約 384 ms かかります。
MCU はポーリング方式で、任意の高速 SCK や短い CS パルスに対応するという
意味ではありません。READY は選択後に Low になるため、転送途中では待ちません。
CS を上げずに複数フレームを連結してはいけません。受信した応答は
**CS開始前に準備された返信snapshot**です。同じ転送で送った要求の完了を
意味しないため、CRC、session、sequence、phaseを照合して完了を待ちます。

フレーム定義は [README](README.md) にあります。
`normal_port_extender_frame.py` は標準ライブラリだけで動くコーデックです。
hostの実ピン番号・電圧・SPI/GPIO APIへの接続は、この汎用契約だけでは
確定しません。host実装と実機接続を別に確認し、board descriptorを変更した
場合はMCU側も再ビルドして新しい証拠を取得してください。

## Windows で書き込む

1. Microchip 公式の MPLAB X / IPE と、ボードガイド指定のプログラマを用意する
2. IPE で上表の **完全な MCU 型番** を選ぶ。ボードのシルク・搭載 MCU と照合する
3. 対応ボードの `firmware/<build-name>/*_normal_extender.hex` を選ぶ
4. ボードガイドの給電・ジャンパ・デバッグ接続を確認し、Program 後に Verify を実行する
5. デバッガの Run/Release、または電源再投入で単独動作に戻す。SPI ホストはまだ開始しない
6. 初回は READY と GPIO/PWM の停止状態を測定してから HELLO を送る

未接続や型番未対応を無視して近い型番を選ばないでください。書き込み先の
既存アプリケーションは置き換わるので、必要な元の HEX は保存しておきます。
このリポジトリのビルド・パッケージツールは書き込みを実行しません。

PowerShell でファイルの SHA256 を確認できます。各 HEX の正しい値は同梱の
`build-evidence.json` と `SHA256SUMS` にあります。

```powershell
Get-FileHash .\firmware\mc-eval\mc-eval_normal_extender.hex -Algorithm SHA256
```

## 起動時の SESSION と再起動

評価イメージは毎回 session=0、needs_session=true で起動します。
ホストは、過去に使っていない 32 bit 値を永続保存してから SESSION を送信し、
APPLIED を確認します。次に sequence=1 から通常の要求を送ります。SESSION
だけでは ARM されません。実行中のセッションを別の値へ切り替えることはできません。

付属ホストは `%LOCALAPPDATA%\OpenPeripheralCore\sessions.txt` に単調増加する
値を追記して flush/fsync し、排他ロックで二重利用を防ぎます。ログを削除・
巻き戻し・別 PC の古いコピーで置き換えないでください。クラッシュ後の `.lock`
が残った場合は、他のホストが動いていないことを確認してその lock だけを除き、
sessions.txt は保存します。ログ末尾が壊れている場合は自動修復せず停止します。
`LOCALAPPDATA`が未設定の場合の既定パスは
`~/.local/state/OpenPeripheralCore/sessions.txt`です。

POSIX では新しく作ったディレクトリエントリも fsync します。Windows では
ファイルの flush/fsync までを行い、PC の突然の電源断やストレージ障害をまたぐ
カウンタの耐久性は保証・検証していません。そうした事象の後は評価を停止し、
ボードを RESET して配線上の古い要求を破棄し、ホストの journal を確認してください。
本評価方式を製品の永続リプレイ保護として使わないでください。

これは単独ホストによる評価を動かすための方式です。デバイス側に永続カウンタを
持たないため、電源断をまたいで録画済み SESSION と ARM の一式を送り直す攻撃は
排除できません。認証や製品用の再起動後リプレイ保護ではありません。通常の
同一セッション内では、古い sequence や内容の異なる再送を拒否します。

再評価するときはホストを終了し、ボードを RESET してから新しい SESSION を
確保します。既に動いているセッションを付属ホストが勝手に引き継ぐことはありません。

## 任意のUSB–SPIホスト：FT232H

同梱のUSB–SPI adapter実装を使う場合は、
[Adafruit FT232H USB-C breakout（製品 2264）](https://www.adafruit.com/product/2264)
を使えます。所持・購入を前提にはしていません。
[メーカーのピン表](https://learn.adafruit.com/circuitpython-on-any-computer-with-ft232h/pinouts)
に従い、I2C スイッチを OFF にし、D0=SCK、D1=MOSI、D2=MISO、D3=CS、
D4=READY 入力、GND=共通 GND とします。5V/3V 電源ピンは対象ボードへ接続しません。

Windows のドライバは
[Adafruit の手順](https://learn.adafruit.com/circuitpython-on-any-computer-with-ft232h/windows)
と [PyFtdi の手順](https://eblot.github.io/pyftdi/installation.html#windows)
を参照します。Zadig を使う場合は対象 FT232H の USB ID **0403:6014** だけを
選び、他の USB デバッガのドライバを変更しないでください。メーカー側と PyFtdi
側でバックエンドの案内が異なるため、実際に列挙できることを確認して進めます。
この公開候補ではWindows USB実行と実機USB通信は未検証です。使用する
PyFtdi/backendの対応OSと導入手順を上記の公式資料で確認してください。

Python 3.10 以降の PowerShell 例（パッケージを展開したディレクトリ）：

```powershell
py -3 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r .\host\requirements-eval.txt
.\.venv\Scripts\python.exe -c "from pyftdi.ftdi import Ftdi; Ftdi.show_devices()"
.\.venv\Scripts\python.exe .\host\normal_port_extender_eval.py probe
# ボードを RESET してから、GPIO/PWM/ADC を評価
.\.venv\Scripts\python.exe .\host\normal_port_extender_eval.py demo --hold 10
# 再び RESET してから、KEEPALIVE を止めたときの回復を評価
.\.venv\Scripts\python.exe .\host\normal_port_extender_eval.py lease-test
```

リポジトリから実行する場合は `host` を `tools` に読み替え、requirements は
`experimental/normal-port-extender/requirements-eval.txt` を指定します。
複数の FT232H がある場合は列挙で確認したシリアル番号付き URL を `--url` に指定します。
`demo` は ADC 読み出し、ARM、GPIO High/読み戻し、PWM 25%、KEEPALIVE、DISARM
を行います。`lease-test` は KEEPALIVE を止め、5 秒以上の lease 後に armed=false、
health=expired、安全停止の HAL 応答を確認します。JSON の PASS は応答の確認で、
実際の端子電圧や波形の測定結果ではありません。

## 実機で記録する項目

- 型番・基板リビジョン、HEX SHA256、Program/Verify の結果
- RESET 中、起動後、DISARM 後、lease 失効後の GPIO/PWM 電圧
- HELLO の能力、時間分解能、lease 値、SESSION の採用
- ADC の GND と基板ポテンショメータ／既知電圧に対する raw 値
- PWM 周波数・25% duty、READY/CS/SCK の実測波形
- ホスト停止、ケーブル切断、途中 RESET 後に勝手に再 ARM しないこと

READY が上がらない場合は給電、正しい eval HEX、ジャンパ、基板ガイドの競合回路を
確認します。CRC 不一致は配線・mode・CS 長・SCK を確認します。異常時に同じ要求を
無制限に増番して送らず、ホストを停止し、出力を測定してから RESET してください。
