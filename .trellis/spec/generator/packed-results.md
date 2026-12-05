本文件说明 EOS 多返回值 API 如何映射为 `EOSPackedResult` 派生类，以及生成器在这条路径上的约定。

# Packed Results — Multi-Value Return Mapping

> How EOS `EOS_EResult` + out-parameter APIs become a single Godot object.

**Scope**: `gd_eos/include/core/eos_struct.h`,
`tools/binding_generator/generator/packed_result_generator.py`,
`tools/binding_generator/generator/handle_generator.py::_make_packed_result`,
and everything under `gd_eos/gen/{include,src}/packed_results/`.

---

## The Problem

Most EOS APIs do not return data directly. They look like:

```c
EOS_EResult EOS_Lobby_CopyLobbyDetailsHandle(
    EOS_HLobby Handle,
    const EOS_Lobby_CopyLobbyDetailsHandleOptions* Options,
    EOS_HLobbyDetails* OutLobbyDetailsHandle);
```

GDScript has no out-parameters. The generator therefore emits a **result class**
per method, deriving from `EOSPackedResult`, carrying:

- `result_code: EOS_EResult` — always present when the C function returns `EOS_EResult`
- one property per out-parameter

Example (`gd_eos/gen/src/packed_results/eos_anticheatclient.packed_results.cpp`):

```cpp
_DEFINE_SETGET(EOSAntiCheatClient_GetSystemRequirementStatusResult, requirement_status)
_DEFINE_SETGET(EOSAntiCheatClient_GetSystemRequirementStatusResult, reason)
_DEFINE_SETGET(EOSAntiCheatClient_GetSystemRequirementStatusResult, result_code)
void EOSAntiCheatClient_GetSystemRequirementStatusResult::_bind_methods() {
    _BIND_BEGIN(EOSAntiCheatClient_GetSystemRequirementStatusResult);
    _BIND_PROP_ENUM(result_code, EOS, Result)
    _BIND_PROP_ENUM(requirement_status, EOSAntiCheatCommon, AntiCheatClientSystemRequirementStatus)
    _BIND_PROP(reason)
    _BIND_END();
}
```

GDScript usage: `var r := lobby.copy_lobby_details_handle(opts); if r.result_code == EOS.Result.EOS_Success: ...`

---

## When A Packed Result Is Emitted

`packed_result_generator.gen_packed_result_type()` decides. The method must:

1. not end with `Release`,
2. not be in `is_need_skip_method`,
3. not be `deprecated`,
4. have at least one out-parameter (`is_out_param_name` = `Out*` / `InOut*` / `bOut*`).

Special cases **bypass** the result class and return a converted value directly
(`_make_packed_result` early-returns and appends to
`r_need_convert_to_return_value`):

| Shape | Result |
|---|---|
| `void` + exactly 1 out-param | that value |
| `void` + 2 out-params that are `(char*, int32_t*)` or `(void*, int32_t*)` | `String` / `PackedByteArray` |
| `EOS_EResult` + 1 out-param that is a handle (non-array) | `Ref<<HandleClass>>` (e.g. `Ref<EOSProductUserId>`), error logged via `ERR_FAIL_COND_V_MSG` |
| `EOS_EResult` + 1 out-param that is a struct | `Ref<<StructClass>>` (derives from `EOSStruct`) |
| `EOS_EResult` + 1 `char*` out-param | `String` |
| `EOS_EResult` + 2 out-params `(char*, int32_t*\|uint32_t*)` where the second is named `...Length` | `String` |

Note the 2-out-param forms require the second parameter to be **named**
`...Length`; the `EOS_EResult` variant additionally accepts `uint32_t*`, while
the `void` variant only accepts `int32_t*`. That asymmetry is real in the code —
do not "harmonise" it without checking every affected method.

Knowing this table matters: adding an out-parameter to a method can silently
change whether it returns a result object or a plain value — a **public API
change** in GDScript.

---

## Out-Parameter → Property Mapping

Per out-param `OutFoo` → property `foo` (`strip_out_param_prefix` + `to_snake_case`).
The property type is chosen by the generator's `elif` chain:

| C type | Property type | Bind macro |
|---|---|---|
| `EOS_H*` handle | `Ref<<HandleClass>>` deriving from `EOSHandle` | `_BIND_PROP_OBJ` |
| struct / struct-ptr | `Ref<<StructClass>>` (derives from `EOSStruct`) | `_BIND_PROP_OBJ` |
| enum | `EOS<E>` | `_BIND_PROP_ENUM` |
| enum flags | `BitField<E>` | `_BIND_PROP_BITFIELD` |
| `EOS_Bool` | `bool` | `_BIND_PROP_BOOL` |
| `char*` | `String` | `_BIND_PROP` |
| `void*` + length | `PackedByteArray` | `_BIND_PROP` |
| socket id | `String` | `_BIND_PROP` |
| numeric | `int32_t` / `uint32_t` / `int64_t` / `uint64_t` / `float` | `_BIND_PROP` |
| anything else | `print_stack_and_exit(...)` | — |

The final `else` **aborts generation**. This is intentional: an unknown out-param
shape must fail loudly rather than emit `Variant`.

