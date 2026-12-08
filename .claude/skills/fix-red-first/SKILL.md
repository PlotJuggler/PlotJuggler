---
name: fix-red-first
description: Use when fixing a PJ4 bug (a QA finding, a user report, a failing driver or audit, a review finding on main), before writing any fix code. Not for features or refactors.
---

# Fix a bug red first

A fix is done when a test that failed for the reported reason passes, and the bug's neighbours are either tested or
ruled out. Recorded failure modes: a test that passed without the fix, a fix in the one caller the report named while a
sibling path kept the bug, a guard downstream of where the wrong state is made, and a fix that re-decided a policy
someone owns.

## 1. Reproduce through the production entry point

Write the test before touching product code. Enter the way the user or agent does: the menu action, the MCP tool, the
plugin's write host, the layout loader. Do not use a test-only door such as `SessionManager::commitChunks` or a private
slot. A QA finding with a `.pjqa` replay can also become a regression script (`scripts/qa/regressions/`).

Run it and read the failure. It must fail for the reported reason, not on a missing symbol or a fixture error. If you
cannot make it fail, you have not found the bug yet: keep tracing, do not fix by inspection.

## 2. Name the neighbours

A bug is one instance of a shape, so list the other instances before fixing. Take them from `ship-check`, Gate 5:

- **Sibling paths:** for each protocol the bug sits in, open every copy in the table. For each copy, decide whether it
  has the same bug.
- **Cross-cutting obligations:** for each concern row the bug touches (undo, layout legs, reload, remove one and remove
  all, merge and same-name datasets, pause and live, browser, theme, time, MCP), name the case that could break the
  same way.

Each neighbour gets a test, or a one-line reason it cannot have the bug. A neighbour that fails is part of this fix;
one that passes stays as a guard.

## 3. Fix where the wrong state is made

Find the shared mechanism every caller goes through and fix it there, not with a guard in the caller the report named.
The PR names the other callers the fix covers. If the right fix is a larger redesign, say so and ask before starting.

## 4. Prove it

Commit, then run `scripts/ci/fail_on_base.sh` under `host-job`. The defect's test must fail on the base and pass with
the fix; a neighbour that passes on both is listed as a guard. Linux CI runs the same script on every PR titled `fix…`.

Then follow `ship-check` from Gate 1. The Verification section of the PR description (the `plotjuggler-pr` template)
carries:

- the fail-on-base output;
- the answered obligations rows;
- the neighbours with their tests or reasons.

## Rationalizations

| Thought | Instead |
|---|---|
| "The fix is obvious, the test can come after" | A test written after the fix is never seen failing |
| "The test passes on base, but it covers the area" | It proves nothing about the fix: rewrite it until it fails |
| "Only the reported path has the bug" | Open every copy in the sibling-path table and say why, one line each |
| "A guard here stops the symptom" | Fix where the state goes wrong; the guard leaves every other caller broken |
