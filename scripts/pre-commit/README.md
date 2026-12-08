# Pre-commit scripts

The local hooks of `.pre-commit-config.yaml`. Each prints the offending line and exits 1 on a violation, 0
when clean.

## `check-forbidden-patterns.py`

Checks for constructs that break a shipped platform:

- `std::getenv()`: not portable (MSVC C4996); use `sdk::getEnv()`.
- Identifiers named `near` / `far`: empty macros in `windows.h`.
- `path::string()`: narrows through the ANSI code page on Windows; use `PJ::pathToUtf8`.
- `std::filesystem::path(qstring.toStdString())`: decodes UTF-8 through the ANSI code page; use `toStdU16String()`.
- `QMenu::exec()` (`*menu*.exec(`, `*menu*->exec(`, or `QMenu::exec(` outside `OwnedMenu.cpp` and `3rdparty/`): aborts
  the Asyncify-free WebAssembly build; use `PJ::showOwnedMenu`.
- A raw string literal holding `\"` inside the arguments of an ALL_CAPS (macro) call or of `assert`, such as
  `ASSERT_TRUE(f(R"(..\"..)"))`: MSVC 14.4x fails with C2017. Bind the string to a local before the macro. This check
  reads the whole file, since such a call spans lines, and finds the enclosing call by a backward scan over balanced
  parentheses and braced initializers. It does not skip comments, and a lambda body inside the call ends the scan.

To add a check, append a 6-tuple to `FORBIDDEN_PATTERNS` in the script: `(pattern, message, extensions, code_only,
skip_tests, exempt_paths)` — the regex, the message, the file extensions it applies to, `code_only` (ignore comments
and string literals, for words that also occur in prose), `skip_tests` (do not apply under a `tests/` directory), and
`exempt_paths` (tuple of POSIX path substrings/fragments matched with `in`, e.g. `'3rdparty/'`, exempt from the rule).

## `check-canonical-chrome.py`

Fails on a raw `QDialog`, `QMessageBox`, `QFileDialog` or `QInputDialog` (OS window decorations); use `PJ::Dialog`,
`PJ::MessageBox` or `PJ::FileDialog` from `pj_widgets`. Exempt: `pj_widgets/` (the wrappers), `tests/` and `demos/`
directories, `*_test.*` files, and a line carrying `NOLINT(pj-canonical-chrome)` (a reviewed exception).

## `check-feature-catalog.py`

Every `path#token` citation in `resources/feature_catalog.json` must name a file that still contains the token: the
same rule as `FeatureCatalogResourceTest`, but run on every commit, because the catalog also cites `.md` files and
docs-only commits reach `main` without a build. Fix by updating the citation, or by restoring the cited text.

## Running

```bash
scripts/pre-commit/check-forbidden-patterns.py path/to/file.cpp      # one hook on specific files
pre-commit run check-canonical-chrome --all-files                    # one hook through pre-commit
```
