# OpenPeripheralCore G05 (P1: Host-side Capture / Logic Analyzer Reference Model)

> **非主張明記 / Non-Claim Notice**: 本パッケージはホスト側で動作する機能参照モデル（Python標準ライブラリのみ）であり、**実機DMA帯域・実バス帯域・ハードウェアサンプリング性能・実ピン遅延は一切主張・検証しない**。

## 概要と `include/mcu_hal/` 対応

`contrib/gemini/G05/` は OpenPeripheralCore の既存コード・CI に影響を与えない独立パッケージである。

| `include/mcu_hal/` | G05 参照モデルでの対応 |
|---|---|
| `status.h` (`mcu_hal_status_t`) | `McuHalStatus` / `CaptureError` (`OK`, `EINVAL`, `ESTATE`, `ERANGE` 等) |
| `gpio.h` (`mcu_hal_gpio_t`) | `ChannelSpec(name, domain="gpio", pin_token=uint16)` |
| `spi.h` / `i2c.h` / `pwm.h` | `ChannelSpec.domain` (`"spi"`, `"i2c"`, `"pwm"`, `"time"`) によるチャネル論理表現 |
| `time.h` (`mcu_hal_tick_t`, `resolution_us`) | `TimeBase(resolution_us, tick_bits=32)` とモジュラ減算による32bitラップ展開 |

## モデル化対象

1. **トリガ前後 (`TriggerConfig`)**: `none` / `rising` / `falling` / `either` / `mask` / `edge_and_mask`、`pre_trigger_samples` / `post_trigger_samples`。直前サンプルが欠測の場合はエッジ偽検出を抑止。
2. **リングバッファ巻戻り (`RingBuffer`)**: トリガ前の固定長リング上書きを `wrap_count` で厳密計数し、トリガ成立時に `pre_trigger_samples` 件へ順序保持トリム。
3. **欠測 (`missing=True`, `record_missing`)**: 欠測スロットを `missing_count` で計数し、CSV では `missing=1`・チャネル値 `X`、VCD では IEEE 1364 の 4値論理 `x` として出力。
4. **オーバーフロー (`overflow`, `overflow_lost_count`)**: ポストトリガ時のバッファ満杯または `record_overflow()` による喪失をフラグ＋喪失サンプル数で記録し、既に確保済みのサンプル列を破壊せず整合出力を維持。

## 上流仕様・ライセンス

- **ベースSHA**: `6b85fc881be6e0ef342c7c45079e2e3eb599ad07`
- **VCD仕様**: IEEE Std 1364-2001 / 1364-2005 Section 18.2 (Value Change Dump: `$date`, `$version`, `$comment`, `$timescale 1us`, `$scope`, `$var wire 1`, `$upscope`, `$enddefinitions`, `$dumpvars`, 値変化時刻 `#t`, 識別子 ASCII `!`..`~`)
- **ライセンス**: Apache License 2.0（リポジトリルート `LICENSE` に準拠）

## 再現コマンド

```bash
python3 contrib/gemini/G05/test_g05.py
```

## 未検証範囲

- 実MCUのDMA転送帯域、バス競合、割り込みレイテンシ、実最大サンプリング周波数
- 実ピンの立ち上がり／立ち下がり遷移時間、外部プルアップ、スキュー、ノイズ耐性
- GTKWave 等の外部GUIビューアでの実描画確認（IEEE 1364 テキスト構文のゴールデン一致のみ検証）
