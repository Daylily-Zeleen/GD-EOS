# 类型化 Callable 回调绑定

## Goal

让 C++ 调用方能向 EOS 接口方法直接传入可调用对象（lambda / 函数指针），而不必手工构造 `Callable`；同时保证 GDScript 侧的 `Callable` API 面完全不变。

## Requirements

### R1 类型化重载

所有当前接收 `const Callable &` 的生成方法，都提供同名模板重载，接受可调用对象：

```cpp
// 现有（保持可用）
Signal ret = auth->auth_login(creds, scope_flags, login_flags, Callable());
// 新增
auth->auth_login(creds, scope_flags, login_flags, [](const auto &info) { ... });
```

### R2 回调形参与返回类型由 SDK 推导

- `CallbackInfo` 形参类型取自 EOS 回调 typedef 的实际参数，不硬编码、不手写特例表。
- 回调返回类型取自同一 typedef：`void` 回调产出 `void`，非 `void` 回调（SDK 中共 4 个）产出其真实返回类型。
- 展开型回调（结构体字段被摊平为多个基础类型参数）同样必须支持，不得跳过。

### R3 类型化重载不发射信号

类型化重载只在用户传入的可调用对象上调用一次，不触发 `emit_signal`，不产生 `Signal` 对象。

### R4 GDScript API 面不变

- 现有方法在 GDScript 侧的签名（返回 `Signal`、形参 `Callable`）逐字节不变。
- `ClassDB::bind_method` 的注册数量与参数列表不变。
- 现有 C++ 调用点无需修改即可继续编译。

### R5 覆盖范围

一次性覆盖全部需要 Callable 的位置，不分阶段：

| 位置 | 说明 |
|---|---|
| 标准回调接口方法 | `gen/include/interfaces/*.h` |
| 句柄类回调方法 | `gen/include/handles/*.handles.h` |
| `add_notify_*` | 返回 `Ref<EOSNotification>` |
| 文件传输 | `read_file` / `write_file` / `update_file` |
| `set_user_pre_logout_callback` | 回调非 `void` 返回 |
| `set_logging_callback` | `EOS_LogMessageFunc`，无 CallbackInfo 结构体 |

### R6 不支持的形式必须给出可理解错误

- 有捕获的 lambda：编译失败，错误需指向签名不匹配。
- `[](auto &&)` 形式的泛型 lambda：编译失败。原因是转换运算符无法推导唯一的目标类型，而非引用折叠。

### R7 头文件不得污染调用方命名空间

生成的头文件不得在全局或类作用域引入 `using namespace`。所需的辅助设施只在函数块作用域内引入。

### R8 生成代码不得成倍膨胀

同一次 EOS 调用只允许存在一份源码级实现。不得为「发信号」与「不发信号」两条路径各复制一份方法体。

## Acceptance Criteria

- [x] 全部需要 Callable 的方法都具备类型化重载：接口方法 139 个、句柄类 2 个，覆盖 27 个接口文件；`set_logging_callback` 另有独立重载。
- [x] 展开型回调（如 `cancel_login`）的类型化形式可编译并调用；字段摊平后枚举映射为 `int64_t`。
- [x] 非 `void` 返回回调（`set_user_pre_logout_callback`）的类型化形式可编译，回调返回 `int64_t`、方法返回 `EOS_EResult`。
- [x] 文件传输方法（返回 `Ref<...FileTransferRequest>`）的类型化形式可编译。
- [x] 以下写法全部编译通过：完全显式 lambda、`const auto &`、`auto`、`auto &`、函数指针、`Callable` 本身。
- [x] 有捕获 lambda 与 `[](auto &&)` 均以编译错误失败，错误信息指向 `is_convertible_v` 条件未满足。
- [x] GDScript 侧 `bind_method` 数量 496，与改动前一致；`decltype(&EOSAuth::auth_login<true>)` 的返回类型 `static_assert` 确认为 `Signal`。
- [x] 生成头文件中 `using namespace` 全局出现次数为 0；内联方法体内有 140 处块作用域 using。
- [x] 删除全部 `.obj` 与 `.sconsign.dblite` 后全量重编，`libgdeos` 与 `libgdeos_editor` 均零错误产出。
- [x] 连续生成两次，输出文件哈希一致。
- [x] 单个回调方法体只出现一次；`_typed_` / `_no_emit` / `_impl` 残留计数为 0。
- [x] 默认（不传开关）：类型化重载 0 个，方法体在 `.cpp`，全量重编零错误。
- [x] `generate_typed_callable_bindings=yes`：类型化重载 141 个，方法体内联进头文件，全量重编零错误。

### R9 生成开关

新增 SCons 选项 `generate_typed_callable_bindings`，**默认关闭**。

- 关闭时：生成结果与改动前完全一致，无模板重载，方法体在 `.cpp`。
- 开启时：生成类型化模板重载，方法体内联进头文件。

```bash
scons platform=windows arch=x86_64 target=template_release generate_typed_callable_bindings=yes
```

## Constraints

- 语言标准固定为 C++17（`thirdparty/godot-cpp/tools/common_compiler_flags.py`），不可使用 concepts / `requires`。
- 不得修改 GDScript 侧的 API 面。
- 不得引入自定义 `CallableCustom`。
- 绕过 `Variant` 装箱不在本次范围。

## Notes

- Keep `prd.md` focused on requirements, constraints, and acceptance criteria.
- Lightweight tasks can remain PRD-only.
- For complex tasks, add `design.md` for technical design and `implement.md` for execution planning before `task.py start`.
