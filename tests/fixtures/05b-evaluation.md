# 05b synthetic evaluation fixture and procedure

These cases contain only synthetic receipt text and IDs. They define expected
facts and forbidden claims; they are not evidence of provider quality or live
delivery. Blood tests drive the same worker code used by the CLI with fake
transports, credentials, clock, presence and speaker. They make no network or
audio calls and do not use real per-user worker locking or user data.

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

## Reproducible synthetic offline procedure

```sh
export BLOOD_OFFLINE=1
blood test 'say_something.both providers globally reconcile a recovery across chunks before exact first-page playback'
blood test 'say_something.presence is rechecked before both chunks and global reconciliation for both providers'
blood test 'say_something.speaker backend is freshly rechecked before every provider request for both providers'
blood test 'say_something.accepted worst-case input fits both provider builders while oversized corrupted input is rejected'
blood test 'say_something.accepted worst-case item reaches both provider builders and the multipage worker fake path'
blood test 'say_something.presence transition after page freshness gate prevents start and exact acknowledgement'
blood test 'say_something.backend becoming unavailable after page freshness gate prevents start and acknowledgement'
blood test 'say_something.genuinely corrupted over-budget receipt is retained without provider access'
blood test 'say_something.worker pauses between pages when presence changes and leaves later page IDs pending'
blood test 'say_something.a matching arrival outside the page prompt stales only its group while the independent group progresses'
blood test 'say_something.changing groups are held while an independent validated page is acknowledged'
blood test 'say_something.a late receipt during a page stays pending outside the exact acknowledgement set'
blood test
```

These are structural and lifecycle tests. Fake outputs are not evidence that a
model's facts are semantically correct.

## Reproducible credentialed model procedure (not run here)

1. Use a disposable queue and synthetic records from the tables above. Record
   provider, exact model ID, date, and three fresh runs per case.
2. Freeze a cutoff of no more than 1,000 synthetic receipts. Issue the bounded
   chunks in receipt order, with no more than eight items and 262,144 encoded
   provider request bytes per chunk; do not display, speak, or acknowledge
   intermediate output.
3. Reconcile the complete chunk set; require typed `StructuredConsolidation`
   output with exact coverage, complete source/key grouping, and the required
   cross-chunk recovery. Reject malformed, incomplete, contradictory, or
   over-budget output without acknowledging anything.
4. Build short pages only from the fully validated global result. Each page is
   capped at six whole groups and 1,200 UTF-8 speech bytes. Before every
   request and page, simulate presence and backend availability. Before each
   page, inspect the full pending queue—not just that page's prompt—for
   complete-pair arrivals after the cutoff. Check that an unrelated key does
   not stale a page, then add a `ci/api` update beyond the page prompt and
   check that `api` is withheld while `disk` progresses. Simulate one final
   away/unknown and backend-unavailable transition after freshness processing
   but just before page start; in either case no playback or page ACK is allowed.
5. Simulate an absent interval between pages, then restart using only remaining
   receipts and recompute. Record required facts, forbidden claims, exact page
   receipt IDs, and limitations. Do not report implementation as live
   acceptance.

Live speech/provider evaluation remains disabled: production still binds
`SystemWorkerPresence` (which always degrades positive presence to `Unknown`)
and `SystemDeliveryUnavailable`. Therefore neither provider can be reached by
the production worker and no page can be spoken. Do not bypass those gates for
this procedure. The credentialed/model procedure is a future acceptance
check, not a requirement for implementation handoff; do not run it against
real user data.

## Implemented bounds and recovery

The worker freezes the current pending IDs at a finite cutoff (maximum 1,000
receipts), batches requests at eight inputs / 262,144 provider-encoded bytes, and permits at most
128 chunk requests plus one global reconciliation request. The aggregate
reconciliation request is bounded by the exact OpenRouter and Anthropic request
builders at their 262,144-byte cap, including each provider's schema/system
framing and nested JSON escaping; the provider response remains capped at 64 KiB. Every
chunk result is typed and locally validated, but cannot be rendered or
acknowledged on its own. Multi-chunk snapshots get one global pass over exact
receipt identities, source/key pairs, timestamps, and chunk facts/links; its
result must validate coverage against the complete original cutoff before
page planning begins.
Chunk planning checks both actual provider request builders against the maximum
accepted model-ID length, so the previously accepted single-item boundary
(16,384-byte worst-escaped body plus both 128-byte metadata fields) fits either
provider. A separate direct-SQL corrupted over-limit fixture is rejected before
credential access; it does not redefine accepted push behavior.

Pages keep fact groups and their exact represented / explicitly superseded or
redundant IDs together. One page is acknowledged only after fake or real
speaker completion has been confirmed and the queue transaction succeeds.
Between pages the worker waits 1.5 seconds and retains its already selected
cutoff in memory rather than starting another collection window. A restart
does not load a page plan; it uses only the remaining pending receipts and
recomputes. Matching post-cutoff arrivals are searched across the full current
pending queue. Stale groups are skipped and remain pending while independent
groups can be acknowledged. If the global aggregate, an individual request,
or a whole group's speech cannot fit its documented bound, nothing in the
unsafe scope is acknowledged; use `status --ids`, explicitly discard only
unhandleable IDs if desired, and restart the worker to recompute. Reasons and
status contain only bounded reason labels and receipt IDs, never receipt text
or caller metadata.

These bounds and fake test results are implementation evidence only. Live
presence, provider semantics, page timing, playback completion, and acoustic
cancellation remain unverified.