---

## String Out-Parameters — Two Shapes

This is the part that has broken before. There are two distinct C signatures:

### A. Buffer followed by a length out-param

```c
EOS_EResult EOS_EpicAccountId_ToString(EOS_EpicAccountId Id, char* OutBuffer, int32_t* InOutBufferLength);
```

Handled by the `arg_type == "char*" and next is (*int32_t* | *uint32_t*) and name ends with "Length"`
branch in both generators. Uses a fixed-size stack buffer sized by the
`EOS_*_MAX_LENGTH` / `*_BUFFER_SIZE` macro, plus a `EOS_LimitExceeded` retry path
(`_gen_str_retry_lines`) that `memnew_arr`s a correctly-sized buffer.

### B. Buffer whose length lives in `Options`

```c
EOS_EResult EOS_AntiCheatClient_GetSystemRequirementStatus(
    EOS_HAntiCheatClient Handle,
    const EOS_AntiCheatClient_GetSystemRequirementStatusOptions* Options,
    EOS_EAntiCheatClientSystemRequirementStatus* OutRequirementStatus,
    char* OutReason);                       // length = Options.OutReasonLength
```

Added in EOS SDK 1.20. Handled by a **separate** branch
(`handle_generator._make_packed_result`) that:

1. Looks up `f"{arg_name}Length"` in the Options struct fields
   (`get_struct_fields(options_type)`),
2. Falls back to `get_str_result_max_length_macro(method_name)` when absent,
3. Allocates `LocalVector<char>` sized `length + 1` and passes `.ptr()`.

```python
r_prepare_lines.append(f"\tLocalVector<char> {arg_name}_buffer;")
r_prepare_lines.append(f"\t{arg_name}_buffer.resize({buffer_size_expr} + 1);")
r_call_args.append(f"{arg_name}_buffer.ptr()")
```

Emits:

```cpp
Options.OutReasonLength = ...;   // comes from the flattened method argument
LocalVector<char> OutReason_buffer;
OutReason_buffer.resize(Options.OutReasonLength + 1);
EOS_EResult result_code = EOS_AntiCheatClient_GetSystemRequirementStatus(
    m_handle, &Options, &OutRequirementStatus, OutReason_buffer.ptr());
// ...
ret->reason = String::utf8(OutReason_buffer.ptr());
```

**When adding a `char*` out-param**, decide which shape applies by reading the
declaration in `thirdparty/eos-sdk/SDK/Include/eos_<module>.h`. Do not assume the
length out-param is present — that assumption is exactly what broke.

---

## The `decay_eos_type` Dependency

`packed_result_generator` calls `decay_eos_type(arg_type)` to classify each
out-param. Any defect there corrupts the emitted property type. The historical
failure:

```
'char *' --decay_eos_type--> 'har'      # buggy str.lstrip("const")
'char *' --decay_eos_type--> 'char'     # correct regex form
```

produced `har reason;` in the header. If generated properties have implausible
type names (truncated, missing first letters), suspect
`utils/naming.py::decay_eos_type` first.

---

## `result_code` Handling

- Emitted only when the C return type is `EOS_EResult`. A `void`-returning method
  with out-params gets no `result_code` property.
- Assigned after the call: `ret->result_code = result_code;`
- `EOS::_set_last_result_code(result_code)` is called when the method also needs
  to update the global, so `EOS.get_last_result_code()` stays consistent with the
  packed result.

---

## Registration

Packed result classes are registered through a generated macro aggregate:

```cpp
#define REGISTER_PACKED_RESULTS_<MODULE>()\
    GDREGISTER_ABSTRACT_CLASS(godot::eos::EOSAntiCheatClient_GetSystemConfigResult)\
    ...
```

`remove_backslash_of_last_line()` strips the trailing `\` from the final line.
Do not hand-write this macro — it is assembled by
`packed_result_generator.gen_packed_results()`.

They are registered as **abstract** classes (no direct instantiation from
GDScript); instances come from the API call.

---

## Verifying A Change In This Area

```bash
# 1. Regenerate and build
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json

# 2. Inspect the emitted property types
grep -n "_DEFINE_SETGET" gd_eos/gen/src/packed_results/eos_<module>.packed_results.cpp

# 3. Confirm no corrupted type names
grep -rnE "\bhar\b|\bunsi\b|\bin[0-9]" gd_eos/gen/ | head

# 4. Confirm the header compiles standalone
grep -n "GDCLASS" gd_eos/gen/include/packed_results/eos_<module>.packed_results.h
```

---

## Forbidden Patterns

| Don't | Why |
|---|---|
| Assume a `char*` out-param has a following length param | SDK 1.20 introduced the `Options`-length form |
| Emit `Variant` for an unclassified out-param | Hides breakage; the generator aborts instead |
| Hand-add a `_DEFINE_SETGET` line to a generated `.cpp` | Regenerated every build |
| Change out-param classification without re-reading the C declaration | The `elif` chain order determines the emitted type |
| Forget `_BIND_PROP_* ` for a new property kind | Property is settable in C++ but invisible in GDScript |
