# 05 — Resolve superseded context and add personas

**Goal:** Make the briefing useful after a long absence. It should reflect what is true now, not read older messages back in a new voice. Decode model output into Blood types at the transport boundary; keep reconciliation, coverage checks, and rendering testable without live providers.

## Tracer bullets

### 05a — Consolidate one batch and speak it neutrally

- Use the whole pending backlog at a committed receipt-ID cutoff when it fits one prompt and one brief utterance. If it doesn't fit, report why and retain it; 05b adds chunking and playback pages. Provide receipt order, timestamps, IDs, and source/key metadata as data. Only a complete `(source, key)` pair identifies a related group. Receipt order is not proof of event order: a recovery must explicitly resolve the same item, and a report known to be delayed cannot supersede a more recent event just because it arrived later. Preserve useful older facts. If the relationship or timeline is ambiguous or contradictory, report uncertainty instead of claiming resolution. A new build or deployment does not automatically resolve a previous one.
- Request structured consolidation output: each fact group has a status and supporting IDs, and every input ID is linked to a represented fact or explicitly classified as superseded/redundant with a link to the fact it supports. Reject missing, unknown, or conflicting ID assignments. Render the validated groups to neutral speech in code and check the resulting text against the speech budget. Schema and coverage checks guard against omission and mismatched IDs; they don't prove that the model interpreted the report correctly.
- Before playback, check presence and look for accepted IDs above the cutoff with a complete pair matching a group in this delivery. Re-evaluate on a match, bringing in the newer reports for affected groups rather than all new arrivals. Track how far each group has been checked so refreshing one group cannot hide an arrival for another. Unkeyed and unrelated arrivals remain pending and do not make the result stale. Bound automatic recomputation; if an item keeps changing, report the affected IDs and leave them pending. In 05a it is acceptable to defer the whole batch; 05b adds independent progress. Document the race after the last check: an arrival during speech is pending for the next delivery, not a retroactive cancellation or acknowledgement.

### 05b — Reconcile a larger backlog, then speak short pages

- Reconcile a finite cutoff in bounded chunks before deciding what to speak. Preserve IDs and complete source/key pairs through cross-chunk reconciliation, including when a failure and its recovery land in different chunks. Never deliver one chunk in isolation while later chunks may change its conclusion. Track coverage across the cutoff; keep a group together when assigning it to a playback page. A page may acknowledge only its represented IDs and IDs explicitly superseded/redundant by those represented groups.
- Speak one bounded page at a time, with a documented pause between pages rather than a new full collection window for an already-selected snapshot. Recheck presence and freshness for each page, including matches anywhere in the pending queue after the cutoff. If repeated changes make a group stale, set it aside unacknowledged and let independently validated groups progress. If a group cannot fit or be safely reconciled within documented request, work, or speech limits, retain it and use the blocked reason and recovery path from slice 03. If the error cannot be isolated safely, leave the whole affected snapshot pending. On restart, recompute from remaining entries; no persisted page plan is required.

### 05c — Add personas without changing the facts

- Ship neutral, Jarvis-style, and Gilded Age English butler presets. Let users define named personas with a multiline `system_prompt` in local config and select one by name. Include the selected prompt in the system messages for consolidation and presentation, alongside fixed application rules that take precedence. Keep caller text in a separate data message; a push cannot select or edit a persona. Validate persona names and prompt size, reject an invalid selection, and keep voice settings separate.
- Keep required facts and coverage independent of tone. Let presentation choose ordering, optional detail, and phrasing from supported rendering choices over already-consolidated facts. Verify that all required groups still appear and that the persona cannot add claims, change status, or exceed limits. Start with validated presentation choices and code-owned rendering rather than letting an unchecked free-text rewrite replace the briefing.

Target `~/.config/say_something/config.toml` example (use the XDG config directory if overridden):

```toml
batch_window_minutes = 5
idle_threshold_minutes = 2
persona = "mission_control"

[model]
provider = "anthropic"
id = "<Claude model ID>"

[personas.mission_control]
system_prompt = """
Lead with unresolved blockers that need my attention. Then mention meaningful
recoveries and outcomes. Group related updates instead of listing them by time.
Use short, plain sentences and a calm mission-control tone.
"""
```

## Acceptance / handoff

- **Automated, 05a:** Use synthetic fixtures and fake provider results for repeated alerts, failure then recovery, recovery during inference, wrong key, same key across different sources, unrelated unresolved issues, delayed/ambiguous reports, and embedded attempts to change instructions. Verify metadata, limits, exact ID coverage, final spoken semantics, and no acknowledgement on invalid output or stale snapshots.
- **Automated, 05b:** Add cross-chunk recovery, page boundaries and exact acknowledgements, absence between pages, unhandleable groups, continuous changes to one item without starving unrelated groups, and restart with pages still pending. Verify an update outside a page's prompt can make that page stale.
- **Automated, 05c:** Use a fake provider to verify persona prompts are in both system messages, push content remains data, and presentation cannot drop a required group or change its status.
- **Evaluation artifacts, at each increment:** Check in the synthetic fixtures with required facts and forbidden claims, and document a reproducible credentialed procedure even if live checks are unavailable.
- **Live, at each increment:** Pin one tested model ID per provider and the repeat count before evaluation (three fresh runs per critical case by default). Check required facts and forbidden claims in the final speech text, not exact wording. Record provider, model ID, date, pass count, and limitations. Critical recovery and unresolved-issue cases must pass every run before claiming the behavior on that model. In 05b cover cross-chunk recovery and the away/return scenario; in 05c repeat the factual cases with a preset and a custom persona, and verify the custom prompt changes ordering and style without changing outcomes. Model claims apply only to the combinations actually evaluated.
