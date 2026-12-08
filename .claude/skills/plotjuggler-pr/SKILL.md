---
name: plotjuggler-pr
description: Use before opening or updating a PJ4 pull request, at ship-check's independent review, or when asked to review a PR, branch or uncommitted change. Runs cleanup, then an independent correctness review, then fixes chosen by weighing each finding.
argument-hint: "[PR number | branch | path]"
---

# PlotJuggler PR review

Cleanup, then an independent correctness review, then fixes chosen by weighing each finding. Effort scales with the
risk of the change. The skill ends with the fixes committed on your branch; `ship-check` owns the push and the PR.

A checklist pass reads the diff for what the checklist lists. On a 34-file feature, the `ship-check` pass missed four
defects that a reviewer without the checklist found in three minutes: a one-shot tool returning truncated results
while a stream ran, production wiring no test reached, engine branches no test covered, and a new class field name
that stopped existing scripts from loading. That is why the reviewer below gets the code and nothing else.

## 1. Resolve the target

- **Scope:** the PR, branch or path given as argument. With no argument: the current branch against its merge-base
  with `origin/main`, plus uncommitted changes (`git diff $(git merge-base origin/main HEAD)`). Empty scope: say so
  and stop.
- **Owner:** a change is yours unless it is a PR whose `gh pr view <N> --json author` differs from
  `gh api user --jq .login`.
- **Your change:** work where its branch is checked out (`./scripts/worktree-new.sh` if it needs a new checkout).
- **Someone else's PR:** `git fetch origin pull/<N>/head`, then
  `git worktree add --detach .worktrees/review-pr-<N> FETCH_HEAD`, and review there. A maintainer (push rights to
  `PlotJuggler/PlotJuggler`) treats it as their own change from step 5 on and applies the fixes: on the contributor's
  branch when `gh pr view <N> --json maintainerCanModify` is true, otherwise on a branch of their own on top of it.
  Anyone else reports only: their branch stays untouched. Nothing is posted to GitHub unless asked.

## 2. Pick the tier

Line counts are rough; the shape of the change decides.

| Change | Cleanup | Reviewer |
|---|---|---|
| Purely mechanical: rename, comment, doc, pin bump | none | none |
| Small and predictable: about 100 lines, one module, no new mechanism | 1 agent, `model: sonnet` | `model: opus`, `effort: xhigh` |
| Medium: the typical PR | 1 agent, `model: sonnet` | `model: opus`, `effort: xhigh` |
| Large: several modules or a new mechanism | 4 agents, `model: opus` | `model: opus`, `effort: xhigh` |
| Large with many implications: plugin C ABI, threading model, layout or other persisted formats | 4 agents, `model: opus` | `model: fable`, no `effort` |

**Risk floor:** a change to concurrency, lifetime, ordering, an API/ABI contract, or a protocol in `ship-check`'s
sibling-path table is at least Medium, whatever its size.

Where `fable` is not available, use `opus` with `effort: xhigh` and say so in the report.

State the tier and the reason in one line. For a mechanical change, say the cycle is skipped, then go to step 7.

## 3. Cleanup

Load the `simplify` skill with the target as its argument. Its prompt always launches 4 agents and takes no tier, so
its Phase 1 dispatch follows your tier instead:

- **1 agent:** one agent receives all four angles.
- **4 agents:** one agent per angle, each with the tier's `model`.

Below Large, one agent covers all four angles. On Medium fixes (2026-12) the four per-angle agents returned small
findings, several on the same lines; Anthropic's harness guidance measured fixed sub-agent roles adding cost without
better results. Go back to four if a merged Medium change shows a cleanup miss.

Add a YAGNI check to the simplification angle's brief: an abstraction with one implementation, a parameter or setting
no caller changes, a layer with one caller, code or flexibility for a need nobody has yet. Each finding names what to
delete or inline, and what replaces it. Add to the reuse angle: the module `AGENTS.md` key-header lists
(`pj_widgets/AGENTS.md` for Qt controls) before the code.

When you report only, skip its Phase 2 edits and carry the findings as suggestions.

## 4. Review

