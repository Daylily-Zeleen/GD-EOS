本文件说明 EOS SDK 绑定代码生成器的分层架构、数据流与扩展方式，是修改生成逻辑前必读的规范。

# Binding Generator Guidelines

> The Python generator that turns EOS C headers into Godot GDExtension bindings.

**Scope**: `tools/binding_generator/` (~6.4k lines of Python) and `tools/gd_eos.py`
(the SCons integration).

This is the **real source** of the project. `gd_eos/gen/` is its output.

---

## Why This Layer Matters Most

| Area | Lines |
|---|---|
| Generator (Python) | ~6,400 |
| Hand-written C++ | ~4,300 |
| Generated C++ | ~25,100 |

Nearly all behavior visible from GDScript is produced here. A one-line change in
the generator can alter hundreds of generated methods. Treat it accordingly:
**a generator change is never a one-line change in terms of risk.**

---

## Pipeline

```
thirdparty/eos-sdk/SDK/Include/*.h
        │  parser/header_parser.py        parse C decls
        ▼
    models/  (Arg, Method, Callback, Enum, Struct, Handle, FileInfo, ...)
        │  resolver/handle_resolver.py    attach methods→handles, files→interfaces
        ▼
    context.py  (global mutable state: structs, handles, interfaces, variant_unions, ...)
        │  generator/*.py                 emit files per interface
        ▼
gd_eos/gen/{include,src}/...
        │  main.py: gen_all_in_one()      REGISTER_EOS_CLASSES() macros
        ▼
        + generator/union_generator.py   → core/variant_union_conversions.inl
```

Entry points:

- `binding_generator.main.generate_bindings()` — full run
- `binding_generator.main.main(argv)` — CLI (`min_field_count_to_expand_input_structs=...`)
- Invoked by SCons via `tools/gd_eos.py::_generate_bindings`

`main.generate_bindings()` sequence (read this before adding a generator):

1. Create output dirs (`enums/`, `structs/`, `packed_results/`, `handles/`, `interfaces/`)
2. `parse_all_file()`
3. `collect_variant_union_infos()`
4. `preprocess_docs()`
5. `for fbn in generate_infos: gen_files(...)`
6. `gen_all_in_one()`
7. `_gen_variant_union_inl()`

**If you add a new artifact type, register it in step 5–7.** Anything produced
outside this sequence will not be cleaned by `scons -c` and will linger.

---

## Module Responsibilities

All paths in this table are relative to `tools/binding_generator/`.

| Module | Responsibility | Do not put here |
|---|---|---|
| `parser/header_parser.py` | C header text → model objects | Godot-specific naming |
| `resolver/handle_resolver.py` | Group methods/callbacks under the right handle, resolve includes, cross-link `release_methods` | Code emission |
| `models/__init__.py` | Pure dataclasses describing parsed EOS constructs | Logic, conditionals |
| `context.py` | The single global mutable state shared by all phases | Derivation, file I/O |
| `utils/type.py` | Type predicates (`is_struct_type`, `is_handle_type`, `remap_type`, ...) and struct/union collection | Emission strings |
| `utils/naming.py` | All name conversions (`to_snake_case`, `decay_eos_type`, `convert_enum_type`, ...) | Type classification |
| `generator/*.py` | Emit C++ text | Parsing |
| `doc/doc_processor.py` | Doc comment extraction and reflow into Godot XML | Emitting C++ |

---

## Global State Discipline

`context.py` is a **module-level mutable singleton**. This is the project's
actual design — do not refactor it into a class hierarchy as a drive-by change.

Implications you must respect:

- **Generation is not re-entrant.** One process, one run.
- **Order of collection affects results.** `collect_variant_union_infos()` clears
  and rebuilds `variant_unions`; anything cached from a previous shape is stale.
- **Caches in `utils/type.py` persist across runs within a process**
  (`_decay_eos_type_cache`, `_callback_types_cache`, `_method_to_macro_cache`,
  `_struct_api_macro_cache`). When testing generator changes in a REPL, run each
  experiment in a fresh process. Stale caches produced a false "it works" result
  during the union-dispatch fix.

