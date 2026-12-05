本文件规定 GD-EOS 手写 C++ 代码的组织方式与实现约定，涵盖目录划分、Godot 类型映射、错误处理、生命周期与可移植性要求。

# C++ Runtime Guidelines

> How hand-written C++ in this project is organized and written.

**Scope**: `gd_eos/include/`, `gd_eos/src/`, `gd_eos_editor/include/`, `gd_eos_editor/src/`.
Everything under `*/gen/` is generated — see [Binding generator](../generator/index.md).

---

## Directory Layout

```
gd_eos/                      # runtime GDExtension (ships to players)
├── include/
│   ├── core/                # shared infrastructure, no EOS module ownership
│   │   ├── utils.h          # ~1000 lines of macros + templates (the heart of the project)
│   │   ├── eos_data_class.h # EOSDataClass / EOSOptions / EOSCallbackInfo / EOSPackedResult
│   │   ├── eos_handle.h     # EOSHandle base for every non-interface handle
│   │   ├── eos_interface.h  # EOSInterfaces base for interface singletons
│   │   └── eos_notification.h
│   ├── eos_multiplayer_peer.h
│   └── eos_packet_peer_mediator.h
├── src/
│   ├── core/                # implementations of the above
│   ├── eos_multiplayer_peer.cpp
│   ├── eos_packet_peer_mediator.cpp
│   └── register_types.cpp   # module entry point
└── gen/                     # GENERATED — do not edit

gd_eos_editor/               # editor-only GDExtension
├── include/
├── src/
│   └── register_editor_types.cpp
└── gen/                     # GENERATED — do not edit
```

Rules:

- **Header/source split is strict.** A class declared in `include/foo.h` has its
  implementation in `src/foo.cpp` at the mirrored path. The only exception is
  `core/utils.h`, which is intentionally header-only and macro-heavy.
- **`core/` means "no EOS module ownership".** Code in `core/` must not assume a
  specific EOS interface exists. It is infrastructure.
- **One class per file.** `eos_multiplayer_peer.h` holds
  `EOSMultiPlayerConnectionInfo`, `EOSMultiplayerPeer`, and their nested packet
  types — they are a single cohesive unit and never used separately.

---

## Namespacing

Everything runtime lives in `namespace godot::eos`. Editor code in
`namespace godot::eos::editor`.

- File endings use `}; //namespace godot::eos` (note: no space after `//` in
  newer files, `}; //namespace` in older ones — match the surrounding file).
- Internal helpers that must not be exposed go in `godot::eos::internal`
  (see `gd_eos/include/core/utils.h` line ~48).

---

## EOS Handle Wrapping

Raw EOS handles are `void*` typedefs. They are **never** exposed to GDScript
directly. Three mechanisms exist:

### 1. `HandleCache` — handle → Godot object, identity-preserving

`gd_eos/include/core/utils.h:62`. A `HashMap<HandleIntPtr, Ref<WeakRef>>`.

```cpp
template <typename EOSHandle, typename GDHandle>
static godot::Ref<GDHandle> HandleCache::get(EOSHandle p_handle);
```

Key consequences:

- The **same EOS handle always maps to the same GDScript object**. This is what
  makes `is_same()` / signal comparisons work for handles like `EOS_ProductUserId`.
- The cache holds `WeakRef`, so entries die with the Godot object. Dead entries
  are removed lazily on the next lookup.
- Use `HandleCache::get<T, GDClass>(handle)` instead of `memnew`-ing a wrapper
  manually. Constructing a wrapper directly breaks identity.

### 2. `handle_int_t<T>` — exposing handles as integers

`gd_eos/include/core/utils.h:36`:

```cpp
template <typename T>
using handle_int_t = std::conditional_t<sizeof(T) == 8, int64_t, int32_t>;
```

When GDScript needs to hold a handle it cannot keep a `Ref<>` for (e.g. inside a
`TypedArray`), pass `handle_int_t<T>` and convert with `int_to_handle` /
`handle_to_int`. Do not `reinterpret_cast` at the call site.

### 3. `_FROM_EOS_FIELD_PURE_HANDLE` — inline handle fields in structs

For EOS structs with a handle as a plain member. See
`gd_eos/include/core/utils.h`.

