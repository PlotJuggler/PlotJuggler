---
name: ship-check
description: Use when a PJ4 change is believed complete and it's time to prepare a commit or PR, when tests are red at finishing time and you must decide whether the failure is yours, or before any "done / ready to merge" claim.
---

# Finish-line checklist before commit / PR

## Overview

Recorded failure modes at the finish line: shipping with a stalled recompile, misreading a pre-existing red as a regression (or vice versa), hook-dirty commits after rebases, stale docs, acting without a go-ahead, a fix whose test passes without it, a sibling path left without the change, a feature that forgot a concern such as undo or layout restore, and a defect the checklist pass read past. Run the gates **in order**; each exists because skipping it has cost real time.

**Gate 0 — the go-ahead.** Root `CLAUDE.md` "Commit policy" lists the actions that need the user's explicit go-ahead (PRs and issues, releases and uploads, deletions, force-pushing another's branch); it comes after the user has seen the diff. `git commit` and `git push` to your own branch need none.

## Gate 1 — Build proof + full tests

```bash
./build.sh 2>&1 | tee /tmp/build.log        # then grep Building …cpp.o for your files
./test.sh                                    # headless; never bare ctest, it opens windows on the desktop
```

CI lanes a PR does not trigger by path still apply: the macOS lane runs on PRs only for build and rendering paths, so for a
change to ingest, marker rules, streams or other timing, start it by hand before the merge
(`gh workflow run "macOS CI" --ref <branch>`). Its slower runner found a duplicate rule run the Linux lanes passed.

## Gate 2 — Red-test triage (decision procedure, not judgment)

1. **Pre-existing?** Reproduce on clean `origin/main` (primary checkout or fresh worktree). Red there too → pre-existing: **report it, don't fix it** unless asked, don't let it block.
2. **Yours.** Red only with your diff → fix before any "done" claim.
3. **Never** delete, weaken, `GTEST_SKIP`, or comment-out a failing test to get green. Surfacing a real failure is success; hiding it is the failure.

## Gate 3 — Hooks and hygiene

```bash
pre-commit run --all-files
```

Mandatory after any rebase with manual conflict resolution (rebase skips hooks); fold fixes into the originating commit (`--fixup` + `--autosquash`).

## Gate 4 — Docs freshness

Behavior, public API, ABI structs, module ownership, or user-facing semantics changed? Then the owning module's `CLAUDE.md` / `docs/` must still be true — update in this same change or ask. **Do not commit known-stale docs.**

## Gate 5 — Diff self-review

Read the full diff once, checking exactly:

- [ ] No module-dependency violation (root CLAUDE.md → Architecture and Placement rules) in any `CMakeLists.txt` / `#include` change
- [ ] SPDX header on every new file
- [ ] No `.ui` `objectName` renamed
- [ ] No history or change-note comments ("previously", "changed from", "instead of", "NOT persisted"), no PR or phase numbers in comments and docs
- [ ] Host stayed domain-neutral (no plugin-specific terms in `pj_app`/`pj_runtime`/`conanfile.txt`)
- [ ] No leftover debug output, commented-out code, or scratch files

### Sibling paths

Most regressions here are one copy of a protocol missing a step its sibling has. For every protocol the diff touches, open each copy in the list below and decide: does it need the same change, or does this change break an assumption it makes? Answer the same question for the other store, widget family, derived engine and dialog engine, and for desktop against browser. When a change folds copies into one, update this list in the same change.

