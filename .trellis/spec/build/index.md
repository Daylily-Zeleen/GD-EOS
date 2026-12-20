本文件说明构建系统、产物布局、平台矩阵与 SDK 版本约束，修改构建流程或产物路径前必读。

# Build & Tooling Guidelines

> SCons build, artifact layout, platform matrix, and SDK wiring.

**Scope**: `SConstruct`, `tools/gd_eos.py`, `build_profile.json`, `misc/`,
`.github/workflows/`, `.github/actions/`.

---

## Build Commands

Development (the canonical Windows x64 release build):

```bash
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json
```

Debug build (with symbols), per README:

```bash
scons platform=windows target=template_debug debug_symbols=yes
```

CI uses exactly the release form with `build_profile` and adds `ios_simulator=no`
for iOS (`.github/actions/build-extension/action.yml:122,128`).

### Required environment

- Python ≥ 3.9 and `scons`
- A C++17 compiler (MSVC, or clang-cl via `use_llvm=yes`)
- `thirdparty/godot-cpp` submodule initialised
- `thirdparty/eos-sdk` populated with the EOS C SDK (not redistributable, so it is
  a private submodule — a fresh clone has an **empty** directory and the build
  fails at `thirdparty/eos-sdk/SDK/Include/eos_version.h`)

---

## Build Pipeline (SConstruct)

`SConstruct` does far more than compile. In order:

1. `os.system("chcp 65001")` — forces UTF-8 on Windows consoles. Removing this
   garbles the Chinese diagnostics on CP936 terminals.
2. Loads godot-cpp with `api_version = "4.3"` — this pins the API surface the
   generator targets, independent of the installed Godot editor.
3. Registers the `gd_eos` SCons tool (`tools/gd_eos.py`) which exposes
   `GD_EOS_GENERATE_BINDINGS`, `GD_EOS_PREPROCESS`, `GD_EOS_POSTPROCESS`,
   `GD_EOS_ADD_CLEAN_FILES`, `GD_EOS_GENERATE_DOC_DATA`,
   `GD_EOS_GET_SDK_VERSION`.
4. **SDK version gate** — EOS SDK > 1.18.1.2 refuses 32-bit Windows/Android and
   calls `Exit(1)`. The check compares the parsed
   `(major, minor, patch, hotfix)` tuple.
5. Builds two targets from cloned environments (see `_build_gd_eos` and
   `_build_gd_eos_editor`).
6. Post-processing (`_on_complete` / `_on_editor_complete`) copies the library,
   platform DLLs/frameworks, rewrites the manifest, and copies the READMEs.

`env.NoCache(sources)` disables SCons caching for generated sources — they change
too often for a cache hit to be meaningful, and stale cache entries caused
confusion before.

---

## Artifact Layout

```
bin/<platform>/                                  # build output
  libgdeos.<platform>.<arch>.<ext>
  libgdeos_editor.<platform>.<arch>.<ext>

demo/addons/gd-eos/                              # what actually ships
  gd-eos.gdextension                             # runtime manifest
  gd-eos-editor.gdextension                      # editor manifest
  bin/windows/libgdeos.windows.x86_64.dll
  bin/windows/EOSSDK-Win64-Shipping.dll
  bin/windows/x64/xaudio2_9redist.dll
  bin/editor/windows/libgdeos_editor.windows.x86_64.dll
  README.md / README.zh.md / LICENSE             # copied, gitignored
  doc/
```

`SConstruct` constants (line ~60):

```python
OUTPUT_BIN_FOLDER = "bin/"
PLUGIN_FOLDER     = "demo/addons/gd-eos/"
PLUGIN_BIN_FOLDER = os.path.join(PLUGIN_FOLDER, "bin")
MANIFEST_FILE        = os.path.join(PLUGIN_FOLDER, "gd-eos.gdextension")
EDITOR_MANIFEST_FILE = os.path.join(PLUGIN_FOLDER, "gd-eos-editor.gdextension")
```

**`PLUGIN_FOLDER` must match `EOS_PLUGIN_FOLDER` in `gd_eos_defs.h`.** They are
two independent literals for the same directory.

---

## Manifest Post-Processing — The Idempotency Trap

`_update_manifest_file()` rewrites two lines of each `.gdextension` on every
build:

```python
if lines[i].startswith("version = "):
    lines[i] = f'version = "{version}"\n'                      # from ./version
if lines[i].startswith("compatibility_minimum"):
    lines[i] = f"compatibility_minimum = {_get_min_compatible_version()}\n"
```

Consequence: the committed manifests hold **placeholder** values
(`version = "v0.0.0"`, `compatibility_minimum = 4.2`), while every build rewrites
them. `git status` therefore shows these two files as modified after any build.

This is a known, accepted trade-off — not a bug to "fix" casually. The important
part is that the rewrite is **line-based and idempotent**: it touches only those
two lines and leaves everything else byte-identical. Do not refactor it into a
"regenerate the whole manifest" step; that would discard hand-maintained content
(the `[dependencies]` blocks are maintained by hand).

The manifests **must stay tracked in Git**: the build reads and rewrites them in
place, and CI packages `demo/addons/` directly. Moving them out of the repository
makes a fresh checkout fail with `FileNotFoundError`.

---

## Generated File Lifecycle

- `gd_eos/gen/` and `gd_eos_editor/gen/` are gitignored and regenerated.
- `GD_EOS_ADD_CLEAN_FILES` registers them with `env.Clean`, so `scons -c` removes
  them. **A new generated artifact must be registered there or it will linger.**