Currently only `EOS_AntiCheatCommon_ClientHandle` is classified as a
"pure handle" (`utils/type.py::is_pure_handle_type`, an explicit one-entry list).
It has **no wrapper class at all** — it is exposed to GDScript as a plain
integer everywhere, through `_FROM_EOS_FIELD_PURE_HANDLE` /
`_TO_EOS_FIELD_PURE_HANDLE` for struct fields and through `handle_int_t` for
method arguments. A former wrapper class `EOSAntiCheatCommon_Client` was deleted;
do not reintroduce one without also removing `is_pure_handle_type` and the
corresponding branches in `struct_generator` / `handle_generator` /
`packed_result_generator`.

**Integer/union ambiguity.** `EOS_AntiCheatCommon_LogEventParamPair.ParamValue`
is a union holding both a `ClientHandle` and ordinary integer members, so a
plain integer cannot express which one is meant. The generator therefore adds an
`int_at_client_handle` boolean property to that one struct and emits the
direction decision into **that struct's own `set_to_eos` / `set_from_eos`**, not
into the shared `variant_to_eos_union`. Keep it that way: the generic union
conversion must stay free of per-struct semantics, otherwise every new SDK
union with the same ambiguity forces another parameter through
`variant_to_eos_union`, `to_eos_data_union`, and `_TO_EOS_FIELD_VARIANT_UNION`.
The trigger is generic (`utils/type.py::is_ambiguous_int_union` — a union with
both a ClientHandle and integer members), not a hardcoded struct name.

---

## Type Mapping

The project maintains a strict, bidirectional mapping between EOS C types and
Godot types. Both directions live in `gd_eos/include/core/utils.h`:

- `to_godot_type<EosT, GdT>(value)` — EOS → Godot
- `to_eos_type<GdT, EosT>(value)` — Godot → EOS

### `gd_arg_t<T>` — the argument-passing rule

`gd_eos/include/core/utils.h:33`:

```cpp
template <typename T>
using gd_arg_t = std::conditional_t<!std::is_trivial_v<T> || (sizeof(T) > 8), const T &, T>;
```

Every generated getter/setter uses this:

```cpp
#define _DECLARE_SETGET(field)           \
    decltype(field) get_##field() const; \
    void set_##field(_ARG_TYPE(field) p_val);
```

Do not hand-write `const T&` or `T` parameters for EOS-mirrored types. Use
`gd_arg_t<T>` uniformly, otherwise generated and hand-written code signatures
diverge and Godot's method binder rejects them.

### `_DECLARE_SETGET*` macro families

`gd_eos/include/core/utils.h` defines the full family. Pick by **field type**:

| Macro | Use for |
|---|---|
| `_DECLARE_SETGET` / `_DEFINE_SETGET` | plain value types, enums, handles-as-int |
| `_DECLARE_SETGET_STR` | `CharString` fields exposed as `String` |
| `_DECLARE_SETGET_STR_ARR` | `LocalVector<CharString>` ↔ `PackedStringArray` |
| `_DECLARE_SETGET_STRUCT_PTR` | EOS struct with a `*` field, mapped to a `Vector3`-like Godot type |
| `_DECLARE_SETGET_TYPED` | `Ref<>` members (`Ref<X> get_x() const`) |
| `_DECLARE_SETGET_FLAGS` | bitfield types |
| `_DECLARE_SETGET_BOOL` | `EOS_Bool` → `bool` |
| `_DEFINE_SETGET_STR_SOCKET_ID` / `_STR_SOCKET_NAME` | fixed-size socket-name buffers, truncation logic included. **These have no `_DECLARE_` counterpart** — declare the pair by hand |

**Do not invent new SETGET macros inline.** If a new pattern is needed, add it to
`core/utils.h` next to its siblings so the convention stays in one place.

---

## Error Handling

The project uses Godot's `ERR_*` family exclusively. There is no exception
handling and no custom error type.

### Return-value validation macros

```cpp
ERR_FAIL_NULL_V_MSG(local_user_id, ERR_UNCONFIGURED, "Failed to create server. Local user id has not been set.");
ERR_FAIL_COND_V_MSG(_is_active(), ERR_ALREADY_IN_USE, "Failed to create client. Multiplayer instance is already active.");
ERR_FAIL_COND_MSG(gd_id_type::_get_local_native() != nullptr && ..., "Unexpected: ...");
```

(from `gd_eos/src/eos_multiplayer_peer.cpp:142-180`)

Conventions observed in the codebase:

- **Always use the `_MSG` variants** in new code. The message is user-facing and
  becomes part of the debugging trail.
- **Message style**: sentence, states the failed operation first, then the cause.
  `"Failed to create server. Local user id has not been set."` — not
  `"local_user_id is null"`.
- Return `ERR_UNCONFIGURED` when a required precondition (like login) is missing,
  `ERR_INVALID_PARAMETER` for bad input, `ERR_ALREADY_IN_USE` for double-init.

