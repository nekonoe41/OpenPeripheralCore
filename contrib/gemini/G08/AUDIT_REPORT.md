# G08 再現性監査レポート: 公開 AK512 FOC / LAN9253 Lean 4 証明

- **監査日**: 2026-12-07
- **対象リポジトリ**: `https://github.com/nekonoe41/OpenPeripheralCore.git`
- **ベース SHA**: `6b85fc881be6e0ef342c7c45079e2e3eb599ad07`
- **作業ブランチ**: `contrib/gemini/G08`（既存 `verification/lean4/`, `tools/foc_lean4/` は無変更）
- **参照上流 Lean 4**:
  - バージョン: `v4.36.0` (`Lean (version 4.36.0, x86_64-unknown-linux-gnu, commit 611c117bfaf7b7ae1cfcf246ce6fba31e8f509e9, Release)`)
  - URL: `https://github.com/leanprover/lean4`（Release: `https://github.com/leanprover/lean4/releases/tag/v4.36.0`）
  - 配布アーカイブ検証（Linux x86_64）: `lean-4.36.0-linux.zip` SHA-256 `92a996be487b48e1c2f2985be6b150490475c94d02f5a5e26665a9dab780902a`
  - ライセンス: `Apache-2.0`

---

## 1. 公開ソースのみから再生できる部分

公開リポジトリのファイルのみ（プロプライエタリな XC-DSC / DFP なし）で再現・実測検証できた範囲は以下の通り。

1. **Lean 4.36.0 形式検証（隔離コピー環境での実実行 PASS）**
   - 対象: `verification/lean4/ak512_foc_ethercat/{lakefile.toml, ExtractedBinaries.lean, DsPIC33AKVerify.lean}`
   - 結果: Lean 4.36.0 上で `lake build` が 6 ジョブすべて成功（0 `sorry`）。
   - 公理検査（`#print axioms`）: 以下 4 定理すべてが標準公理 `[propext, Classical.choice, Quot.sound]` のみに依存し、`sorryAx` / `Lean.ofReduceBool` / `Lean.trustCompiler` / 独自 `axiom` は一切不在。
     - `DsPIC33AKVerify.ethercat_esm_fail_closed`（**純粋定理**: `ExtractedBinaries` に非依存）
     - `DsPIC33AKVerify.normal_binary_violates_safety`（コミット済み `ExtractedBinaries.normalMem` に対する反例検証）
     - `DsPIC33AKVerify.verified_binary_pwm_safety`（コミット済み `ExtractedBinaries.verifiedMem` に対する全入力安全後条件証明）
     - `DsPIC33AKVerify.verified_binary_zero_shoot_through`（出力許可時のデッドタイム `0x00500050` 再設定保証）
2. **ホスト C 統合テスト（GCC + ASan/UBSan 実実行 PASS）**
   - 対象: `src/core/time.c`, `src/core/foc_core.c`, `src/core/lan9253_esc.c`, `tests/host/test_foc_lan9253.c`
   - 結果: `gcc -Wall -Wextra -Werror -fsanitize=address,undefined` で警告ゼロ・実行 PASS。
3. **Python 抽出・パッチスクリプトのロジックおよび静的整合性検証**
   - `tools/foc_lean4/extract_elf_to_lean.py` の `read_vma_bytes` / `format_words_fn` は合成 ELF に対し正常動作（ラウンドトリップ一致）。
   - `ExtractedBinaries.lean`（`normalMem` 118 B, `verifiedMem` 118 B + 208 B, 差分 115 / 118 B, `.lean_gate` SHA-256 `73f7fd0aff8039281fafe532528ae45d0e10589150ea15537df7aaeb838ac6e9`）、`verified_pwm_gate.s`、`DsPIC33AKVerify.lean`（58 個の `dec_*` 補題・15 個の SFR アドレス）、`include/mcu_hal/{foc.h,ethercat.h}` の定数整合性はすべて公開ソースのみで機械検証可能。

---

## 2. 必要な生成物・前提ツール（公開ソースだけでは再生不可な境界）

