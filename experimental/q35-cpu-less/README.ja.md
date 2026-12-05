# Q35 ランタイム CPU-less Port Extender の研究実装

[English（正本）](README.md) · [プロトコル・構成の詳細](../../docs/q35-true-cpu-less-r3.md)

OpenPeripheralCore v0.1.0 Development Preview に含める、PIC18F56Q35 /
EV55P36A 向けの**実験用モデルと参照 RTL**です。初期化後に CPU を動かさず、
SPI フレームの検証、出力の一括更新、通信タイムアウト、PWM／ADC のイベント処理を
ハードウェアで行う設計を扱います。起動時の初期化では CPU を使用します。

**実機に書き込める Q35 実装は未完成です。** 汎用合成のリソース判定は不合格で、
対象デバイス用の CLB イメージと周辺回路の接続も未完了です。
実機検証は `HIL_NOT_RUN`、CPU-less の書き込み用ファームウェアは含みません。
旧設計が想定した RB0 から `CLBINxPPS` への直結は、このデバイスでは使用できません。
代替となる物理経路も未確定です。
[配線前提の訂正](../../docs/q35-true-cpu-less-r3.md#clb-resource-discipline)を参照してください。

## この Snapshot で再現した検証

v0.1.0 候補に対し、Linux 上で次の結果を確認しました。

| 検証 | 結果と範囲 |
| --- | --- |
| Python 動作モデル・実機用生成の拒否 | 11 テスト合格。固定 seed による不正フレーム 20,000 件と、使用できない旧 MOSI 経路の拒否を含む |
| DFP デバイス分離 | 人工データによる 4 テスト合格。他機種の情報で対象機種の不足を補えないことを確認 |
| RTL シミュレーション | Icarus Verilog 12.0 で engine／raw SPI の両テストベンチが合格 |
| ソース・公開境界の検査 | 動作モデルと RTL を含めて 51 項目合格 |
| exact-device DFP の token 検査 | PIC18F-Q DFP 1.30.487 の PIC18F56Q35 ファイルだけを読み、22 symbols・7 capability families を確認 |
| exact-device 統合境界の compile／link | XC8 4.00＋PIC18F-Q DFP 1.30.487 で合格。副産物の HEX はビルドスクリプトが削除 |
| 汎用合成のリソース判定 | **不合格**。Yosys 0.52／ABC 0.52 で engine は 4 入力 LUT 229 個・FF 111 個、top 全体は LUT 237 個・FF 164 個 |
| 公式ツールによる exact-device CLB の fit／routing・生成イメージ | 未成立。検証済みの生成イメージなし |
| ボードの実機検証 | `HIL_NOT_RUN` |

engine の汎用 LUT 数は、既存 verifier が比較する 128 要素の基準を超えています。
これは汎用合成による見積りであり、Microchip の配置配線結果や、別の実装も不可能だと
いう証明ではありません。今後の変更を同じ条件で測定できるよう、不合格となるゲートを
そのまま残しています。

内部のアーキテクチャ改訂は R3（`0.3.0-prehil`）です。
OpenPeripheralCore パッケージのバージョンとは別に扱います。

## ローカルでの実行

リポジトリのルートから実行します。動作モデル、デバイス分離、ソース検査には
Python 3.10 以降を使用します。Windows で Python が `python` として登録されている
場合は、以下の `python3` を `python` に置き換えます。

```sh
python3 tests/host/test_q35_true_cpu_less_r3_final.py
python3 tests/host/test_q35_true_cpu_less_r3_dfp.py
python3 tools/verify_q35_true_cpu_less_r3.py
```

RTL の確認は、Icarus Verilog の `iverilog` と `vvp` を `PATH` に置いて実行します。

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --run-tests
```

Yosys と付属の ABC を `PATH` に置くと、既知のリソース不足を再現できます。
次のコマンドは現状では非ゼロで終了し、見積り結果をファイルに出力します。

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --run-yosys --output build/q35-true-cpu-less-r3/resource-evidence.json
```

この Preview では、次の書き込み可能性の検査も**不合格になるのが正しい状態**です。

```sh
python3 tools/verify_q35_true_cpu_less_r3.py --require-flashable
```

exact-device コンパイルの境界確認には
`tools/build_q35_true_cpu_less_r3_boundary.py` を使用します。別途導入した XC8 と
対象の PIC18F-Q DFP を `XC8_ROOT`／`PIC18F_Q_DFP_ROOT` で指定します。
これは安全停止を行う統合境界のコンパイルで、スクリプトはコンパイラが副産物として
生成した HEX を削除します。プロトコルエンジン全体のリソース適合や実機動作を
確認するものではありません。

## ソースの構成

- 採用した RTL は `rtl/` の `q35_true_cpu_less_r3_engine_v2.sv`、
  `q35_true_cpu_less_r3_spi_frontend.sv`、`q35_true_cpu_less_r3_top_v2.sv` です。
- 動作モデルは `tools/q35_true_cpu_less_r3_model.py` です。
- `authority/q35-true-cpu-less-r3-build-manifest.json` が最終入力を示します。
  superseded の一覧は履歴情報であり、旧入力ファイルは今回の Snapshot には含みません。
- 対象デバイスの統合境界コードは `targets/pic18f56q35/experimental/` にあります。

managed Port Extender と hardware-only SPI／DMA endpoint では、CPU の動作や
フレーム検証の保証が異なります。それらの測定結果で R3 の未達ゲートを合格にすることは
できません。