### EOS result codes

EOS APIs return `EOS_EResult`. Two patterns coexist:

**A. Packed-result methods** (generated, see
[generator](../generator/packed-results.md)) return a `Ref<EOSPackedResult>`
whose `result_code` field carries the status. No `ERR_FAIL` — the caller inspects
`result_code`.

**B. Direct `EOS_EResult` returns.** The generated method records the code into a
global:

```cpp
EOS::_set_last_result_code(result_code);
```

GDScript reads it back via `EOS.get_last_result_code()`. Defined by
`_CODE_SNIPPET_DECLARE_LAST_RESULT_CODE` at `gd_eos/include/core/utils.h:880`.

Rule: if your hand-written method calls an EOS API, call
`EOS::_set_last_result_code(result_code)` before returning. Skipping it leaves
`get_last_result_code()` stale and silently misleads callers.

### Callback-bridge failures

Callback trampolines print with `ERR_PRINT` and continue (they must not abort the
EOS callback thread). See `_EOS_USER_PRE_LOGOUT_CALLBACK` at
`gd_eos/include/core/utils.h:863`.

---

## Logging

There is **no logging framework**. Output goes through Godot's print family:

| Macro | When |
|---|---|
| `ERR_PRINT(vformat(...))` | recoverable but wrong (invalid directory, truncated name, unexpected callback payload) |
| `WARN_PRINT(vformat(...))` | caller used an unsupported option |
| `ERR_FAIL_*` | hard precondition failure, returns immediately |
| `print_line` / `print_verbose` | not used in this codebase — do not introduce them |

Conventions:

- Prefix user-visible EOS messages with `"EOS: "` when the message originates in
  shared infrastructure: `ERR_PRINT(vformat("EOS: Socket name \"%s\"'s length is greater than %d ..."))`
  (`gd_eos/include/core/utils.h:150`).
- Use `vformat`, never `String + String` concatenation.
- Warning text names what was substituted:
  `WARN_PRINT("EOSMultiplayerPeer does not support unreliable ordered. Setting to reliable instead.")`
  (`gd_eos/src/eos_multiplayer_peer.cpp:632`).

---

## Module Guards — Always Compile Out Cleanly

Every EOS module can be disabled at build time. Generated files are wrapped in
`#ifndef EOS_<MODULE>_DISABLED` (e.g. `eos_auth_interface.h:2` is
`#ifndef EOS_AUTH_DISABLED`).

Hand-written code that touches a module must use the **identical guard**:

```cpp
// gd_eos/src/register_types.cpp:3
#if !defined(EOS_P2P_DISABLED) && !defined(EOS_CONNECT_DISABLED)
#include "eos_packet_peer_mediator.h"
#endif
```

Note the `!defined(...) && !defined(...)` form when a feature spans two modules
(P2P needs Connect). Use `#ifndef X` only for a single-module dependency.

Failure mode if you forget: the default build succeeds, but a user building with
`EOS_AUTH_DISABLED` gets link errors for symbols that no longer exist.

---

## Object Lifecycle and Registration

- **Registration is centralised.** Runtime classes are registered in
  `gd_eos/src/register_types.cpp` at `MODULE_INITIALIZATION_LEVEL_SCENE`; editor
  classes in `gd_eos_editor/src/register_editor_types.cpp` at
  `MODULE_INITIALIZATION_LEVEL_EDITOR`. Never register a class from a
  constructor or a static initialiser.
- Generated registrations are pulled in via `REGISTER_EOS_CLASSES()` /
  `REGISTER_EOS_SINGLETONS()` macros emitted by the generator. Do not hand-list
  generated classes.
- **Singletons** are registered explicitly:
  ```cpp
  memnew(godot::eos::EOSPacketPeerMediator);
  Engine::get_singleton()->register_singleton(
      godot::eos::EOSPacketPeerMediator::get_class_static(),
      godot::eos::EOSPacketPeerMediator::get_singleton());
  ```
  A singleton must be de-registered and `memdelete`d in the matching
  `uninitialize` function.
- **`EOSDataClass` is the base for all EOS-mirrored data** and provides
  `to_dict()`. Derive from it (not `RefCounted`) for anything that mirrors an
  EOS struct.
