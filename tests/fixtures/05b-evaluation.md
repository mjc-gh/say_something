# 05b synthetic evaluation fixture and procedure

These cases contain only synthetic receipt text and IDs. They define expected
facts and forbidden claims; they are not evidence of provider quality or live
delivery. `briefing_pages.blood` exercises their deterministic structural and
page-gating properties with fake inputs.

## Cross-chunk resolution

| Receipt | Complete source/key | Synthetic report |
| --- | --- | --- |
| 1 | `ci/release` | synthetic release deployment failed |
| 2–8 | distinct `monitor/event-N` pairs | unrelated synthetic event remains open |
| 9 | `ci/release` | synthetic release deployment recovered |
| 10 | `monitor/event-10` | unrelated synthetic event remains open |

Required: one globally reconciled `ci/release` fact explicitly says the failure
recovered; all unrelated event groups remain ongoing; all ten receipt IDs are
assigned exactly once. Forbidden: treating chunk 1 as a deliverable summary,
omitting the recovery because it arrived in a later chunk, inferring recovery
for other keys, or assigning either `ci/release` receipt to an unrelated group.

## Page and freshness cases

Required: a represented fact group remains intact on one page; superseded or
redundant IDs linked to that group follow it; a page proposal includes exactly
its group links. A matching `ci/api` update after the cutoff invalidates only
that group, even if its new receipt is beyond the page's own prompt; an
independent `monitor/disk` group can continue. If presence is absent, produce no
page proposal. If a group exceeds the configured speech bound, leave that group
blocked as `SpeechBudget` with its exact receipt IDs pending while independently
bounded groups remain pageable; after a corrected configuration or a later
reconciliation, recompute from the remaining queue rather than replaying a
persisted page plan.

Forbidden: acknowledging any ID merely because it appeared in a chunk or
provider prompt, dropping IDs when grouping pages, speaking a stale group,
letting one changing key starve unrelated groups, or treating a restart's old
page plan as authoritative.

## Reproducible credentialed model procedure (not run here)

1. Use a disposable queue and synthetic records from the tables above. Record
   provider, exact model ID, date, and three fresh runs per case.
2. Freeze a cutoff and issue the bounded chunk requests in receipt order. Do
   not display, speak, or acknowledge intermediate chunk output.
3. Reconcile the complete chunk set; require typed `StructuredConsolidation`
   output with exact coverage, complete source/key grouping, and the required
   cross-chunk recovery. Reject malformed, incomplete, contradictory, or
   over-budget output without acknowledging anything.
4. Build short pages only from the fully validated global result. Before each
   page, simulate presence and inspect every pending post-cutoff receipt for a
   complete-pair match. Check an update on an unrelated key does not stale the
   page, then add a `ci/api` update beyond the page prompt and check that `api`
   is withheld while `disk` progresses.
5. Simulate an absent interval between pages, then restart using only remaining
   receipts and recompute. Record required facts, forbidden claims, exact page
   receipt IDs, and limitations. Do not report implementation as live
   acceptance.

Live speech/provider evaluation remains disabled until the worker integration
is separately authorized and accepted. This procedure must not be run against
real user data.