---

## Naming Conventions (`utils/naming.py`)

All naming logic is centralised here. Never inline a rename in a generator.

Key functions:

| Function | Purpose |
|---|---|
| `to_snake_case` | `EOS_AntiCheatClient_BeginSession` → `begin_session`; also strips Hungarian prefixes and handles acronyms |
| `decay_eos_type` | Strip `const`/`struct`/`enum`/`class`/`volatile` and trailing `*`/`&` |
| `convert_enum_type` | `EOS_EAntiCheatClientMode` → `AntiCheatClientMode` |
| `convert_handle_class_name` | `EOS_HLobby` → `EOSLobby` |
| `convert_interface_lower` | Directory/file stem for an interface |
| `convert_method_name` | **The GDScript-visible method name.** `EOS_Lobby_CreateLobby` → `create_lobby`, with same-handle dedup (see below) |
| `strip_out_param_prefix` | `OutReason` → `reason` |
| `is_out_param_name` | `Out*` / `InOut*` / `bOut*` detection |

### `convert_method_name` — the dedup rule, and the bug it caused

This is the single source of truth for every method name a GDScript user types.
It takes the last `_`-segment of the EOS symbol (`EOS_Auth_Login` → `Login`) and
then checks the **same handle** for a collision, because two methods on one
interface may otherwise collide.

The collision test must compare the **final segment for equality**:

```python
if m.rsplit("_", 1)[1] == candidate_method_name:   # correct
```

**Never** use `endswith` here:

```python
if m.endswith(candidate_method_name):              # WRONG — shipped once
```

`EOS_Auth_CancelLogin.endswith("Login")` is `True`, so `EOS_Auth_Login` was
falsely judged to collide with `EOS_Auth_CancelLogin`. The candidate escalated
from `Login` to `AuthLogin`, and the public API became `EOSAuth.auth_login()`
instead of `EOSAuth.login()` — inconsistent with `EOSConnect.login()`, which has
no such sibling. See PR #35.

Suffix overlap is **not** a name collision. `Login` and `CancelLogin` are
different methods.

Only 5 symbols in the current SDK reach this dedup path:

| Method | Collides with | Same final segment? | Outcome |
|---|---|---|---|
| `EOS_Auth_Login` | `EOS_Auth_CancelLogin` | no | `login` (was `auth_login`) |
| `EOS_EResult_ToString` | `EOS_ByteArray_ToString` | yes | `result_to_string` |
| `EOS_ByteArray_ToString` | `EOS_EResult_ToString` | yes | `byte_array_to_string` |
| `EOS_EApplicationStatus_ToString` | `EOS_EResult_ToString` | yes | `application_status_to_string` |
| `EOS_ENetworkStatus_ToString` | `EOS_EResult_ToString` | yes | `network_status_to_string` |

The `*_ToString` family genuinely collides (all would be `to_string`) and must
keep deduplicating. When touching this function, regenerate and diff the whole
tree — the blast radius is every public method name.

**It is also consumed by the doc processor and packed-result generator**, so a
name change is user-visible in three places at once: bindings, editor docs, and
result-class doc strings. Changing it is a breaking GDScript API change; update
`README.md` / `README.zh.md` samples in the same PR.

### `decay_eos_type` — the bug that shipped

**Correct** (`utils/naming.py`):

```python
_TYPE_LEADING_QUALIFIERS = re.compile(r"^(?:const\s+|struct\s+|enum\s+|class\s+|volatile\s+)+")
_TYPE_TRAILING_POINTERS = re.compile(r"[\s*&]+$")
```

**Never** write `t.lstrip("const")`. `str.lstrip(chars)` removes a *character
set*, so `"char *"` becomes `"har"` — the `c` and `h` get eaten. This reached CI
and produced uncompilable output.

Use `removeprefix` / `removesuffix` / regex. Concern the same about
`str.strip("...")` and `str.rstrip("...")` anywhere in the generator.

---

## Type System (`utils/type.py`, ~1.2k lines)