- **Base-class hierarchy for generated types.** The generator picks the base
  from the EOS type name (`tools/binding_generator/utils/type.py::get_base_class`
  for handles/interfaces, `generator/struct_generator.py::_gen_struct` for
  structs). Do not hand-pick a different base in a generator branch:

  | Generated type | Base | Chosen by |
  |---|---|---|
  | Interface singleton (`EOSPlatform`, `EOSAntiCheatCommon`, …) | `EOSInterfaces` | `get_base_class` when the handle is `EOS`/`EOS_HAntiCheatCommon`/an interface name |
  | Ordinary handle (`EOSProductUserId`, `EOSEcom_HTransaction`, …) | `EOSHandle` | `get_base_class` fallback |
  | Struct ending in `Options` | `EOSOptions` | `_gen_struct` |
  | CallbackInfo struct (union arg of any callback) | `EOSCallbackInfo` | `is_callback_info_type` |
  | `EOSIntegratedPlatform_*InitOptions` | `EOSIntegratedPlatformInitOptions` | `is_integrated_platform_init_option_type` |
  | `*Result` packed result | `EOSPackedResult` | `packed_result_generator` |
  | Any other nested struct | `EOSDataClass` | `_gen_struct` fallback |

  `EOSOptions` / `EOSCallbackInfo` / `EOSPackedResult` all derive from
  `EOSDataClass`, and `EOSIntegratedPlatformInitOptions` derives from
  `EOSOptions`. `EOSHandle` / `EOSInterfaces` are separate roots
  (`RefCounted` / `Object`). Every one of them is registered as an abstract
  class in `gd_eos/src/register_types.cpp`; adding a new root without
  registering it there makes `is_class()` checks on derived types fail.
- **`_notification`**: use `NOTIFICATION_POSTINITIALIZE` for deferred setup that
  needs the full node tree (see `_EOS_PLATFORM_SETUP_TICK` at
  `gd_eos/include/core/utils.h:905`, which connects `process_frame` to
  `EOS_Platform_Tick`).

---

## Portability — The Lesson That Cost A Broken CI

This project has produced **platform-dependent generated output** more than once.
Related incidents:

- A `decay_eos_type` bug using `str.lstrip("const")` — a character-set strip, not
  a prefix strip — turned `"char *"` into `"har"`. Only surfaced when a new SDK
  version routed a type down that path.
- `variant_unions` was keyed by enum type, but `EOS_EAttributeType` is
  `typedef`-shared by three structs with different union members. Which struct
  won depended on `os.listdir` order — Windows and Linux disagreed.

Rules that follow from this:

1. **`str.lstrip` / `str.rstrip` with a string argument strips a character set,
   not a prefix/suffix.** Use `removeprefix` / `removesuffix` / regex.
2. **Never let file-iteration order affect generated output.** Sort before
   emitting.
3. **Test the generator's output on more than one platform** — or at minimum
   re-read the emitted `.inl`/`.h` for member access that only exists in one
   struct.
4. **When a C++ type is a typedef of another, it is the *same type* in the
   compiler's eyes.** `EOS_ELobbyAttributeType` and `EOS_EAttributeType` cannot be
   distinguished by `std::is_same_v`. Use the underlying anonymous-union type
   instead: `decltype(Struct::Field)`.

---

## Portability: Platform-Specific Code

- Windows needs `/ignore:4099` on the link line (see `SConstruct`
  `_configure_windows`) to silence a PDB warning.
- EOS SDK ≥ 1.18.1.2 dropped 32-bit Windows and Android. `SConstruct` hard-fails
  those targets — do not try to "fix" it in C++.
- `EOS_PresenceModification_SetTemplateDataOptions` lives in
  `eos_presence_localized_types.h`, **not** in `eos_presence_types.h`. It is
  conditionally included by version in `core/utils.h:16`.
- `MSC_VER` vs POSIX is handled via `STRNCPY_S` (`core/utils.h:116-118`). Use that
  macro instead of calling `strncpy_s` / `strncpy` directly.

---

## Forbidden Patterns

| Don't | Why |
|---|---|
| Edit anything under `*/gen/` | Overwritten on every build |
| Expose a raw `EOS_*` handle as an `int` without `handle_int_t` | Size mismatch on 64-bit vs 32-bit handles |
| `memnew` a handle wrapper directly | Breaks `HandleCache` identity |
| Use `const T&` instead of `gd_arg_t<T>` for mirrored fields | Signature mismatch with generated code |
| Throw exceptions or use `std::optional` for error signalling | The project is plain `ERR_FAIL_*` |
| Add `print_line` / `std::cout` | Not the project's output channel |
| Register classes outside `register_types.cpp` | Ordering and unload cleanup break |
| Guard a module with `#ifndef` when it spans two modules | Half-registered singletons |
