# RCP over CAN FD — dsPIC Peripheral Fabric node implementation

更新・一次資料確認：2026-12-08（日本時間）。

## 目的と今回の実装

**TC18 clientのRCPメッセージを保持し、配送をCAN FDへ置き換え、
dsPIC33AK/CK側でRCP server/I/Oノードを実行する。**

旧[CAN peripheral調査](TC18_CAN_FD_COMPATIBILITY.ja.md)のEP9は、RCP要求で
CAN peripheralを操作する別機能。その24-bit IDや60-byte CLI制限を、この
RCP transportの能力制限へ転用しない。旧調査と生結果は履歴として残す。

実装を以下の境界に分ける。

| 部分 | 実装と役割 | 検証境界 |
| --- | --- | --- |
| RCP application/codec | 固定版TC18の `rcc_core` / `rcs_core` / ACF codecを無改変で使う | simulatorの実装との互換。会員仕様全体の認証ではない |
| CAN port | `targets/tc18_rcp/port_can_fd.*`：固定相手、PDUキュー、fault通知、単調時刻 | bounded Host adapter。Ethernet/gPTPの代替を装わない |
| Peripheral Fabric node loop | `targets/tc18_rcp/server_can_fd.*`：完成PDUを既存serverへ渡す | 1回最大1 PDU。実peripheral backendとCPU deadlineは別 |
| ISO-TP | `src/vhrc_can_transport.c`：CAN FDへの分割・再組立・flow control | [有限profile](CAN_TRANSPORT.md)。独立vectorとLinux対向試験 |
| dsPIC接続 | `targets/dspic_can/mcc_can_adapter.*`：実在するMCC `CAN_INTERFACE` ABI | 公式CK headersでHost compile。SFR、firmware image、実busは未検証 |

このRCP-on-ISO-TPのbindingは本研究の実験profileである。
**RCP PDUのbyte互換と、OPEN AllianceのEthernet上の規格適合は別**。
新しいRCP opcodeやEP9への包み直しは追加しない。

## 保持するメッセージと置換する層

TC18 `core/port.h` が送受信する**AVTPDU先頭からのRCP PDU全体**を、
1つのISO-TP PDUとして扱う。ACF、Stream ID、sequence、transaction、
CRC、request/responseを再エンコードしない。元のEthernet header、FCSや
simulatorのUDP envelopeはCANへ送らない。[R1][R2]

client側にもCAN portが必要である。既存Ethernet版client binaryを無変更で
CAN adapterへ接続できるとは主張しない。既存client **coreとcommand生成**は
そのまま使い、下位portを差し替える。Ethernet clientをそのまま残すgatewayは
別構成であり、今回のI/Oノードの必須条件にはしていない。

CANにはdata link layerがあり、CAN FDのframe/arbitration/error検出と、
physical側のtransceiver/配線は別の責務を持つ。[S3]
64-byte frameを超えるRCPには、さらにISO-TPのSF/FF/CF/FCを使う。[S1][S2]

### 初版profile

- 事前設定した1対1のphysical addressing。11-bitまたは29-bit CAN ID。
- 送信IDと受信IDは異なる値。相手の送受信IDと逆向きに対応させる。
- CAN FD専用。最大frame data長64 bytes、最大RCP PDU1500 bytes。
- TX/RXはそれぞれ1 PDU進行可能。動的allocationなし。
- ISO-TPのblock size、STmin、WAIT上限、各timeoutを明示設定する。
- CFは順序を検証し、完全なPDUになるまでRCPへ渡さない。
- logical MACとCAN ID pairを固定対応させ、RCP Stream ID内の識別子を保持する。
- Ethernet broadcast discoveryは、明示設定した既知の1 peerへだけ配送できる。
  CAN全ノードの自動発見やmulti-client arbitrationは今回のprofileに含めない。

`rcp_port_send_to`に未知のlogical宛先が来た場合は拒否し、faultを保持する。
動的な`target`切替には、上位session終了とdriver停止後の再設定が必要である。
ISO-TPのextended/mixed addressingやfunctional broadcastを暗黙に追加しない。

RCP自身のresponse分割とCANのISO-TP分割は独立している。
既存RCPが複数のresponse PDUを生成した場合は、各PDUを個別にそのまま配送する。
1500-byte transportを用意しても、既存 `RCS_REQ_PL_MAX` の制限が増えるわけではない。

## 受理・完了・失敗

| 観測 | 意味 |
| --- | --- |
| `rcp_port_send_to` が長さを返す | 完全PDUをport queueへコピーした |
| driver `send_frame` が正を返す | CAN frameをdriverが受理した |
| token付き `tx_complete(success=1)` | そのframeについてplatformが通知したlocal完了 |
| `completed_pdus` | 最終frameのlocal完了まで到達したPDU数 |
| 対向RCPのresponse | 対向のRCP処理結果。上記local完了からは推定しない |