| Protocol | Where its copies live |
|---|---|
| What happens after rows land (advance filters, marker rules, trim, TF, catalog, announce) | `StreamingSourceManager` (ingest tick, resume after pause), `FileLoader` (progress flush, load finish), `HeadlessDescriptorProviderSession`, `SessionManager` (`commitChunks`, stream end and others), the toolbox panel session built in `MainWindow` |
| Removing data | `MainWindow`: every dataset (`removeAllDatasets`, after the question `onRemoveAllDatasetsRequested` asks for the menu's "Remove all" and the trash with everything selected), one dataset (`removeDatasetData`, through `removeDatasets` for the rows and `unload_file`, the last dataset included), one dataset's storage through `removeDatasetStorage` (`CatalogModel.h`) from `removeDatasetData`, a load's cleanup in `FileLoader` and a stream start that never launched in `StreamingSourceManager`; the datasets a merge consumes (the `datasetsMerged` handler); the stream-end paths |
| The pause buffer | `StreamingSourceManager`'s paused stores: every creation primitive of the write hosts needs a twin there, and every removal, a merge's consumed datasets included, must drop its paused rows |
| Layout restore | the synchronous leg (`applyRestoredLayout`), the progressive leg (`beginProgressiveLayoutRestore` to `maybeSettleProgressiveRestore`), the browser leg (`restoreBrowserChromeAndPanels`), undo and redo (`restoreHistoryState`); each load emits `layoutRestoreSettled` exactly once |
| References that bind when data arrives | `PendingDisplayBinder` (curves) and each plot's retained intents (`PlotWidget::rememberPendingCurveIntent`, saved with the layout and staged again by the next binding rebuild) and its hidden marker scopes for datasets not loaded, the pending scene restores in `MainWindow`, a Log panel's pending topics, a Custom Widget panel's unresolved wires, a State Transitions strip's unresolved series |
| Fan-out to widget families | the `MainWindow::forEach*` walkers, one per family: a new event or a new family is wired into each |
| Plugin dialogs | `pj_dialog_host`'s dialog engine and panel engine |

### Cross-cutting obligations

A change that adds a widget kind, a user edit, a data path or user-visible state owes each concern below that it touches. Answer every row that applies with a named test, existing or new, or with a one-line reason it does not apply. A row answered "should be fine" is not answered.

| Concern | Owed when the diff… | The test shows |
|---|---|---|
| Undo and redo | adds or changes a user edit | the edit is exactly one undo step, and undo then redo restores the state |
| Layout save and restore | adds state a user sets, a widget kind or a derived object | save then load round-trips it; a layout from the previous release still loads; an absent attribute keeps the old default |
| Restore legs | changes restore code | the synchronous, progressive and browser legs and undo/redo end in the same state |
| Reload | changes how a dataset's data or derived state is built | reload gives the same state as a fresh load |
| Remove one, Remove all | adds state tied to a dataset or a topic | removing the dataset drops it; "Remove all" leaves the app as a restart would (`pj_app/tests/support/restart_check.h`) |
| Merge and same-name datasets | keys anything by dataset or topic name | a merge and a second dataset with the same name behave |
| Pause and live streaming | adds a data path or a consumer of data | paused then resumed gives the same state as never paused, including a stream that ends while paused |
| Browser build | adds UI, file access, a dialog or a blocking prompt | it is reachable in the browser build, with no nested event loop |
| Theme | adds colours or icons | it follows a live light/dark switch |
| Time | shows or computes times | clock time, the time offset and a display offset all behave |
| MCP surface | adds a user-visible operation | the MCP route matches the UI route, or `docs/agents/ui_tasks/` says "UI only" |

### Tests prove the change

- Each new test enters the code the way a user does: through the production entry point, not a test-only door such as `SessionManager::commitChunks` or a private slot.
- **A fix's test fails without the fix.** With the change committed on your branch, run `scripts/ci/fail_on_base.sh` (under `host-job`): it puts back the base version of the modified product files, rebuilds, runs the gtest cases the diff adds, and restores the files. Only a failed assertion or a crash counts. The script fails when every new case passes on the base, when the base does not build with the new tests (write them against the base's API first, then change the API in the fix), and when a case does not run to a result on the base, a timeout included (a case that can hang gets its own deadline). Read the failures: each must fail for the reported reason. Linux CI runs it on every PR titled `fix…`. Put the script's output in the PR description. The build it leaves holds the base's objects: rebuild before running tests.
- **Every behaviour the diff changes has a test.** List each behaviour the diff changes, the ones beside the fix included (a timeline range no longer recomputed, a signal emitted once more). Each gets a named test, or a one-line reason no test can observe it. One with neither blocks the merge.
- Read every comment the diff adds or touches that states an assumption about another component ("whoever erases a dataset must also…"). Make it executable with a test or an assertion, or say why not.

### Independent review

Start it at Gate 1, so it reads while the build runs. A pass through this checklist reads the diff for what the checklist lists. On a 34-file feature, that pass missed four defects that a reviewer without the skill found in three minutes, with no false finding:

- a one-shot tool that returned truncated results while a stream ran;
- production wiring that no test reached;
- engine branches that no test covered;
- a new class field name that stopped existing scripts from loading.

To run it:

