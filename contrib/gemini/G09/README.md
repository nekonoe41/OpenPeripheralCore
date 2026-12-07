# OpenPeripheralCore G09 (P1): Five-Domain Isolated CI Evidence Checker

**Test fixtures only.** The files under `fixtures/` are synthetic, including all HIL runner labels, instrument readings and PASS examples. They do not record a physical test. This checker validates manifest structure, declared provenance and file hashes; it does not authenticate a physical lab run. Do not feed fixture data to release or hardware gates.

Standalone CI evidence specification, Python checker, public fixtures, and regression tests under `contrib/gemini/G09/`.
No existing `.github/workflows/*.yml`, CI permissions, or release configurations are modified.

## Five Strictly Separated Verification Domains

| Domain | Scope | Allowed `status` values |
| --- | --- | --- |
| `host` | `host_semantics`, `host_regression_suite` | `PASS`, `FAIL`, `NOT_RUN`, `BLOCKED` |
| `target_build` | `exact_device_compile_link`, `actual_migration_vendor_static` | `PASS`, `FAIL`, `NOT_RUN`, `BLOCKED` |
| `rtl_sim` | `reference_rtl_simulation`, `rtl_resource_screen` | `PASS`, `FAIL`, `NOT_RUN`, `BLOCKED` |
| `lean_proof` | `formal_lean4_proof`, `lean4_binary_verification` | `PASS`, `FAIL`, `NOT_RUN`, `BLOCKED` |
| `hil` | `physical_hardware_in_the_loop` | `HIL_NOT_RUN`, `PASS`, `FAIL`, `PARTIAL`, `BLOCKED` |

## Enforced Rules

1. **Schema & Integrity**: Exact required fields, no duplicate JSON keys, no path traversal, exact byte size and SHA-256 verification for every declared input and artifact.
2. **Domain Isolation**: No foreign domain in `evidence_source_domains`, no artifact shared across domains, no mismatched file `domain` metadata, and no JSON artifact declaring a foreign internal `domain`.
3. **HIL Boundary & Anti-Promotion**:
   - `hil_boundary_state` must match `domains.hil.status`.
   - `HIL_NOT_RUN` must have `runner_kind == "none"`, empty `artifacts`, and empty `evidence_source_domains`.
   - `HIL=PASS` (or `PARTIAL`) requires a physical HIL runner (`physical_hil_bench` / `lab_hil_rig`), `evidence_source_domains == ["hil"]`, at least one verified `hil` artifact, and `hil_hardware` attestation with `exact_device_match == true` and `mounted_device == target_device`. Host, target_build, RTL sim, Lean proof, or surrogate boards can never promote `HIL=PASS`.
4. **Unknown Artifact Detection**: Passing `--artifact-dir` rejects any unregistered file present under the artifact directory (`UNKNOWN_ARTIFACT`).

## Reproduction Commands

Run from the repository root:

```bash
python3 contrib/gemini/G09/checker.py contrib/gemini/G09/fixtures/valid/manifest.json \
  --artifact-dir contrib/gemini/G09/fixtures/valid/artifacts

python3 contrib/gemini/G09/checker.py contrib/gemini/G09/fixtures/valid/manifest_hil_pass.json \
  --artifact-dir contrib/gemini/G09/fixtures/valid/artifacts \
  --artifact-dir contrib/gemini/G09/fixtures/valid/hil_artifacts

python3 -m unittest discover -s contrib/gemini/G09/tests -v
python3 -m unittest discover -s tests/ci -v
```