ISO-TP単独にはapplication実行完了の保証がない。[S2]
送信queue受理、CANのACK、RCP responseを同じ成功として扱わない。

固定版 `rcs_core.c` の `q_flush` は、port送信の戻り値を上位へ伝播せず、
一度queueから取り出したresponseを自動では戻さない。[R3]
そのため新portは**queue満杯、route不一致、受信不正、timeout、driver障害を
latched faultとして公開**する。Peripheral Fabric node helperはfault後のPDU dispatchを止める。
呼出し側も全loopで戻り値/faultを確認し、結果不明をapplicationへ通知する。
実行済みGPIO/PWM等の副作用がrollbackされたとは扱わない。
停止の境界は次のcore callの開始前であり、既に入ったupstream関数の内部を
中断する仕組みではない。即時の出力保護は既存backend/applicationの責務である。

timeoutで書込要求を自動再送しない。response喪失時は実行済みかもしれない。
CF順序検査は任意の重複/古いsessionを識別する仕組みではない。
完全なSFの再送は再び受信できるし、CF sequenceは4-bitでwrapする。
既存RCPのsequence/transaction/session検証を残し、exactly-onceを主張しない。

resetの前にboard ownerが送信を取消し/停止し、古いdriver queueをdrainする。
RCP sessionとtransportを協調してresetする。古いcompletion tokenは無視できるが、
ISO-TP自体にsession epochがないため、bus上の古いSF/FFを自動識別はできない。
callbackに渡す時刻は**呼出し時の現在の単調µs**。古いframe timestampを代入しない。

## I/Oノードへの組込み

boardの既存初期化でclock、pin、CAN bit timing、FIFO、filter、transceiverを設定する。
本adapterは未知のSFRやpinを定義せず、初期化やblocking mode切替も呼ばない。
Microchip接続の詳細は[実headerとの接続](../targets/dspic_can/README.md)を参照。

owner taskで以下を行う。ISRが直接このstate machineへ再入しない。

1. static port、RCP server、TX/RX packet slotsとMCC adapterを用意する。
2. 既存 `CAN_INTERFACE` と実TX完了通知元をMCC adapterへ接続する。
3. `vhrc_rcp_can_port_init`、`vhrc_rcp_can_server_init` で固定peer/profileを設定する。
4. driver RXをcopy-outし、`vhrc_rcp_can_port_receive` へ渡す。
5. boardの実completionをtokenと対応させ、`vhrc_rcp_can_port_tx_complete` へ渡す。
6. `vhrc_rcp_can_server_step` を呼び、完成した要求とtimer、TXを進める。
7. 負の戻り値/faultではdispatchを止め、既存applicationのfault/safe-output方針へ移る。

MCCの `Transmit` 成功はFIFO投入にすぎず、FIFOに空きがあることをTX完了にしない。
公式の確認対象driverには十分な成功completion/token callbackがなく、board側の
実完了源との対応が必要である。これが未設定のtarget imageを動作済みにしない。
RX overflowも既存driverがflagをclearする前にboardで捕捉する必要がある。

gPTP packetやhardware TX/RX timestampの代替は実装していない。
`now_us` はlocal timeout用であり、RCP presentation timeの同期品質を保証しない。
時刻指定要求を使う場合は、CAN上の別の時刻同期/時計取得契約を決め、
誤差とworst-case配送時間を検証する。それまでは `ptp_synced` を偽のまま扱う。

## Host検証と資源評価

```sh
cc -std=c99 -O2 -Wall -Wextra -Werror -pedantic -UNDEBUG -Iinclude src/vhrc_can_transport.c tests/test_can_transport.c -o build/test_can_transport
./build/test_can_transport
python3 targets/tc18_rcp/check_transport.py --source-dir /path/to/pinned/tc18-rcp-simulator
python3 targets/dspic_can/check_host.py --source-dir /path/to/pinned/dspic33ck-curiosity-canfd
```

固定sourceが異なる場合はhash検査で停止する。依存repoを変更しない。
HostテストはC99、Python 3.10以上、GCC/Clangを使用する。
`CC` / `--cc` は実行ファイルであり、flagsを混ぜない。
TC18のmanifestはGitに保存されたLF byte列を検証する。Windowsで新規checkoutを
作る際は `core.autocrlf=false` と `core.eol=lf` の両方を指定する。
upstreamの `* text=auto` では前者だけだとnative CRLFになる場合がある。
CIはcheckout processだけにこの設定を与え、内容のhash検査を緩めない。[S4]

差分harnessは**既存client/serverを両経路で実行**する。
対照はISO-TPを持たないwhole-PDU FIFO。方向別の全PDU bytes、client/server events、
最終GPIO/EEPROM/PWM状態を比較する。RC5既定、RC5要求slot数1、
RC1のregister-map用容量334を別buildにする。
正常動作だけでなくCRC error、RC1未提供のADC/PWMの拒否を保持する。
時計は固定して比較するので、latency/jitter/throughputやtimed request成立の証拠ではない。