- Spawn one `general-purpose` agent with `model: "fable"` and `run_in_background: true`.
- Give it the diff to review (`git diff <base>...HEAD` in a named checkout, or the PR number) and nothing of yours: not this skill, not your findings, not where you think the bugs are. A reviewer handed a hypothesis tends to confirm it.
- Brief it to stay read-only (no edits, builds, tests, commits or GitHub posts) and to find real defects: logic errors, wrong edge cases, state that is not reset or kept consistent, lifetime and ownership problems, places that should have changed and did not, tests that would not catch a regression, docs or comments the code contradicts. For each finding it gives file:line, what is wrong, a concrete scenario, a severity (bug, design concern or nit) and its confidence, and it drops any finding it cannot support from the code. It also lists what it checked and found correct, in under 800 words.
- Check every finding against the code yourself before acting on it. In your own change, fix a confirmed bug and run Gates 1 to 3 again; on someone else's PR, report it. Keep a rejected finding in the Gate 6 summary with the reason it does not hold.
- **The PR merges only after every finding is decided**: fixed, or recorded in the PR description as not applied with the reason. A finding that arrives after the merge is a regression's follow-up PR.
- A change to concurrency, object lifetime or a new mechanism gets a second reviewer, briefed the same way; any other change gets one.

### Regressions

A bug found on `main` that a merged PR caused is a regression. The PR that fixes it names the PR that caused it and the gate that should have caught it, under a "Regression" heading in its description, and fixes that gate in the same PR (a test the suite lacked, a CI path filter, a checklist row), or says why no gate can.

## Gate 6 — Surface and ask

Present: summary of the change, test results (including any pre-existing red), the fail-on-base result for a fix, the sibling paths checked, the answered obligation rows, the independent reviewer's findings with your verdict on each, the diff or `git diff --stat`, and the proposed commit message:

```
type(scope): subject          # feat|fix|chore|ci|docs|refactor|perf|test; scope = module/feature

<body: why + what>

Co-Authored-By: <model attribution>
```

Then commit and push your own branch; **stop and ask** before any Gate 0 action (opening the PR, for one).

## After approval — git execution traps

| Trap | Rule |
|---|---|
| `git mv` + edits | `git add` the new path again — "100% similarity" in output means you shipped a stale blob |
| Force-push | `--force-with-lease`, never bare `--force`; **reopen a closed PR before force-pushing** (after, reopen becomes impossible) |
| Squash-merge | Verify every intended commit landed: `git log --oneline <merge-commit>` |
| Merge from `origin/main` | Grep that feature entry points still have production callers — modify/delete conflicts drop wiring while CI stays green |
| `gh pr edit` GraphQL error | Fall back to `gh api repos/…/pulls/<n> -X PATCH -f …` |
| PR stacked on an unmerged PR | Once the lower PR is squash-merged, the upper one is unmergeable wherever both touched the same lines, and its rebase reruns CI. To test the tree that lands, use an integration branch over PRs that each target `main` |

## Reading CI

- **`gh run view --log-failed` usually prints nothing** (at run level and per job). Don't retry it — go straight to the job log:
  ```bash
  gh run view <run-id> --json jobs -q '.jobs[] | select(.conclusion=="failure") | "\(.databaseId) \(.name)"'
  gh api repos/PlotJuggler/PlotJuggler/actions/jobs/<job-id>/logs | tr -d '\r' | grep -n -E "error|FAILED|Error:" | head -40
  ```
- Windows red at `conan install` with "Cannot load recipe / conanfile.py not found" after a cache HIT = **poisoned Conan cache**, not your code → invalidate the key that the `Compute Conan cache key` step of `windows-ci.yml` produces.

## Rationalization table

| Excuse | Reality |
|---|---|
| "Only one test red, probably flaky" | Run the triage procedure; "flaky" is a conclusion from a clean-`origin/main` rerun, not a guess |
| "Failure is in a module I didn't touch" | Still triage — step 2 takes two minutes and settles it |
| "The new test covers the fix" | Only if it fails on the base: run the fail-on-base check |
| "The other paths don't need this" | Open each copy in the sibling-path table and say why, one line per copy |
| "I'll fix the docs in a follow-up PR" | Same change or an explicit question; stale docs don't ship |
| "Skip pre-commit, CI will catch it" | CI catching it costs a full round-trip; the hook costs seconds |
| "I already read the whole diff" | Your read follows this checklist; the independent reviewer reads for what the checklist does not list |
| "The user said run to completion" | Run-to-completion stops **at** the Gate 0 actions, not through them |
