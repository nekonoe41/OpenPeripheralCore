# G03 (P0): ODRI `master_board_sdk` オフラインセッション試験

OpenPeripheralCore 向け独立検証パッケージ G03 です。上流 ODRI (`open-dynamic-robot-initiative/master-board`) の実 SDK（`sdk/master_board_sdk`、固定 SHA）を未改変のまま隔離環境でビルドし、仮想トランスポートモック（`LINK_manager` 置換）によって **NIC 操作・実ソケット通信・パケット縮小なし** でセッション状態遷移と異常系ハンドリングをオフライン検証します。

## 1. 上流 ODRI 情報およびライセンス確認

- **リポジトリ URL**: `https://github.com/open-dynamic-robot-initiative/master-board.git`
- **固定 SHA**: `574fe988270aa3da948484ad3fa1f15dbf8162bf`（2026-06-30, PR #188）
- **ライセンス確認結果**:
  - リポジトリルート `LICENSE`: **BSD 2-Clause License**（Copyright (c) 2019, solo-bl）
  - SDK ディレクトリ `sdk/master_board_sdk/license.txt` および `package.xml`: **BSD 3-Clause License**（Copyright (c) 2019, New York University and Max Planck Gesellschaft）
  - いずれも許容的（permissive）な公開ライセンスであるため、隔離ディレクトリ（`/tmp/...`）にクローンし、実 SDK ソースを直接リンクしてオフライン試験ハーネスを実行します（リポジトリ内へ上流コード・ビルド生成物は配置しません）。

## 2. 構成ファイル（`contrib/gemini/G03/`）

- `mock_link_manager.hpp` / `mock_link_manager.cpp`:
  - 上流 `LINK_manager` / `ESPNOW_manager` のインメモリ仮想トランスポート実装。
  - `socket()` / `bind()` / `sendto()` / `recvfrom()` / `ioctl()` を一切呼ばず、上流の `ETHERNET_packet::toBytes()` / `get_payload_FromRaw()` / `get_payload_len_FromRaw()` をそのまま経由してフルサイズフレームを送受信します。
- `test_odri_session.cpp`:
  - 実 SDK（`master_board_interface.cpp`, `motor.cpp`, `motor_driver.cpp`, `ETHERNET_types.cpp`, `ESPNOW_types.cpp`）に対するオフラインセッション試験スイート（T01〜T10）。
  - 各アサーションを `[SPEC]`（上流定義）、`[OBS]`（実 SDK 観測挙動）、`[UNSPEC]`（上流未規定）に分類して検証します。
- `run_offline_test.sh`:
  - 上流リポジトリの隔離クローン・固定 SHA 検証・ビルド・`nm -u` によるソケット/NIC シンボル非リンク検証・テスト実行を一括で行います。

## 3. 再現コマンド

```bash
# 標準実行（/tmp が実行可能な環境）
bash contrib/gemini/G03/run_offline_test.sh

# /tmp が noexec マウントの環境では実行可能な隔離ディレクトリを G03_BUILD_DIR に指定
G03_BUILD_DIR=/path/to/isolated_exec_dir bash contrib/gemini/G03/run_offline_test.sh
```

既に上流クローンが `/tmp/...` にある場合は `ODRI_REPO_DIR=/tmp/.../master-board` を指定して再利用できます。

## 4. 検証項目と分類（上流定義 / 観測 / 未規定）

