# Touch adapters and separately acquired Microchip inputs

## 公開するソース

OpenPeripheralCore が公開するのは独自に実装した Touch 契約、状態管理、
ボード設定、Microchip API への薄いアダプタ、取得・検証用ツールとテストです。
これらのプロジェクト独自部分にはリポジトリの [Apache License 2.0](../../../LICENSE)
を適用します。Microchip の取得・校正・キー検出・スライダー／ホイール計算を
再実装したライブラリではありません。

## 外部ライブラリ

内蔵 Touch のローカルビルドは **@mchp-mcc/touch-library 4.4.0** を別途取得します。
Microchip の `.a`、API ヘッダ、テンプレート、ダウンロードした DFP、生成した
ファームウェアは、この公開ソースには含めません。Microchip 部分の権利者は
© 2023 Microchip Technology Inc. and its subsidiaries です。

- [固定版の root LICENSE](https://unpkg.com/@mchp-mcc/touch-library@4.4.0/LICENSE.txt)
- [固定版パッケージ](https://registry.npmjs.org/@mchp-mcc/touch-library/-/touch-library-4.4.0.tgz)
- パッケージ SHA-256: `c3346ca3d101f691dc06a5b922013750b482c239d7e530f3d7a76809e3f38763`
- root LICENSE SHA-256: `d2d27365b261a2f116175378507e8488b9adcfa97654d62c2405d38ceb366d7a`

利用者が同梱の利用条件と各ファイルの通知を確認し、同意した環境でのみ
`prepare_touch_vendor.py --accept-microchip-license` を実行します。
取得物は無視対象の `build/` に置きます。このフラグは利用者の明示的な選択であり、
本プロジェクトが第三者の権利や配布許可を付与するものではありません。

Microchip 製品での使用条件や同梱第三者条件は外部パッケージの原文に従います。
本リポジトリの Apache License は外部パッケージ、リンクした成果物全体、
その他のベンダー資産を再許諾しません。生成した Touch ELF/HEX の提供・公開には、
その成果物に適用される権利と条件を別途確認する必要があります。

公開側の `package_normal_port_extender_eval.py` は従来の GPIO/PWM/ADC 用
3 構成だけを対象とし、内蔵 Touch の ELF/HEX を自動的に同梱しません。
外付け MTCH2120 の独自ドライバは、この Touch ライブラリをリンクしません。

## 検証範囲

ホストのテストダブルは状態・エラー・期限・データ整合性を検査します。
ベンダーの実センシング処理や電極の精度を証明しません。
実機書込み、校正、感度、ノイズ耐性、処理時間、物理 HIL は未検証です。
