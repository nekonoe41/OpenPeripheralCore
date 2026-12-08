# 仮想センサー：既存TC18 EEPROMモデルのHost再利用

既存の仮想デバイス基盤のHost再利用実験。
**既存のCモデルを無改変でコンパイル・実行し、20 transaction／57 checkを確認した。**
別のEEPROMモデル、RCP wire、HAL、需要駆動frameworkは作っていない。

## 何を再利用したか

一次実装は`MicrochipTech/tc18-rcp-simulator`の固定HEAD
[`9995c9526a13ea3bb8559a85e3de598a7201f800`](https://github.com/MicrochipTech/tc18-rcp-simulator/commit/9995c9526a13ea3bb8559a85e3de598a7201f800)。
`rc_server/endpoints.c`のSPI EEPROMモデルを、公開`ep_models_exec` APIで呼ぶ。
[`ep_api.h`](https://github.com/MicrochipTech/tc18-rcp-simulator/blob/9995c9526a13ea3bb8559a85e3de598a7201f800/rc_server/ep_api.h)
が示すとおり、request/responseとモデル状態が境界であり、RCP lifecycle・CRC・queueはserver coreの責務である。

[C harness](reuse_eeprom.c)は入力transactionと期待する観測だけを定義する。
[runner](check_host.py)は既存の
[TC18 source manifest](../peripheral-fabric/targets/tc18_rcp/source_manifest.json)を再利用し、外部checkoutから読み取ってbuildする。
上流sourceを本repoへコピーしたり、外部checkoutを変更したりしない。

| コンパイルに使う一次source | SHA-256 |
| --- | --- |
| `rc_server/endpoints.c` | `92e1a6f0d46b4f698fc58c99286f93d26c8d20fa580c44edf6102c121aa05038` |
| `rc_server/ep_api.h` | `2695b4b5bafe76277b4799246421b5ea38c04bd28b58eb95a662ac89a95bcd04` |
| `core/rcp.h` | `3cdd87d8c3615e74930968eb7da6f16791a1de96a56a7dd20e01fc334461d7cb` |

モデルはすでにtransaction駆動で軽い。EEPROMに新しいtick省略処理を加える意味はない。
温度モデルも存在するが、今回は追加のモデルを同時に移植せず、EEPROM一つへ限定した。
温度側には実際に`ep_tick`のdriftがあり、呼出し時刻・回数・`tick_dir`が意味を持つ。
温度を扱う次段階で、read時だけの再計算へ勝手に置換しない。

## 固定した観測と結果

| 実行した条件 | 固定HEADで確認した結果 |
| --- | --- |
| ID／初期内容／status | ID `29 41`、初期pattern、status 0を返す |
| WRITE後のREAD／status | 指定dataを読み返せ、statusのWEL bitが立つ。WRITE完了待ちやwrite-enable手順を物理品と同等には模擬しない |
| 256-byte境界／大きい16-bit address | addressを256で剰余化してwrapする。大きいaddressをerrorとするモデルではない |
| 空transaction／短いREAD・WRITE command | error 15。空入力はtransfer数を増やさず、短いcommandは増やす。内容は変化しない |
| 未知command | errorなしのzero応答。独自に拒否する実装へ置換しない |
| commandだけの取引と別dummy取引 | 別transactionは継続readにならない。READには改めてcommand/addressが必要 |
| configuration event 7 | device commandを実行せず成功応答。EEPROMとtransfer数は変化しない |
| 応答容量超過 | `EP_RSP_MAX`（このbuildでは320）へclampしerrorなし。対応済みの無損失long transferとは解釈しない |
| reset／二つのinstance | resetでdemo pattern・status・transfer数を復元し、他instanceは変化しない。ownerのclock/contextとtick stateは残る |

観測値の出典は上記固定版の
[`endpoints.c`](https://github.com/MicrochipTech/tc18-rcp-simulator/blob/9995c9526a13ea3bb8559a85e3de598a7201f800/rc_server/endpoints.c)
と実行log。特に**resetでEEPROM内容がdemo patternへ戻る**のはこのモデルの意味であり、
実EEPROMの不揮発性を再現した証拠ではない。目的は既存モデルをoracleとして再利用すること。
実センサー／EEPROM製品への忠実度は別の仕様・試験が必要である。

transactionはこのAPIではatomic。取引中のchip-select変化、byte間の応答、電気的reset中断は試験していない。
resetをtransaction間に入れる検証を、in-flight reset検証へ読み替えない。

## 再実行

Python 3.10以上、C99に対応するGCC/Clangと、固定版の既存checkoutが必要。
外部sourceのhashが違えばbuild前に失敗する。`CC`または`--cc`にはcompiler実行ファイルを指定する。

```sh
python3 experimental/virtual-device/check_host.py \
  --source-dir /path/to/tc18-rcp-simulator \
  --out build/virtual_sensor_host.json
```

実compile flagsは`-std=c99 -O2 -Wall -Wextra -Werror -UNDEBUG`。
2026-12-08のHost実行ではGCC 14.2.0でbuild・実行が成功した。
JSONへcompiler version、実command、stdout/stderr、全transactionの入力・出力・error・状態counter、
source SHA-256を保存する。上流sourceとharnessのhashを実行後にも照合する。
`UPSTREAM_MODEL_REUSED`はこの固定モデルの再利用・列挙した観測の確認を示す。
CAN/RCP適合、全入力に対する証明、実機driver、性能改善を意味しない。

## 次に接続する境界

本harnessはdevice backendのHost試験であり、RCP codec/server、network transport、
Mock pin waveform、実SPI target/slaveを通していない。RCP自体の既存資産は
[TC18 Host audit](../peripheral-fabric/targets/tc18_rcp/check_host.py)を再利用し、ここで重複実装しない。

実デバイスへ進む際には、**DUTのSPI/I2C controller → 仮想デバイスMCUのtarget/slave**という
bus側の役割と、**RCP Peripheral Fabric node → アプリ設定**の制御側の役割を分ける。
上位側のSPI controllerだけでは、MCU側のtarget/slave応答期限は満たされない。
通常PEのupstream SPIを下流device busへ無条件に共用しない。

次のMockでは既存RCP transactionをfixture入力へつなぎ、busの分割・reset・欠測と期限を明示する。
Targetでは対応するdriver、pin/instance、bus速度、応答期限、電圧、同時I/O、clock、全RAM/stackを固定し、
logic analyzerで比較する。新wireや通常PE予約byteへのpayloadは追加しない。
必要なdriver・電気条件が成立しなければその配置を棄却し、別ownerの機能を完成済みと扱わない。