Dispatch these in one message, as fresh `general-purpose` agents with `run_in_background: true`, so they read while
the build runs. Give each the goal (PR description or task), the checkout path and the diff command. Keep your
session history, this skill and the cleanup results out of the prompt: a reviewer handed a hypothesis tends to
confirm it.

**Reviewer (always):**

> Review this change for correctness. Read the changed code and trace it through its callers and callees. Check that
> it does what the goal asks and that nothing the goal requires is missing. Look for wrong results, crashes, races,
> lifetime and ordering errors, state that is not reset or kept consistent, unhandled error paths, boundary values,
> broken contracts, places that should have changed and did not, docs or comments the code contradicts, and tests
> that do not assert the behaviour they claim. Style and simplification are out of scope. Report every real defect,
> however unlikely; someone else decides what to fix. For each: `file:line`; the concrete trigger (inputs or state
> leading to the wrong outcome); the consequence; whether a deterministic test could reproduce it; the smallest fix.
> Drop any finding you cannot support from the code. Stay read-only (no edits, builds, tests, commits or GitHub
> posts) and do not spawn agents.

A change to concurrency, object lifetime or a new mechanism gets a second reviewer with the same brief.

**Adversarial architect (`model: fable`, no `effort`), only when the change adds a mechanism, new shared state, a
thread, a cross-module API, or special cases on shared infrastructure.** When it is self-contained and
straightforward, skip it and say why in one line.

> First work out the problem this change solves. Then answer: was there a simpler and/or better way to solve the same
> problem? "No, this is the right shape" is a valid answer. If yes: the alternative mechanism, what it removes, what
> it costs, and the effort to switch. Bugs are out of scope. Stay read-only and do not spawn agents.

**QA pass (suggest, do not start).** When the change reaches what unit tests cannot (UI wiring between widgets,
dialogs, focus, undo, layout save and restore, the browser build), suggest in one line a QA pass with the
`qa-session` skill, one charter scoped to the change, and run it if the user agrees. A change fully covered by tests
below the UI needs none: say so in one line. QA findings join the table in step 5.

## 5. Weigh the findings

Check each finding against the code first; the reviewer can be wrong. Then build one table, with a row for every
reviewer finding, including false positives, and every architect or cleanup finding not applied:

| # | Finding | Reproducible / test | Probability | Severity | Fix size | Decision | Why |
|---|---|---|---|---|---|---|---|

Use short words plus the concrete trigger, not scores. Decide each row:

- **Fix:** a plausible trigger with real damage, or any real defect with a small fix that adds no new state or
  mechanism.
- **Skip:** improbable and low severity, or improbable with a fix that adds a mechanism. Record it as "not applied"
  in the PR description.
- **Ask:** the factors disagree and the fix is not small, such as severe but rare with a costly fix. Give options
  with pros and cons plus a recommendation, including a smaller mitigation if one exists.
- **Report:** every row, when you report only (someone else's PR and no push rights), with your recommendation
  in place of a decision.

An architect's alternative is always **Ask**, and is settled before any fix is written, because it may replace the
code those fixes touch.

## 6. Fix (unless you report only)

Apply the Fix rows and any Ask rows the user approves, one at a time:

- **Deterministically reproducible:** follow `fix-red-first`: the test first, its failure captured, then the fix.
- **No practical test (such as a race, or a fixture too large for CI):** fix it and say in its row that no unit test
  pins it. Run `ship-check`'s sanitizer step (Gate 1) on it.

Run one build at a time, then `./build.sh` and `./test.sh` once at the end: that run is `ship-check` Gate 1's build
and test run for the fixed tree. There is one fix round. Re-review only
when a fix touched concurrency: one fresh reviewer, scoped to that fix.

**The PR merges only after every finding is decided**: fixed, or recorded in the PR description as not applied with
the reason. A finding that arrives after the merge is a regression's follow-up PR.

## 7. Report and PR description

End with: the tier, which agents ran and on which model, what cleanup changed, the decision table, build and test
results, and anything not verified. Commit your change's fixes on its branch (`scripts/ci/fail_on_base.sh` needs
them committed); `ship-check` owns the push and the PR.