The largest and most central module. It answers "what kind of C type is this?"

Core predicates used everywhere:

```python
is_struct_type / is_handle_type / is_pure_handle_type / is_handle_arr_type
is_enum_type / is_enum_flags_type / is_callback_type
is_str_type / is_str_arr_type / is_internal_struct_field / is_internal_struct_arr_field
is_arr_field / is_socket_id_type / is_special_builtin_type
```

`remap_type(type, field, ...)` performs the EOS→Godot type name mapping.
It is **field-aware** — the same C type can map differently depending on the
field name (`condition_remap` table). When adding a mapping, prefer extending
`simple_remap` / `condition_remap` over special-casing in a generator.

### Optional outer parameters

Several predicates accept an optional struct name (`struct_name=""`) used for
disambiguation when a field type collides across structs. If you call such a
predicate from a new site, pass the struct name when you have it.

---

## Emitting Code — Rules

1. **One generator per artifact kind.** `struct_generator`, `handle_generator`,
   `interface_generator`, `enum_generator`, `packed_result_generator`,
   `union_generator`, `all_in_one_generator`.
2. **Build line lists, never string-concatenate while emitting.** The convention
   is `r_h_lines: list[str]`, `r_cpp_lines: list[str]`, then `"\n".join(...)`.
   This is what makes trailing-backslash macro assembly tractable
   (`remove_backslash_of_last_line`).
3. **Fail loudly on unsupported shapes.** The codebase uses
   `print_stack_and_exit(f"[<module>] 不支持的...")` and `assert_condition(...)`.
   Silently emitting a placeholder `Variant` is **not** the convention — it hides
   breakage until a user compiles. Match this:
   ```python
   print_stack_and_exit(f"[packed_result_generator] 不支持的字符串类型输出参数: 方法 '{method_name}', 参数 '{arg_name}'")
   ```
4. **Prefix every diagnostic with the module name** in brackets. This is how the
   team locates which generator broke.
5. **Generated headers include their own dependencies.** Each `*.structs.h` emits
   `<core/eos_struct.h>` and the matching EOS `_types.h`; each
   `*.packed_results.h` emits `<core/eos_struct.h>` (where `EOSPackedResult`
   now lives) plus the matching `.structs.h`; each `*.handles.h` emits
   `<core/eos_handle.h>`. Do not rely on transitive includes.

   One deliberate exception: sub-interface headers (`eos_anticheatclient_interface.h`,
   `eos_anticheatserver_interface.h`) get `EOSInterfaces` transitively through
   `eos_anticheatcommon_interface.h`, because they derive from
   `EOSAntiCheatCommon` rather than directly from `EOSInterfaces`. They compile
   only because of that include graph — if you ever change the AntiCheat
   interface hierarchy, re-check those two.

### Determinism — mandatory

Generated output must be a pure function of the SDK headers.

- **Sort before emitting.** Iterate `sorted(...)`, never a raw `dict`/`os.listdir`
  order that could differ between filesystems.
- Windows and Linux return directory entries in different orders. This has
  already produced one platform-only compile failure.
- `variant_unions`, `generate_infos`, and handle lists are dicts whose insertion
  order follows parse order — sort at the emission site if order is observable.

---

## Variant Unions — A Worked Example of the Hard Case

`generator/union_generator.py` emits
`gd_eos/gen/include/core/variant_union_conversions.inl`, the
`variant_to_eos_union` / `eos_union_to_variant` templates.

The subtlety: an EOS "variant union" is an anonymous C union paired with a
companion type enum (`Value` + `ValueType`). Several structs share one enum by
`typedef`:

```
EOS_EAttributeType            ← real enum
EOS_ELobbyAttributeType       ← typedef of the above
EOS_ESessionAttributeType     ← typedef of the above
```

In C++ **these are the same type**. But the anonymous unions differ:

