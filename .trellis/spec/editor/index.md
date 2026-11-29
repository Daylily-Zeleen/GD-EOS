本文件说明编辑器扩展（EditorPlugin 与 Android 导出插件）的实现约定，以及它们与运行时库之间的隔离要求。

# Editor Extension Guidelines

> Editor-only plugins: the tool menu and the Android export automation.

**Scope**: `gd_eos_editor/` (~293 lines of hand-written C++), built into
`libgdeos_editor.*` and loaded only by the Godot **editor**.

---

## Why It Is A Separate GDExtension

| | Runtime (`gd_eos/`) | Editor (`gd_eos_editor/`) |
|---|---|---|
| Entry symbol | `gdeos_library_init` | `gdeos_editor_library_init` |
| Init level | `MODULE_INITIALIZATION_LEVEL_SCENE` | `MODULE_INITIALIZATION_LEVEL_EDITOR` |
| Manifest | `gd-eos.gdextension` | `gd-eos-editor.gdextension` |
| Ships to players | yes | **no** |
| May include `editor_*.hpp` | no | yes |

This split is deliberate and must be preserved. `EditorPlugin`,
`EditorExportPlugin`, and `ProjectSettings` editor APIs **never** belong in
`gd_eos/`. If a runtime feature needs editor data, the dependency runs the other
way: the editor plugin reads/modifies the project, it does not get linked into
the runtime library.

Note that `SConstruct` builds the editor target from a **cloned, independent
environment** (`_build_gd_eos_editor` → `env.Clone()`) precisely so the EOS SDK
link flags of the runtime target do not leak into it.

---

## Entry Point

`gd_eos_editor/src/register_editor_types.cpp`

```cpp
void _initialize_gdeos_editor_module(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_EDITOR) return;
    // register ProjectSettings defaults
    GDREGISTER_INTERNAL_CLASS(eos::editor::EOSAndroidExportPlugin);
    GDREGISTER_INTERNAL_CLASS(eos::editor::EOSEditorPlugin);
    EditorPlugins::add_by_type<eos::editor::EOSEditorPlugin>();
}
```

Two conventions:

1. **Use `GDREGISTER_INTERNAL_CLASS`, not `GDREGISTER_CLASS`.** Editor classes are
   internal — they are not part of the public GDScript API and must not appear in
   the class reference.
2. **`uninitialize` must mirror `initialize`.** Every `EditorPlugins::add_by_type`
   has a matching `remove_by_type` in `_uninitialize_gdeos_editor_module`.

Project settings are registered with both `set_setting` (current value) and
`set_initial_value` (the value "reset to default" restores). Set both, or the
editor shows a stale default.

---

## Project Settings Keys

All key strings live in `gd_eos_defs.h` — never inline a settings key:

```cpp
#define EOS_PLATFORM_SPECIFIC_SETTING_ANDROID_INTERNAL_DIRECTORY "GD_EOS/platforms/android/optional_internal_directory"
#define EOS_PLATFORM_SPECIFIC_SETTING_ANDROID_EXTERNAL_DIRECTORY "GD_EOS/platforms/android/optional_external_directory"
#define EOS_PLUGIN_FOLDER "gd-eos"
```

Add new keys there. Scattering `"GD_EOS/..."` literals across `.cpp` files makes
renames unsafe and breaks the manifest/plugin-folder contract.

---

## EditorPlugin (tool menu)

`gd_eos_editor/src/eos_editor_plugin.cpp`

Pattern:

- Menu items are added in `_notification(NOTIFICATION_ENTER_TREE)` and removed in
  `NOTIFICATION_EXIT_TREE` (see `TOOL_MENU_ITEM_NAME`).
- The menu action is a private method (`_generate_env_template()`), not a bound
  method — there is no reason to expose it to GDScript.
- Version/entry constants such as `EOS_PLUGIN_FOLDER` must match the values used
  by the SCons post-processing step (`SConstruct::PLUGIN_FOLDER`) and the
  `.gdextension` manifests. Changing one without the others breaks plugin
  discovery.