- `.sconsign.dblite` and `*.obj`/`*.os` are gitignored build residue.
- `.eos_base.h.bak` at the repo root means `preprocess()` ran without its
  `postprocess()` partner (interrupted build) — see
  [Binding generator](../generator/index.md#sdk-header-preprocessing).

---

## Platform Matrix

From `.github/workflows/builds.yml`:

### 64-bit (always built)

| Platform | Arch | Runner | Notes |
|---|---|---|---|
| Linux | `x86_64` | ubuntu | |
| macOS | `universal` | macos | framework bundle output |
| Windows | `x86_64` | windows | `use_llvm=yes` in CI |
| Android | `arm64`, `x86_64` | ubuntu | NDK r28b, aar extraction |
| iOS | `arm64` | macos | `ios_simulator=no`, self-contained dylib check |

### 32-bit (built only when the SDK supports it)

Windows `x86_32`, Android `arm32`/`x86_32`. The `check-sdk-version` job computes
`skip_32bit` and the whole 32-bit job is skipped when EOS SDK > 1.18.1.2.

`merge_artifacts` additionally **strips 32-bit entries from the `.gdextension`
manifests** when `skip_32bit` is true, so the shipped plugin does not advertise
libraries that were never built.

---

## Per-Platform Link Configuration

| Platform | What `SConstruct` does |
|---|---|
| Windows | `/ignore:4099`; links `EOSSDK-Win64-Shipping.lib` / `EOSSDK-Win32-Shipping.lib` |
| Linux | links `EOSSDK-Linux-Shipping` |
| macOS | links `EOSSDK-Mac-Shipping` |
| Android | extracts `jni/<arch>` from the static-stdc++ `aar` into `.android_build_tmp/`, links `EOSSDK` |
| iOS | only `arm64`; copies `EOSSDK.xcframework` into the plugin bin dir and links `-framework EOSSDK` + `AuthenticationServices` |

Adding a platform means: a new `_configure_<platform>()`, a new entry in
`_copy_platform_dependencies()`, and a manifest `[libraries]`/`[dependencies]`
entry. All three, or the plugin loads but cannot reach the SDK at runtime.

---

## `build_profile.json`

```json
{"enabled_classes": ["Object", "Engine", "MainLoop", "RefCounted", "WeakRef",
  "EditorExportPlugin", "EditorExportPlatform", "EditorPlugin",
  "MultiplayerPeerExtension", "OS", "ProjectSettings", "FileAccess", "DirAccess"]}
```

Restricts which godot-cpp classes are compiled in. This is what keeps the build
tractable given ~25k lines of generated code.

**Adding a Godot API to hand-written C++ requires adding its class here**, or the
build fails on an incomplete-type error inside godot-cpp. Symptoms look like a
godot-cpp problem; the fix belongs in this file.

Verified against the current workflows: `.github/actions/build-extension` passes `build_profile`
for both `template_release` builds, and
`.github/actions/generate_documents_and_recompile` passes it for its
`template_debug` *and* `template_release` compiles. So every CI build is
class-restricted.

What is **not** restricted: the README's debug recipe
(`scons platform=windows target=template_debug debug_symbols=yes`) omits
`build_profile` and therefore compiles the full godot-cpp surface. A class that
is missing from `build_profile.json` will build fine with that command and then
fail in CI. Always reproduce CI failures with the profile passed.

---

## Versioning

`./version` holds a single line (`v0.6.1-dev`). It is:

- read by `_update_manifest_file()` into both manifests,
- used by CI for artifact naming (`BUILD_VERSION=$(head -n 1 ./version)`),
- **not** consumed by the C++ code.

`compatibility_minimum` is derived, not stored: `_get_min_compatible_version()`
returns `"4.3"` when godot-cpp provides the `GodotCPPDocData` builder, else
`"4.2"`. Do not hard-code it in the manifests.

---

## Demo Project

`demo/` is a real Godot project used to exercise the plugin
(`demo/scenes/main/*.gd`). Notes:

- `demo/addons/gd-eos/` is the **packaging target**, not a library — the build
  writes into it. Treat it as output.
- `README.md`, `README.zh.md`, `LICENSE` under `demo/addons/gd-eos/` are copies
  produced by `_copy_readme_files()`, with image paths rewritten from
  `(demo/addons/gd-eos/` to `(`. They are gitignored.
- CI packages this directory verbatim via `misc/copy_dir.py`.

---

## Formatting

`.clang-format` (LLVM base) is enforced by `pre-commit`
(`.pre-commit-config.yaml` → `ssciwr/clang-format-hook` v16.0.2).

Notable settings: 4-space indent, `ColumnLimit: 0` (no wrapping), tabs disabled,
`IndentCaseLabels: true`, `Cpp11BracedListStyle: false`, C++17.

There is **no** Python formatter hook. Match surrounding style in
`tools/binding_generator/` by hand.

---

## Forbidden Patterns

| Don't | Why |
|---|---|
| Read the EOS SDK version with `#if` in C++ | `_EOS_VERSION_MIN_VERSION` in `core/utils.h` is the mechanism |
| Bypass `skip_32bit` for a new platform | SDK has no 32-bit binaries past 1.18.1.2 |
| Add a generated artifact without `env.Clean` registration | Survives `scons -c`, confuses incremental builds |
| Hard-code `compatibility_minimum` | It is derived from godot-cpp capabilities |
| Move the `.gdextension` manifests out of Git | CI reads and packages them; fresh checkout breaks |
| Add a Godot class to C++ without `build_profile.json` | Builds with the README debug command, fails in every CI build |
| Assume the README debug command sees the same godot-cpp API as CI | Only the README command omits `build_profile` |