| Struct | Union members |
|---|---|
| `EOS_Lobby_AttributeData` | `AsInt64, AsDouble, AsBool, AsUtf8` |
| `EOS_Sessions_AttributeData` | `AsInt64, AsDouble, AsBool, AsUtf8` |
| `EOS_AntiCheatClient_PersistentSettingValue` | `AsInt64, AsBool, AsUtf8` — **no `AsDouble`** |
| `EOS_AntiCheatCommon_LogEventParamPair` | `ClientHandle, String, UInt32, Int32, UInt64, Int64, Vec3f, Quat, Float` |

`EOS_AntiCheatCommon_ClientHandle` is a `void*` in the SDK, but
`union_generator._BASIC_C_TYPE_RULES` maps it to `Variant::INT` through
`int_to_handle` / `handle_to_int`, matching how every struct field of that type
is exposed. Mapping it to `Variant::OBJECT` — as it once was — produced an
`Object*` where EOS expects an opaque handle. Because that direction
(`to_variant`) for `LogEventParamPair` is never instantiated (the struct has no
`from_eos`), the mismatch and a `p_union->` typo both survived until the
per-union specializations were introduced.

Therefore dispatch **must not** be keyed on the enum. The current implementation
dispatches on the union's own type:

```python
def _union_type_expr(info: VariantUnionInfo) -> str:
    return f"decltype({info.struct_name}::{info.union_field_name})"
```

and `_group_by_union_type()` merges records by that expression and sorts the
result. `collect_variant_union_infos()` keys `variant_unions` by
`"<Struct>.<Field>"` so records cannot overwrite each other.

**Any new union type must keep both properties**: a unique key, and a dispatch
predicate that is not an enum typedef. Note also that
`EOS_PresenceModification_SetTemplateDataOptions` is declared in
`eos_presence_localized_types.h` — the emitted `.inl` references
`decltype(...)` of it, so the header must be reachable (it is, via
`core/utils.h`).

### Emission shape: one partial specialization per union

The `.inl` does **not** emit one big template function with an `if constexpr`
chain. It emits a primary declaration plus one `_UnionCodec` partial
specialization per union:

```cpp
template <typename UnionType, typename EOSUnion, void *Placeholder = nullptr>
struct _UnionCodec;

template <void *Placeholder>
struct _UnionCodec<EOS_ELobbyAttributeType, _VU_EOS_Lobby_AttributeData_Value, Placeholder> {
    static void to_eos(...);
    static Variant to_variant(...);
};
```

`variant_to_eos_union` / `eos_union_to_variant` stay plain forwarding functions.

The `void *Placeholder` parameter is load-bearing, not decorative:

- A **function** template cannot be partially specialized, and a **full**
  specialization's body is compiled eagerly — even if never called. An unused
  full specialization containing a broken expression fails the build.
- A class-template **partial** specialization's member function bodies are only
  instantiated on use, so an unused union cannot break the build.

Consequence: an unsupported (enum, union) pair is a **link error at the call
site** rather than silently falling through. And a bug in an unused union's
branch stays latent until something instantiates it — this is exactly how the
`p_union->{field}` typo survived: `EOSAntiCheatCommon_LogEventParamPair` has no
`from_eos`, so its `to_variant` was never instantiated. When you change a union
rule, grep for the struct's `_FROM_EOS_FIELD_VARIANT_UNION` usage to know
whether the reverse direction is actually compiled.

### Per-struct ambiguity never goes into the shared conversion

`EOS_AntiCheatCommon_LogEventParamPair.ParamValue` holds both a
`ClientHandle` and ordinary integers, and both map to `Variant::INT`, so the
variant alone cannot express intent. The `int_at_client_handle` flag is emitted
**into that struct's own `set_to_eos` / `set_from_eos`**, after/before the
generic conversion:

```python
# struct_generator.py
def _gen_union_flag_override(struct_type, field, snake_field_name) -> list[str]: ...
def _gen_union_flag_readback(struct_type, field) -> list[str]: ...
```

Both derive the handle field, enum member and type-field name from
`variant_unions["<Struct>.<Field>"]`, and both are gated on
`is_ambiguous_int_union()` — a generic predicate, not a struct-name check.