---

## Android Export Plugin

`gd_eos_editor/src/eos_android_export_plugin.cpp` (174 lines) automates what the
README documents as manual steps. It is the most intricate editor file.

Overridden extension points:

| Method | Purpose |
|---|---|
| `_get_name()` | Plugin display name |
| `_supports_platform()` | Only Android |
| `_get_android_libraries()` | Injects the EOS `aar` as a Gradle `implementation files(...)` dependency |
| `_get_android_dependencies()` | Adds `androidx.appcompat`, `constraintlayout`, `security:security-crypto`, `browser`, `webkit` |
| `_export_begin()` | Injects `eos_login_protocol_scheme` into `res/values/strings.xml` |

### ClientId resolution order

This is a documented contract (README § Automatic Configuration) and must not be
reordered:

1. `res://.env` → key `CLIENT_ID`
2. System environment → `EOS_CLIENT_ID`
3. System environment → `CLIENT_ID`

Constants at the top of the file:

```cpp
static constexpr const char *CLIENT_ID_ENV_KEY = "CLIENT_ID";
static constexpr const char *EOS_CLIENT_ID_ENV_KEY = "EOS_CLIENT_ID";
```

The source of the resolved value is reported back to the user
(`r_cliend_id_source_msg`), e.g. `"CLIENT_ID" from "res://.env".` Keep that
diagnostic — when login fails on a device, this line is the first thing to check.

### Failure behavior

Missing ClientId is **not fatal**:

```cpp
ERR_PRINT("GD-EOS: Can't not find EOS ClientId to inject EOS login scheme. Please set \"CLIENT_ID=your_client_id\" in \"res://.env\", ...");
```

The export proceeds; login will fail at runtime. That matches the README
statement ("the build will otherwise proceed but login may fail"). Do not turn
this into an `ERR_FAIL` — it would block exporting a project that only uses
non-auth EOS features.

Note the pre-existing typo `"Can't not find"` — do not "fix" strings in passing
unless the change is about that string; it appears in user-facing logs that
existing bug reports quote.

---

## `.env` Template Generation

`_generate_env_template()` writes `res://.env` from a hard-coded template with
`CLIENT_ID=your_client_id`. Details that matter:

- It refuses to overwrite an existing `.env` (checks `FileAccess::open` result)
  and prints `GD-EOS: "res://.env" generated.` on success.
- The template contains documentation comments explaining the precedence order.
  Keep them in sync with `eos_android_export_plugin.cpp` — the `.env` file is what
  users actually read.

---

## Editor Docs (`doc_data`)

`gd_eos_editor/gen/doc_data/doc_data.cpp` is generated by godot-cpp's
`GodotCPPDocData` builder from `doc_classes/*.xml`. The build enables it only when
godot-cpp provides that builder (Godot ≥ 4.3); otherwise
`_get_min_compatible_version()` yields `"4.2"` and the manifest says so.

Do not hand-create `doc_classes/*.xml`. They are produced by running the editor
with `--doctool` (see `.github/actions/generate_documents_and_recompile`).

---

## Forbidden Patterns

| Don't | Why |
|---|---|
| Link editor APIs into `gd_eos/` | Ships editor symbols to players; breaks non-editor builds |
| Use `GDREGISTER_CLASS` for editor classes | They leak into the public class reference |
| Add `EditorPlugins::add_by_type` without `remove_by_type` | Plugin instance survives plugin reload |
| Inline a `"GD_EOS/..."` settings key | Breaks the single-source-of-truth in `gd_eos_defs.h` |
| Make a missing ClientId an `ERR_FAIL` | Blocks exports that do not use auth |
| Change `EOS_PLUGIN_FOLDER` in one place only | Must match `SConstruct::PLUGIN_FOLDER` and manifests |
| Hand-edit `gd_eos_editor/gen/` | Regenerated every build |