For your change, and for someone else's PR you applied fixes to, draft the PR description with these sections, in
this order and each short. It is the one template for a PJ4 PR description: `ship-check` and `fix-red-first` fill its
Verification and Regression sections. On someone else's PR it never replaces their description: it is posted as a PR comment
(`gh pr comment <N> --body-file <file>`), after the go-ahead the commit policy asks for.

```markdown
## Problem

<the bug being fixed (what the user sees, when, on which platform) or the feature being added and who needs it>

## Solution

<the approach in a few sentences: where the change sits and why there; what it deliberately does not do>

## Regression

<only when a merged PR caused the bug: the PR that caused it, the gate that should have caught it, and how this PR
fixes that gate or why no gate can>

## Verification

<fail-on-base output (a fix); the new tests by name; full-suite counts; sanitizer lanes run, with suites, counts and
reports; sibling paths and obligation rows answered, each with its test or reason; what was not verified>

## Size

| | Added | Removed |
|---|---|---|
| production | +N | -N |
| tests | +N | -N |
| other | +N | -N |

## Screenshots

| Before | After |
|---|---|
| ![before](...) | ![after](...) |

## Review

Reviewed with the `plotjuggler-pr` skill: <tier> tier, reviewer on <model>, architect <ran | skipped: reason>,
QA <ran: charter | not needed: reason>. Cleanup: <one line>. <N> findings: <n> fixed, <n> not applied:

<the rows not fixed, each with its reason>
```

- **Problem** is written for a reader who has not seen the issue: the symptom or the need, not the code.
- **Regression** follows `ship-check`'s Regressions rule; drop the section when no merged PR caused the bug.
- **Verification** carries what `ship-check` Gate 5 and `fix-red-first` step 4 ask for; a docs-only change drops it.
- **Size** comes from this command (tests: any `tests/`, `testing/`, `testdata/`, `test_mains/` folder and QA
  regression scripts; other: Markdown, `docs/`, `.github/`, `.claude/`, `scripts/`, `packaging/`; production: the
  rest, `.ui`, `.qrc` and `CMakeLists.txt` included):

  ```bash
  git diff --numstat --no-renames $(git merge-base origin/main HEAD) | awk -F'\t' '
    $1 == "-" { next }
    { f = $3
      c = (f ~ /(^|\/)(tests?|testing|testdata|test_mains)\// || f ~ /^scripts\/qa\/regressions\//) ? "tests" \
        : (f ~ /\.md$/ || f ~ /^(docs|\.github|\.claude|scripts|packaging)\//) ? "other" : "production"
      a[c] += $1; d[c] += $2 }
    END { split("production tests other", o, " ")
          for (i = 1; i <= 3; i++) printf "| %s | +%d | -%d |\n", o[i], a[o[i]], d[o[i]] }'
  ```

- **Screenshots** only when the change is visible in the UI; otherwise drop the section. "Before" comes from the base
  build (a `./scripts/worktree-new.sh` checkout of `origin/main`, or the QA agent's shot of the bug), "after" from
  your branch, the same steps and window size in both. Crop around the change with context, and mark it with
  `scripts/qa/shots.py annotate` (a rectangle or an arrow and a label). Maintainers publish with
  `scripts/qa/shots.py publish <branch> "Before: ...=before.png" "After: ...=after.png"`, which prints the Markdown;
  a contributor without push rights to `PlotJuggler/PlotJuggler` drags the PNGs into the PR description on GitHub.
- **Review** is the record that this skill ran; the full decision table stays in the step 7 report.

## Common mistakes

| Mistake | Instead |
|---|---|
| A small diff gets the small tier | Apply the risk floor first |
| Telling the reviewer what cleanup changed or what you suspect | It gets the goal and the code only |
| Fixing every finding the reviewer returns | Each one goes through the table; skipping is a valid outcome |
| Writing fixes while an architect's alternative is open | Settle the alternative first |
| Opening the PR without the Review section | Every PR description says the skill ran, or why it was skipped |
| A UI change without before/after shots | Take both from the same steps; drop the section only when nothing is visible |
