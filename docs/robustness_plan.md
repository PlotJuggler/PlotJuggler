<!-- SPDX-License-Identifier: MPL-2.0 -->
# Robustness plan: architecture, testing and review (open proposal)

## Hand-over

This file hands a study, its plan and the record of Stage 1 to whoever continues the work.

- **Status.** Stage 1 is done. Defects 1, 3, 5, 13 and 16 are fixed on `main`, and issue #1782 was fixed by #1784.
  [Stage 1 record](#stage-1-record) lists the PRs, the rulings made on the maintainer's behalf, and what was found and
  deferred. Stage 2 is done too (#1791): [Stage 2 record](#stage-2-record). Stage 3 is done (#1796 to #1808). Stage 4 is done (#1809 to #1815). Stage 5 is done (#1817 to #1824, then #1843 and #1844 for its last GUI projections); the TF merge-rebuild loss stays a known gap. Stage 7 is done (#1832 to #1841).
- **Base.** The study read PlotJuggler `7187feb5`, `plotjuggler_sdk` 1.2.0 (`7f827f4`) and `pj-official-plugins`
  `11ff266`; counts and "today" in the study sections refer to those commits. The defect list and the sections on
  publication, dataset removal and the streaming pause were brought up to date with `main` at `c12f17bc` plus #1787.
- **What was done.** The study only read: the fix history, the test and CI inventory, the code at the seams, and a
  partial adversarial check. An independent review followed: one agent tried to refute this plan, three agents proposed
  alternatives without seeing it, and a judge compared both against the code. Stage 1 then built and ran everything it
  changed: one test-first PR per confirmed defect, each test shown to fail on its base, each branch reviewed by a fresh
  agent, the sanitizer lanes dispatched by hand.
- **Where to start.** [Stage
  4](#stage-4-stop-regressions-at-the-merge-and-one-ingest-contract-at-every-producer) is done: the ledger and
  the review gates are in `ship-check`, the stricter fail-on-base and the lifecycle browser suite in #1809, the
  producer conformance suite in #1811, the driver's new operations, value oracle and nightly seeds in #1813, and the
  driver's findings fixed in #1813 to #1815. Next: the three process costs under the ledger's first review, then
  [Stage 5](#stage-5-pause-removal-and-saved-state-owners-keep-their-invariants).
- **What to distrust.** Every claim carries a label, explained under [How to read this](#how-to-read-this). Only three
  of thirteen seams were challenged by a skeptic. Re-check a **Reported** claim against the code before acting on it.
- **What needs a decision.** [Open questions](#open-questions) lists them, with the decisions already made. The
  playhead and time-origin rows are decided.
- **Open PRs in the same seams.** #1770 and #1766 merged. #1771 (`pj.time_origin`) is open. The producer table under
  [Publication of committed data](#publication-of-committed-data) has its resume row updated; re-check the other rows
  against #1770's live step before Stage 2's oracles rely on them.
- **Keeping this file honest.** When an item lands, move what became true into the owning module's `CLAUDE.md` or
  `docs/` and delete it here. When a defect is struck or fixed, remove its entry.

## Summary

PJ4's module layering is sound. Changes break other parts in two ways, and both come from links nobody is required to
write.

- **Hand-copied protocols.** What must happen when rows land, when a dataset goes away or when a stream pauses is
  re-enacted by hand by each producer and each entry point, mostly in `pj_app`. The bug is one copy missing a step its
  sibling has.
- **Features that miss a cross-cutting concern.** This is the larger class. A new feature or edit path forgets undo,
  layout save and restore, reload, merge, remove, the browser build or the theme. Layout and restore alone account for
  about 40 fix commits, undo for 11.

Tests and reviews share the blind spot. Most tests feed data through a function no real producer calls, every build runs
with assertions off, and nothing asks a new feature which concerns it must handle. More of the same layers will add
little.

Recommended moves, in priority order:

1. Fix the defects this study traced, one PR per defect, each with a test that fails on the base commit. Five were
   confirmed by two independent traces, and Stage 1 fixed them.
2. Build one seeded operation driver over an offscreen app, with oracles that need no expected value: undo then redo
   restores the workspace, save-load-save is a fixpoint, the catalog equals a full rebuild, removal leaves no residue,
   the same operation through two entry points gives the same state. Pair it with runtime auditors behind a flag that is
   on in every test run and QA session.
3. Put the process where agents finish their work. The `ship-check` skill on `main` now asks the sibling-path question,
   requires a fix's test to fail on the base commit, and asks which cross-cutting concerns the diff touches, each
   answered by a named test or a reason. What remains is the machine-checked part: a fail-on-base script in CI and a
   feature-registration table.
4. Add conformance suites at the seams (producers, widget families, removal entry points, restore legs), and make each
   owner keep its own invariant: the pause buffer reconciles against the primary store instead of trusting every
   remover.
5. Make GUI projections such as plot trackers reconcile against current state on their own tick. Extend pull-based
   freshness to data only for producers that never trim: for a live stream, a missed advance loses rows.
6. Move protocols out of `MainWindow`, in the order the driver's failures point to, behind its oracles.

Nothing was built or run for this study, and part of the verification was not completed. Every claim below carries a
label that says how far to trust it.

## How to read this

Each finding carries one of three labels, and none of them means "executed".

- **Verified**: a skeptic agent was told to refute the claim against the code and confirmed it. Its corrections are
  folded in.
- **Checked**: read directly in the code, at commit `7187feb5` of PlotJuggler and SDK 1.2.0, after the agents reported.
- **Reported**: a reading agent reported it and nobody challenged it. Treat it as a lead.

Suspected defects are grouped by how far they were traced: confirmed by two independent traces, plausible, probable,
or unlikely and unknown.

The work had six parts, and three of them were cut short:

| Part | What it did | Completed |
| --- | --- | --- |
| Fix history | Classified the 386 fix commits by root cause and by the cheapest layer that would have caught each | All |
| Safety-net inventory | Read the tests, CI, the QA harness and the documented invariants | All |
| Fragility reading | Four agents read the data plane, the shell, the plugin boundary and the widget families | All |
| Skeptic verification | One skeptic per seam, told to refute and to assess the proposed change | 3 of 13: publication, removal, pause mirror and ids |
| Back-test | Judged 42 sampled fixes strictly against the proposals in this file | 21 of 42 |
| Reviewer experiment | Replayed a reviewer on 9 known bug-introducing commits, with and without review cards | 2 of 9, no blind judge |
| Plan review | One agent tried to refute the plan, three proposed alternatives without reading it, a judge checked both against the code | All |

Nothing was built or run: the environment the study ran in could not reach `download.qt.io` or `center2.conan.io`. The
classifications in the history section are an agent's judgement, so read their numbers as approximate.

## What the fix history says

One commit in three is a fix, and unit tests are not what is missing.

- 386 of about 1,080 commits are fixes, and 338 of those repair a product defect.
- Test code is as large as product code: 233k against 238k lines of C++ (**Checked**).
- The fix rate is about the same in every core module, so it does not single out the shell (**Checked**): `pj_app` 162
  of 478 commits, `pj_runtime` 88 of 295, `pj_datastore` 38 of 116, `pj_plotting` 58 of 179. `pj_marketplace` is the
  highest, 55 of 108.
- Concentration is a different matter: 119 fixes touch two or more modules in product code, and 81 of those include
  `pj_app` (**Reported** by the plan review).
- Fix subjects cluster by concern (**Checked**, by `git log` subject at `7187feb5`): layout or restore 40, reload 12,
  undo or redo 11, pause or resume 5.
- Only 44 fixes repair a regression from an identifiable earlier commit, so most fixes are first-order defects in a new
  feature. 18 of the 44 cross a module or repository boundary. The leading mechanisms are an implicit contract (17) and
  a duplicated path (9).
- Fixes arrive in QA bursts: 155 of 312 November commits (**Reported**). Several are a fix of a fix whose first test
  pinned only the reported case: #1647 then #1651, #1728 then #1752.
- Of 34 user-reported defects since June, none is a plain logic bug. 13 concern packaging or environment and 7 need real
  data.

The classifier judged which layer would have caught each of the 338 defects most cheaply:

| Cheapest catching layer | Defects |
| --- | --- |
| Property or metamorphic test | 79 |
| Scripted GUI test | 47 |
| Review checklist | 42 |
| Random walk | 30 |
| Conformance suite | 29 |
| Visual golden | 28 |
| None | 25 |
| Corpus of real files | 14 |
| Integration test | 13 |
| Lint | 11 |
| Unit test | 10 |

The same classifier gave the reason each defect escaped: feature interaction (76), no test on that path (63), sequence
or state (47), visual only (34), real plugin or real data (33).

### Back-test of these proposals

Twenty-one past fixes were judged strictly against the proposals below; about half would have been prevented or caught
without knowing the bug in advance.

- The most common root cause, 8 of 21, was "a second path lacks what its sibling has".
- A structural change would have prevented 5. Only 2 of those would have become impossible; the other 3 only less
  likely.
- A generic layer would have caught 8 with no foreknowledge: relational oracles 3, producer conformance 3, family
  conformance 2, and one each for the random walk, a rendering lane and a corpus.
- Together that is 11 of 21. For the other 10, the best catcher is still an example test that someone has to think of.
- An assertions lane would have caught none of the 21, because no assertion stands where those bugs were.
- A reviewer checklist was credited with no blind catch. In 5 cases the judges wrote "maybe".
- Of the 21 fixes, 12 shipped a test that fails without the fix, 5 a test that reaches the bug through a path production
  does not use, and 4 no test.

Treat these numbers as hypotheses. Several sampled fixes date from June, when the code was very different, and the
judges knew the proposals they scored. Replaying a reviewer on the 44 regression pairs is the better ranking, and it is
cheap with agents.

One judge's note is worth quoting: in six of seven cases "the unsafe assumption was written in a comment at the site
when it was introduced. The knowledge existed; nothing made it executable."

## Where the architecture is fragile

Two kinds of fragility show up: concerns that every feature must handle but nothing makes it declare, and protocols that
exist as several hand-kept copies. Counting the copies, and the concerns a feature skipped, gives a map of where the
next bug will be.

### Features that miss a cross-cutting concern

**Reported** by the plan review, with the counts **Checked**. A new widget kind, edit path or data path must handle a
list of concerns that no table records, so each one is remembered by hand.

- The concerns: undo steps, layout save and restore, reload, merge, remove one and remove all, the browser build, the
  theme, clock time, the MCP surface.
- The Log panel shows the pattern: #1657 added it, and two QA passes then fixed merge, reload, seek-back, same-name
  topics and dark rows (#1683, #1756).
- Undo fixes add one path at a time (#1723, #1637, #1591, #1572), and layout fixes one attribute at a time (#1620,
  #1639, #1724, #1640).
- Playhead and time-origin policy was re-decided by about 12 fixes (#1647, #1651, #1691 and others). An oracle cannot
  settle policy; a table the maintainer owns can.
- A test that checks one feature at a time cannot see this. An obligations table can: for each concern the diff touches,
  a named test or a stated reason.

### Publication of committed data

**Verified.** The stores announce nothing, so every producer hand-writes what happens after rows land, and no two
sequences are the same.

- `DataEngine` and `ObjectStore` have no commit observer. Rows become readable when a write host flushes, on a worker or
  on the GUI thread.
- The skeptic counted ten hand-made sequences in five owners, and 14 production call sites of `notifyIngest`.
- `advanceOnCommit`, which advances filters and transforms, has three production callers: the stream tick, the resume
  and `SessionManager::commitChunks`.
- `commitChunks` has one production caller, the `--test-data` generator (**Checked**). Its own comments in
  `StreamingSourceManager` and `FileLoader` say the write host bypasses it.
- Four fixes in one month were each one missing step: #828, #1520, #1722, #1775.
- #1770 added one more step, marking a dataset live for the multi-input joins (`DataProcessorService::setDatasetLive`),
  at the tick, the resume and the stream end. The stream end now runs its own markers-then-announce sequence.

What each producer runs today:

| Producer | Advance filters | Marker rules | Trim | TF | Catalog | Announce |
| --- | --- | --- | --- | --- | --- | --- |
| Stream tick | yes | yes | yes | no | no | yes |
| Resume after pause | yes | yes | yes | no | no | yes |
| File load, progress flush | no | no | no | yes | no | yes |
| File load, finish | no | no | no | yes | yes | yes |
| Fan-out load, finish | no | no | no | yes | yes | no |
| Toolbox, data changed | no | no | no | yes | yes | no |
| Toolbox, ingest progress | no | no | no | yes | no | yes |
| Headless import session | no | no | no | yes | yes | yes |
| `commitChunks` (test data) | yes | yes | no | no | no | yes |

The stream rows skip filters and marker rules while paused, and the 3D dock drains TF itself on a live announcement. The
resume row covers running streams and every dataset whose stream ended during the pause and that the main store still
lists; for those the resume also repeats the stream end.

### Dataset removal

**Verified** at the base, then updated for Stage 1. Removing a dataset is four hand-ordered sequences, plus merge as a
fifth way for a dataset to disappear.

- The four are `MainWindow::removeAllDatasets` (the one wipe, run once the user confirms the question
  `onRemoveAllDatasetsRequested` asks), `removeDatasetData`, `FileLoader::removeCreatedDataset` (three flags over eight
  call sites) and `StreamingSourceManager::discardDataset`.
- `SessionManager` and `AppSession` emit no removal signal. `MainWindow` calls each family by name, except in the wipe,
  which reaches every dock through `IDataWidget::discardAllDataReferences`.
- The wipe and single removal differ on purpose: the wipe drops every waiting reference, and single removal keeps the
  ones that wait for sources not loaded. Single removal drops the removed dataset's paused rows, Log panel topics and
  scene restores, but not the plot curve drops or Custom Widget wires that wait for it.
- A merge stops a stream still running into a dataset it consumes and drops that dataset's paused rows, in the
  `AppSession::datasetsMerged` handler.
- The order is a memory-safety contract kept in comments: TF, then objects, then the catalog, then the engine.
- At the base, tests re-implemented the single-removal sequence nine times in five files. Every "Remove all" test now
  ends in one shared check, `pj_app/tests/support/restart_check.h`.
- History: #249 created the copies, #1625 moved one step into the shared function and still needed hand edits in three
  callers, #1520 patched one copy of three, and #1787 folded the two "Remove all" copies into one.

### Streaming pause and the meaning of ids

**Verified.** Pause is a second datastore that must mirror every id and every lifecycle event of the first.

- Pause re-points four write-host classes at a secondary `DataEngine` and `ObjectStore` whose dataset, topic and field
  ids must equal the primary's. Resume swaps back and flushes both.
- Each engine counts topic ids on its own. A topic first seen mid-pause takes the secondary's next id, which a topic
  only the primary holds can already use (defect 19).
- Each creation primitive needs a twin on the secondary. Two have none: a topic registered through
  `pj.source_object_write.v1`, and a rebind onto an existing object topic.
- The halves are not symmetric. `ObjectStore::flushTo` trims and `DataEngine::flushTo` does not. The tick and the resume
  run the same steps in different orders.
- The resume catch-up covers live sessions and every dataset whose stream ended during the pause, if the main store
  still lists it. A paused topic with no destination still fails the whole `DataEngine::flushTo`, with only a log line.
  Removal and merge drop a dataset's paused rows so that none is left; defect 19 is a way in that they do not cover.
- `ObjectStore::clear()` restarts object topic ids at 1, while `DataEngine` ids are never reused.
- Scalar topic names are normalised and object topic names are not, so one source topic can exist as `robot/imu` and
  `robot//imu`.
- Eight fix commits concern this one mechanism: #132, #145, #200, #240, #539, #1520, #1595, #1600.
- 54 tests cover fixed pause scenarios. None compares a paused run with the same run unpaused.

### The widget contract and the shell's fan-out

**Checked** for the contract, **Reported** for the fan-out. `IDataWidget` makes two things mandatory and leaves the rest
to silent defaults.

- Only `widget()` and `onTrackerTime()` are pure virtual. Ten hooks default to a permissive answer.
- No member says data changed, dataset removed, datasets merged, streaming state, or "my state changed" for undo.
- The shell reaches families through type-specific walkers, about 37 casts and five `TopicDemandController::register*`
  functions.
- Each event has its own hand-written list of families. Dataset removal reaches scene docks and Log panels only.
  `finishRestore` is called through scene docks only. Embedded plugin views are visited in about 2 places against about
  13 scene-dock walks.
- The playhead fan-out visits the active tab only, with four hand-kept re-seed sites.
- A new family needs edits at about 10 sites in 4 modules. Two of them are machine-checked.

### Derived data: three engines

**Verified** for filter freshness, **Reported** for the rest. Derived data comes from three engines, and the
dependencies between them are edges in no graph.

- The engines are `IncrementalEngine` behind `DataProcessorService` (eager filters and transforms), `BatchEngine`
  (marker rules) and `OnDemandService` with its `RecipeGraph`.
- A cross-engine dependency is a name lookup plus a hand-wired notification.
- Each engine rejects cycles only inside itself. Whether a user can build a cycle across engines was not traced.
- An eager node is advanced only by the stream tick, the resume and `commitChunks`. Every other producer leaves it
  behind (see the defects).
- Adding a script output type is a documented seven-step recipe across three modules (**Checked**).

### Layout restore

**Reported.** The header says `applyWorkspace` is "the one path for layout load and undo/redo, so the two cannot drift",
and that holds for only some of the legs.

- It holds for the synchronous leg, undo and redo, and the rollbacks.
- The progressive leg, taken when a layout loads its own sources, re-assembles the same steps by hand across an
  event-loop gap. The browser leg wraps the core a third way.
- The legs differ in order: timeline offsets go before the restore in one and after it in another.
  `commitRestoredLayout` is not called from the browser leg.
- Which leg is live is about ten members reset by hand, and about 17 `emit layoutRestoreSettled` sites must each fire
  exactly once per load.
- Three blocking prompts run inside the sequence, so a second load can start while the first is half applied.
- About 22 of the roughly 74 fix commits on `MainWindow.cpp` concern layout save and restore, and about 40 fix subjects
  across the tree. It is the largest cluster. No test compares two legs.
- "Wait until the data shows up" is implemented separately for curves, scene restores and, with open PR #1766, derived
  series, each with its own trigger.
- The oracles are within reach: `CapturedWorkspace` has a defaulted `operator==` (**Checked**), so "undo then redo
  restores the capture" and "save, load, save is a fixpoint" need no new state model.

### Undo and redo

**Reported.** History is correct only if every edit path remembers to announce itself, and a failed restore is absorbed
instead of detected.

- A snapshot is pushed only when an edit reaches `MainWindow::onUndoableChange`. Families announce through their own
  signals: about 37 emit sites in `pj_plotting` and 7 elsewhere.
- A path that forgets is folded into the next step, so one Ctrl+Z reverts two edits.
- After every undo, `hydrateCurrentUndoState` overwrites the baseline with a fresh capture. A restore that does not
  reproduce the snapshot is hidden by it.
- Tests enumerate known edit paths. None states "any edit, then undo, restores the previous snapshot" across families.

### Reference binding and plot freshness

**Reported**, with two facts **Checked**. Freshness depends on every writer announcing the right topic ids, and binding
is implemented once per family.

- Plot adapters are invalidated by push: the `samplesIngested` handler refreshes adapters whose topic id is in the
  emitted list.
- The rule "a saved reference binds when exactly one dataset matches, waits otherwise, binds later, is dropped on
  removal" is implemented five times with five vocabularies.
- `collectPendingDisplayBindings` has branches for plots, scenes, custom widgets and Log panels, and none for State
  Transitions (**Checked**).
- About nine of ten Scene3D layers repeat the same `attach()` block.
- The datastore already carries a per-topic `seriesGeneration()`, and the plot adapter already pulls it to validate its
  cache (**Checked**).

### The parser bridge between repositories

**Reported**, with one fact **Checked**. The host calls parser plugins through a C++ virtual, so an ABI the version
gates do not watch must match between binaries built apart.

- The host casts the plugin context to `MessageParserPluginBase*` and calls `parseObject()` directly. The layout of the
  SDK base class, `Expected`, `ObjectRecord` and every builtin struct must match, and so must the compiler and standard
  library.
- `PJ_ABI_VERSION`, the abidiff gate and the feature floors observe none of it. The SDK's own architecture doc says
  "Nothing detects it".
- A returned record holds code and data owned by the plugin library, so each consumer repeats a keepalive. Two quit-time
  crashes were fixed this way.
- `parserForObjectTopic` has one production caller, which holds a raw pointer and a separate mutex with no keepalive
  (**Checked**).
- A wire path that avoids the cast exists, `pj.parser_functional.v2`, and is used for Log topics only.

### State machines hidden in flags

**Reported**, with two facts **Checked**. Several lifecycles are sets of flags reset at many sites.

- Live-follow has no owning object: two `MainWindow` members with about 40 mentions.
- `FileLoader::beginLoad` is one coroutine of about 890 lines with about 25 exits. Its cancel latch `cancel_mode_` is
  cleared at 8 sites (**Checked**).
- `MessageBox::questionAsync` runs `exec()` on desktop and `open()` in the browser, so the same caller sees two
  orderings (**Checked**).
- The marketplace window owns an install batch through about eight members changed by button slots and asynchronous
  signals.
- `~MainWindow` runs a hand-ordered teardown of about a dozen steps, with one dedicated test.

### Plugin dialogs and test doubles

**Reported.** A dialog capability exists only when hand-written pieces in two repositories agree.

- The pieces are the SDK setter and its wire key, the SDK view accessor, and a branch in the host's widget binding, on
  two dialog engines.
- The SDK reference documents setters for `QTreeWidget` and `QStackedWidget`. The reading agent found no handling of
  those classes in `pj_dialog_host`.
- Plugin tests use about 15 hand-written fake hosts. About four exist as diverged copies in two repositories.
- The rule for which plugin release a host should take is implemented four times.

### The shell became the integration layer

**Checked.** The copies live in `pj_app` because nothing below it owns the protocols.

- `pj_app` is the largest module at 46.5k source lines, ahead of `pj_runtime` at 42.8k. Its rule says "executable shell
  only".
- `MainWindow.cpp` is 11,154 lines. `FileLoader.cpp` is 2,637 lines and mixes dialogs and layouts with plugin handles
  and ingest.
- `TransformService` is a `pj_runtime` class created by `MainWindow` and handed to `FileLoader` as a raw pointer. That
  is why the publication and removal sequences sit in the shell.
- On desktop `pj_runtime` links `Qt6::Widgets` through `pj_marketplace`. Only the browser build enforces the "no
  Widgets" rule.

### What is sound

**Reported.** The stores, `pj_tf`, `CatalogModel`, the C-ABI plumbing and the scene base need no restructuring. The
stores have a documented lock discipline and ThreadSanitizer entry points.

The marketplace is not on this list. It has the highest fix rate of any module (**Checked**): `ExtensionManager.cpp`
takes 16 of its 32 commits as fixes and `marketplace_window.cpp` 31 of 50, many of them queue and state bugs. Open issue
#1782 is a use-after-free in that window.

## Defects found while reading

Comparing the copies of three seams turned up 18 suspected defects; running the Stage 1 tests found one more, and the
Stage 2 driver three more. The
numbers are identifiers; they do not rank the defects. The five confirmed by two independent traces (1, 3, 5, 13 and
16) are fixed: see [Stage 1 record](#stage-1-record). The others come from traced code and none was executed, so the
first step for each is a test that fails.

### Plausible

The code path is real; whether a user reaches it was not traced.

- **2. Filters and transforms are not advanced by producers other than a running stream.** Fixed for file loads by
  #1804, for the toolbox write API and merge by #1811.
   - Steps: open a large file that loads progressively, apply a filter to a growing topic while the progress row runs,
     let the load finish.
   - Effect: the filtered curve stops at the rows present when the filter was created, with no stale mark. Statistics,
     exports and marker rules that read it are wrong until a reload.
   - Variants: a toolbox appends through the write API to an existing topic; a dataset merge.
   - Test: write N rows through `DatastoreSourceWriteHost`, flush, `notifyIngest`, `applyFilter`, write N more the same
     way, and expect 2N output rows. The control feeds the same rows through `commitChunks`.
- **4. The last rows of a stream are not announced when it exits on a poll error.** Fixed by #1803.
   - Steps: stop the PJ Bridge server while data flows, or send a UDP batch in which one datagram fails to parse.
   - Effect: up to one poll of final samples, the data just before the connection loss, is stored but undrawn, and
     filters never consume it.
   - Test: a mock plugin whose `onPoll` pushes K rows and returns an error.

### Rated probable

- **6. Object topics fail to bind after "Remove all" and a reconnect.**
   - Steps: a stream with an image, point cloud or TF topic ends on its own, "Remove all Datasets", start the stream
     again.
   - Effect: "Failed to create parser ... object topic id already in use", and those topics receive no data until
     restart.
   - Cause: the wipe restarts primary object ids at 1 while the paused store still holds the dead stream's ids.
   - Since Stage 1, "Remove all" drops the paused object topics of every dataset, and `restart_check.h` asserts that
     the paused object store is empty after it. That removes the cause as stated; a test that restarts an object
     stream after the wipe would strike the defect.
- **7. Final rows are unannounced for fan-out loads and for a toolbox releasing parser ingest.** Fixed by #1808. #828 fixed this for
   single-file loads only. A curve bound during the load ends early until the user zooms.
- **8. Marker rules are not re-marked stale while a file load grows or when it finishes.** Fixed by #1804. Markers cover only the part
   loaded when the rule last ran.
- **9. A dataset merge runs no filter step.** Fixed by #1811. The filtered curve keeps its pre-merge output while the raw curve shows
  the
   merged data.
- **10. A robot model layer keeps a raw object topic id after "Remove all"** and re-binds to whatever topic reuses the
  id.
    A layout saved in between loses the layer.
- **11. The TF buffer is not frozen by the pause.** In a paused 3D view, poses are lost once the pause exceeds about
  twice
    the buffer length.
- **12. "Remove all" can re-list datasets it is about to erase**, because each `removeDataset` triggers a catalog
  rebuild
    inside the loop.
- **14. MCP `stop_stream` while paused discards the paused rows**, although the tool says the data stays loaded.
   - Stage 1 kept it: every `stopAllAndWait` caller relies on the drop. A killed stream job keeps its paused rows, which
     the resume merges, so the two ways to stop a paused stream differ.

### Rated unlikely or unknown

- **15.** Object topics registered through `pj.source_object_write.v1` have no twin in the paused store. No official
  streaming
    plugin does this today.
- **17.** A toolbox that appends to an already plotted topic and calls `notifyDataChanged` announces no ingest. Fixed by
  #1811.
- **18.** A toolbox import running across "Remove all" may push object entries into a topic of the next dataset. Not
  traced to the end. `pj_app` ARCHITECTURE lists loads in flight across "Remove all" as a known gap.

The skeptic also cleared one suspicion: scene layers, Log panels, custom widgets, TF sets and parser slots do not alias
a reused object id, and three existing tests assert that.

### Found by running the tests

Defects 19 to 22 are fixed by #1795 (one commit each, each test failing on its base, run by `fail_on_base.sh`). The
entries below keep how each was found.

- **19. A topic first seen during a pause can take a topic id the main store already uses, and then every resume
  fails.** A Stage 1 test reproduced it (`StreamingPauseBufferTest` in #1787), and the code confirms the cause.
   - Steps: load a file, start a stream, press Pause before the stream sends its first row (or while it starts a new
     topic), press Resume.
   - Effect: the resume merges nothing, for every stream, and logs "flushTo: destination has no topic". Every later
     resume fails the same way until "Remove all".
   - Cause: while paused, the source write host registers a new topic in the secondary `DataEngine`, which takes the
     id from its own counter, then mirrors the topic into the primary with that id. A topic only the primary holds (a
     loaded file's) can already have it, so the mirror fails ("Topic N already exists") and the secondary keeps a
     topic with no destination.
   - Priority: low. Loading files while streaming is unusual, since their timestamps rarely line up. A derived output
     on a stream also takes an id in the primary alone, which would bring the defect to a streaming-only session; that
     path was not traced.
   - Fix direction: take every id the pause mirrors from one engine, the primary. Fix it only with a change that is
     safe and has no side effects outside the pause path.
   - Test: `StreamingPauseBufferTest`, with a file loaded and the next stream paused before its first row.
   - The driver avoids it by tag: no stream is paused before its first row while a file is loaded.
- **20. An agent removing a series that an undo or redo state plots leaves that state unrestorable.**
   - Steps: plot a series an agent made (`add_script_series` or `add_filter`), edit the layout, let the agent remove
     it (`remove_script_series`), undo back to the state that plotted it.
   - Effect: the restore refuses the curve with no data, the status bar says only "Unable to restore undo state", and
     undo stops there for good.
   - Seen by the driver at 150 steps. Fix direction: an undo state is restorable by construction, so either the
     removal drops the curve from the states that plot it, or the restore keeps a curve whose series is gone as a
     waiting reference. Decide which with the maintainer before coding.
- **21. An undo past a curve added beside the same series of another file can keep that file's curve.** The undo
   drops the first curve instead. Seen by the driver, not traced to the end.
- **22. Plugin-created transforms save in `DataProcessorService`'s hash-map order.** Save, load and save reorders
   `<data_processors>`: the same workspace, different bytes. The driver and the undo audit compare those entries by
   identity (`audit::sortDataProcessors`) until the save order is fixed where it is written.

## Stage 1 record

Every Stage 1 PR was squash-merged with every check green.

| PR | Defect | What it changed |
| --- | --- | --- |
| #1785 | 16 | `DataSourceRuntimeHost` locks `parser_bindings_`; a parser bound while a pause toggle lands gets the current target |
| #1789 | 16 | the flushes walk the bindings under the same lock |
| #1786 | 3 | the resume catches up a dataset whose stream ended while paused: filters, marker rules, trim, a live announcement, the stream end again |
| #1790 | 3 | the catch-up skips paused rows whose dataset the main store no longer lists; the timeline widens on a live ingest only while no stream runs |
| #1787 | 1, 5, 13 | "Remove all Datasets" asks, then `MainWindow::removeAllDatasets` wipes as a restart; every dock drops its waiting references in `IDataWidget::discardAllDataReferences`; a merge stops the streams of the datasets it consumes and drops their paused rows |
| #1784 | issue #1782 | the Marketplace use-after-free |

Later stages can reuse these tests. `pj_app/tests/support/restart_check.h` asserts what a restart leaves, the
no-residue check for the wipe. `pj_app/tests/support/remove_all.h` answers the question on each route.
`StreamingPauseBufferTest` presses the real Pause button. The parser-binding race tests in
`DataSourceRuntimeHostObjectIngestTest` catch the race only under ThreadSanitizer.

### Rulings made on the maintainer's behalf

Each holds until the maintainer overturns it. The cost is what a user gets if the ruling is wrong.

- A merge drops a consumed stream's paused rows instead of flushing them into the merged dataset, because no
  per-dataset flush exists. Cost: merging the dataset of a stream that ended while paused loses its unseen paused tail.
- A merge stops a stream still running into a consumed dataset, as single removal does. Cost: an agent that merges a
  running stream it does not follow ends that stream.
- The resume announces an ended stream's merged rows as live, so the 3D view's TF drain, on-demand series and
  follow-live views see them, and the playhead stays where the user paused. Cost: a user who expects the cursor at the
  stream's last sample drags it there.
- The catch-up of an ended stream runs the retention trim, so paused then resumed matches never paused. Cost: history
  beyond the window, if an ended stream should keep everything it merged.
- The push path's lookup in the parser-binding map stays unlocked: the SDK calls a plugin on one thread at a time, so
  the thread that inserts is the thread that looks up. Cost: a plugin calling from two threads at once races its own
  lookup, as before Stage 1.
- Space confirms the "Remove all" question, as it does the merge question. Cost: a stray Space wipes the session.
- A plugin's embedded scene views re-attach topics by name after "Remove all", since the plugin stays open through the
  wipe. Cost: such a view shows a reloaded file's topic of the same name.
- The "Remove all" gtests emit the panel's signal. Only the QA script `remove_all_datasets_drops_agent_series.pjqa`
  covers the menu wiring. Cost: a broken menu connection passes the gtest suite.

### Found and deferred

- File loads, toolbox imports, layout-import batches and progressive restores in flight run on through "Remove all",
  and what they add lands in the emptied session. `pj_app` ARCHITECTURE lists it as a known gap; defect 18 is one case.
- The browser build's own waiting state (a layout replay waiting for file picks, a preset's datasets) was not traced
  against "Remove all".
- `resetUndoHistory` leaves an armed scene undo debounce running, so a capture pending at a reset lands after it. It
  adds no undo step today only because a capture equal to the last state is dropped.
- `CurveListPanel::onTrashClicked` is connected to nothing, so `MainWindow::onCatalogTrashRequested` (trash of the
  selected topics, or of every curve) has no production caller. Its topic branch also clears the kept derived entries
  when it empties the catalog. Wire it to a control or delete it.
- Single removal ("Remove" on a row, MCP `unload_file`) drops the removed dataset's paused rows, scene restores and Log
  panel topics, but not the plot curve drops or Custom Widget wires waiting for it. Proposed: a per-dataset discard in
  every family. Undecided: whether stream datasets are in it.
- Waiting references are invisible, so a curve that binds later seems to come from nowhere. Proposed: show them, for
  example as a dimmed legend entry.
- A push in flight while a pause toggle lands can reach the store the toggle left and merge out of order (the TODO in
  `DataSourceRuntimeHost::setObjectStoreTarget`).
- Rows a plugin pushes during its own `stop()` are never announced when a stream that is not paused ends. Fixed by
  #1803.
- No test covers marker rules at a resume, or one resume merging a running and an ended stream.
- `DataEngine::flushTo` could return the datasets it merged into, replacing the scan the resume runs before the flush.
- PRs run no sanitizer, so Stage 1 dispatched `sanitizers.yml` by hand for each head. The nightly baseline on `main`:
  ASan red only on `AppAcceptsGeometryOffXcb` (a leak), MSan red at configure (zstd), TSan green. The proposal to run
  ASan and TSan on PRs was not made.

## Stage 2 record

#1791 was squash-merged with every check green. It added:

- **Runtime audits behind `PJ_AUDIT=1`.** Every test main that can build a window sets the flag
  (`cmake/test_mains/pj_test_audit.h`), and so does `pjqa.py`; a report on the `pj.audit` category fails the test or
  the QA script. Each owner checks its own invariant: `StreamingSourceManager::pauseBufferViolations` (every paused
  topic holding rows has a twin in the main store), `CatalogModel::consistencyViolations` (every listed dataset is in
  the datastore, under the same label), and `MainWindow::historyRestoreDifferences` (an undo or redo restores its
  history state, checked before `hydrateCurrentUndoState` overwrites the tip). `MainWindow::auditInvariants` runs the
  first two at teardown, after "Remove all", at a stream's end, at pause and resume, and before every MCP reply.
- **`OperationDriverTest`.** Seeded sequences against a shown, offscreen `MainWindow`: agent operations through the MCP
  tools on loopback, user operations through the window. Its oracles: the audits after each step; the catalog equals a
  scratch catalog built over the same stores; the newest undo step is the live workspace; an undo or redo applies, or
  the app gives its reason; save, load, save and a restart give the same layout; "Remove all" leaves what a restart
  leaves (`restart_check.h`). CI runs twelve seeds of 40 steps.

The undo audit allows what a restore changes by design; `pj_app` ARCHITECTURE "Tests" lists each allowance. They have
no unit test each, so an allowance that is too wide is caught only by the negative controls.

| Negative control (product part reverted) | Result |
| --- | --- |
| #1723, a Custom Topics transform delete is an undo step | caught: 6 of 12 seeds at 150 steps |
| #1620, Lines and Dots survives undo | caught: 3 of 12 seeds at 40 steps |
| #1724, curves that bind late keep their order | not caught: the mock files load in one event-loop turn, so curves never bind late |

The controls ran before the review changes and were not re-run after them.

The audits also caught two existing tests that changed state behind the app's back
(`ChosenDatasetsRemovedMeanwhile*`, `UndoAndRedoCountAScenePanelOncePerSession`); both now go through the production
paths. The driver found defects 20, 21 and 22, and reaches 19; each is tagged in the generator, listed in the owning
module's "Known gaps", and its tag goes with its fix. A Source Timeline scroll one pixel off after a layout load is
left out of the fixpoint checks and listed in `pj_app` "Known gaps".

### Not done in Stage 2

- Operations: reload, duplicate a tab, a layout loaded before its stream. Oracles: path, leg, cadence and pause
  invariance, and derived series equal a from-scratch computation (Stages 4 and 5 take them).
- Data enters through mock file and stream plugins, not a production-path test producer of its own.
- No shrinking: a failure prints its seed and step, and `PJ_DRIVER_SEED` with `PJ_DRIVER_STEPS` replays it.
- Auditors not written: data stamps ahead of announcements, nested event loops on desktop, the log allow-list.
- No nightly long run. 150 steps found defects 20 and 22 that 40 did not.
- Teardown (SIGTERM) and browser instances of `pjqa.py` are not audited.
- Review findings not applied: a false audit when a merge consumes several paused streams that hold object entries
  (improbable, test-only); one MCP test client shared with `mcp_server_test`; a mock toolbox plugin in place of the
  driver's direct transform calls.

## What to change in the architecture

These moves follow the oracles, not the other way round. Start with the two that remove whole classes of bug without a
large refactor, and put an oracle in front of every other move. All three skeptics gave the same verdict on the larger
refactors: oracle first, then refactor. The plan review added: order the larger moves by what the operation driver
finds, not by this list.

### 1. Owners keep their own invariants

Replace "whoever removes a dataset must also clean X" with owners that reconcile against the current state.

- `StreamingSourceManager` enforces "the paused stores hold nothing the primary lacks" itself: it drops orphan datasets
  before each resume flush and before mirroring a new session.
- The resume catch-up runs over every dataset present in the paused stores, not over live sessions.
- A failed `flushTo` is reported to the user, not logged.
- `ObjectStore::clear()` keeps its id counter, so object topic ids are never reused. The skeptic rated this low risk:
  one line, three tests to rewrite, and by-name re-resolution for the robot layer in the same change.
- `parser_bindings_` gets a lock.

None needs a new owner. Stage 1 fixed defects 1, 3 and 16 at their sites: the bindings lock, a resume catch-up over
every dataset with paused rows that the main store lists, and removal and merge dropping paused rows. Still to do: the
paused stores reconciling against the primary themselves, the reported flush failure and the id counter. With them, a
paused topic with no destination (defects 1 and 19) would cost its own rows instead of every later resume (reasoning,
not tested), and the header comment that states the obligation in prose can go.

### 2. Level-triggered freshness, where it is safe

Let consumers reconcile against current state on their own tick, so a missing announcement costs one tick of latency.
That holds only where nothing is lost while waiting.

- **GUI projections, now.** Trackers, the curve adapter's generation check, zoom limits and side-panel pages never
  consume rows, so pulling has no retention hazard. The plot tracker alone took six fixes (**Reported**). Start with
  `PlotWidget`'s stale-tracker flag, and give a frame-rate number at streaming rate.
- **Data, only for producers that never trim.** On a live stream the tick advances stateful filters before it trims, so
  each node consumes every row before eviction. A pull on the node's own tick could let rows be evicted unseen; the
  engine can detect that gap but not recover the rows (**Verified** by the plan review). File loads, toolboxes and
  headless sessions never trim, so pull is safe there. Streams keep the push-before-trim step.
- Today a view is correct only if every producer announces the right topic ids at the right moment. Defects 2, 3, 4, 7,
  8, 9 and 17 are all a missing announcement or a missing advance.
- The proposal for data: stamp a per-topic commit sequence in the stores. Consumers of non-trimming producers compare it
  on their own tick. Announcements stay as wake-up hints.
- Two precedents exist: the plot adapter pulls `seriesGeneration()`, and `SessionManager` already computes a per-topic
  marker input stamp.
- A back-test judge proposed the same for #1601 without prompting, because chunk ids come from one process-wide counter
  and are compared across topics.
- Measure first: advancing user filters on the GUI thread during bulk file flushes. The skeptic flagged that cost as
  unmeasured, and it matters more in the browser.
- First step: use the pull check as an oracle. A runtime auditor compares each topic's stamp with the stamp at its last
  announcement, and each node's consumed position with its input, and asserts when a mismatch persists while no ingest
  is active.

### 3. Publication: grow one shared step from sequences that prove identical

The skeptic rejected a single `publishCommitted(dataset, phase)` call as specified, for the reasons below.

- Rows are committed on worker threads and publication is GUI-only, so it stays a queued call each producer must
  remember.
- A grep on method names cannot catch the real bug class, a flush with no publish at all.
- Pause is producer state the runtime does not own, and resume is ordered across datasets.
- The order differs by phase: advance before trim, markers after trim, and file phases never trim.
- `notifyIngest` is also the generic "rows changed" announcement of nine runtime sites that are not producer commits.
- Toolbox notifications carry no topic list, and TF has four publication variants.

First step: extract the post-commit order of `commitChunks` (advance, markers, announce) into a GUI-thread helper that
takes a topic list. Use it in `commitChunks` and at the end of a non-replacing file load. That closes the end-of-load
half of defect 2 at one site. Risk is high as one change and medium to low one producer at a time.

### 4. Removal: one owner, behind a no-residue oracle

The target is one owner in `pj_runtime` that runs the order once and announces "about to be removed" and "removed".

- "Remove all" is not N single removals: ids restart, session-bound generators go, and the catalog emits one
  `cleared()`.
- Writers must stop in an earlier phase than readers drop.
- The subscriber order is part of the memory-safety contract, so the order of `connect` calls cannot carry it.
- The subscribers are `pj_app` objects today, and 26 test calls use `SessionManager::removeDataset` directly.
- The two "Remove all" copies are one function now, `MainWindow::removeAllDatasets`, and nothing tied to data survives
  it (see [Decided](#decided)).
- No removal path stops a load or ingest still running into the erased dataset. Under restart semantics, "Remove all"
  must stop file loads and toolbox imports in flight too, as it already stops streams.

Stage 1 took the first step: the failing tests, `restart_check.h` as the no-residue check, and one wipe function. Next:
stop loads in flight at the wipe, then grow the owner. Risk is high as one change and medium when staged.

### 5. Move protocol ownership from `MainWindow` to `AppSession`

The shell should wire views; the session should own what happens to data.

- Candidates: `TransformService`, the paused stores, the publication helper, the removal owner, a layout restore
  session.
- Order them by what the operation driver and the conformance suites fail on, not by fix rate. Fix rates are flat across
  modules; what singles out `pj_app` is that most cross-module fixes touch it.
- Each extraction starts with a characterisation test and replaces one copy at a time.
- Guard the direction with ratchets on structure, not lines: the number of hand-written family walkers, the entries on
  the copy list, member flags that track a lifecycle. A line count is easy to game by moving code to another file. Allow
  a reviewed bump with a stated reason.
- Add a target-graph allow-list test. It fails today on the `Qt6::Widgets` edge of `pj_runtime`.

### 6. Explicit state machines

Give each lifecycle one enum, one transition function and one table test.

- Loader: idle, config dialog, loading, cancelling (keep or discard), finishing.
- Stream session: starting, live, paused, ending.
- Layout restore: one session object per load in place of about ten members, with one exit that emits
  `layoutRestoreSettled`.
- Marketplace: move the install queue into `ExtensionManager`, so no entry point can race the single-install guard. The
  marketplace has the highest fix rate in the tree, so this move may deserve to come early.

### 7. Widget families: one registry, required lifecycle hooks

One table of kinds should drive the dock factory, the demand registration and a conformance test.

- Keep one registry of live `IDataWidget` instances, docks and embedded views, so the shell iterates one list.
- Add the hooks the conformance test shows are missing: discard a dataset or topic, announce a workspace change, finish
  a restore.
- A mandatory hook is not enough. In #235 the hook was already pure virtual and one factory seeded on creation, but the
  seed ran before `xmlLoadState`. For the playhead, replay the current value after every load or binding change.

### 8. The parser bridge

**Reported**, so run the skeptic first. The direction is one host function for decoding, the wire path where throughput
allows, and layout sentinels for `ObjectRecord` and each builtin struct on all three standard libraries.

### 9. Plugin ownership scope

One owner should guarantee that everything a plugin created dies before its library unloads. Today that rests on member
declaration order at each owner. **Reported** as a seam, and no skeptic has assessed the change.

### What the back-test says about these moves

Five of the 21 sampled fixes would have been prevented by a move in this list, so expect these changes to remove a
minority of future bugs.

- Two by the publication step or its pull variant, rated "unlikely" afterwards.
- One by the install-queue state machine, rated "unlikely".
- One by plugin ownership scope and one by the single decode path, both rated "impossible".
- The removal owner, the restore session and required widget hooks prevented none in this sample. Neither did typed ids
  everywhere, undo taken by one observer, or one asynchronous dialog model.
- The sample is small, and 21 further fixes were never judged. The defects found by reading the removal and pause seams
  are not in the sample at all.

### Considered and not recommended

- Replacing the pause mirror with a frozen read watermark on one store. The skeptic rated it high risk: it moves one
  invariant from about five writer-side classes to every reader in six modules and the plugin read ABI, and retention
  would need holes.
- Unifying the three derived engines now. Add the cross-engine tests first and see what they find.
- A `MainWindow` rewrite. Extraction by fix history gets the benefit without the freeze.

## Complementary test layers

The existing layers share the same holes, so a new layer is worth adding only if its holes are elsewhere. The plan
review's three independent angles converged on one layer as the core: a seeded operation driver with oracles that need
no expected value. The others support it or cover what it cannot see.

### The holes the current layers share

- **Tests feed data through a door production does not use.** `SessionManager::commitChunks` has one production caller,
  the `--test-data` path. About sixty test files outside the datastore call it. They exercise a publication sequence no
  real producer runs. **Checked.**
- **Test peers call private slots.** A test that enters below the entry point skips the wiring, which is where the bugs
  are.
- **Test mirrors re-implement protocols.** A helper that removes a dataset in its own order tests the helper.
- **Tests check one feature at a time.** Nothing exercises a feature against every concern it must handle: undo, layout,
  reload, remove, the browser.
- **Plugins and hosts are mocked.** Real parsers, real files and real plugin timing arrive only in manual use.
- **Every build is a Release build.** No build enables Qt or SDK assertions, so stated invariants are never executed. QA
  sessions run Release builds too. **Checked.**
- **Sanitizers run nightly only.** ASan, TSan and MSan run when `main` has moved, so a race reaches `main` before any
  instrumented run. **Checked.**
- **Rendering is mostly off.** GUI tests disable the GPU plot canvas and replay scripts run offscreen. **Reported.**
- **The QA agent samples.** Two passes found 22 and 16 issues with 7 in common. Capture–recapture puts the findable pool
  at least near 50, with 31 found; the passes used the same skill and charters, so the true pool is larger. A sampler
  finds bugs; it cannot say that none remain, so it cannot gate.

### 1. A seeded operation driver with equivalence oracles

Run random, seeded sequences of operations against an offscreen app and check relations that need no expected value. A
failure shrinks to a minimal sequence and prints its seed.

- **Operations.** Name them after the MCP data tools, which already have stable schemas: open, reload, unload, remove
  all, start and stop a mock stream, pause and resume, add a filter or script series, add a curve, duplicate a tab,
  undo, redo, save layout, load layout. The same vocabulary then drives the in-process tests and the MCP walker.
- **Data enters through a production-path test producer**, not `commitChunks`.
- **Undo identity.** Undo then redo restores the captured workspace, and each edit adds exactly one undo step.
  `CapturedWorkspace` already compares with `==`.
- **Fixpoint.** Save, load, save gives the same layout bytes.
- **Fresh twin.** The catalog equals a full rebuild, and incrementally derived series equal a from-scratch computation.
  `CatalogModelIncrementalRebuild` in `catalog_model_test.cpp` already does the first and is the model to copy.
- **No residue.** Add then remove leaves every store, catalog, cache and widget as it was.
- **Remove all equals a fresh start.** After any sequence, "Remove all" gives the same capture as a freshly started app
  that only rebuilt the same windows. This is the decided behaviour, stated as an oracle.
- **Entry-point equivalence.** The same operation through two entry points (menu and MCP, trash and menu "Remove all",
  Custom Topics and the toolbox) gives the same capture.
- **Leg equivalence.** Every way to restore a layout (startup argument, menu, MCP, drop, a layout loaded before its
  stream) ends in the same state.
- **Path equivalence.** The same rows through file load, stream, toolbox and headless session give the same stored data,
  filter output and markers.
- **Pause invariance.** A sequence with pause and resume inserted gives the same final state as without them. Pause and
  resume are two more operations, not a separate harness.
- **Cadence and relocation invariance.** Chunk size and commit timing do not change what is stored
  (`ChunkGrowthProperty.CommitCadenceDoesNotChangeWhatIsStored` does this today); save, move the folder, load.
- **Negative controls.** Revert the product part of three past fixes (#1723, #1620, #1724) and check that the driver
  fails on each.

Compare a normalised projection: sorted rows per topic and column, time and payload per object topic, id and name sets.
Storage layout differs legitimately. Start with about a dozen seeds per test run and a longer nightly run.

### 2. Conformance suites at the seams

This is the answer to the "submodule testing" question: test each seam once, typed over every participant, not each
module again. The back-test credits producer conformance with three blind catches and family conformance with two.

- **Producers.** One typed test over stream tick, poll-error exit, pause and resume, file progress, file completion,
  fan-out completion, reload, toolbox write API, parser ingest and release, headless session, merge and processor edit.
  Pre-install a filter, a marker rule and a spy on `samplesIngested`. Assert that filter rows equal input rows, that
  every stored row is covered by an announcement issued after it became readable, and that the marker stamp is current.
  By reading, this fails today for at least five producers.
- **Widget families.** One suite run against plot, 2D scene, 3D scene, log and custom widget: remove a dataset under it,
  reload, restore, playhead after restore, a second dataset with the same name, and `xmlLoadState(xmlSaveState())` on a
  live dock changes nothing.
- **Removal entry points.** The no-residue check over the seven entry points listed under the removal seam.
- **Transport twins.** One MCP client-lifecycle suite run over both the socket and the relay.
- **SDK contract probe.** A plugin that exercises every host surface and reports what it observed, run against each host
  build.

### 3. Runtime auditors

An auditor is an invariant checked inside the running app, so every existing test and every QA run becomes a test of it.

- Compile them into every build behind a runtime flag: `--debug-mode`, which already exists, or an environment variable.
  Turn the flag on in every test run, at each GUI test's teardown, after each MCP reply, and in the `qa-session` skill.
  An auditor gated on assertions would never run, because every build and every QA session is Release.
- Paused stores hold no dataset the primary lacks, checked after each wipe and each stream end.
- The undo tip equals a live capture of the workspace. Today `hydrateCurrentUndoState` overwrites the baseline after
  every undo and hides a mismatch.
- The catalog matches the stores; labels are unique.
- No topic's data stamp is ahead of its last announcement while ingest is idle, and no derived node's consumed position
  is behind its input.
- No nested event loop on desktop where the browser build cannot have one.
- A log allow-list: any warning not on the list fails the test.

### 4. An obligations table for cross-cutting concerns

One table lists the concerns every feature must handle: layout legs, undo, reload, remove one and remove all, merge, the
browser build, theme, clock time, the MCP surface. When a diff adds a widget kind, an edit path or a data path, each
concern it touches is answered by a named test or a stated reason.

- Machine-check what can be: every widget kind and edit path registers its undo, layout and browser handling in a table,
  in the spirit of the existing feature-catalog test.
- The rest lives in the `ship-check` skill's obligations table (see the reviewer section).
- A playhead and time-origin decision table the maintainer owns, read by a table-driven test. A changed row is a policy
  change and needs the maintainer.

### 5. Repeatable QA through the MCP data tools

- A seeded walker (`pjqa.py walk`) picks random legal operations through the MCP data tools, with the auditors on, and
  writes a `.pjqa` replay when one fires. Keep a walk through the UI tools only for UI wiring.
- Record every QA-agent session as a `.pjqa` script, so a finding replays without the agent.
- Then a differential: the same script on the desktop and the browser build, compared on the capture.

This answers the concern that the QA agent is not repeatable. It finds crashes, auditor violations and divergences, not
wrong pixels.

### 6. Real plugins, real data and a small golden corpus

- A corpus lane: for each file and layout pair, load, restore, exit, and compare the diagnostics dump with a stored one.
  The app already has the flags for this.
- About five scenarios compared on a normalised capture: layout bytes, catalog, curve hashes, playhead, undo depth. A
  `--bless` step updates them, and the PR body explains every blessed difference. This covers "unintended effect
  elsewhere" without the problems of pixel goldens.
- Fuzz targets for the parsers and the layout reader. None exists today, and the pinned Clang already serves the
  sanitizer lanes.
- Fault injection at the plugin boundary: a source that fails mid-load, a parser that throws, a stream that ends during
  pause.
- One lane with the GPU canvas on. The back-test has one fix only this would have caught.
- A packaged-artifact lane: install and launch each package, with a non-C locale and a non-ASCII path. #1490 was a
  locale bug.
- A released-plugin lane: the host at head with the latest released plugins, and plugins at head with released hosts.

### 7. Gates on the process

- **Fail-on-base.** On a fix PR, run the new test against the base commit and require it to fail. `ship-check` asks for
  it by hand today; a script in CI should run it on every fix PR. In the back-test, 12 of 21 fix tests fail without the
  fix; 5 pass through a non-production path and 4
  fixes had no test.
- **Red-first fix workflow.** A fixing agent writes the failing test first, then enumerates the neighbouring cases from
  the obligations table. Fix-of-fix chains (#1647 then #1651, #1728 then #1752) show the first test pinned only the
  reported case.
- **Sanitizers on every PR.** ASan and TSan move from the nightly schedule to the PR path; their slowness was the only
  reason given for keeping them off it.
- **Mutation on the diff.** Mutate only changed lines, Qt-free modules first, and report survivors to the reviewer.
- **Skip budget.** The count of skipped or disabled tests may only go down.
- **Merge when green.** `main` has no required checks today.
- **A soak rule before a release tag.** Every feature merged since the last QA pass gets a full `qa-session` pass. #1728
  merged shortly before the 4.2.0 tag and shipped a crash that #1752 fixed.

### What these layers will not do

Together, the architecture moves and the generic layers cover 11 of the 21 back-tested fixes. Nine had no cover from
anything proposed here: UI style, product decisions and plain logic slips. Example tests and a human look at the screen
stay necessary for those. A per-PR set of before-and-after screenshots, judged by a reviewer agent that can see images,
is a cheap way to give that look.

## Reviewer agent

A long free-text checklist is unlikely to be the lever; what the reviewer can see, three questions, and an obligations
table answered with named tests matter more. With coding agents, review happens at the agent's finish line, so that is
where these belong: the `ship-check` skill. The evidence is thin, as noted below.

### What the experiment showed

- The design: take a past change that later needed a fix, and give a reviewer the change without the fix. One arm gets
  change-triggered review cards, the other gets none.
- Only two of nine pairs ran before the study stopped, and no blind judge scored them.
- In both pairs, both arms reported the defect that was later fixed (#587 then #678, and #408 then #528). Both arms had
  the whole tree to read.
- The back-test agrees: judges credited a reviewer checklist with no blind catch in 21 fixes, and five "maybe".
- Both arms found the bug in both pairs, a ceiling effect that cannot separate them. So the cards showed no measurable
  gain, and two cases cannot show they are useless either. The cards are in the appendix.

### Three questions that carry most of the value

1. **Which sibling paths do the same job, and do they need the same change?** Other producer, other store, other widget
   family, other derived engine, other dialog engine, desktop and browser. This targets the largest root-cause group in
   the back-test, 8 of 21.
2. **Does each new test fail without the change, and does it reach the code the way a user does?** Five of 21 fix tests
   passed through a path production does not take.
3. **Which comment in the diff states an assumption about another component, and what would make it executable?**
   "Whoever erases a dataset must too" is a failing test waiting to be written.

### Where it runs: `ship-check`

The skill's diff self-review gate now holds, beside its form checks:

- the sibling-path table: each protocol and where its copies live, to be opened one by one;
- the cross-cutting obligations: each concern the diff touches is answered by a named test or a one-line reason, and
  "Remove all" is held to the behaviour of a restart;
- tests that prove the change: production entry points, a fix's test failing on the base commit, and assumptions stated
  in comments made executable.

Still to do: a red-first fix skill that takes its neighbouring cases from the obligations table, and measuring the
effect with the 44-pair replay.

### What to give the reviewer

- The whole tree, not the diff alone. Both successful reviews found the bug by reading code the diff did not touch.
- The owning module's `CLAUDE.md` invariants and the target-graph rules.
- A copy list: for each protocol, where its copies live. A change to one copy then names its siblings without a search.
  Each consolidation shortens the list.
- The fail-on-base result and the mutation survivors for the diff, as facts and not as questions.

### What to take away from the reviewer

Anything a machine can decide should not use reviewer attention.

- Target-graph allow-list: a new dependency edge fails a test.
- Ratchets on structure: hand-written family walkers, copy-list entries, lifecycle flags. Not on lines, which an agent
  can move to another file.
- A small clang-tidy subset for lifetime and unchecked results, and `[[nodiscard]]` on `Status` returns.
- Lints for known slips: every tooltip key is bound; what a hover accepts, the drop accepts.
- `objectName` removals checked against stylesheets, tests and replay scripts.

### A pipeline worth trying

1. Deterministic gates run first and fail fast.
2. A risk tier from the paths touched: shell wiring, ingest, stores and ABI get the full review; docs and leaf widgets
   get a light one.
3. Two or three finders with different lenses: sibling paths, lifetime and threads, tests.
4. A skeptic tries to refute each finding before a human sees it. In this study the skeptics corrected details in every
   cluster they read.
5. The report ends with a "not examined" list, so silence is not read as approval.
6. Record the outcome: which findings were accepted, and which later fixes the review missed.

### How to know whether it works

The history holds 44 pairs of a change and the fix that followed. Replay the reviewer on the change, without the fix,
and count how often it names the defect. Do this before ranking review against the test layers: it is cheap with agents,
and the back-test's ranking rests on 21 fixes judged by agents who knew the proposals. Re-run after every change to the
prompt, the cards or the table. Seven of the nine sampled pairs are still unrun.

## What not to do

Each item below is a reasonable-sounding move that the evidence here argues against, at least for now.

- **More example tests per module.** Test code already matches product code in size, 233k lines against 238k. The
  escaped bugs sit between modules and on paths the tests do not enter.
- **A long static checklist for the reviewer.** No blind catch in 21 back-tested fixes, and no gain in the two
  experiment pairs. Attention spent on a list is not spent reading sibling code.
- **A `MainWindow` rewrite.** It freezes feature work and re-creates the copies in a new place. Extract one protocol at
  a time, behind an oracle, in the order the oracles' failures point to.
- **One operation registry shared by the UI, MCP, plugin services and headless sessions.** It would catch entry points
  that diverge, but it costs an estimated 15 to 25 agent-days, and a half-finished migration leaves two paths per
  operation. The driver's entry-point equivalence oracle catches the same bugs more cheaply. Reconsider for one
  operation family if that oracle keeps failing.
- **A workspace document as the single source of truth, with widgets reconciling to it.** An estimated 25 to 40
  agent-days and the highest risk of any option. Its cheap part, "restoring a dock's saved state onto itself changes
  nothing", is already an oracle in the family suite.
- **One graph in front of the three derived engines.** About 6 to 8 past fixes point at it. Write the cross-engine tests
  first.
- **Usage counters to decide which modes to drop.** Telemetry is opt-in and desktop-only, and it would take a release
  cycle to say anything.
- **Line-count ratchets.** An agent satisfies them by moving code to a sibling file. Ratchet structural counts instead.
- **`publishCommitted` as one change.** The skeptic listed about a dozen obstacles, among them thread affinity,
  phase-dependent order and GUI cost. Grow a helper from the one sequence that is already shared.
- **One removal owner as one change.** The same verdict: "Remove all" is not N removals, and the subscriber order is a
  memory-safety contract.
- **A single store with a frozen read watermark.** It moves the pause invariant from about five writer-side classes to
  every reader in six modules and the plugin read ABI.
- **QA agent passes as a merge gate.** It samples: two passes shared 7 of 31 findings. Use it to discover, then turn
  each finding into a replay script or a test.
- **Pixel goldens everywhere.** They break across four graphics backends and on font changes. Keep them to a few
  rendering contracts and prefer checks on the render key and the scene state.
- **Coverage targets.** The typical bug is a line that was never written in the second path. Coverage of existing lines
  cannot see it.
- **Full deterministic simulation.** It needs control of every thread, timer and plugin, which the plugin ABI does not
  give. Seeded sequences with a workerless ingest seam get most of the value.
- **An assertions lane.** It would have caught none of the 21 fixes, and auditors gated on assertions would never run
  where bugs are found, because every build and every QA session is Release. Put the auditors behind a runtime flag
  instead.
- **Parking known defects behind new infrastructure.** A defect that silently stops every resume should not wait for
  auditors or oracles. Fix it with its own failing test first.

## Regression ledger

A regression is a defect a merged PR introduced. Each row names the gate that should have caught it; the PR that fixes
the regression also fixes that gate, or says why no gate can.

| Caused by | Fixed by | Found by | Gate that should have caught it | Gate fixed |
| --- | --- | --- | --- | --- |
| #1786 | #1790 | #1786's review, after #1786 merged | Review before merge; a behaviour change ships with a test | Stage 4 |
| #1787 | #1794 | Full browser suite, run after merge | Run the full browser suite on shared lifecycle changes | Stage 4 |
| #1796 | #1805 | Lost review edits on a local run | None: a local tool; its guard landed in #1805 | #1805 |

### First review (Stage 4 exit, 2026-12-07)

- **Escaped regressions:** none in the eight PRs merged since #1805 (#1807 to #1815, of which #1809, #1811, #1813,
  #1814 and #1815 in Stage 4): 0 per merged PR, against 3 in the five PRs before the driver and fail-on-base existed.
  Too few PRs to call it a trend; the next review is at Stage 5's exit.
- **Stopped before merge in Stage 4,** by gate:
  - CI on macOS: a marker rule ran twice over the same rows (#1811).
  - Independent review: a nightly step whose budget the per-case timeout overrode, a seed whose replay depended on
    machine speed, a merge allowed during a reload and during a first load, a merge answered after a reload started
    (#1813); a refused merge that gave processors new ids, recipes dropped with only a log line, a hash-order tie-break
    (#1814); a test writing into a dead vector on failure, a finished fan-out entry reported loaded (#1815).
  - The operation driver's value oracle: a reload losing its Source Timeline bar, a stale bar after a shortened
    reload, transforms reordered by save-load-save, filters and transforms left on a merged-away dataset, a marker
    rule silent after its topic was dropped, a removal failing the load writing into it.
- **Process costs to fix:**
  - MSVC 14.4x rejects a raw string holding `\"` inside a gtest macro argument (C2017); it cost two CI rounds
    (#1808, #1811). A pre-commit check for it is cheap.
  - Stacking a PR on another costs an extra CI round when both touch the same lines, because a squash-merge of the
    lower one leaves the upper one unmergeable (#1814). Test the landing tree with an integration branch instead.
  - The macOS lane runs on PRs only for build and rendering paths; ingest and rule timing changes get a manual run
    before merge (#1815), since macOS timing found #1811's duplicate run.

### Second review (Stage 5 exit, 2026-12-07)

- **Escaped regressions:** none in the seven PRs merged since #1815 (#1817, #1819 to #1824): 0 per merged PR again,
  15 PRs in a row since the driver and fail-on-base. #1819's reviews found two TF bugs, both on main before it.
- **Stopped before merge in Stage 5,** by gate:
  - Fail-on-base: #1819's first TF tests called the new pause API, so they could not build on the base; the pause
    moved behind main's API. A test pushing identical transforms could not fail on the base (the buffer skips
    repeats).
  - Independent review: the saved-state suite passed vacuously for scenes, Log and Custom Widget (an unresolved
    restore saves back the same bytes; 10 of 17 mutations passed on bytes alone) and stripped the splitter sizes it
    was meant to check (#1822); a re-enabled tracker left an empty view's box shown, and hidden plots tripled the
    per-commit tracker cost during a load, 3.3 ms instead of 1.05 ms for 20 plots (#1824); two dead TSan suppressions
    (#1823).
  - The local sanitizer lane: TSan aborted 23 loading tests on one uninstrumented Qt hand-off (FileLoader), which hid
    every other report until #1823; after it, the pause seeds are clean under TSan and ASan+UBSan.
- **Flakes:** one browser snapshot (`scene2d.spec.js`, Foxglove JPEG recreation, 12% of pixels) failed on #1821's
  own run and passed on the rerun and in the train on the same tree. Retried once, not quarantined; a second
  occurrence gets its own investigation.
- **Process costs:**
  - The merge train landed five PRs in two CI rounds, each landing tree byte-checked against `main` after the merges.
    Stacking the second train on the first's tree, before the first merged, saved one more round.
  - `git cherry-pick` takes no `-q`: a scripted train built with it pushed an unchanged tree and five wasted runs.
    Check the commit count before dispatching.

## Suggested order of work

The order assumes a continuous stream of coding agents, coarse PRs, and CI time that is not the constraint. Each stage
has a checkable exit criterion. Fixes for confirmed defects come first and do not wait for infrastructure.

### Before Stage 2: settle the open PRs in the same seams

- #1770 (inputs joined across sample times) and #1766 (derived series restored when their input arrives) merged.
  #1771 (`pj.time_origin`) is open: land it or rebase onto it.
- Refresh the producer table against #1770's live step before the driver's oracles rely on it.

### Stage 1. One fix PR per confirmed defect

Done: see [Stage 1 record](#stage-1-record). Defects 1, 5 and 13 shipped as one PR, since all three changed the same
two "Remove all" copies. Not done: the proposal to run ASan and TSan on PRs, and a comparison of the whole state with a
fresh start; each "Remove all" test checks what a restart leaves through `restart_check.h` instead.

### Next batch of fixes

Done in #1795 (merged 2026-12-05):

- Defects 19 to 22, one commit each, each test first; each removed its driver tag and its "Known gaps" line. The
  driver keeps one tag, the Source Timeline scroll after a layout load.
- Defect 20, as the maintainer decided: removing an agent's series that an undo or redo state plots clears the history,
  as unloading a file does; a removal no state plots keeps it.
- One unit test per undo-audit allowance (`HistoryComparable.*`), the normaliser moved into `RuntimeAudit.cpp`.
- The review found five more defects in the change (filters of two files tied in the save order, agent on-demand
  series not counted, every agent removal clearing the history, the reset running before every widget pruned the
  series, a stale comment); all fixed in the PR, each with a test that failed first where one could.
- Not done: the source object write host's missing pause twin (defect 15) stays a "Known gap" in `pj_datastore`.

### Stage 2. The operation driver and runtime auditors

Done: see [Stage 2 record](#stage-2-record).

- One coarse PR: the production-path test producer, the seeded operation driver over an offscreen `MainWindow`, its
  first oracles (undo identity, save-load-save fixpoint, catalog equals rebuild, no residue, entry-point equivalence),
  and the auditors behind a runtime flag that is on in every test run and in `qa-session`.
- Reuse what Stage 1 built: `restart_check.h` is the no-residue check for the wipe, `remove_all.h` drives both "Remove
  all" routes, and `PresetTestPeer` (`preset_test_support.h`) reaches the session, the streams and the undo history of
  an offscreen `MainWindow`.
- A seed that loads a file and pauses a stream before its first row reaches defect 19: tag it, so it does not hide
  other failures.
- Negative controls: revert the product part of #1723, #1620 and #1724 and show the driver fails on each.
- **Exit:** the driver runs in CI with fixed seeds; each failure on `main` is either fixed or tagged with a new defect
  entry here, and the tag count may only go down.

### Stage 3. Put the process at the agents' finish line

- Documentation: a red-first fix skill (`fix-red-first`) that takes its neighbouring cases from `ship-check`'s
  obligations table; in #1796.
- Code: the fail-on-base script in CI (`scripts/ci/fail_on_base.sh`, a Linux CI step on every PR titled `fix…`); in
  #1796. Its first run, on #1795, matched the hand-run red results for all four defects.
- Code: the playhead and time-origin decision table, `pj_runtime/tests/playhead_policy_test.cpp`, in #1797: 12 rows
  pinning the behaviour the maintainer confirmed.
- The maintainer's decisions on the six rows the code contradicted itself on: a paused stream keeps a stream-only
  range; trashing curves pauses playback as removing a dataset does; a layout's saved offsets win over alignment; a
  seek from an agent or plugin while following a live stream is refused with an error; an import keeps the full range
  and only moves the playhead; undo and layout restore keep the playhead's display time (today's rule). The first five
  are fix PRs, each moving its rule from a `MainWindow` lambda into `AppSession` and adding its row to the table, as
  the time-origin shift will.
- **Exit:** the next five fix PRs show a fail-on-base result and an answered obligations table. **Done**: #1800,
  #1801, #1803, #1804, #1807 and #1808 each did.

### Stage 4. Stop regressions at the merge, and one ingest contract at every producer

Stage 3's gates prove that a fix's test fails without the fix. Nothing in them proves that a change breaks nothing
else, and that is the goal of this plan. Three defects in the two days to 2026-12-06 came from the work itself (see
[Regression ledger](#regression-ledger)); all three merged before the driver (#1791) and fail-on-base (#1796) existed.
Since then no escaped regression is known in the eight PRs merged after it (#1797 to #1807), and the gates stopped four before
their merge: the driver failed #1803 on a plotting bug it exposed (fixed by #1807), and reviews found a double rule
run in #1804, an integer narrowing in #1800 and three unpublished producer paths in #1808. Eight PRs in one day prove
nothing yet; the ledger is how to tell.

Process, first, in small PRs:

- **Regression ledger.** Every regression found on `main` gets a row: the PR that caused it, how it was found, and the
  gate that should have caught it. The PR that fixes the regression also fixes that gate, or the row says why no gate
  can. Metric: escaped regressions per merged PR, reviewed at each stage exit.
- **Review before merge.** A PR merges only after its reviewer's findings are decided. #1790 fixed findings that
  arrived after #1786 had merged.
- **A behaviour change ships with a test.** The review table lists each behaviour the diff changes; one with neither a
  test nor a stated reason that nothing can observe it blocks the merge. #1790's timeline change had neither.
- **Run the suites a change can break.** A change to a shared lifecycle (ingest, removal, pause, layout, undo) runs the
  full browser suite, not only `@smoke`, triggered by path in CI. #1787 ran only `@smoke` and broke the streaming spec
  (#1794).
- **fail-on-base credits a behavioural failure only.** A base that does not build, a case that did not run and a
  timeout each fail the gate. A fix that changes an API writes its test against the base API first. A runner
  registered as one ctest test (`FileLoaderTest`) registers its cases one by one, so the gate can run them.
- **Review scaled to risk.** One correctness reviewer by default; a second only for concurrency, lifetime or a new
  mechanism.

Producer conformance, the regression net for the publication cluster (#1786, #1804, #1808; earlier #828, #1520,
#1722, #1775):

- One typed test over the real producer adapters, entered as production enters them: stream tick, stream end (stop
  and poll error), pause and resume, file progress and finish, fan-out entry, reload (committed and rolled back),
  toolbox parser import (release and panel close), toolbox write API, headless provider, merge.
- Pre-install a filter, a marker rule and a spy on `samplesIngested`. Assert values, not counts: the filter output
  equals the filter applied afresh to the stored input; the markers equal a fresh run of the rule; every stored row is
  announced after it became readable and before the producer's terminal (`ingestEnded`, `fileLoaded`, the stream's
  end); no rule runs twice over the same rows.
- A failing row carries its defect number (9 for merge, 17 for the toolbox write API) and the count only goes down.
- From the failures, write the contract in `pj_runtime` ARCHITECTURE: a producer's rows are published before its
  terminal, by `publishDatasetRows` or the stream tick, and a callback for a removed dataset or a stale token publishes
  nothing. Then fix the failing rows one mechanism at a time, including "Remove all" stopping loads and imports in
  flight (defect 18) and the second announcement at a single-file load's end (#1808's review).

Driver:

- Add reload, merge and a growing file load to the operations. Record refused operations: a seed whose operations are
  mostly refused tests nothing.
- A value oracle: at each check, every filter and marker output equals a fresh computation over its current input.
- A nightly job rotates seeds and runs longer sequences; a failing seed becomes a fixed seed in the PR that fixes it.

**Exit:** the ledger exists and has had its first review; fail-on-base refuses a red that is only a build failure;
producer conformance and the value oracle run in CI, every row green or tagged; every regression found during the
stage has its gate fixed.

**Done** (2026-12-07):

- Done: the process gates (`ship-check`, #1809); producer conformance with four fixes (#1811: nothing published for a
  removed dataset, a toolbox's rows outside a progress tick, a merge replaying the anchor's filters, marker input
  stamps kept with no rule installed); the driver's reload, failing reload, growing load and merge, the value oracle,
  refusal counts and the nightly ASan seeds (#1813), with three fixes (a reloading dataset's Source Timeline bar, the
  bar following a load or reload end, a merge refused while a selected dataset is still written).
- #1814: save, load, save keeps the layout, and a merge moves its sources' filters and transforms (driver seed 2).
- #1815: a reload's marker rules re-run after the topics it dropped are retired (driver seeds 4 and 6); removing a
  dataset cancels the load writing into it.
- The ledger's first review is under [Regression ledger](#regression-ledger).
- Found, not fixed:
  - During an open load the catalog rebuild lags up to 1 s; a dataset-bound marker run in that window can miss a
    topic not listed yet (#1811's review; narrow).
  - A marker brake run can repeat its last run's input once when rows land between a tick and its staging
    (`pj_runtime` Known gaps; harmless).
- Gates in this stage stopped, before merge: duplicate rule runs on macOS (#1811), a nightly budget the per-case
  timeout overrode, a machine-dependent replay and two merge-during-load windows (#1813's reviews), and a refused
  merge that left processors with new ids (#1814's reviews), a finished fan-out entry reported loaded (#1815's review).
  No regression reached `main` since #1805.
  - A merge guard misses a first load whose plugin never starts progress, and a removal while a load waits at its
    config dialog is not latched (#1815's review); neither is reachable today.

### Stage 5. Pause, removal and saved state: owners keep their invariants

The other two clusters: the pause buffer (#1785, #1789, #1786, #1790, #1787, the id fix in #1795) and saved widget
state against live Qt geometry (identity and order in #1795, #1800, #1801, #1807).

- **Pause.** The paused stores reconcile against the primary themselves; a failed `flushTo` is reported to the user;
  object topic ids are never reused (defects 6 and 10). Decided 2026-12-07: the pause freezes TF too, so a paused 3D
  view reads the paused snapshot and the resume merges it (defect 11); stopping a paused stream drops its paused rows on
  every path, so `stop_stream`'s description says so and a killed stream job drops them too (defect 14).
  Status 2026-12-07: defects 6, 10, 11 and 14 fixed in #1819 (merged); defect 12 fixed in #1821 (merged).
  #1819's reviews left two bugs that were on main before it, traced since:
  - A merge rebuild loses a TF sample a running stream tapped just before it. The tap runs before the store commit
    (`DataSourceRuntimeHost`), so a sample tapped, then cleared by `ingestFrameTransformsForDataset`'s `clear()`, is
    not yet in the store its drain reads, and the tap does not retry. A routing-generation swap does not close it (the
    tap has finished); the rebuild would have to keep tapped state instead of clearing. Needs a running stream as the
    anchor of a merge (only the active stream is refused) and the race; a lost static transform stays lost.
    Decided 2026-12-07: a known gap, recorded in pj_scene3D ARCHITECTURE "Known gaps"; no redesign.
  - A merged-away running stream is invalidated before it stops, so its last taps recreate a TF buffer for its dead
    id. Ids are never reused since #1819, so nothing reads it: a small leak bounded by the cache window. Skipped
    (improbable, harmless); the fix is to stop consumed streams before invalidating their TF. Known gap, recorded in pj_scene3D
  ARCHITECTURE: a merge rebuilding a paused anchor loses the TF tapped since the pause (main loses it too).
  Process lesson: TF unit tests calling the new pause API cannot build on the base, so the fail-on-base gate would
  have refused the PR; the pause moved into `applyWriteTargetsForCurrentPauseState` and its tests drive
  `StreamingSourceManager` with main's API. A first version of that test pushed identical transforms, which the TF
  buffer skips as repeats, so it could not fail on the base: test data for a "nothing changed" assertion must change.
- **Pause in the driver, with an equivalence oracle.** Status 2026-12-07: #1820 (merged). The mock stream
  publishes only released rows (`budget_file`), `release_rows` releases them, and after every step each stream's
  dataset holds exactly the released rows; 12 seeds at 150 steps green, and dropping the resume's data flush turns seed
  2 red. Plan: The same sequence with and without a pause and resume gives the
  same stored rows and derived values. A test stream plugin emits rows when the test says so, so a seed fixes timing
  too: the seed-5 failure took about 14 runs to show.
- **Saved state.** Status 2026-12-07: `SavedStateFamiliesTest` in #1822 (merged): the restart round trip compares raw bytes
  and checks that every dock binds again (no pending bindings or unresolved restores, one curve per plot); 17 cases
  green over five families and four data shapes. Renaming the other topics in the restarted window turns all 17 red,
  bytes alone only 7. The 17 never-shown cases skip on one known gap, a window never shown saving its splitters'
  pre-layout sizes (70/30 comes back 50/50), which no path reaches today: a hidden tab of a shown window saves
  correctly. Plan: A widget-family suite over plot, 2D scene, 3D scene, log and custom widget: save, load into a fresh
  window and save again gives the same bytes; a dock never shown saves what it would after being shown; a degenerate
  view (no data, one sample, one value) saves and loads back. Layout leg equivalence joins the driver.
- **GUI projections.** Trackers and zoom limits, which never consume rows, reconcile on their own tick, with a
  frame-rate number at streaming rate.
  Status 2026-12-07: the plot tracker in #1824 (merged). `trackers_stale_` and its six setters are gone; `beforeCanvasReplot`
  compares a key of every tracker input (canvas maps, label format, per curve identity, content revision, pen,
  visibility, title). Two paths were still stale on main (a still view with new samples, a pen set on the Qwt curve).
  Cost: 5.7 µs per replot for the key; live-follow time per tick unchanged; hidden plots skip until shown, or a load
  with 20 hidden plots would cost 3.3 ms instead of 1.05 ms per commit.
  Status 2026-12-08: zoom limits in #1844 (merged). `PlotWidgetBase::reconcileZoomLimits()` compares a key of what the
  zoom-out extent reads (XY and keep-ratio modes, the canvas size when the extent fits it, per curve identity,
  visibility and data bounding rect) at every replot and in `maxZoomRect()`; the eleven direct
  `updateMaximumZoomArea()` calls and `restoring_curves_` are gone. Three paths were stale on main (hide or show a
  curve, keep-ratio turned on, an XY keep-ratio resize): five new cases fail on main. Cost: 0.17 to 0.33 µs per replot
  for the key with 8 curves; live-follow 572 to 586 µs per tick against 577 to 618 µs on main.
  Side-panel pages in #1843 (merged): the Scene2D, Scene3D and Custom Widget pages reconcile against the dock and the
  catalog once per event-loop turn and in `showEvent`; signals only wake them. Two handlers stay synchronous
  (`layerRemoved` releases the Settings widget, the dock's `destroyed` empties the page). Five new cases fail on
  main. The AddressSanitizer + UBSan run over the panel suites caught a bug the review missed: from the dock's
  `destroyed()` the page still held the half-destroyed dock while clearing its rows; fixed before merge, 47 of 47
  then clean.
- **Sanitizers stay local.** The pause seeds and every ingest or lifetime change run once under TSan and ASan before
  merge (`./build.sh --sanitize tsan`), recorded in the PR.
  Status 2026-12-07: the pause seeds under the GCC TSan lane (main + #1819 + #1820), with the driver, pause, preset,
  ingest, transform and Scene3D persistence suites: 45 of 45 green, 0 reports, after #1823. Before it, 23 tests
  aborted on one false positive: FileLoader's worker posts used plain `invokeMethod`, whose hand-off TSan cannot see;
  they now use `tsan::invokeQueued`. The same filter under the GCC ASan+UBSan lane: 45 of 45 green, 0 reports.
- **Exit:** the pause-equivalence seeds pass, with one local TSan run; the family suite runs in CI, every case green or
  tagged; defects 6 and 9 to 14 are fixed or struck; every regression found during the stage has its gate fixed.

### Stage 6. Decide on data-plane pull for non-trimming producers

- Measure the GUI-thread cost of advancing filters during a bulk file flush, on desktop and in the browser.
- Write the per-topic revision design for file loads, toolboxes and headless sessions, and run a skeptic on it.
- **Exit:** a go or no-go with a number behind it.
- **Result 2026-12-07, desktop (measured): no-go for pull on cost grounds.** A bench with a real `AppSession` wrote
  100 float64 topics at 1 kHz through a `DataWriter`, flushing every `kFileLoadFlushInterval` as `FileLoader` does,
  with N eager filters from the bundled catalogue and K threshold marker rules (i7-13700H, Release, main 6aa2e0198).
  - The push itself is negligible: announcing a flush and marking the rules costs 0.02 to 0.2 ms per flush. Pull
    would save at most that (reasoning: the filter work is the same whichever side drives it).
  - The filter advance is the cost: `advanceOnCommit` runs `scheduleAll` synchronously on the GUI thread, unsliced,
    about 1.76 µs per sample for moving_average (window 100; O(window) per sample in its Luau) and 0.23 µs for
    derivative. 100×1e5 rows: one flush stalls the GUI 0.45 s with 10 filters, 2.3 s with 50; filters take 64% to 89%
    of the GUI time of the load. The advance holds the engine lock, so the loader waits: 100×1e6 rows load in 5.5 s
    without filters, 54.6 s with 50. At 1 M scalars/s, 10 filters still stall 26 ms per flush.
  - Marker rules stall separately: the brake stages a full copy of each rule's growing series on the GUI thread; 5
    rules over 100×1e6 rows cost 4.2 s of a 9.3 s load (5.5 s without), 365 ms worst pass.
  - When it happens: only when filters or rules already exist on the dataset while it loads (added mid-load, or a
    layout restored before its data finishes loading). An in-place reload replays processors once at its end; that
    replay was not measured. Browser not measured.
  - Follow-up levers, all compatible with push: time-slice the flush advance as the create-time replay already is
    (`kMaterializationSliceBudget`), or move it off the GUI thread without holding the engine lock across
    `scheduleAll`; a ring buffer with a running sum for moving_average and its windowed siblings; incremental
    marker staging. Each needs a stream-safety check: a live stream must still advance every row before it trims.
- **Follow-up design 2026-12-07 (reviewed by a skeptic, not built): slice the flush advance.**
  - Shape: a service-side backlog of node ids. `publishDatasetRows` marks readers dirty, runs one
    `kMaterializationSliceBudget` slice inline in `topologicalOrder()`, and arms the existing materialization timer;
    the engine lock is taken per node step (`materializeStep`). `materializationPending` and the
    `awaitCompleteSeries` barrier cover backlog plus deferred nodes. Stream ticks, stream end, resume, previews and
    edits call `scheduleActive` over the nodes with an input in that dataset instead of `scheduleAll`, so streams
    keep push-before-trim. A refill clears its dataset's backlog and dirty flags (both paths replay at the end).
  - Skeptic findings the build must meet: step a MIMO node only when none of its producers is pending (a hold join
    over a lagging filter emits stale held values, then each upstream slice triggers a full replay: quadratic);
    every path that clears `dirty` clears the backlog entry; the deadline is read after the lock; Python nodes check
    the clock every row; the inline slice returns its outputs instead of announcing twice.
  - The contract change: today a filter is current when the load's terminal arrives (`ProducerConformanceTest`
    contract A, `ProgressivePublishTest`). Sliced, that holds only by timing. Needs a named "derived settled" state,
    contract A restated as terminal and settled, surfaced in the progress strip, `get_status`/`wait_for`, the layout
    settle behind `--exit-after-layout`, and the browser filter probe; tests wait on it through a calculate-call
    budget seam, never wall time.
  - What it does not buy: total compute is unchanged (about 49 s of GUI time for 50 filters over 100×1e6 rows runs
    after the load); only responsiveness and loader throughput improve. Faster filters attack the cost itself.
  - Not covered: reload end, merge and undo replay under one lock (`recomputeBatch`); out-of-order loads regress at
    every flush and replay undeadlined (coalesce resets while an ingest is active).
  - Effort, reasoning: about 3 to 5 days with tests; marker incremental staging about 2 more; a worker-thread advance
    rejected for now (engine state read unlocked, GUI-thread-only `FilterInstance`, Python GIL lane, barrier).

- **Built 2026-12-07.**
  - Windowed builtin filters cost O(1) per sample: #1827, merged. moving_average at window 1000 went from 12.5 to
    0.36 µs per sample, and outlier_removal from 0.36 to 0.21.
  - The sliced flush advance with a derived-settled state: #1829, merged. Its worst flush stall is 8.5 ms against 0.45 s to
    2.36 s before. Loads finish near their no-filter time (100×1e6 rows: 10.2 s against 54.6 s). The derived series
    settle 42.3 s later, the same total work.
  - Its reviews found eight defects, all fixed with tests: readers in other datasets left dirty, spurious
    announcements, a stream tick finishing a sliced create, and a reload dropping work it never replays.
  - CI caught two misses of the local gates, both from running named suites instead of every runner:
    - #1827 changed a bundled resource that a layout fixture embeds byte for byte;
    - #1829's new MCP parameter overran the tool-schema budget, checked in `pj_agent_tools_tests`.
  - Marker staging copies by chunk runs, decoded in bulk: #1830, merged. The old copy paid about 70 ns per sample in
    `SeriesCursor` overhead (perf).
    - 5 rules over a 100×1e6 load: worst stall 289-316 ms before, 56-61 ms after; GUI time 2.9 s before, 0.66 s
      after; the load 7.9 s before, 5.8 s after (5.5 s without rules).
    - Its review found that a string column read NaN where `forEach()` reads 0.0 (fixed test-first) and that the
      reference numbers were stale (re-measured).
  - Not done yet:
    - incremental staging of only the appended rows (via `seriesGeneration`);
    - the plot adapter's per-sample window copy: measured 42 ms per 1M-sample rebuild on the GUI thread, 10.6 ms
      through `forEachRun`; #1831 merged (f19b37a2d; reviewed, no defects; its test now covers a growing last chunk);
    - the browser measurement.

### Stage 7. Move protocols out of `MainWindow`

- One protocol at a time, in the order the driver and the suites point to: candidates are `TransformService`, the paused
  stores, the publication helper, the removal owner, a layout restore session, and the marketplace install queue.
- **Exit per extraction:** the driver and the suites are unchanged and green, and the structural ratchets have gone
  down.
- Status 2026-12-08: the maintainer approved the move (Open questions, Decided). The first extraction is #1832:
  `AppSession::enableTransforms()` owns the `TransformService`, and `mergeDatasets()` rebuilds TF before it emits
  `datasetsMerged`; `FileLoader` reads the service from the `SessionManager`. Reviewed: no functional defect, three
  comments fixed. Merged 2026-12-08 (0685ce30d). Full suite green; ASan+UBSan 134 of 134 over the driver, pause,
  preset, ingest, TF, AppSession, persistence, teardown and conformance suites; TSan 133 of 134.
  - The TSan report was on main: `QtDiagnosticBridge::sink()` posts from a loader worker with a plain
    `invokeMethod`, the hand-off class `tsan::invokeQueued` fixed in `FileLoader`; the bridge lived in
    `pj_marketplace`, which does not link `pj_runtime`. #1838 moved it.
  - Windows CI showed a test race on main: `LayoutImportBatchTest` pumped until `isFinished()` and counted the
    queued `finished()` after it. Fixed in the same PR (the tests wait for the signal).
  - Second extraction, #1833 merged 2026-12-08 (12e10a7d2): `publishDatasetRows` publishes the dataset's TF after
    the rows; the producer copies are gone. Conformance contract F (after each producer's terminal the TF buffer holds
    exactly the stored frames) failed on main for 4 cases: every in-place reload lost its canonical TF, a toolbox
    import whose panel closes lost its TF (with and without progress), and a reload shut down after a tick kept its
    attempt's frames. The publication skips TF while a refill is open, so a reload's transforms appear at its end.
    Not done: a toolbox writing only TF through the write surface and closing without a notify still loses it.
  - Third extraction, #1834 merged 2026-12-08 (853f2cbd5): `pj_runtime`'s `PauseBuffer` owns the paused stores and
    reconciles against the primary before each resume flush, at each stream start and on `datasetRemoved` /
    `objectTopicsEvicted`, so a remover no longer has to clean the buffer for correctness; a failed merge is a
    `pause-merge-failed` diagnostic. Fixed a bug on main: trashing a stream's object topic while paused made every
    later resume refuse the whole object merge. Two opus reviews (six fixes, then none). Defect 15 fixed in #1835
    (merged 2026-12-08, c96526a20): `pj.source_object_write.v1` registers in the primary and mirrors into the pause
    buffer under the same id. Its test found the worse half too: a topic registered live had no paused twin, so every
    push while paused failed ("unknown topic") and the paused object data was lost.
  - Fourth extraction, #1837 merged 2026-12-08 (9efe81424): `removeDatasetStorage` (`pj_runtime`'s `CatalogModel.h`)
    is the one storage erase of a single dataset (TF, object topics, catalog items, engine, in that order), used by
    `MainWindow::removeDatasetData`, 8 `FileLoader` cleanup sites and 5 `StreamingSourceManager` sites; the three
    hand-ordered copies are gone. `RemovalConformanceTest` failed on main for a stream start cancelled at its dialog:
    its TF frames stayed behind. The fan-out prologue's cleanup now also evicts object topics a plugin registered
    before its first row. One opus review: no defect; the operation moved from `SessionManager` to a free function so
    the session does not drive the catalog that observes it.
  - #1838 merged 2026-12-08 (841d3151d): `QtDiagnosticBridge` moves to `pj_runtime` and posts through `tsan::invokeQueued`, which removes
    the TSan report above and its suppression. The TSan lane then showed a gap in the helper itself: a post Qt
    discards undelivered (its receiver destroyed first) freed its captures with no visible hand-off; the functor now
    acquires before its destruction too. TSan: 0 reports over the conformance, removal, ingest and loader suites.
  - Fifth extraction, #1839 merged 2026-12-08 (1bc951bf7): `ExtensionManager` owns the install queue
    (`InstallQueue`: idle, running, finishing; one lane each for downloads, sideloads and uninstalls) and emits
    `installQueueSettled`. Fixed a bug on main: an install requested while the replace question of a sideload was open
    lost the sideload's extraction folder. Review fixes: a cancelled sideload no longer stalls the queue.
  - #1840 merged 2026-12-08 (e6286b48f) fixed three bugs on main: "Remove all" left loads running (desktop and
    browser), a toolbox's TF-only writes were lost when it closed without a notify, and a tap lease's release did not
    wait for a callback in progress. Not done: a tap counts calls per kind, not per lease; a startup-layout post can
    still land after a wipe.
  - Sixth extraction, #1841 merged 2026-12-08 (fa5a73323): a layout load's state is one
    `MainWindow::LayoutRestoreSession` (`Preparing`, `WaitingForData`, `Draining`, `Settled`) held while a
    progressive restore is in flight; `settle()` is the only emit of `layoutRestoreSettled`, and the 18 former emit
    sites go through it. Nine `MainWindow` members and the restore-waiter list are gone (`batch_workspace_checkpoint_`
    was dead on main). Fixed on nested loads only: a replaced restore settles false, and a drain superseded under its
    missing-curve question leaves the new restore alone (on main, Remove dropped the new load's curves and Cancel
    rolled it back). Three opus reviews; the second caught a regression of the first fix (a plain Cancel no longer
    settled), fixed test-first. Not done: a load begun under `restorePinnedToolboxes`' running-job question during an
    old load's commit sees the old commit replace the toolboxes, left panel and undo history until its own commit.
  - **Stage 7 is done**: all six candidates moved. Ratchets on `MainWindow`, before #1832 against after #1841: data members 143 to 135, `emit layoutRestoreSettled` sites in `MainWindow.cpp` 17 to 1, `MainWindow.cpp` 11525 to 11519 lines (the fix PRs of the stage added code there). The driver and the conformance suites were green at each merge; #1833, #1837 and #1840 only added cases to them (contract F, removal, TF-only toolbox writes). The AddressSanitizer run over the layout, history and MCP suites
    found a heap-buffer-overflow on main in `pj_datastore`'s multi-input transform (`runMimoIncremental` reading past
    a chunk when the inputs have different lengths), fixed in its own PR.
  - The overflow fix is #1845 (merged): the cause was on the write side, `DataWriter::appendScalar` storing a
    value at its own width instead of the series' declared type (an `int` in a float64 series left the column half
    its length). A value is now converted to the declared type: an integer series stores it exactly or null, a float
    series the nearest value it holds. `TopicChunkBuilder::set<T>` and `appendColumns` still trust the caller's type,
    checked only by a Debug assert; making them convert or refuse is open.
  - `fail_on_base.sh` read every `TEST_P` case as not run (ctest names one `<name>  # GetParam() = <v>` up to CMake
    3.31, `<name>/<v>` since, and the value can hold spaces), so a fix whose new tests are parameterised could not
    prove itself; fixed in #1843, which also keeps the CI scripts out of the files the run swaps to the base.
  - Already on main, seen by the review: a tap callback running while the lease is released is not waited for; a
    worker mid-callback at shutdown would reach a destroyed service. #1832 makes it rarer (the service now outlives
    every producer `MainWindow` owns).

### In parallel, at any time

- QA charters aimed at what the driver cannot see: real plugins and files, the GPU canvas, the browser, large data,
  shutdown, layouts from earlier releases.
- The 44-pair reviewer replay, before ranking review against tests.
- The MCP walker and the QA session recorder, then the desktop and browser differential.
- The small golden corpus, the nightly real-data corpus and the first fuzz targets.
- The target-graph allow-list test, the skip budget, merge-when-green and the soak rule before a release tag.

## Open questions

These are product and ownership decisions the code cannot answer; each one blocks or shapes a stage above.

### Decided

- **"Remove all Datasets" is a hard reset, like restarting the application.** The maintainer's answer. It asks first.
  After it, nothing tied to the removed data survives: paused rows, pending curve drops, a plot's hidden marker scopes,
  pending scene restores, Log panel topics, Custom Widget wires, a strip's waiting series, derived entries kept for
  later and the undo history; the Pause button is released. The tabs, docks and panels stay. Only "Remove all
  Datasets" and trash covering every curve run it; MCP has no such operation (`docs/agents/ui_tasks/layouts.md` says
  "UI only"). Loads in flight should stop too, which is not built yet.
- **Removing datasets one at a time stays an ordinary removal, the last one included.** "Remove" on rows and MCP
  `unload_file` keep the references that wait for sources not loaded, such as a layout's curves for a stream that has
  not started.
- **Streams get their own "clear and keep watching" action**, the softer removal PJ3 had for long streaming sessions,
  which keeps the fields (issues #31 and #104). Agreed, not built.
- **Mixing file loads and streaming in one session is unusual**, since their timestamps rarely line up. Fix the bugs
  it shows only with a change that is safe and has no side effects elsewhere.
- **Protocols move out of `MainWindow` to where they can be tested.** The maintainer's answer (2026-12-07):
  publication, removal, `TransformService` and the other protocols Stage 7 lists move into `AppSession` or
  `pj_runtime`, which matches the root placement rule that `pj_app` is a shell only.
- **Process changes to the agents' skills go straight to `main`**, under the repository's documentation exception. The
  `ship-check` additions landed that way.

### Decisions for the maintainer

1. **Is the pause mirror a requirement, or one way to meet it?** The assumed requirement is: while paused, views stay
   frozen and no data is lost. If that is all, the mirror can stay and only needs to keep its own invariant.
2. **Should filters and markers stay current during a file load, or only at its end?** The first costs GUI time during
   bulk flushes; the second leaves derived series stale while progress is shown.
3. **May `IDataWidget` grow required hooks?** Every family and every custom-widget plugin host then has to implement
   them. The alternative is a conformance test that tolerates the defaults.
4. **Which released hosts and layout versions must keep working?** This sets the size of the layout fixture set and the
   SDK contract-probe matrix.
5. **May ASan and TSan run on every PR?** CI time is not the constraint, and their slowness is the only reason the
   workflow gives for running them nightly.
6. **Is the raster canvas a supported path or a fallback?** If supported, it needs the same family conformance run as
   the GPU canvas.
7. **Which rows go in the playhead and time-origin decision table?** Answered 2026-12-05: see Stage 3. The rules
   move into `AppSession` so one table covers every row.

### What is still unverified

- Three of thirteen seam clusters were challenged by a skeptic: publication, removal, and the pause mirror with object
  ids. The other ten are **Reported** only.
- Twenty-one of 42 sampled fixes were judged in the back-test.
- Two of nine reviewer pairs ran, with no blind judge.
- No defect was executed. The study environment could not reach the Qt and Conan hosts, so nothing was built.
- The level-triggered proposal for data is untested reasoning, and the plan review showed it unsafe for trimming
  producers. Nothing has been measured.
- The plan review's own claims are labelled **Reported** unless a count or a location was re-checked.

## Appendix: review cards, the back-test sample and the alternatives

This appendix holds the artefacts the sections above refer to. The cards showed no measurable gain in the two pairs
that ran, so read them as a starting point to evaluate.

### Review cards

The first card applies to every change. The others apply when the diff touches the named area.

- **Any change.** Does each new test fail without the change, and reach the code by the path a user takes? Which sibling
  paths do the same job: other store, other widget family, other producer, other derived engine, other dialog engine or
  apply mode, desktop and browser? Do they need the same change, or does this change break an assumption they make?
- **Store access.** Is the lock held for the whole life of every pointer? Is there a nested store lock, or a store call
  inside a visitor? Is a whole-series read made only after the series is complete?
- **Dataset lifecycle.** How does this behave under reload, merge, removal, a display-offset change, a second dataset
  with the same name and a paused stream, in each family and each derived engine? Does removal go through the session
  manager? Is anything keyed by name, or holding a chunk pointer?
- **Widget contract.** Optional `IDataWidget` hooks default silently: which implementers need this change? Is a new kind
  wired into demand registration, every fan-out loop, layout kind tags and undo?
- **Saved state.** Does the previous release's layout still load, and the reverse? Does an absent attribute keep the old
  default? Are dataset references in the layout vocabulary? Is a fixture added?
- **Shell wiring.** Can a queued call or single-shot outlive its receiver? Are destruction and restore order intact?
  Could the logic live in a controller with its own test?
- **Ingest.** Is the same change needed on the file, stream, toolbox and headless paths? Is the handle and host
  declaration order right? Is there exactly one terminal "load finished" on failure and on cancel? Is a new host slot
  guarded?
- **Derived engines.** Does the newest completed result win? Is nothing computed without demand? Does a missing input
  clear the display? Do workers touch only staged copies, with no script under a store lock?
- **Script and object types.** Is the operation in both binders and the operations catalog? Is every switch on object
  type updated?
- **Browser.** Is this reachable in the browser build? Is there an asynchronous variant in place of a nested event loop?
- **Rendering.** Are shader packs re-baked? Does the render key cover every state that changes pixels? Is the raster
  fallback equivalent?
- **Plugin hosts.** Are rows addressed by role and never by index? Is the same change in both dialog engines? Is there
  no deferred delete of plugin-created objects? Does store mutation go through the single writer?
- **Cross-repo contracts.** Did a builtin struct member change? Is a new host surface classified in the feature floors?
  Do released plugins still load?
- **Threads.** Which thread owns each object? What is joined before destruction? What is the lock order against engine,
  store and catalog?
- **Build graph and names.** Is a new dependency edge allowed by the placement rules? Is a removed `objectName` used by
  a stylesheet, a test or a replay script? Is a licence notice or feature-catalog entry needed?

### Back-test sample

Twenty-one fixes, each judged against the proposals in this document. "Prevented" names an architecture move that makes
the bug unlikely or impossible. "Caught" names a generic test layer that would have failed without knowing the bug.
"Example test only" means nothing proposed here helps.

**Prevented by an architecture move**

- \#1775 toolbox TF publication: a single publication step or its pull variant, rated unlikely afterwards. Also caught
  by producer conformance.
- \#1691 time-offset origin memo: a single publication step or its pull variant, rated unlikely afterwards.
- \#534 marketplace "Install local" queue: an explicit state machine for the install queue, rated unlikely afterwards.
- \#1727 plugin registry lifetime: one owner for everything a plugin creates, rated impossible afterwards.
- \#175 parser bindings per use: one decode path, rated impossible afterwards. Also caught by family and producer
  conformance.

**Caught by a generic layer**

- \#1601 MIMO late chunk: equivalence oracle.
- \#1644 explicit files against layout datasets: equivalence oracle.
- \#166 reload wiring: producer conformance, also equivalence and random walk.
- \#183 asynchronous mesh repaint: family conformance.
- \#235 playhead in restored docks: a rendering lane.
- \#1490 CSV export locale: a real-data corpus.

**Example test only, or nothing**

- \#1524 MCP relay session.
- \#761 moved layout folder.
- \#482 dialog outline.
- \#512 scope of load diagnostics.
- \#546 service registration failures.
- \#1576 preferences reset button.
- \#511 restored version report.
- \#1630 `ui_click` in a popup: random walk only with foreknowledge.
- \#346 MIMO column bounds: a reviewer "maybe".
- \#829 playback controls: nothing.

### Additions the judges proposed

- A per-topic commit sequence stamped in the datastore's commit function.
- Transport-twin conformance for the MCP socket and relay.
- Relocation invariance: save, move the folder, load.
- One TF feed with a per-topic cursor in place of a global tap flag.
- A screenshot gallery on each PR for a human glance.
- Staged visibility for partially loaded data, a cache-audit build, and a leg table with a meta-test that every leg is
  listed.

### Alternatives the plan review considered

Three agents proposed approaches without reading this plan, from three angles: architecture, verification, and product
scope and process. A judge decided each against the code.

**Adopted or added**

- A seeded operation driver with metamorphic oracles over an offscreen app. Both the architecture and the verification
  angle named it their best single bet. It is now the first test layer.
- Runtime auditors behind a flag, in place of an assertions lane.
- GUI projections that reconcile on their own tick, starting with the plot tracker.
- A seeded walker through the MCP data tools, recording of QA sessions, and a desktop and browser differential.
- A small golden corpus compared on a normalised capture.
- An obligations table for cross-cutting concerns, in `ship-check`. The process angle named it its best single bet.
- A maintainer-owned decision table for playhead and time-origin policy.
- A red-first, neighbour-enumerating fix workflow.
- A soak rule before a release tag.

**Rejected for now**

- One operation registry for the UI, MCP, plugins and headless sessions.
- A workspace document as the single source of truth.
- One graph in front of the three derived engines.
- Usage counters to shrink the mode space.
- A nightly preview channel and crash upload: a deploy and a privacy cost, both the maintainer's call.

The reasons are under [What not to do](#what-not-to-do). The judge's bottom line: the plan stays the backbone, with the
operation driver as its core and the architecture moves ordered by what the driver finds.