| 項目 | 現状（ベース SHA 時点） | 再現に必要な前提・ギャップ |
|---|---|---|
| `build/ak_foc_ethercat_normal.elf` | **リポジトリ未コミット（欠落）** | 記録 SHA-256: `fb15d4d06344b4ac322006f192c67eb18acd25f8490ba4f9f293e170851e5267`（`161,072 B`）。C ソースから同 ELF を生成するビルドスクリプト／Makefile コマンドも `tools/foc_lean4/` に未収録。 |
| `build/ak_foc_ethercat_verified.elf` / `.hex` | **リポジトリ未コミット（欠落）** | 記録 SHA-256: `7f9101aa1b358acecb465110c735b9ac5aa2ca39a3cfd48eacb66d4d9e460e5a`（`162,888 B`）。`patch_binary_for_lean4.py` の実行には `normal.elf`・XC-DSC・DFP が必須。 |
| Microchip XC-DSC v4.00 & `dsPIC33AK-MP_DFP` | **プロプライエタリ外部ツール** | `patch_binary_for_lean4.py` は `xc-dsc-gcc`、`p33AK512MPS506.gld`、`xc-dsc-bin2hex` を直接呼び出して `.lean_gate` とトランポリンをリンク・HEX 変換する。隔離 OSS 環境では実行不可。 |
| `verification/lean4/ak512_foc_ethercat/lean-toolchain` | **欠落（監査指摘事項）** | `docs/AK512_FOC_LAN9253_LEAN4.md` には `Lean 4.36.0` と明記されているが、`lean-toolchain`（および `lake-manifest.json`）が未配置のため、Lake 実行時に `toolchain not updated; no toolchain information found` となりホスト側デフォルト Lean に依存する。 |
| `sorry` 不在・標準公理のみ自動ゲート | **リポジトリ標準構成では未自動化** | `lake build` 単体では `sorry` 警告がエラーにならず、`#print axioms` 検査も自動実行されない。本パッケージの `check_foc_lean4_reproducibility.py` で自動化した。 |

---

## 3. 証明と実物（C / アセンブリ / ELF セクション）の対応関係と信頼境界

### 3.1 定理・仕様・実装の対応表

| Lean 4 定理 / 定義 | 対応するアセンブリ / 機械語 / ELF セクション | 対応する C ソース / 定数 | 検証される性質 |
|---|---|---|---|
| `normal_binary_violates_safety` | `ExtractedBinaries.normalMem` (`0x0080191C..0x00801990`, 118 B) | `targets/dspic33ak512mps506/ak_foc_ethercat_hal.c` L400-416 (`mcu_hal_foc_hw_apply_pwm`) | 反例 `(du=5000, dv=2000, dw=2000, ecat=8, fault=0)` で範囲外デューティが未検査のまま `PG1DC` に書かれ、`PGxDT=0` のまま出力許可されること |
| `dec_80191c`〜`dec_802dbc`（58 補題） | `ExtractedBinaries.verifiedMem`（トランポリン 4 B + `neop` スクラブ 114 B + `.lean_gate` `0x00802CF0..0x00802DBE` 208 B） | `tools/foc_lean4/verified_pwm_gate.s`, `tools/foc_lean4/patch_binary_for_lean4.py` | 抽出済み 16-bit 機械語ワード列が dsPIC33A 命令（OP-path 44 命令、Safe-Off 14 命令）へ確定的にデコードされること |
| `verified_binary_pwm_safety` | `verifiedMem` 全体（`0x0080191C` → `bra 0x00802CF0` → `.lean_gate`） | `include/mcu_hal/foc.h` (`MIN_DUTY=120`, `MAX_DUTY=3880`, `DEADTIME_MIN=80` → `0x00500050`), `include/mcu_hal/ethercat.h` (`ECAT_AL_STATE_OP=8`) | 任意の 32-bit 引数 `(du,dv,dw,ecatState,faultMask)` に対し 50 ステップ以内に停止し、(a) 全相 Safe-Off (`OVRENH=OVRENL=1, OVRDAT=0, UPDREQ=1`) または (b) `ecat=8 ∧ fault=0 ∧ du,dv,dw ∈ [120,3880]` かつ `PGxDT=0x00500050` かつ `PGxDC` 更新・出力許可、のいずれかを満たすこと |
| `verified_binary_zero_shoot_through` | 同上（`verified_binary_pwm_safety` の系） | `PG1DT=0x10bc`, `PG2DT=0x1130`, `PG3DT=0x11a4` | いずれかの相で `OVRENH=0`（出力許可）となる場合、必ず 3 相すべてのデッドタイムレジスタが `0x00500050`（DTL=80, DTH=80; 500 ns）に再設定されていること |
| `ethercat_esm_fail_closed` | **バイナリ非対応（抽象モデルのみ）** | `src/core/lan9253_esc.c` L155-177 (`mcu_hal_ecat_esm_next_state`) | `wdtOk = false ∨ faultMask ≠ 0` のとき `esmNext` が `8` (`ECAT_AL_STATE_OP`) を決して返さないこと |
| `.lean_cert` セクション（64 B） | **Lean 4 証明対象外**（`patch_binary_for_lean4.py` L96-97, L125） | `b"LEAN4-CERT-V1\0\0\0"` + `(0x0080191C, 0x00802CF0, 208, 0x00500050)` + `SHA-256(.lean_gate)` | オフライン監査用ダイジェスト。非 ALLOC (`sh_flags=0, sh_addr=0`) のため `.hex` や Flash 実行時には載らない |