**Do not add parameters to `variant_to_eos_union` / `to_eos_data_union` /
`_TO_EOS_FIELD_VARIANT_UNION` for this.** They are shared by every union; a
per-struct flag there makes every future SDK ambiguity another parameter in the
common path. This was tried and reverted.

---

## Base Class Selection

`generator/struct_generator.py::_gen_struct` decides the base of every generated
struct; `utils/type.py::get_base_class` decides it for handles and interfaces.

```python
base_class = ""
if is_integrated_platform_init_option_type(struct_type):
    base_class = "EOSIntegratedPlatformInitOptions"
elif is_callback_info_type(struct_type):
    base_class = "EOSCallbackInfo"
elif struct_type.endswith("Options"):
    base_class = "EOSOptions"
else:
    base_class = "EOSStruct"
```

```python
def get_base_class(handle_type: str) -> str:
    if handle_type.startswith("EOS_HAntiCheat") and handle_type != "EOS_HAntiCheatCommon":
        return convert_handle_class_name("EOS_HAntiCheatCommon")
    elif "EOS" == handle_type or "EOS_HAntiCheatCommon" == handle_type or handle_type.removeprefix("EOS_H") in interfaces:
        return "EOSInterfaces"
    else:
        return "EOSHandle"
```

Hierarchy:

```
EOSStruct  (RefCounted)  ─┬─ EOSOptions ── EOSIntegratedPlatformInitOptions
                             ├─ EOSCallbackInfo
                             └─ EOSPackedResult
EOSHandle     (RefCounted)
EOSInterfaces (Object)
```

Rules:

- `struct_type.endswith("Options")` is a **name heuristic**, and it currently
  holds for the whole SDK: no `*CallbackInfo` ends in `Options`, and every
  `EOS_*_Options` struct is an input-parameter struct. If the SDK ever ships a
  `Result` or `CallbackInfo` whose name ends in `Options`, the order of the
  branches (`is_callback_info_type` before `endswith("Options")`) decides it —
  keep callback detection ahead of the suffix test.
- `is_callback_info_type()` scans **every callback of every handle** on each
  call. It is `O(handles × callbacks)` per struct and is currently called once
  per struct, i.e. quadratic over the SDK. It is fast enough today (~1.8 s
  end-to-end generation) because callbacks are a small fraction of the parse,
  but if generation time regresses, cache the set of callback arg types once
  instead of rescanning.
- Every base class must be registered as an abstract class in
  `gd_eos/src/register_types.cpp`. `EOSOptions`, `EOSCallbackInfo`,
  `EOSPackedResult`, `EOSHandle` and `EOSIntegratedPlatformInitOptions` are all
  registered there. A base missing from that list makes `is_class()` return
  false on derived types, which silently breaks `Object::cast_to<T>()` and
  `Variant::OBJECT` checks.
- `EOSPackedResult` used to live in its own header (`core/eos_packed_result.h`).
  It now lives in `core/eos_struct.h`, and
  `packed_result_generator` includes that header instead. Do not reintroduce a
  separate `eos_packed_result.h`.

---

## Adding Support for a New EOS API Shape

When the SDK introduces a call whose signature the generator has never seen, the
build breaks in generated code. Procedure:

1. **Reproduce.** Note the exact error and the generated file/line.
2. **Locate the branch.** Grep the generator for the type/pattern. The relevant
   site is usually a `elif` chain in `handle_generator._make_packed_result`,
   `struct_generator`, or `packed_result_generator`.
3. **Confirm with the real header**, not from memory:
   `thirdparty/eos-sdk/SDK/Include/eos_<module>.h`
4. **Add the branch**, preferring the most specific guard first.
5. **Regenerate and build.** Both the runtime and editor libraries.
6. **Check determinism**: regenerate twice, compare hashes.
7. **Check portability**: at minimum re-read the emitted code for members that
   exist in only one struct (the union pitfall above).

Real precedent — `char*` out-parameters with the length inside `Options`:

- `EOS_AntiCheatClient_GetSystemRequirementStatus(..., char* OutReason)` with
  `Options.OutReasonLength`
