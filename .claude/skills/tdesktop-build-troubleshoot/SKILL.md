---
name: tdesktop-build-troubleshoot
description: "Telegram Desktop build failure fixes. Use when a build or configure step fails or output files are locked."
---

Moved from the repository rule file. Paths are relative to the repository root. Approval and safety limits in the rule file take precedence.

## Troubleshooting

### "Libraries not found"
Ensure the repository is in `L:\Telegram\tdesktop`. The build system requires `../win64/Libraries` to exist.

### Build fails with "wrong command prompt"
On Windows, use the correct Visual Studio Native Tools Command Prompt matching your target (x64/x86/ARM64).

### macOS crashes while reading the cached language pack

After an incremental Xcode build that regenerated `lang.strings` outputs, the
app can link a new generated key lookup with stale objects that still use an
older `kKeysCount`. The characteristic failure is:

- the Debug log stops immediately after
  `Lang Info: Loaded cached, keys: ...`;
- stderr and `tdata/working` may be empty;
- a fresh `~/Library/Logs/DiagnosticReports/Telegram-*.ips` shows `SIGABRT`
  from `std::vector<unsigned char>::operator[]`, then
  `Lang::Instance::applyValue()`, `fillFromSerialized()`, and
  `Local::readLangPack()`.

If this exact startup failure repeats twice, do not change the implementation,
test overlay, or portable account. Rebuild every object once by following the
`out/build` deletion in "### Forcing a full recompile on macOS" exactly as
written there, its precondition and checks included, never with an Xcode clean
(see the macOS statement in "### Build Commands" under
"## Build Configuration"). Then rerun the same test once. If the signature
persists after that clean rebuild, continue normal crash diagnosis or report
the blocker. Do not loop clean rebuilds.

### Forcing a full recompile on macOS

Start only when no build of this checkout is running and this checkout's exact
Telegram process is stopped. Never stop any other process for this procedure.
Outside the autonomous `continue` / `perform-task` workflow, stopping that
process follows "### Build output locks": the user may be testing it, so ask
the user first and never terminate it without explicit permission. Then
rebuild every object by deleting the intermediate tree `out/build`, never with
an Xcode clean (see the macOS statement in "### Build Commands" under
"## Build Configuration").

The generated project keeps every intermediate (object files, precompiled
headers and Xcode's build database) under `out/build`, its `SYMROOT`, and
only build products in `out/Debug` and the other per-target `Debug` folders.
Deleting `out/build` therefore works the same whether or not `out/Debug`
carries the `com.apple.xcode.CreatedByBuildSystem` attribute, and it touches
nothing in `out/Debug`. From the repository root, record what `out/Debug`
holds, delete the intermediates and confirm that `out/build` is gone:

```bash
test -d out/Telegram.xcodeproj &&
  ls -A out/Debug | sort > out/language-rebuild-mark.txt &&
  rm -rf out/build &&
  test ! -e out/build &&
  echo 'out/build is gone'
```

It must print `out/build is gone`: no intermediate object survived. Object
files elsewhere in `out/`, such as CMake's compiler checks or a release
build's tree, belong to other builds; leave them alone. This step has no
accepted failure: an error, other output or no output stops the procedure.
Then run one full Debug rebuild, which has to compile every object again:

```bash
python3 .agents/skills/process-inbox/scripts/workspace.py build-wait
cmake --build out --config Debug --target Telegram
```

It must end `** BUILD SUCCEEDED **`. Then check that the rebuild compiled every
object and that nothing in `out/Debug` was lost:

```bash
test -f out/language-rebuild-mark.txt &&
  find out/build -name '*.o' ! -newer out/language-rebuild-mark.txt | wc -l &&
  find out/build -name '*.o' | wc -l &&
  ls -A out/Debug | sort | comm -23 out/language-rebuild-mark.txt -
```

It must print `0` (no object file is older than the mark written before
`out/build` was deleted), then a nonzero object count, and nothing else (every
entry `out/Debug` held before is still there). Anything else stops the
procedure; report what it printed.

### Build output locks

For builds owned by the autonomous `continue` / `perform-task` workflow, read
and follow `.agents/shared/build-lock-recovery.md`. PDB, EXE, OBJ, and other
build-output lock errors are recoverable: stop only the exact checkout
executable or verified build-tree holders, delete only exact named artifacts
inside that checkout's build tree, and retry within the bounded recovery
budget. Never stop an installed Telegram client, another checkout, an IDE, or
an unknown process.

Outside that autonomous workflow, an exact checkout executable may be running
because the user is testing it. Do not terminate it or delete locked build
outputs without explicit permission. Report the exact locked path and ask the
user to close that checkout's Telegram/debugger before rebuilding.
