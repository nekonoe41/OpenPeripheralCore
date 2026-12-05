# Snapshot publication process

OpenPeripheralCore publishes reviewed source snapshots. Original project
material uses [Apache License 2.0](../LICENSE), with existing upstream notices
preserved in [NOTICE](../NOTICE) and [third-party provenance](THIRD_PARTY.md).
The initial package is v0.1.0 Development Preview.

## Source and update policy

The maintainer's development source remains authoritative. This repository
receives an explicitly selected export. The first public snapshot contains no
inherited Git history; later approved snapshots can be normal commits in this
repository. External PRs are accepted with required maintainer review and are
incorporated into the development source through that review process.

Synchronization is manual. There is no scheduled source-copy job, automatic
branch mirroring, or unattended publication. Public source does not need
access to another repository to run its host checks.

## Prepare an exact candidate

1. Fix the intended version and included scope. Select experimental source
   individually, with its actual validation state.
2. Inspect every included file for publishability, provenance, license notices,
   confidential content, credentials, generated payloads, and broken references.
3. Produce a clean source tree with a complete license, notices, documentation,
   changelog, and support matrix. Exclude inherited history, downloaded vendor
   packages, compiler trees, build outputs, and local reports.
4. Run reproducible host and relevant vendor checks. Record commands, source
   and input hashes, tool versions, logs, failures, and unrun gates.
5. Have an independent reviewer examine the candidate and evidence. Resolve
   material findings and re-test affected behavior.
6. Present the exact source manifest, included/excluded scope, and results to
   the project owner. **Publish only after the owner's final approval of that
   candidate.**

A changed candidate needs its changed scope reviewed; approval for one manifest
does not authorize silently replacing it with another. General license and
publication policy decisions do not turn an unreviewed file into an approved
export.

## Evidence and limits

Keep the review record separately from the distributed source. It should identify
the fixed inputs, per-file checksums, changes, test commands and raw results,
independent findings and resolutions, remaining limitations, and owner approval.

The optional `tools/publication_manifest.py` inventories a committed Git ref:

```sh
python3 tools/publication_manifest.py --ref HEAD --output build/publication/manifest.json
```

It requires a local commit. It is not needed to run host checks from a source ZIP.
Its heuristic findings and `public_release_approved: false` field do not replace
the file audit or grant permission to publish.

`PASS` belongs to the named check. `FAIL`, `NOT_RUN`, and `BLOCKED` must remain
visible. The Q35 CPU-less resource failure is an explicit preview limitation.
All physical HIL remains unperformed. A source preview can include those
documented experiments without describing them as validated hardware.

## Public CI and release

Public CI workflows use GitHub-hosted runners, minimal read-only permissions,
reviewed actions, and public vendor inputs. The one-time initial release workflow
is separate: a maintainer-authorized main update with an explicit parent and
commit-message guard must pass both CI workflows for the exact same commit.
Only its final release job has contents-write permission; it never checks out
or executes repository code and cannot publish from a pull request. Ordinary
pushes do not authorize another release. Do not expose credentials or
hardware access to untrusted contributions. Vendor packages are separate
dependencies; they are not part of the published source license.

After approval, publish the reviewed snapshot, verify the resulting public
content, update the changelog, and create the corresponding version tag and
GitHub Release. Release notes must preserve the validation limits recorded in
[SUPPORT_MATRIX](../SUPPORT_MATRIX.md). See [CONTRIBUTING](../CONTRIBUTING.md)
for contribution and review policy.
