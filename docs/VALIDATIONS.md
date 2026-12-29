# PixieEngine validation attempts

**Document ID:** PXE-DOCS-VALIDATIONS
**Schema version:** 1
**Kind:** audit
**Lifecycle:** current
**Subject:** validation attempts for PixieEngine
**Surface:** validation-evidence
**Boundary:** global
**Authority role:** evidence
**Mutation:** append-only
**Indexing:** include

Link each attempt to its [acceptance criteria](VALIDATION_REQUIREMENTS.md). Record the revision and environment that were actually exercised. Keep retries separate.

The [SDK compatibility report](evidence/sdk-040-compatibility-2026-11-22.md) applies to its recorded SDK and toolchain. Recheck the selected SDK before using the result for another consumer.

<!-- vaw-tracking:1 -->

<!-- vaw:block id="PXE-DOCS-RUN-001" -->
## Documentation route check

**Record ID:** PXE-DOCS-RUN-001

**Scope:** pixieengine

**Date:** 29/12/2026 00:35 -03:00

**Requirement:** [PXE-DOCS-REQ-001](VALIDATION_REQUIREMENTS.md#verify-the-documentation-routes)

**Environment:** Windows, PowerShell 7.6.9, Git 2.56.0 and VAW 0.17.

**Revision:** 96423751ab4474b4a56baee8813382195d89d5ea with the local documentation additions.

**Tree state:** dirty

**Seed:** Use the existing planning and evidence corpus with the eight selected tracking documents and the original README.

**Replay:** Check scripts/checkdocs.json and scripts/checkdocs.workspace.json with the repository checker. Select docs/tracking.json separately with VAW and -TrackingOnly. Include new files before committing. Follow the particle investigation to its completion record. Check the D09 roadmap anchor and the link to the earlier SDK qualification. Repeat the pack preview with history enabled.

**Expected:** The runtime investigation and completion still resolve to their original files. The D09 anchor and the SDK qualification remain available.

**Actual:** The runtime finding linked to the recorded particle fix. The D09 GLFW distribution anchor and the earlier SDK compatibility record still resolved.

**Evidence:** All 3 selected checks passed with no skipped inputs. The repeat preview preserved all nine documents. The original README, ROADMAP and TODO still form the exact prefixes of the adopted files.

**Result:** passed

**Gaps:** none

<!-- vaw:end -->
