#!/usr/bin/env python3
"""OpenPeripheralCore G09: Five-Domain Isolated CI Evidence Manifest Checker.

Enforces strict separation across the five verification domains:
  1. host
  2. target_build
  3. rtl_sim
  4. lean_proof
  5. hil

Zero third-party dependencies (Python 3 standard library only).
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, asdict
import hashlib
import json
import pathlib
import re
import sys
from typing import Any

SCHEMA_VERSION = "1.0.0"

REQUIRED_DOMAINS = ("host", "target_build", "rtl_sim", "lean_proof", "hil")
NON_HIL_DOMAINS = frozenset({"host", "target_build", "rtl_sim", "lean_proof"})

TOP_LEVEL_REQUIRED = frozenset({
    "schema_version",
    "manifest_id",
    "generated_utc",
    "repository",
    "source_commit",
    "target_device",
    "hil_boundary_state",
    "domains",
})

DOMAIN_REQUIRED = frozenset({
    "domain",
    "status",
    "claimed_scope",
    "runner_kind",
    "inputs",
    "artifacts",
    "evidence_source_domains",
})

HIL_DOMAIN_ALLOWED = DOMAIN_REQUIRED | frozenset({"hil_hardware"})

FILE_RECORD_REQUIRED = frozenset({"path", "size", "sha256", "domain", "kind"})

HIL_HARDWARE_REQUIRED = frozenset({"board_id", "mounted_device", "exact_device_match"})

ALLOWED_STATUS_BY_DOMAIN = {
    "host": frozenset({"PASS", "FAIL", "NOT_RUN", "BLOCKED"}),
    "target_build": frozenset({"PASS", "FAIL", "NOT_RUN", "BLOCKED"}),
    "rtl_sim": frozenset({"PASS", "FAIL", "NOT_RUN", "BLOCKED"}),
    "lean_proof": frozenset({"PASS", "FAIL", "NOT_RUN", "BLOCKED"}),
    "hil": frozenset({"HIL_NOT_RUN", "PASS", "FAIL", "PARTIAL", "BLOCKED"}),
}

ALLOWED_SCOPE_BY_DOMAIN = {
    "host": frozenset({"host_semantics", "host_regression_suite"}),
    "target_build": frozenset({"exact_device_compile_link", "actual_migration_vendor_static"}),
    "rtl_sim": frozenset({"reference_rtl_simulation", "rtl_resource_screen"}),
    "lean_proof": frozenset({"formal_lean4_proof", "lean4_binary_verification"}),
    "hil": frozenset({"physical_hardware_in_the_loop"}),
}

ALLOWED_PHYSICAL_HIL_RUNNERS = frozenset({
    "physical_hil_bench",
    "lab_hil_rig",
})

SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
COMMIT_RE = re.compile(r"^[0-9a-f]{40}$")
UTC_RE = re.compile(r"^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$")


@dataclass(frozen=True)
class Finding:
    code: str
    location: str
    message: str


@dataclass(frozen=True)
class CheckResult:
    ok: bool
    manifest_path: str
    checked_inputs: int
    checked_artifacts: int
    hil_boundary_state: str | None
    findings: list[Finding]

    def to_dict(self) -> dict[str, Any]:
        return {
            "ok": self.ok,
            "manifest_path": self.manifest_path,
            "checked_inputs": self.checked_inputs,
            "checked_artifacts": self.checked_artifacts,
            "hil_boundary_state": self.hil_boundary_state,
            "findings": [asdict(item) for item in self.findings],
        }


def _no_duplicate_keys_hook(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    obj: dict[str, Any] = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError(f"duplicate JSON key: {key}")
        obj[key] = value
    return obj


def _sha256_file(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _is_safe_relative_posix_path(raw_path: str) -> bool:
    if not raw_path or raw_path.startswith("/") or "\\" in raw_path:
        return False
    pure = pathlib.PurePosixPath(raw_path)
    if pure.is_absolute():
        return False
    return all(part not in {"", ".", ".."} for part in pure.parts)


def _check_file_records(
    records: Any,
    *,
    domain_name: str,
    expected_kind: str,
    base_dir: pathlib.Path,
    location_prefix: str,
    findings: list[Finding],
    artifact_owners: dict[str, str],
) -> tuple[int, set[pathlib.Path]]:
    checked = 0
    resolved_paths: set[pathlib.Path] = set()
    if not isinstance(records, list):
        findings.append(Finding(
            "INVALID_TYPE",
            location_prefix,
            f"expected array for {expected_kind}s",
        ))
        return 0, resolved_paths

    seen_in_list: set[str] = set()
    base_resolved = base_dir.resolve()

    for idx, entry in enumerate(records):
        loc = f"{location_prefix}[{idx}]"
        if not isinstance(entry, dict):
            findings.append(Finding("INVALID_TYPE", loc, "file record must be an object"))
            continue

        missing = sorted(FILE_RECORD_REQUIRED - set(entry.keys()))
        for key in missing:
            findings.append(Finding("MISSING_FIELD", f"{loc}.{key}", f"missing required field '{key}'"))
        unknown = sorted(set(entry.keys()) - FILE_RECORD_REQUIRED)
        for key in unknown:
            findings.append(Finding("UNKNOWN_FIELD", f"{loc}.{key}", f"unexpected field '{key}'"))
        if missing:
            continue

        raw_path = entry["path"]
        size = entry["size"]
        expected_sha = entry["sha256"]
        rec_domain = entry["domain"]
        rec_kind = entry["kind"]

        if rec_domain != domain_name:
            findings.append(Finding(
                "FILE_DOMAIN_MISMATCH",
                f"{loc}.domain",
                f"file record domain '{rec_domain}' does not match owning domain '{domain_name}'",
            ))

        if rec_kind != expected_kind:
            findings.append(Finding(
                "FILE_KIND_MISMATCH",
                f"{loc}.kind",
                f"file record kind '{rec_kind}' does not match expected '{expected_kind}'",
            ))

        if not isinstance(raw_path, str) or not _is_safe_relative_posix_path(raw_path):
            findings.append(Finding(
                "INVALID_FILE_PATH",
                f"{loc}.path",
                f"path must be a safe relative POSIX path without '..': {raw_path!r}",
            ))
            continue

        if raw_path in seen_in_list:
            findings.append(Finding(
                "DUPLICATE_FILE_PATH",
                f"{loc}.path",
                f"duplicate path '{raw_path}' in {location_prefix}",
            ))
            continue
        seen_in_list.add(raw_path)

        if expected_kind == "artifact":
            prior_owner = artifact_owners.get(raw_path)
            if prior_owner is not None and prior_owner != domain_name:
                findings.append(Finding(
                    "SHARED_ARTIFACT_ACROSS_DOMAINS",
                    f"{loc}.path",
                    f"artifact '{raw_path}' is shared between domains '{prior_owner}' and '{domain_name}'",
                ))
            else:
                artifact_owners[raw_path] = domain_name

        if isinstance(size, bool) or not isinstance(size, int) or size < 0:
            findings.append(Finding("INVALID_TYPE", f"{loc}.size", "size must be a non-negative integer"))
            continue

        if not isinstance(expected_sha, str) or not SHA256_RE.match(expected_sha):
            findings.append(Finding(
                "INVALID_FORMAT",
                f"{loc}.sha256",
                "sha256 must be a 64-character lowercase hexadecimal digest",
            ))
            continue

        full_path = (base_dir / raw_path).resolve()
        try:
            full_path.relative_to(base_resolved)
        except ValueError:
            findings.append(Finding(
                "INVALID_FILE_PATH",
                f"{loc}.path",
                f"resolved path escapes base directory: {raw_path}",
            ))
            continue

        if not full_path.exists() or not full_path.is_file():
            findings.append(Finding(
                "MISSING_FILE",
                f"{loc}.path",
                f"referenced {expected_kind} file does not exist: {raw_path}",
            ))
            continue

        actual_size = full_path.stat().st_size
        if actual_size != size:
            findings.append(Finding(
                "SIZE_MISMATCH",
                f"{loc}.size",
                f"size mismatch for '{raw_path}': expected {size}, actual {actual_size}",
            ))

        actual_sha = _sha256_file(full_path)
        if actual_sha != expected_sha:
            findings.append(Finding(
                "SHA256_MISMATCH",
                f"{loc}.sha256",
                f"sha256 mismatch for '{raw_path}': expected {expected_sha}, actual {actual_sha}",
            ))

        # For JSON artifacts, verify embedded domain claim (if present) matches owning domain.
        if expected_kind == "artifact" and full_path.suffix.lower() == ".json":
            try:
                payload = json.loads(full_path.read_text(encoding="utf-8"), object_pairs_hook=_no_duplicate_keys_hook)
            except (UnicodeDecodeError, ValueError) as exc:
                findings.append(Finding(
                    "INVALID_JSON",
                    f"{loc}.path",
                    f"JSON artifact '{raw_path}' is unreadable or malformed: {exc}",
                ))
            else:
                if isinstance(payload, dict) and "domain" in payload:
                    if payload["domain"] != domain_name:
                        findings.append(Finding(
                            "ARTIFACT_DOMAIN_MISMATCH",
                            f"{loc}.path",
                            f"artifact '{raw_path}' declares internal domain '{payload['domain']}', expected '{domain_name}'",
                        ))

        checked += 1
        resolved_paths.add(full_path)

    return checked, resolved_paths


def check_manifest(
    manifest_path: pathlib.Path,
    *,
    base_dir: pathlib.Path | None = None,
    artifact_dirs: list[pathlib.Path] | None = None,
) -> CheckResult:
    findings: list[Finding] = []
    manifest_path = manifest_path.resolve()
    effective_base = (base_dir if base_dir is not None else manifest_path.parent).resolve()

    if not manifest_path.exists() or not manifest_path.is_file():
        findings.append(Finding("MISSING_FILE", "$", f"manifest file not found: {manifest_path}"))
        return CheckResult(False, str(manifest_path), 0, 0, None, findings)

    try:
        raw_text = manifest_path.read_text(encoding="utf-8")
        data = json.loads(raw_text, object_pairs_hook=_no_duplicate_keys_hook)
    except (UnicodeDecodeError, ValueError) as exc:
        findings.append(Finding("INVALID_JSON", "$", f"failed to parse manifest JSON: {exc}"))
        return CheckResult(False, str(manifest_path), 0, 0, None, findings)

    if not isinstance(data, dict):
        findings.append(Finding("INVALID_TYPE", "$", "manifest root must be a JSON object"))
        return CheckResult(False, str(manifest_path), 0, 0, None, findings)

    for key in sorted(TOP_LEVEL_REQUIRED - set(data.keys())):
        findings.append(Finding("MISSING_FIELD", f"$.{key}", f"missing required top-level field '{key}'"))
    for key in sorted(set(data.keys()) - TOP_LEVEL_REQUIRED):
        findings.append(Finding("UNKNOWN_FIELD", f"$.{key}", f"unexpected top-level field '{key}'"))

    if data.get("schema_version") != SCHEMA_VERSION:
        findings.append(Finding(
            "INVALID_FORMAT",
            "$.schema_version",
            f"schema_version must be '{SCHEMA_VERSION}', got {data.get('schema_version')!r}",
        ))

    for str_field in ("manifest_id", "repository", "target_device"):
        val = data.get(str_field)
        if str_field in data and (not isinstance(val, str) or not val.strip()):
            findings.append(Finding("INVALID_TYPE", f"$.{str_field}", f"'{str_field}' must be a non-empty string"))

    if "generated_utc" in data:
        val = data["generated_utc"]
        if not isinstance(val, str) or not UTC_RE.match(val):
            findings.append(Finding(
                "INVALID_FORMAT",
                "$.generated_utc",
                "generated_utc must match ISO-8601 UTC format YYYY-MM-DDTHH:MM:SSZ",
            ))

    if "source_commit" in data:
        val = data["source_commit"]
        if not isinstance(val, str) or not COMMIT_RE.match(val):
            findings.append(Finding(
                "INVALID_FORMAT",
                "$.source_commit",
                "source_commit must be a 40-character lowercase hex Git SHA",
            ))

    hil_boundary_state = data.get("hil_boundary_state")
    if "hil_boundary_state" in data and hil_boundary_state not in ALLOWED_STATUS_BY_DOMAIN["hil"]:
        findings.append(Finding(
            "INVALID_STATUS",
            "$.hil_boundary_state",
            f"invalid hil_boundary_state: {hil_boundary_state!r}",
        ))

    domains = data.get("domains")
    if not isinstance(domains, dict):
        if "domains" in data:
            findings.append(Finding("INVALID_TYPE", "$.domains", "'domains' must be a JSON object"))
        return CheckResult(False, str(manifest_path), 0, 0, hil_boundary_state if isinstance(hil_boundary_state, str) else None, findings)

    for req_domain in REQUIRED_DOMAINS:
        if req_domain not in domains:
            findings.append(Finding("MISSING_DOMAIN", f"$.domains.{req_domain}", f"missing required domain '{req_domain}'"))
    for extra_domain in sorted(set(domains.keys()) - set(REQUIRED_DOMAINS)):
        findings.append(Finding("UNKNOWN_DOMAIN", f"$.domains.{extra_domain}", f"unexpected domain '{extra_domain}'"))

    total_inputs = 0
    total_artifacts = 0
    artifact_owners: dict[str, str] = {}
    registered_artifact_paths: set[pathlib.Path] = set()
    target_device = data.get("target_device")

    for domain_name in REQUIRED_DOMAINS:
        if domain_name not in domains:
            continue
        dom = domains[domain_name]
        loc = f"$.domains.{domain_name}"
        if not isinstance(dom, dict):
            findings.append(Finding("INVALID_TYPE", loc, f"domain '{domain_name}' must be an object"))
            continue

        allowed_keys = HIL_DOMAIN_ALLOWED if domain_name == "hil" else DOMAIN_REQUIRED
        for key in sorted(DOMAIN_REQUIRED - set(dom.keys())):
            findings.append(Finding("MISSING_FIELD", f"{loc}.{key}", f"missing required field '{key}'"))
        for key in sorted(set(dom.keys()) - allowed_keys):
            findings.append(Finding("UNKNOWN_FIELD", f"{loc}.{key}", f"unexpected field '{key}'"))

        if "domain" in dom and dom["domain"] != domain_name:
            findings.append(Finding(
                "DOMAIN_KEY_MISMATCH",
                f"{loc}.domain",
                f"domain field '{dom['domain']}' does not match key '{domain_name}'",
            ))

        status = dom.get("status")
        if "status" in dom and status not in ALLOWED_STATUS_BY_DOMAIN[domain_name]:
            findings.append(Finding(
                "INVALID_STATUS",
                f"{loc}.status",
                f"invalid status '{status}' for domain '{domain_name}'",
            ))

        claimed_scope = dom.get("claimed_scope")
        if "claimed_scope" in dom and claimed_scope not in ALLOWED_SCOPE_BY_DOMAIN[domain_name]:
            findings.append(Finding(
                "FORBIDDEN_SCOPE_CLAIM",
                f"{loc}.claimed_scope",
                f"claimed_scope '{claimed_scope}' is not permitted for domain '{domain_name}'",
            ))

        runner_kind = dom.get("runner_kind")
        if "runner_kind" in dom and (not isinstance(runner_kind, str) or not runner_kind.strip()):
            findings.append(Finding("INVALID_TYPE", f"{loc}.runner_kind", "runner_kind must be a non-empty string"))

        sources = dom.get("evidence_source_domains")
        if "evidence_source_domains" in dom:
            if not isinstance(sources, list) or not all(isinstance(s, str) for s in sources):
                findings.append(Finding(
                    "INVALID_TYPE",
                    f"{loc}.evidence_source_domains",
                    "evidence_source_domains must be an array of domain names",
                ))
            else:
                foreign = [s for s in sources if s != domain_name]
                if foreign:
                    code = "HIL_PROMOTION_FORBIDDEN" if domain_name == "hil" else "CROSS_DOMAIN_EVIDENCE"
                    findings.append(Finding(
                        code,
                        f"{loc}.evidence_source_domains",
                        f"domain '{domain_name}' cannot cite evidence from foreign domain(s): {foreign}",
                    ))

        in_count, _ = _check_file_records(
            dom.get("inputs"),
            domain_name=domain_name,
            expected_kind="input",
            base_dir=effective_base,
            location_prefix=f"{loc}.inputs",
            findings=findings,
            artifact_owners=artifact_owners,
        )
        art_count, art_paths = _check_file_records(
            dom.get("artifacts"),
            domain_name=domain_name,
            expected_kind="artifact",
            base_dir=effective_base,
            location_prefix=f"{loc}.artifacts",
            findings=findings,
            artifact_owners=artifact_owners,
        )
        total_inputs += in_count
        total_artifacts += art_count
        registered_artifact_paths |= art_paths

        artifacts_list = dom.get("artifacts") if isinstance(dom.get("artifacts"), list) else []

        # Non-HIL domain status rules
        if domain_name in NON_HIL_DOMAINS:
            if status == "PASS":
                if not artifacts_list:
                    findings.append(Finding(
                        "MISSING_EVIDENCE_FOR_PASS",
                        f"{loc}.artifacts",
                        f"domain '{domain_name}' claims PASS without any artifact evidence",
                    ))
                if isinstance(sources, list) and sources != [domain_name]:
                    findings.append(Finding(
                        "MISSING_EVIDENCE_FOR_PASS",
                        f"{loc}.evidence_source_domains",
                        f"domain '{domain_name}' claims PASS and must have evidence_source_domains == ['{domain_name}']",
                    ))
                if runner_kind == "none":
                    findings.append(Finding(
                        "INVALID_RUNNER_KIND",
                        f"{loc}.runner_kind",
                        f"domain '{domain_name}' claims PASS with runner_kind='none'",
                    ))
            elif status == "NOT_RUN":
                if artifacts_list or (isinstance(sources, list) and sources):
                    findings.append(Finding(
                        "INVALID_STATUS",
                        loc,
                        f"domain '{domain_name}' is NOT_RUN but declares artifacts or evidence_source_domains",
                    ))

        # HIL domain boundary and anti-promotion rules
        if domain_name == "hil":
            if "hil_boundary_state" in data and status in ALLOWED_STATUS_BY_DOMAIN["hil"]:
                if hil_boundary_state != status:
                    findings.append(Finding(
                        "HIL_BOUNDARY_MISMATCH",
                        "$.hil_boundary_state",
                        f"top-level hil_boundary_state '{hil_boundary_state}' does not match domains.hil.status '{status}'",
                    ))

            if status == "HIL_NOT_RUN":
                if artifacts_list:
                    findings.append(Finding(
                        "HIL_NOT_RUN_VIOLATION",
                        f"{loc}.artifacts",
                        "HIL_NOT_RUN must not declare HIL artifacts",
                    ))
                if isinstance(sources, list) and sources:
                    findings.append(Finding(
                        "HIL_NOT_RUN_VIOLATION",
                        f"{loc}.evidence_source_domains",
                        "HIL_NOT_RUN must have empty evidence_source_domains",
                    ))
                if runner_kind != "none":
                    findings.append(Finding(
                        "HIL_NOT_RUN_VIOLATION",
                        f"{loc}.runner_kind",
                        f"HIL_NOT_RUN must have runner_kind='none', got {runner_kind!r}",
                    ))
            elif status in {"PASS", "PARTIAL"}:
                if not artifacts_list:
                    findings.append(Finding(
                        "HIL_PROMOTION_FORBIDDEN",
                        f"{loc}.artifacts",
                        f"HIL '{status}' requires at least one physical HIL artifact",
                    ))
                if isinstance(sources, list) and sources != ["hil"]:
                    findings.append(Finding(
                        "HIL_PROMOTION_FORBIDDEN",
                        f"{loc}.evidence_source_domains",
                        f"HIL '{status}' requires evidence_source_domains == ['hil']",
                    ))
                if runner_kind not in ALLOWED_PHYSICAL_HIL_RUNNERS:
                    findings.append(Finding(
                        "HIL_PROMOTION_FORBIDDEN",
                        f"{loc}.runner_kind",
                        f"HIL '{status}' requires a physical HIL runner ({sorted(ALLOWED_PHYSICAL_HIL_RUNNERS)}), got {runner_kind!r}",
                    ))
                hw = dom.get("hil_hardware")
                if not isinstance(hw, dict):
                    findings.append(Finding(
                        "HIL_PROMOTION_FORBIDDEN",
                        f"{loc}.hil_hardware",
                        f"HIL '{status}' requires 'hil_hardware' exact-device attestation",
                    ))
                else:
                    for key in sorted(HIL_HARDWARE_REQUIRED - set(hw.keys())):
                        findings.append(Finding("MISSING_FIELD", f"{loc}.hil_hardware.{key}", f"missing required field '{key}'"))
                    for key in sorted(set(hw.keys()) - HIL_HARDWARE_REQUIRED):
                        findings.append(Finding("UNKNOWN_FIELD", f"{loc}.hil_hardware.{key}", f"unexpected field '{key}'"))
                    if hw.get("exact_device_match") is not True:
                        findings.append(Finding(
                            "HIL_PROMOTION_FORBIDDEN",
                            f"{loc}.hil_hardware.exact_device_match",
                            "exact_device_match must be true; surrogate or neighboring boards cannot close exact-device HIL",
                        ))
                    if isinstance(target_device, str) and hw.get("mounted_device") != target_device:
                        findings.append(Finding(
                            "HIL_PROMOTION_FORBIDDEN",
                            f"{loc}.hil_hardware.mounted_device",
                            f"mounted_device '{hw.get('mounted_device')}' does not match target_device '{target_device}'",
                        ))

    # Strict unknown-artifact detection across requested artifact directories
    for art_dir in artifact_dirs or []:
        art_dir_resolved = art_dir.resolve()
        if not art_dir_resolved.exists() or not art_dir_resolved.is_dir():
            findings.append(Finding(
                "MISSING_FILE",
                str(art_dir),
                f"artifact directory not found: {art_dir}",
            ))
            continue
        for file_path in sorted(art_dir_resolved.rglob("*")):
            if file_path.is_file() and file_path.resolve() not in registered_artifact_paths:
                try:
                    rel = file_path.resolve().relative_to(effective_base).as_posix()
                except ValueError:
                    rel = file_path.as_posix()
                findings.append(Finding(
                    "UNKNOWN_ARTIFACT",
                    rel,
                    f"unregistered artifact file present in artifact directory: {rel}",
                ))

    return CheckResult(
        ok=len(findings) == 0,
        manifest_path=str(manifest_path),
        checked_inputs=total_inputs,
        checked_artifacts=total_artifacts,
        hil_boundary_state=hil_boundary_state if isinstance(hil_boundary_state, str) else None,
        findings=findings,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Verify OpenPeripheralCore G09 five-domain isolated CI evidence manifests."
    )
    parser.add_argument("manifest", type=pathlib.Path, help="Path to the evidence manifest JSON file.")
    parser.add_argument(
        "--base-dir",
        type=pathlib.Path,
        default=None,
        help="Base directory for resolving relative input/artifact paths (default: manifest directory).",
    )
    parser.add_argument(
        "--artifact-dir",
        type=pathlib.Path,
        action="append",
        default=[],
        help="Artifact directory to scan for unknown/unregistered files (may be repeated).",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="Emit machine-readable JSON summary to stdout.",
    )
    args = parser.parse_args(argv)

    result = check_manifest(
        args.manifest,
        base_dir=args.base_dir,
        artifact_dirs=args.artifact_dir,
    )

    if args.json:
        print(json.dumps(result.to_dict(), indent=2, sort_keys=True))
    else:
        verdict = "PASS" if result.ok else "FAIL"
        print(
            f"[G09] {verdict} manifest={result.manifest_path} "
            f"inputs={result.checked_inputs} artifacts={result.checked_artifacts} "
            f"hil_boundary_state={result.hil_boundary_state} findings={len(result.findings)}"
        )
        for item in result.findings:
            print(f"  - [{item.code}] {item.location}: {item.message}", file=sys.stderr)

    return 0 if result.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