| テスト | 対象 | 分類 | 主な確認内容・知見 |
| :--- | :--- | :--- | :--- |
| T01 | プロトコル定数・フレーム長 | 上流定義 / 観測 | `PROTOCOL_VERSION=4`, `N_SLAVES=6`, `init=4B`, `ack=5B`, `command=172B` を確認。**乖離発見**: `documentation/masterboard_communication.md` は `sensor_packet=212B` (`Power Board=12B`) と記載するが、SDK ヘッダ・FW 実体は `powerboard_packet_t=8B` のため **`sizeof(sensor_packet_t)==208B`**。 |
| T02 | `Init()`・IF プレフィックス | 上流定義 / 観測 | `'e'` で Ethernet、`'w'` で WiFi を選択し、その他（`"lo0"` 等）は `-1` で拒否。`GenerateSessionId()` は `epoch_ms` の下位 16bit で、仕様上予約値である `0` を除外していない。 |
| T03 | ハンドシェイク前遮断・版検証 | 上流定義 / 観測 / 未規定 | `SendInit()` 前の ACK および ACK 前の sensor は無視。不正長（3B/6B）も無視。`session_id` 不一致 ACK はプロトコル版検証より前に無視され例外を送出しない。一致 `session_id` で `protocol_version!=4` の場合は `std::runtime_error` を送出し `ack_received=false` を維持。 |
| T04 | セッション確立・フルフレーム | 上流定義 / 観測 | 正常 ACK で `spi_connected` 6bit 反映・`ack_received=true`。重複 ACK は無視。フルサイズ 172B command（Wire 188B）送出・208B sensor 受信・`ParseSensorData()` 復号（`velocity == ±1 -> 0` クランプ含む）・別 `session_id` sensor 遮断を確認。 |
| T05 | 16bit sequence wrap | 観測 / 未規定 | `command_index` は 65538 回連続送信で `65534->65535->0->1` へ正常折返し。`sensor_index` 無欠落折返し（`65534->65535->0->1`）は `lost=0, sent=4`。**欠落を伴う折返し**（`65534->1`）は `nb_sensors_lost` が `uint16_t` 演算で `2` を正しく加算する一方、ヒストグラムは符号付き `int` 減算が負になるためスキップされる。 |
| T06 | パケット欠落・ヒストグラム | 上流定義 / 観測 | センサ単発欠落（1）・バースト欠落（3）・飽和（25 → `hist[19]`）、コマンド欠落フィードバック（1, 3, 26 → `hist[19]`）、範囲外インデックス（`MAX_HIST` → `-1`）を確認。コマンド欠落カウンタの折返しは安全に扱える上流版で別途確認が必要なため、今回の対象外。 |
| T07 | 重複・逆順センサパケット | 観測 / 未規定 | 上流 SDK に重複排除がないため、同一 `sensor_index` 再送（`50->50`）で `nb_sensors_lost` が `uint16_t(-1)=65535` 増加（`sent` 不変）。逆順（`50->49`）では `lost+=65534, sent+=65535`。 |
| T08 | 制御タイムアウト (50ms)・再接続 | 上流定義 / 観測 / 未規定 | 50ms 超無応答で `SendCommand()` が `-1`・`IsTimeout()==true`・`Stop()` 実行・送信 0。タイムアウト中は `SendInit()` も `-1`。`ResetTimeout()` で新 `session_id` 生成・統計リセット・旧 `session_id` パケット遮断・再確立成功。**未規定**: `cmd_packet_index` は `ResetTimeout()` でも 0 に戻らず継続。 |
| T09 | ACK タイムアウト (2500ms)・復帰 | 上流定義 / 観測 | 2500ms 以内の `SendInit()` 再送は成功、2500ms 超過で `-1`・`IsTimeout()==true`・`Stop()`。`ResetTimeout()` 後の再ハンドシェイク成功。 |
| T10 | Listener モード | 上流定義 / 観測 | `session_id=-1` 開始、`SendCommand()==-1`。途中参加 sensor から `session_id` を自動採用し、別 `session_id` sensor は無視。ACK 受信時は新 `session_id` へ追従し統計をリセット。 |

## 5. 未検証範囲

- 実 NIC（`AF_PACKET` / `SOCK_RAW` / `SIOCGIFINDEX` / `PF_NDRV`）・実ケーブルでの L2 フレーム送受信
- 実 MasterBoard（ESP32 ファームウェア）および BLMC µDriver との HIL（Hardware-in-the-Loop）通信、SPI オートディテクト、実機 1kHz 制御ループ遅延・ジッタ
- WiFi（ESP-NOW モニタモード / パケットインジェクション / BPF フィルタ）
- マルチスレッド競合（実運用時の `sock_recv_thread` 上での `std::runtime_error` 未捕捉による `std::terminate` 挙動を含む）