- `EOS_AntiCheatClient_GetPersistentSetting(..., char* OutValueStringBuffer)` with
  `Options.OutValueStringBufferLength`

The generator previously assumed `char*` out-params were always followed by a
`...Length` out-param. Both the generator branch
(`handle_generator._make_packed_result`) and the result-struct branch
(`packed_result_generator`) needed widening.

---

## SDK Header Preprocessing

Some EOS headers must be temporarily rewritten before parsing.
`binding_generator.main.preprocess()` comments out `#define EOS_HAS_ENUM_CLASS` in
`thirdparty/eos-sdk/SDK/Include/eos_base.h`, backing the original up to
`./.eos_base.h.bak`; `postprocess()` restores it.

Consequences:

- **Never commit `thirdparty/eos-sdk` with `eos_base.h` modified.** If a build is
  interrupted, run `git -C thirdparty/eos-sdk checkout -- SDK/Include/eos_base.h`.
- A stray `./.eos_base.h.bak` at the repo root means a run did not finish, and
  it is **not** gitignored, so it shows up as an untracked file. Delete it
  (after restoring the SDK header) rather than committing it.
- `postprocess()` runs even on `scons -c`; `preprocess()` is skipped then.

---

## Generator Options

Exposed as SCons variables (`tools/gd_eos.py::options`) and as CLI args in
`main.main`:

| Option | Default | Effect |
|---|---|---|
| `min_field_count_to_expand_input_structs` | 3 | Options structs with ≤N fields are flattened into individual method args |
| `min_field_count_to_expand_callback_structs` | 1 | Same for callback info structs |
| `assume_only_one_local_user` | false | Hides all `LocalUserId` fields and fills them internally |
| `generate_eos_bindings` | true | Skip generation entirely |
| `generate_typed_callable_bindings` | false | Also emit `template <typename F>` / `template <typename T, typename C>` overloads accepting lambdas and member-function pointers. Inlines those method bodies into the headers. |
| `reuse_eos_struct` | false | Defines `REUSE_EOS_STRUCT_ENABLED`; `EOSStruct::create<T>()` recycles instances returned by EOS instead of allocating fresh ones. |

`generate_typed_callable_bindings` has a generation-order constraint worth
knowing: the `<bool EmitSignal>` primary template must be emitted **before** the
two typed overloads, because their bodies call `name<false>(...)` and in-class
member lookup only sees already-declared overloads. Non-`Signal` return types
skip the template entirely — wrapping them causes clang-cl to crash in IR
generation (`cannot compile this l-value expression yet`). See PR #34.

`build_profile.json` restricts which godot-cpp classes are compiled in
(`enabled_classes`). Changing expansion thresholds changes the public GDScript
signature — treat it as an API change, not a tuning knob.

---

## Testing Generator Changes

**There is no test suite.** Verification is:

```bash
# 1. Regenerate + build both targets
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json

# 2. Inspect the emitted artifact directly
grep -n "AsDouble" gd_eos/gen/include/core/variant_union_conversions.inl

# 3. Determinism: generate twice, diff
python -c "import sys; sys.path.insert(0,'tools'); import binding_generator.main as m; m.generate_bindings(3,1,False)"
md5sum gd_eos/gen/include/core/variant_union_conversions.inl
```

A passing Windows build is **not** sufficient evidence of correctness — the
union-dispatch bug compiled on Windows while silently dropping a conversion path.

---

## Forbidden Patterns

| Don't | Why |
|---|---|
| `str.lstrip("const")` / `rstrip("...")` character-set stripping | Eats real characters (`char*` → `har`) |
| Emitting from unsorted dict/`os.listdir` iteration | Platform-dependent output |
| Keying lookups by an enum type that has typedef siblings | Silent overwrite; one struct's shape wins |
| `print()` a warning and emit `Variant` placeholder | Hides breakage until compile; use `print_stack_and_exit` |
| Adding a generator outside `generate_bindings()` | Not covered by `scons -c`, leaves stale files |
| Editing `gen/` to work around a generator bug | Overwritten on next build |
| Trusting cached results in a REPL | `utils/type.py` caches persist per process |
