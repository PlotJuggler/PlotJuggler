<!-- SPDX-License-Identifier: MPL-2.0 -->
# Robustness plan: architecture, testing and review (open proposal)

## Hand-over

This file hands a study and its plan to whoever continues the work. Nothing in it is implemented.

- **Base.** PlotJuggler `7187feb5`, `plotjuggler_sdk` 1.2.0 (`7f827f4`), `pj-official-plugins` `11ff266`. Line numbers,
  counts and "today" refer to those commits.
- **What was done.** Reading only: the fix history, the test and CI inventory, the code at the seams, and a partial
  adversarial check. No product code was changed, built or run.
- **Where to start.** [Suggested order of work](#suggested-order-of-work). Stage 1 turns the five defects under [Rated
  reachable](#rated-reachable) into failing tests. It is the first step that needs a build, and it confirms or strikes
  each defect.
- **What to distrust.** Every claim carries a label, explained under [How to read this](#how-to-read-this). Only three
  of thirteen seams were challenged by a skeptic. Re-check a **Reported** claim against the code before acting on it.
- **What needs a decision.** [Open questions](#open-questions) lists them. Stages 1 to 4 need none.
- **Keeping this file honest.** When an item lands, move what became true into the owning module's `CLAUDE.md` or
  `docs/` and delete it here. When a defect is struck or fixed, remove its entry.

## Summary

PJ4's module layering is sound; what is fragile is a set of protocols that no module owns. What must happen when rows
land, when a dataset goes away, when a stream pauses or when a layout is restored is re-enacted by hand, by each
producer and each entry point, mostly in `pj_app`. The typical escaped bug is one copy of a sequence missing a step its
sibling has.

Tests and reviews share that blind spot. Most tests feed data through a function no real producer calls, and no
automated run has assertions enabled. More of the same layers will add little.

Recommended moves, in priority order:

1. Turn the defects traced in this review into failing tests. Reading three seams side by side found 18 suspected
   defects, five of them rated reachable.
2. Run the existing suite with assertions enabled in one CI lane, as the place where runtime auditors live. Alone it
   would have caught none of the 21 back-tested fixes.
3. Add oracles that need no expected value: no residue after removal, pause then resume equals never paused, the same
   data through every producer gives the same result.
4. Make each owner keep its own invariant. The pause buffer should reconcile against the primary store instead of
   trusting every remover to clean it.
5. Make data freshness level-triggered: a per-topic write revision that consumers compare on their own tick, so a
   forgotten notification costs latency and not correctness.
6. Fold each duplicated sequence into one owner, behind those oracles, and move it from `MainWindow` to `AppSession`.
7. Keep the reviewer checklist to three questions and move everything else into machine checks.

Nothing was built or run for this study, and part of the verification was not completed. Every claim below carries a
label that says how far to trust it.

## How to read this

Each finding carries one of three labels, and none of them means "executed".

- **Verified**: a skeptic agent was told to refute the claim against the code and confirmed it. Its corrections are
  folded in.
- **Checked**: read directly in the code, at commit `7187feb5` of PlotJuggler and SDK 1.2.0, after the agents reported.
- **Reported**: a reading agent reported it and nobody challenged it. Treat it as a lead.

Suspected defects also carry the skeptic's reachability word: yes, probably, unlikely or unknown.

The work had six parts, and three of them were cut short:

| Part | What it did | Completed |
| --- | --- | --- |
| Fix history | Classified the 386 fix commits by root cause and by the cheapest layer that would have caught each | All |
| Safety-net inventory | Read the tests, CI, the QA harness and the documented invariants | All |
| Fragility reading | Four agents read the data plane, the shell, the plugin boundary and the widget families | All |
| Skeptic verification | One skeptic per seam, told to refute and to assess the proposed change | 3 of 13: publication, removal, pause mirror and ids |
| Back-test | Judged 42 sampled fixes strictly against the proposals in this file | 21 of 42 |
| Reviewer experiment | Replayed a reviewer on 9 known bug-introducing commits, with and without review cards | 2 of 9, no blind judge |

Nothing was built or run: the environment the study ran in could not reach `download.qt.io` or `center2.conan.io`. The
classifications in the history section are an agent's judgement, so read their numbers as approximate.

## What the fix history says

One commit in three is a fix, and unit tests are not what is missing.

- 386 of about 1,080 commits are fixes, and 338 of those repair a product defect.
- Test code is as large as product code: 233k against 238k lines of C++ (**Checked**).
- `MainWindow.cpp` takes 73 of its 255 commits as fixes, `FileLoader` 28 of 92, `StreamingSourceManager` 15 of 42. The
  controllers already extracted from the shell take almost none.
- 44 fixes repair a regression from an identifiable earlier commit. 18 of those cross a module or repository boundary.
  The leading mechanisms are an implicit contract (17) and a duplicated path (9).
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

One judge's note is worth quoting: in six of seven cases "the unsafe assumption was written in a comment at the site
when it was introduced. The knowledge existed; nothing made it executable."

## Where the architecture is fragile

The fragile parts are protocols that exist as several hand-kept copies; counting the copies gives a map of where the
next bug will be.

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
resume row covers only streams that are still running.

### Dataset removal

**Verified.** Removing a dataset is five hand-ordered sequences, plus merge as a sixth way for a dataset to disappear.

- The five are the "Remove all" lambda in the `MainWindow` constructor, the trash-all branch of
  `onCatalogTrashRequested`, `removeDatasetData`, `FileLoader::removeCreatedDataset` (three flags over eight call sites)
  and `StreamingSourceManager::discardDataset`.
- `SessionManager` and `AppSession` emit no removal signal. `MainWindow` calls each family by name.
- The copies differ. Only single removal drops the paused buffers and the Log panels' pending topics. The pending binder
  is flushed in one copy, cleared in another and untouched in the third.
- The order is a memory-safety contract kept in comments: TF, then objects, then the catalog, then the engine.
- Tests re-implement the sequence nine times in five files, in a different order. The trash-all branch has no test.
- History: #249 created the copies, #1625 moved one step into the shared function and still needed hand edits in three
  callers, #1520 patched one copy of three.

### Streaming pause and the meaning of ids

**Verified.** Pause is a second datastore that must mirror every id and every lifecycle event of the first.

- Pause re-points four write-host classes at a secondary `DataEngine` and `ObjectStore` whose dataset, topic and field
  ids must equal the primary's. Resume swaps back and flushes both.
- Each creation primitive needs a twin on the secondary. Two have none: a topic registered through
  `pj.source_object_write.v1`, and a rebind onto an existing object topic.
- The halves are not symmetric. `ObjectStore::flushTo` trims and `DataEngine::flushTo` does not. The tick and the resume
  run the same steps in different orders.
- The resume catch-up loops over live sessions only, so a stream that ended during the pause is flushed with no filter,
  marker, trim or announcement step.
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
- About 22 of the roughly 74 fix commits on `MainWindow.cpp` concern layout save and restore. No test compares two legs.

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

**Reported**, from fix rates. The stores, `pj_tf`, `CatalogModel`, the C-ABI plumbing, the marketplace core and the
scene base take few fixes for their size. The stores also have a documented lock discipline and ThreadSanitizer entry
points. None of them needs restructuring.

## Defects found while reading

Comparing the copies of three seams turned up 18 suspected defects; five are rated reachable. All come from traced code,
and none was executed, so the first step for each is the failing test.

### Rated reachable

1. **Paused rows survive "Remove all" and block every later resume.** Two skeptics traced it and a direct re-read
   confirmed it.
   - Steps: start a stream that can end by itself (PJ Bridge), press Pause, let rows arrive, the stream ends, choose
     "Remove all Datasets" or trash with everything selected, start a stream, pause, resume.
   - Effect: every resume merges nothing for the rest of the session, for every stream. Only a log warning says so.
   - Cause: `onWorkerFinished` and both wipe copies never call `removeSecondaryDataset`, and `DataEngine::flushTo` fails
     as a whole when one paused topic has no destination.
   - Test: copy `StreamingPresetTest.RemovingADatasetDropsThePausedRowsOfItsEndedStream` and remove through
     `clearAllCurvesRequested`, then through `onCatalogTrashRequested({}, true)`.
2. **Filters and transforms are not advanced by producers other than a running stream.**
   - Steps: open a large file that loads progressively, apply a filter to a growing topic while the progress row runs,
     let the load finish.
   - Effect: the filtered curve stops at the rows present when the filter was created, with no stale mark. Statistics,
     exports and marker rules that read it are wrong until a reload.
   - Variants: a toolbox appends through the write API to an existing topic; a dataset merge.
   - Test: write N rows through `DatastoreSourceWriteHost`, flush, `notifyIngest`, `applyFilter`, write N more the same
     way, and expect 2N output rows. The control feeds the same rows through `commitChunks`.
3. **A stream that ends while paused is merged at resume with no filter, marker or announcement step.**
   - Steps: start a stream, plot a topic, add a filter, press Pause, the stream ends by itself, press Resume.
   - Effect: the rows received between Pause and the end are stored, but plots keep the old curve until a zoom, and
     filters and markers never see them.
   - Test: extend `streaming_preset_test` with its `end_file` mock and expect a `samplesIngested` naming the ended
     dataset's topics.
4. **The last rows of a stream are not announced when it exits on a poll error.**
   - Steps: stop the PJ Bridge server while data flows, or send a UDP batch in which one datagram fails to parse.
   - Effect: up to one poll of final samples, the data just before the connection loss, is stored but undrawn, and
     filters never consume it.
   - Test: a mock plugin whose `onPoll` pushes K rows and returns an error.
5. **Log panels keep a wiped dataset's topics pending after "Remove all".** Single removal discards them. This is a
   product decision nobody recorded, not a crash.

### Rated probable

6. **Object topics fail to bind after "Remove all" and a reconnect.**
   - Steps: a stream with an image, point cloud or TF topic ends on its own, "Remove all Datasets", start the stream
     again.
   - Effect: "Failed to create parser ... object topic id already in use", and those topics receive no data until
     restart.
   - Cause: the wipe restarts primary object ids at 1 while the paused store still holds the dead stream's ids.
7. **Final rows are unannounced for fan-out loads and for a toolbox releasing parser ingest.** #828 fixed this for
   single-file loads only. A curve bound during the load ends early until the user zooms.
8. **Marker rules are not re-marked stale while a file load grows or when it finishes.** Markers cover only the part
   loaded when the rule last ran.
9. **A dataset merge runs no filter step.** The filtered curve keeps its pre-merge output while the raw curve shows the
   merged data.
10. **A robot model layer keeps a raw object topic id after "Remove all"** and re-binds to whatever topic reuses the id.
    A layout saved in between loses the layer.
11. **The TF buffer is not frozen by the pause.** In a paused 3D view, poses are lost once the pause exceeds about twice
    the buffer length.
12. **"Remove all" can re-list datasets it is about to erase**, because each `removeDataset` triggers a catalog rebuild
    inside the loop.
13. **The menu "Remove all" keeps pending curve drops and scene restores.** The trash-all copy clears them.
14. **MCP `stop_stream` while paused discards the paused rows**, although the tool says the data stays loaded.

### Rated unlikely or unknown

15. Object topics registered through `pj.source_object_write.v1` have no twin in the paused store. No official streaming
    plugin does this today.
16. `parser_bindings_` is iterated on the GUI thread while the stream thread inserts, with no lock. A ThreadSanitizer
    test would report it.
17. A toolbox that appends to an already plotted topic and calls `notifyDataChanged` announces no ingest.
18. A toolbox import running across "Remove all" may push object entries into a topic of the next dataset. Not traced to
    the end.

The skeptic also cleared one suspicion: scene layers, Log panels, custom widgets, TF sets and parser slots do not alias
a reused object id, and three existing tests assert that.

## What to change in the architecture

Start with the two moves that remove whole classes of bug without a large refactor, and put an oracle in front of every
other move. All three skeptics gave the same verdict on the larger refactors: oracle first, then refactor.

### 1. Owners keep their own invariants

Replace "whoever removes a dataset must also clean X" with owners that reconcile against the current state.

- `StreamingSourceManager` enforces "the paused stores hold nothing the primary lacks" itself: it drops orphan datasets
  before each resume flush and before mirroring a new session.
- The resume catch-up runs over every dataset present in the paused stores, not over live sessions.
- A failed `flushTo` is reported to the user, not logged.
- `ObjectStore::clear()` keeps its id counter, so object topic ids are never reused. The skeptic rated this low risk:
  one line, three tests to rewrite, and by-name re-resolution for the robot layer in the same change.
- `parser_bindings_` gets a lock.

These close defects 1, 3, 6 and 16, and they need no new owner. The header comment that states the obligation in prose
can then go.

### 2. Level-triggered freshness

Make consumers pull a per-topic write revision, so a missing announcement costs one tick of latency and not correctness.
This is untested reasoning: no skeptic has challenged it yet.

- Today a view is correct only if every producer announces the right topic ids at the right moment. Defects 2, 3, 4, 7,
  8, 9 and 17 are all a missing announcement or a missing advance.
- The proposal: stamp a per-topic commit sequence in the stores. Plot adapters, the processor service, marker rules and
  scene docks compare it on their own tick. Announcements stay as wake-up hints.
- Two precedents exist: the plot adapter pulls `seriesGeneration()`, and `SessionManager` already computes a per-topic
  marker input stamp.
- A back-test judge proposed the same for #1601 without prompting, because chunk ids come from one process-wide counter
  and are compared across topics.
- Measure first: advancing user filters on the GUI thread during bulk file flushes. The skeptic flagged that cost as
  unmeasured, and it matters more in the browser.
- First step: use the pull check as an oracle. A debug auditor compares each topic's stamp with the stamp at its last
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
- Unifying forces product decisions that the copies answer differently (see the open questions).
- No removal path stops a load or ingest still running into the erased dataset.

First step: the failing tests, a shared no-residue helper grown from `expectNothingLeftBehind()`, and the two "Remove
all" copies folded into one function. Risk is high as one change and medium when staged.

### 5. Move protocol ownership from `MainWindow` to `AppSession`

The shell should wire views; the session should own what happens to data.

- Candidates, in order: `TransformService`, the paused stores, the publication helper, the removal owner, a layout
  restore session.
- The local evidence for extraction is the fix rate: the shell's big files take a quarter to a third of their commits as
  fixes, and extracted controllers almost none.
- Each extraction starts with a characterisation test and replaces one copy at a time.
- Guard the direction with ratchets that may only go down: lines, includes, `connect` calls and friend test peers of
  `MainWindow`.
- Add a target-graph allow-list test. It fails today on the `Qt6::Widgets` edge of `pj_runtime`.

### 6. Explicit state machines

Give each lifecycle one enum, one transition function and one table test.

- Loader: idle, config dialog, loading, cancelling (keep or discard), finishing.
- Stream session: starting, live, paused, ending.
- Layout restore: one session object per load in place of about ten members, with one exit that emits
  `layoutRestoreSettled`.
- Marketplace: move the install queue into `ExtensionManager`, so no entry point can race the single-install guard.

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

The existing layers share the same holes, so a new layer is worth adding only if its holes are elsewhere. The first two
layers are ranked by the back-test of 21 fixes. Auditors and model-based tests were not in its catalogue, and the other
layers scored one or two catches.

### The holes the current layers share

- **Tests feed data through a door production does not use.** `SessionManager::commitChunks` has one production caller,
  the `--test-data` path. Sixty-two test files outside the datastore call it. They exercise a publication sequence no
  real producer runs. **Checked.**
- **Test peers call private slots.** A test that enters below the entry point skips the wiring, which is where the bugs
  are.
- **Test mirrors re-implement protocols.** A helper that removes a dataset in its own order tests the helper.
- **Plugins and hosts are mocked.** Real parsers, real files and real plugin timing arrive only in manual use.
- **Every lane is a Release build.** No lane enables Qt or SDK assertions, so stated invariants are never executed.
  **Checked.**
- **Rendering is mostly off.** GUI tests disable the GPU plot canvas and replay scripts run offscreen. **Reported.**
- **The QA agent samples.** Two passes found 22 and 16 issues with 7 in common. Capture–recapture puts the findable pool
  near 50, with 31 found. A sampler finds bugs; it cannot say that none remain, so it cannot gate.

### 1. Equivalence oracles

Assert that two routes to the same state agree, so the test needs no expected value and no knowledge of the bug. The
back-test credits this layer with three blind catches.

- **Path equivalence.** The same rows through file load, stream, toolbox and headless session give the same stored data,
  the same filter output and the same markers.
- **Pause invariance.** Any sequence run with pause and resume inserted gives the same final state as the sequence
  without them.
- **No residue.** Add then remove leaves every store, catalog, cache and widget as it was.
- **Fixpoint.** Save, load, save gives the same layout file.
- **Fresh twin.** A state reached incrementally equals the state rebuilt from scratch.
- **Cadence invariance.** Chunk size and commit timing do not change what is stored.
  `ChunkGrowthProperty.CommitCadenceDoesNotChangeWhatIsStored` already does this and is the model to copy.
- **Leg equivalence.** Every way to restore a layout (startup argument, menu, MCP, drop) ends in the same state.
- **Relocation invariance.** Save, move the folder, load.

Compare a normalised projection: sorted rows per topic and column, time and payload per object topic, id and name sets.
Storage layout differs legitimately.

### 2. Conformance suites at the seams

This is the answer to the "submodule testing" question: test each seam once, typed over every participant, not each
module again. The back-test credits producer conformance with three blind catches and family conformance with two.

- **Producers.** One typed test over stream tick, poll-error exit, pause and resume, file progress, file completion,
  fan-out completion, reload, toolbox write API, parser ingest and release, headless session, merge and processor edit.
  Pre-install a filter, a marker rule and a spy on `samplesIngested`. Assert that filter rows equal input rows, that
  every stored row is covered by an announcement issued after it became readable, and that the marker stamp is current.
  By reading, this fails today for at least five producers.
- **Widget families.** One suite run against plot, 2D scene, 3D scene, log and custom widget: remove a dataset under it,
  reload, restore, playhead after restore, a second dataset with the same name.
- **Removal entry points.** The no-residue check over the seven entry points listed under the removal seam.
- **Transport twins.** One MCP client-lifecycle suite run over both the socket and the relay.
- **SDK contract probe.** A plugin that exercises every host surface and reports what it observed, run against each host
  build.
- **A production-path test producer.** Replace direct `commitChunks` calls in tests with a helper that goes through a
  real producer path. This is the cheapest way to close the first hole.

### 3. Always-on auditors

An auditor is an invariant checked inside the running app, so every existing test and every QA run becomes a test of it.

- Paused stores hold no dataset the primary lacks, checked after each wipe and each stream end.
- No topic's data stamp is ahead of its last announcement while ingest is idle.
- No derived node's consumed position is behind its input while ingest is idle.
- A log allow-list: any warning not on the list fails the test.
- The auditors need a lane with assertions enabled. That lane alone would have caught none of the 21 fixes, so treat it
  as the cheap precondition and not as a layer.

### 4. Stateful model-based tests

Generate random command sequences against a small model and shrink failures to a minimal sequence. Three machines
justify the cost: dataset lifecycle (load, reload, merge, remove, remove all), pause and resume with a stream that can
end by itself, and the `ExtensionManager` install queue. Start with about a dozen fixed seeds in CI and a longer nightly
run.

### 5. Seeded random walk through the UI

A script picks random legal actions through the MCP UI tools, with the auditors on, and writes a `.pjqa` replay when one
fires. This turns the QA agent's sampling into something repeatable and cheap. The back-test credits it with one catch.
It finds crashes and auditor violations, not wrong pixels.

### 6. Real plugins and real data, nightly

- A corpus lane: for each file and layout pair, load, restore, exit, and compare the diagnostics dump with a stored one.
  The app already has the flags for this.
- Fuzz targets for the parsers and the layout reader. None exists today, and the pinned Clang already serves the
  sanitizer lanes.
- Fault injection at the plugin boundary: a source that fails mid-load, a parser that throws, a stream that ends during
  pause.
- One lane with the GPU canvas on. The back-test has one fix only this would have caught.
- A packaged-artifact lane: install and launch each package, with a non-C locale and a non-ASCII path. #1490 was a
  locale bug.
- A released-plugin lane: the host at head with the latest released plugins, and plugins at head with released hosts.

### 7. Gates on the process

- **Fail-on-base.** On a fix PR, run the new test against the base commit and require it to fail. In the back-test, 12
  of 21 fix tests fail without the fix; 5 pass through a non-production path and 4 fixes had no test.
- **Mutation on the diff.** Mutate only changed lines and report survivors to the reviewer.
- **Skip budget.** The count of skipped or disabled tests may only go down.
- **Merge when green.** `main` has no required checks today.

### What these layers will not do

Together, the architecture moves and the generic layers cover 11 of the 21 back-tested fixes. Nine had no cover from
anything proposed here: UI style, product decisions and plain logic slips. Example tests and a human look at the screen
stay necessary for those.

## Reviewer agent

A longer checklist is unlikely to be the lever; what the reviewer can see, and three questions, matter more. The
evidence for this is thin, as noted below.

### What the experiment showed

- The design: take a past change that later needed a fix, and give a reviewer the change without the fix. One arm gets
  change-triggered review cards, the other gets none.
- Only two of nine pairs ran before the study stopped, and no blind judge scored them.
- In both pairs, both arms reported the defect that was later fixed (#587 then #678, and #408 then #528). Both arms had
  the whole tree to read.
- The back-test agrees: judges credited a reviewer checklist with no blind catch in 21 fixes, and five "maybe".
- So the cards showed no measurable gain. Two cases cannot show they are useless either. The cards are in the appendix.

### Three questions that carry most of the value

1. **Which sibling paths do the same job, and do they need the same change?** Other producer, other store, other widget
   family, other derived engine, other dialog engine, desktop and browser. This targets the largest root-cause group in
   the back-test, 8 of 21.
2. **Does each new test fail without the change, and does it reach the code the way a user does?** Five of 21 fix tests
   passed through a path production does not take.
3. **Which comment in the diff states an assumption about another component, and what would make it executable?**
   "Whoever erases a dataset must too" is a failing test waiting to be written.

### What to give the reviewer

- The whole tree, not the diff alone. Both successful reviews found the bug by reading code the diff did not touch.
- The owning module's `CLAUDE.md` invariants and the target-graph rules.
- A copy list: for each protocol, where its copies live. A change to one copy then names its siblings without a search.
  Each consolidation shortens the list.
- The fail-on-base result and the mutation survivors for the diff, as facts and not as questions.

### What to take away from the reviewer

Anything a machine can decide should not use reviewer attention.

- Target-graph allow-list: a new dependency edge fails a test.
- Ratchets on `MainWindow`: lines, includes, `connect` calls, friend test peers.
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
and count how often it names the defect. Re-run after every change to the prompt or the cards. Seven of the nine sampled
pairs are still unrun.

## What not to do

Each item below is a reasonable-sounding move that the evidence here argues against, at least for now.

- **More example tests per module.** Test code already matches product code in size, 233k lines against 238k. The
  escaped bugs sit between modules and on paths the tests do not enter.
- **A long static checklist for the reviewer.** No blind catch in 21 back-tested fixes, and no gain in the two
  experiment pairs. Attention spent on a list is not spent reading sibling code.
- **A `MainWindow` rewrite.** It freezes feature work and re-creates the copies in a new place. Extract one protocol at
  a time, behind an oracle, guided by fix history.
- **`publishCommitted` as one change.** The skeptic listed about a dozen obstacles, among them thread affinity,
  phase-dependent order and GUI cost. Grow a helper from the one sequence that is already shared.
- **One removal owner as one change.** The same verdict: "Remove all" is not N removals, and the subscriber order is a
  memory-safety contract.
- **A single store with a frozen read watermark.** It moves the pause invariant from about five writer-side classes to
  every reader in six modules and the plugin read ABI.
- **A unified derived engine now.** No back-tested fix points at the split itself. Write the cross-engine equivalence
  tests first.
- **QA agent passes as a merge gate.** It samples: two passes shared 7 of 31 findings. Use it to discover, then turn
  each finding into a replay script or a test.
- **Pixel goldens everywhere.** They break across four graphics backends and on font changes. Keep them to a few
  rendering contracts and prefer checks on the render key and the scene state.
- **Coverage targets.** The typical bug is a line that was never written in the second path. Coverage of existing lines
  cannot see it.
- **Full deterministic simulation.** It needs control of every thread, timer and plugin, which the plugin ABI does not
  give. Seeded sequences with a workerless ingest seam get most of the value.
- **An assertions lane as a layer.** It caught none of the 21 fixes. It is worth having only as the place where auditors
  run.

## Suggested order of work

Each stage produces something that makes the next one safer, and each has a checkable exit criterion. The first four
stages need no design decision.

### Stage 1. Turn the traced defects into failing tests

- Write a test for each of the five defects rated reachable, entering through the production path.
- They were traced by reading and never executed, because the study environment could not build the app.
- **Exit:** each test fails on `main` for the stated reason, or the defect is struck from the list.

### Stage 2. An assertions lane and three auditors

- One CI lane with Qt and SDK assertions enabled.
- Auditors: paused stores are a subset of the primary; no data stamp ahead of its last announcement at idle; no derived
  node behind its input at idle.
- **Exit:** the lane is green apart from failures that map to listed defects, and the QA skill runs with auditors on.

### Stage 3. Two conformance oracles

- The no-residue test over the seven removal entry points.
- The producer-conformance test over the producer list.
- **Exit:** both run in CI; each known failure is tagged with its defect number, and the tag count may only go down.

### Stage 4. The small fixes

- One shared "Remove all" function that also clears the paused stores.
- Resume catch-up over the datasets present in the paused stores.
- The post-commit helper used at the end of a non-replacing file load.
- A lock for `parser_bindings_`, a user-visible error on a failed flush, and monotonic object topic ids.
- **Exit:** the Stage 1 tests pass and the Stage 3 tag count has dropped accordingly.

### Stage 5. The pause-invariance property

- Add a workerless session-adoption seam next to `ingestTickForTests`.
- Step alphabet: tick, pause, resume, stream ends unprompted, remove dataset, remove all, second stream, object topic
  write.
- **Exit:** about a dozen seeds pass in CI and a longer run passes nightly, with one run under TSan.

### Stage 6. Decide on level-triggered freshness

- Measure the GUI-thread cost of advancing filters during a bulk file flush, on desktop and in the browser.
- Write the per-topic revision design and run a skeptic on it.
- **Exit:** a go or no-go with a number behind it.

### Stage 7. Extractions into `AppSession`

- One protocol at a time, in the order the fix history gives: `TransformService`, paused stores, publication helper,
  removal owner, layout restore session.
- **Exit per extraction:** the oracle from Stage 3 or 5 is unchanged and green, and the `MainWindow` ratchets have gone
  down.

### In parallel, at any time

- The fail-on-base gate, the skip budget and merge-when-green.
- The target-graph allow-list test and the `MainWindow` ratchets.
- The nightly corpus lane and the first fuzz targets.
- The reviewer replay set of 44 pairs.

## Open questions

These are product and ownership decisions the code cannot answer; each one blocks or shapes a stage above.

### Decisions for the maintainer

1. **May publication, removal and `TransformService` move into `AppSession`?** The root placement rules say `pj_app` is
   a shell only, but the protocols live there today. Stage 7 depends on a yes.
2. **Is the pause mirror a requirement, or one way to meet it?** The assumed requirement is: while paused, views stay
   frozen and no data is lost. If that is all, the mirror can stay and only needs to keep its own invariant.
3. **What should "Remove all" do with pending state?** The copies disagree about Log topics not yet shown, pending
   layout restores and session-bound generators. A single owner needs one answer.
4. **Should filters and markers stay current during a file load, or only at its end?** The first costs GUI time during
   bulk flushes; the second leaves derived series stale while progress is shown.
5. **May `IDataWidget` grow required hooks?** Every family and every custom-widget plugin host then has to implement
   them. The alternative is a conformance test that tolerates the defaults.
6. **Which released hosts and layout versions must keep working?** This sets the size of the layout fixture set and the
   SDK contract-probe matrix.
7. **What CI budget is acceptable?** An assertions lane adds a second build and test run on one platform. A sanitizer
   subset on each PR costs more.
8. **Is the raster canvas a supported path or a fallback?** If supported, it needs the same family conformance run as
   the GPU canvas.

### What is still unverified

- Three of thirteen seam clusters were challenged by a skeptic: publication, removal, and the pause mirror with object
  ids. The other ten are **Reported** only.
- Twenty-one of 42 sampled fixes were judged in the back-test.
- Two of nine reviewer pairs ran, with no blind judge.
- No defect was executed. The study environment could not reach the Qt and Conan hosts, so nothing was built.
- The level-triggered proposal is untested reasoning. No skeptic has read it and nothing has been measured.

## Appendix: review cards and the back-test sample

This appendix holds the two artefacts the sections above refer to. The cards showed no measurable gain in the two pairs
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