port境界はshort buffer非消費、queue overflow、route mismatch、timeout後のdispatch禁止、
reset/completionと単調時計を別に検証する。coreは1〜1500の全長と独立PCI vectorsで検証する。
さらに `targets/linux_can` はLinux kernel CAN_ISOTPと両方向のbyte列を比較する。
実CANには送信せず、link kindがvcanであることを確認する。環境制限で未実行なら
`BLOCKED`を記録し、Hostの自己往復を独立実装との相互接続に読み替えない。

全静的領域に加え、server helperの1500-byte局所buffer、既存codecのstack、
driver FIFO、ISR/context、application RAMを含めてlink mapを確認する。
Host `sizeof` はABIが異なるためMCU RAMの確定値ではない。

以下は開発時のLinux x86-64 ABIによる参考値。現在の実行値は各runnerのJSONで確認する。
clientはPC側に置き、この表にclientのautoconfig burst用queueを含めない。

| 実行構成 | server本体 | CAN port | Peripheral Fabric node TX/RX queue | 小計 |
| --- | ---: | ---: | ---: | ---: |
| RC5既定、8 TX/2 RX slots | 19,320 B | 3,416 B | 15,020 B | 37,756 B |
| RC5 compact、要求1/EP・1 TX/1 RX slot | 11,928 B | 3,416 B | 3,004 B | 18,348 B |
| RC1 map容量334、8 TX/2 RX slots | 31,816 B | 3,416 B | 15,020 B | 50,252 B |

小計にdriver、CAN FIFO、stack、application、他coreの領域は入っていない。
公式CK demoのFIFO設定だけでも4,608 bytesあるが、その設定を別boardへそのまま採用しない。
compact構成でも今回のcommand traceは一致した。queueを減らすと受けられるburstや
保留するtimed request数が変わるため、全入力に対する同値最適化とは呼ばない。
実使用の同時要求数・response滞留・flow control条件を先に固定する。

| Target | 今回の到達点 | 残る採用条件 |
| --- | --- | --- |
| dsPIC33CK256MP508 | 実在するCAN FD driver interfaceへのAdapter。小さいrequest-slot設定も比較 | 完全なmap/stack、TX完了/overflow通知、exact-device compiler/DFP、board/実bus |
| dsPIC33AK512MPS506等 | 同じportable transportとTC18 serverを使う設計 | exact型番・generated headers/DFP・XC-DSCと実CAN driver照合。CK ABIを無条件に外挿しない |
| PIC32CM候補 | exact型番ごとに検討 | CAN有無、RAM、driver、必要backendを型番別に確認。MC00へCANを仮定しない |

## 採用条件と残件

必要な次の証拠は、exact-boardのcompiled image/map/disassembly、独立CAN peerとの
実送受信、bus-off/RX overflowとreset、同じapplication trace、cycles/stack/電力、
E2E latency/jitterとworst-case負荷である。runtime stateや副作用は欠落時にも照合する。
単にframe長を小さくしたことを帯域削減や高速化と数えない。
CAN arbitration、bit stuffing、CRC/ACK、flow controlと相手の処理を含む測定が必要。

CAN transportは既存RCPを再利用する接続実装である。新しい圧縮手法や高速化を実証したものではない。

## 一次資料

- [S1: Linux ISO-TP documentation](https://docs.kernel.org/networking/iso15765-2.html)：addressing、SF/FF/CF/FC、CAN FD options。公開説明に基づく限定profileであり規格全文の認証ではない。
- [S2: ISO 15765-2:2024](https://www.iso.org/standard/84211.html)：DoCAN transport/network layer servicesとunconfirmed communication。
- [S3: ISO 11898-1:2024](https://www.iso.org/standard/86384.html)：CAN data link layerとphysical coding sublayer。URLは規格版の公開catalog参照で、実装の適合証明にはしない。
- [S4: Git config](https://git-scm.com/docs/git-config)：`core.eol`、`core.autocrlf`、processの `GIT_CONFIG_COUNT/KEY/VALUE`。
- [R1: 固定TC18 port](https://github.com/MicrochipTech/tc18-rcp-simulator/blob/9995c9526a13ea3bb8559a85e3de598a7201f800/core/port.h)
- [R2: 固定TC18 codec](https://github.com/MicrochipTech/tc18-rcp-simulator/blob/9995c9526a13ea3bb8559a85e3de598a7201f800/core/avtp_1722.c)
- [R3: 固定TC18 server](https://github.com/MicrochipTech/tc18-rcp-simulator/blob/9995c9526a13ea3bb8559a85e3de598a7201f800/rc_server/rcs_core.c)
- [R4: 公式CK CAN demo](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/tree/06a7943e1c114f5853f7eab8d959fb4bbb57c98f)

実行ごとのcommands・raw output・source hashはrunnerのJSONと公開CIに記録する。Host ABIの値と過去の記録は実機の資源・性能証拠ではない。
