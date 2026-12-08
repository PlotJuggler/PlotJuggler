# Developer guide

Where to start when changing PlotJuggler 4, and what a pull request has to pass.

| To | Read |
|---|---|
| Build, run and test on Linux, Windows or macOS | [BUILDING.md](./BUILDING.md) |
| Find the module that owns a piece of code, and the conventions a change follows | the root [AGENTS.md](../AGENTS.md), then that module's `AGENTS.md` and `docs/` |
| Run the suite under ASan, TSan or MSan | [SANITIZERS.md](./SANITIZERS.md) |
| Build and serve the browser app | [WASM_DEPLOYMENT.md](./WASM_DEPLOYMENT.md) |
| Produce an installer or package | [packaging/README.md](../packaging/README.md) |
| Style widgets, icons or light/dark QSS | [ui_framework.md](../resources/ui_framework.md) and [visual_guidelines.md](../resources/visual_guidelines.md) |
| Find any other design or guide | [docs/README.md](./README.md) |

Code is formatted and checked by `pre-commit` (clang-format, forbidden patterns, file hygiene;
[hooks](../scripts/pre-commit/README.md)): run `pre-commit install` once, and CI runs the same hooks.

## Continuous integration

A pull request merges only when every check that ran on it is green. The core CI workflows (`linux-ci`, `windows-ci`,
`wasm-ci`, `macos-ci`, `pixi-ci`, `nix`, `pre-commit`) skip draft PRs until they are marked ready (`conda-release.yml`
and `macos-release.yml` still run when a draft PR touches their packaging paths).

**On every pull request:**

| Workflow | What it checks | Skipped when the PR touches only |
|---|---|---|
| Linux CI | Build, every test, QRhi display tests (OpenGL 3.3 floor, Vulkan), floating docks across pixel ratios, QA regression scripts (`scripts/qa/pjqa.py regress`); on a PR titled `fix…`, that its new tests fail on the base (`scripts/ci/fail_on_base.sh`) | docs, Markdown, packaging (except `packaging/smoke/**`) |
| Windows CI | Build, every test, QRhi display tests on D3D11 (WARP) | docs, Markdown, packaging |
| WASM CI | Browser build and its smoke specs in Chromium; the full Chromium suite when the PR touches the browser build (`pj_scripting/`, WASM files) or core lifecycle paths (`MainWindow`, `SessionManager`, `AppSession`, `pj_datastore/`, loaders, streams, layouts) | docs, Markdown, `.claude/` |
| pre-commit | Formatting, forbidden patterns, canonical dialog chrome, feature-catalog citations, file hygiene | never skipped by path (skips drafts) |

**Only on pull requests that touch their area:**

- **macOS CI** (Metal QRhi tests and the unit tests): toolchain pins, the build system, vendored code, widget and
  render code the QRhi tests cover, or any PR targeting a `release-*` branch. Start it by hand for any other
  Metal-sensitive change: `gh workflow run "macOS CI" --ref <branch>`. (When repository variable
  `PJ_CI_RELEASE_PR_LITE=true`, `macOS CI`, `Pixi CI`, and `wasm-chromium` skip on all `release-*` PRs regardless of
  changed paths.)
- **Pixi CI** (conda-forge build and tests: 7-module core suite on Linux, full suite on Windows): `pixi.toml` and
  `recipes/`.
- **Nix**, **conda** and **macOS dmg** packaging: their files under `packaging/`, plus `flake.nix`/`flake.lock`/
  `recipes/**` (Nix) and `recipes/**` (conda).

**Nightly on `main`** (UTC; a workflow is skipped when `main` has not moved since its last scheduled run):

| Time | Workflow | What it adds to the PR checks |
|---|---|---|
| 01:00 | macOS CI | Metal QRhi tests and unit tests, plus the QRhi tests on OpenGL (Apple's software renderer) |
| 02:00 | Pixi CI | The conda-forge build (core suite on Linux, full suite on Windows) |
| 03:00 | Sanitizers | Full suite under ASan (plus rotating `operation_driver_test` seeds) and TSan; Qt-free `pj_datastore` closure under MSan |
| 04:00 | WASM CI | The full Chromium suite and the Firefox suite |
| 05:17 | WASM plugins pin | Nothing: it opens the PR that bumps the browser build's official plugins pin, and runs even when `main` has not moved ([WASM_DEPLOYMENT](./WASM_DEPLOYMENT.md#built-in-plugins)) |

A failed nightly opens (or comments on) a `Nightly failure: <workflow>` issue; the next green run closes it.

The badges at the top of the [README](../README.md) show the latest run on `main`: the push after each merge for Linux and Windows, the latest
nightly or manual run for macOS, WASM and Pixi.