### 3.2 ギャップ・信頼境界（Trusted Computing Base: TCB）

1. **ISA・SFR モデルの信頼境界**: `DsPIC33AKVerify.lean` の `decodeAt` / `step` は dsPIC33A 全命令セットではなく、本ゲートで出現する 11 種の命令と 15 個の SFR アドレスのみを手書き定義したサブセット。シリコン実機のエンコーディング・フラグ挙動・パイプライン挙動との一致は TCB。
2. **初期状態の固定前提**: `mkInit` は `pg1OvrDat = pg2OvrDat = pg3OvrDat = 0x30` を前提として `safe_off_tail` を証明している（実機命令 `and.b 0x105d, #0xcf` 自体は任意の初期値で bit4-5 を 0 にクリアするが、Lean 定理は `0x30` 固定）。
3. **ABI・呼び出し経路・周辺コードの境界**:
   - `mcu_hal_foc_hw_apply_pwm` がインライン展開されず（`__attribute__((noinline))`）、引数が `w0..w4` に渡され `w5, w6` が caller-saved であることは C コンパイラ ABI への信頼前提。
   - `ak_foc_ethercat_main.c` L77 の `GATE_EN` GPIO 制御（RC8/RP41）、`foc_core.c` の Q15 演算（Clarke/Park/PI/SVPWM）、`lan9253_esc.c` の SPI/CSR/PRAM 処理、および `mcu_hal_foc_hw_open` の初期レジスタ設定は Lean 4 証明の範囲外。
   - `ethercat_esm_fail_closed` は手書きの `esmNext` に対する証明であり、C 実装 `mcu_hal_ecat_esm_next_state` やそのコンパイル済み機械語との自動同値性検証（translation validation）は未実施。
4. **パッチスクリプトの脆弱性と `.lean_cert` の範囲**:
   - `patch_binary_for_lean4.py` は `APPLY_PWM_VMA = 0x0080191C`, `APPLY_PWM_SIZE = 0x76`, `GATE_VMA = 0x00802CF0` およびセクションインデックス `15`（L123 `15 * e_shentsize + 8`）をハードコードしている。
   - `.lean_cert` は `.lean_gate` の SHA-256 のみを保持し、トランポリン（`0x0080191C`）や他の `.text` 領域は保護しない。実行時検証機構もない。

---

## 4. 自動チェックツールとテストの再現コマンド

```bash
# 1) デフォルト監査モード（Lean 4.36.0 が PATH にある場合。隔離配置時は --lean-bin を指定）
python3 contrib/gemini/G08/check_foc_lean4_reproducibility.py --lean-bin <LEAN_4_36_0_BIN> --require-lean

# 2) 厳格モード（欠落している lean-toolchain / build/*.elf を FAIL として検出）
python3 contrib/gemini/G08/check_foc_lean4_reproducibility.py --lean-bin <LEAN_4_36_0_BIN> --require-lean --strict-artifacts

# 3) 正常ケース（2件）＋負ケース（8件）単体テストスイート
G08_LEAN_BIN=<LEAN_4_36_0_BIN> python3 -m unittest -v contrib/gemini/G08/test_foc_lean4_reproducibility.py

# 4) ホスト C 統合テスト
gcc -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude \
  src/core/time.c src/core/foc_core.c src/core/lan9253_esc.c tests/host/test_foc_lan9253.c \
  -o /tmp/test_foc_lan9253 && /tmp/test_foc_lan9253
```

---

## 5. 未検証範囲

- **XC-DSC v4.00 + `dsPIC33AK-MP_DFP` による実コンパイル ELF / HEX の再生成**（プロプライエタリツールチェーン未導入のため `NOT_RUN`）
- **実機 dsPIC33AK512MPS506 + LAN9253 + インバータ電力段による HIL 検証・EtherCAT バスタイミング検証**（`NOT_RUN`）
- **IIR 800 段の形式証明**（本パッケージ G08 の対象外）
