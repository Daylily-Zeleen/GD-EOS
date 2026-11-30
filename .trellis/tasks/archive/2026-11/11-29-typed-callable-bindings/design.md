本文件是「类型化 Callable 回调绑定」的设计方案：让 C++ 调用方直接传入可调用对象，经 `callable_mp_static` 转为 `Callable` 复用现有链路，不引入自定义 `CallableCustom`。

# 设计：类型化 Callable 重载

## 目标

所有当前接收 `const Callable &` 的生成方法，都增加一个**模板重载**，使 C++ 调用方能直接传可调用对象：

```cpp
// 现状：只有这个
Signal auth_login(const Ref<EOSAuth_Credentials> &p_credentials,
                  const Callable &p_completion_delegate = {});

// 改后：这个也能用
auth.login(creds, [](const EOSAuth_LoginCallbackInfo &info) { /* ... */ });
```

已确定的约束：

| 项目 | 决定 |
|---|---|
| `CallbackInfo` 形参 | `const T &` |
| 返回类型 | 从 EOS SDK 的回调 typedef 推导，绝不手工分类 |
| 错误处理 | 原样复用现有宏路径 |
| 命名 | 同名重载 |
| 信号发射 | 模板重载**不发射信号**；返回类型随 `EmitSignal` 推导（`true`→`Signal`，`false`→`void`） |
| 桥接方式 | `callable_mp_static` → `Callable` → 现有 `_CallbackClientData` |
| 自定义 `CallableCustom` | 本阶段**不使用** |

绕过 `Variant` 装箱明确**不在本次范围**，后续单独处理。

---

## 为什么不需要自定义 `CallableCustom`

`callable_mp_static` 只接受函数指针：

```cpp
template <typename R, typename... P>
Callable create_custom_callable_static_function_pointer(R (*p_method)(P...));
```

出处：`thirdparty/godot-cpp/include/godot_cpp/variant/callable_method_pointer.hpp:215`

因此问题归结为**哪些可调用对象能转成函数指针**。在 clang 16、`-std=c++17` 下用
`std::is_convertible_v<F, void (*)(const CbInfo &)>` 实测：

| lambda 写法 | 能否转换 | 说明 |
|---|---|---|
| `[](const CbInfo &i)` | ✅ | 完全显式 |
| `[](const auto &i)` | ✅ | **推荐写法** |
| `[](auto i)` | ✅ | 值传递 |
| `[](auto &i)` | ✅ | 非 const 引用 |
| `[](auto &&i)` | ❌ | 见下节 |
| `[](CbInfo i)` | ❌ | 值形参与 `const T &` 不匹配 |
| `[x](const CbInfo &i)` | ❌ | 有捕获，无转换运算符 |
| 函数指针 `&f` | ✅ | 直通 |

完整链路已实测通过：

```cpp
auto g = [](const auto &i) { /* ... */ };
callable_mp_static(static_cast<void (*)(const CbInfo &)>(g));   // OK
```

### `[](auto &&i)` 为什么失败——与引用折叠无关

`T &&` 在被调用时确实正确折叠：

```
call fn(const CbInfo&):
  deduced T is lvalue ref
  param type is const CbInfo& : YES
```

`[](auto &&i)` **能**用 `const CbInfo &` 调用。失败的是**转换运算符** `operator Ret (*)(T)() const`：要形成目标类型 `void (*)(const CbInfo &)`，编译器必须确定唯一的 `T`，而转发引用的形参类型取决于 `T` 是否为引用，目标签名无法唯一确定 `T`。编译器报错：

```
note: candidate template ignored: could not match 'auto &&' against 'const CbInfo &'
```

这条信息描述的是**转换运算符的模板实参推导**失败，不是 `operator()` 无法接受该参数。

因此 `static_assert` 的提示必须写成：

> 泛型 lambda 使用 `auto&&` 时无法转换为函数指针，请改用 `const auto&`

**不要**用引用折叠去解释。

---

## 重载决议

```cpp
// 现有
Signal auth_login(const Ref<EOSAuth_Credentials> &, const Callable & = {});

// 新增
template <typename F>
std::enable_if_t<
    std::is_convertible_v<std::decay_t<F>, Ret (*)(const CbInfo &)>
        && !std::is_same_v<std::decay_t<F>, Callable>,
    void>
auth_login(const Ref<EOSAuth_Credentials> &, F &&);
```

`!is_same_v<decay_t<F>, Callable>` 这个排除条件**必须要有**，否则传入 `Callable` 会产生歧义。

实测选择行为（clang 16，C++17）：

| 调用方式 | 选中重载 |
|---|---|
| `api(1, "x")` | 非模板（默认参数） |
| `api(1, "x", Callable{})` | 非模板 |
| `api(1, "x", [](const CbInfo &){})` | **模板** |
| `api(1, "x", [](const auto &){})` | **模板** |
| `api(1, "x", std::function<void(const CbInfo &)>{})` | **模板** |

签名不匹配时会**明确报错**，不会静默退回非模板版本：

```
error: no matching function for call to 'api'
note: candidate template ignored: requirement ... was not satisfied
note: candidate function not viable: no known conversion from
      '(lambda at ...)' to 'const Callable' for 2nd argument
```

---

## 返回类型推导

`Ret` 与 `CbInfo` 从 EOS 回调 typedef 读取，不做硬编码。

SDK 共声明 193 个回调：**189 个走 `EOS_DECLARE_CALLBACK`（全部返回 `void`）**，
另有 4 个走 `EOS_DECLARE_CALLBACK_RETVALUE`：

| 回调 | 返回类型 |
|---|---|
| `EOS_PlayerDataStorage_OnReadFileDataCallback` | `EOS_PlayerDataStorage_EReadResult` |
| `EOS_PlayerDataStorage_OnWriteFileDataCallback` | `EOS_PlayerDataStorage_EWriteResult` |
| `EOS_TitleStorage_OnReadFileDataCallback` | `EOS_TitleStorage_EReadResult` |
| `EOS_IntegratedPlatform_OnUserPreLogoutCallback` | `EOS_EIntegratedPlatformPreLogoutAction` |

生成器**已经**具备这项能力：`parser/header_parser.py:327` 有
`has_return = line.startswith("EOS_DECLARE_CALLBACK_RETVALUE")`，解析结果写入
`models.Callback.return_type`。

实际运行 `parse_all_file()` 验证，4 个非 `void` 回调全部被正确解析：

```
EOS_IntegratedPlatform_OnUserPreLogoutCallback -> EOS_EIntegratedPlatformPreLogoutAction
EOS_PlayerDataStorage_OnReadFileDataCallback   -> EOS_PlayerDataStorage_EReadResult
EOS_PlayerDataStorage_OnWriteFileDataCallback  -> EOS_PlayerDataStorage_EWriteResult
EOS_TitleStorage_OnReadFileDataCallback        -> EOS_TitleStorage_EReadResult
```

所以 `Ret` 直接取 `callback.return_type` 即可，生成器**不需要**任何特例表。

模板重载的返回类型即 `Ret`：

```cpp
template <typename F>
std::enable_if_t<... , Ret>            // Ret 来自 SDK typedef
xxx(..., F &&p_delegate);
```

`void` 回调产出 `void`，上述 4 个产出各自的枚举。这与 C 签名一致，调用方的
lambda 会被按 EOS 的真实要求做类型检查。

---

## 桥接辅助函数

加入 `gd_eos/include/core/utils.h`，放在 `_CallbackClientData` 附近：

```cpp
template <typename Ret, typename CallbackInfo, typename F>
Callable to_static_callable(F &&p_fn) {
    using D = std::decay_t<F>;
    if constexpr (std::is_pointer_v<D>) {
        static_assert(std::is_convertible_v<D, Ret (*)(const CallbackInfo &)>,
                      "回调函数指针签名不匹配");
        return callable_mp_static(p_fn);
    } else {
        static_assert(std::is_convertible_v<D, Ret (*)(const CallbackInfo &)>,
                      "回调必须是函数指针，或参数可匹配的无捕获 lambda"
                      "（推荐写成 [](const auto &)）；"
                      "使用 auto&& 的泛型 lambda 无法转换");
        return callable_mp_static(static_cast<Ret (*)(const CallbackInfo &)>(p_fn));
    }
}
```

生成的方法体：

```cpp
template <typename F>
std::enable_if_t<..., Ret>
EOSAuth::auth_login(const Ref<EOSAuth_Credentials> &p_credentials, F &&p_delegate) {
    // 与 Callable 版本一致，直到 EOS 调用
    Callable callable = to_static_callable<Ret, CbInfo>(std::forward<F>(p_delegate));
    EOS_Auth_Login(m_handle, &Options, _CallbackClientData::create(this, callable),
                   _EOS_METHOD_CALLBACK(...));
}
```

模板重载原样复用 `_CallbackClientData` 与 `_EOS_METHOD_CALLBACK`，因此
`ClientData` 所有权、`ScopedObject`、`before_emit`/`after_emit` 的语义完全不变。

**信号发射**：模板重载不得走到 `emit_signal` 那一行。

> 实施结论：上述两种方案都会导致方法体被复制一份（代码翻倍）。最终改为把回调方法体
> 参数化为 `template <bool EmitSignal = true>`，宏内用 `if constexpr (EmitSignal)`
> 包裹发信号语句，`<false>` 实例连 `Signal` 对象都不构造。方法体只写一份。

返回类型随模板参数推导：`<true>` 得 `Signal`，`<false>` 得 `void`。因此提前返回的
`ERR_FAIL_*_V(..., {})` 需替换为 `fail_return<EmitSignal>()`。

---

## 范围：所有需要 Callable 的位置

一次做完，不分阶段。

| 位置 | 数量 | 所在 |
|---|---|---|
| 标准回调（void + 4 个返回枚举） | 139 个方法 / 27 个接口 | `gen/include/interfaces/*.h` |
| `set_logging_callback` | 1 | `EOS` |
| `set_user_pre_logout_callback` | 1 | `EOSIntegratedPlatform` |
| `add_notify_*` 处理器（返回 `Ref<EOSNotification>`） | 15 | 各接口 |
| 文件传输回调 | 3 | `gd_eos/include/core/file_transfer.inl` |
| `EOSNotification` 的 notify 回调 | 1（变参） | `gd_eos/include/core/eos_notification.h` |

`file_transfer.inl` 需要特别注意：它的回调除 `CallbackInfo` 外还有额外参数：

```cpp
EOS_PlayerDataStorage_EWriteResult write_file_data_callback(
    const EOSCallbackInfoTy *p_data, void *r_data_buffer, uint32_t *r_data_written);
```

因此模板 lambda 必须接受这些额外参数，`Ret (*)(const CallbackInfo &)` 这个固定签名
不够用。辅助函数需改为参数包：

```cpp
template <typename Ret, typename... Params, typename F>
Callable to_static_callable(F &&p_fn);
```

涉及改动的文件：

| 文件 | 改动 |
|---|---|
| `gd_eos/include/core/utils.h` | `to_static_callable`、`fail_return`；三个回调宏加 `EmitSignal` 首参 |
| `tools/binding_generator/generator/handle_generator.py` | 在现有声明旁生成模板重载 |
| `tools/binding_generator/generator/interface_generator.py` | notify 类方法 |
| `gd_eos/include/core/file_transfer.inl` | 三个回调的类型化重载 |
| `gd_eos/include/core/eos_notification.h` | 类型化 notify |

---

## 风险

| 风险 | 应对 |
|---|---|
| 与 `Callable` 的重载歧义 | `!is_same_v<decay_t<F>, Callable>` 守卫（已实测） |
| 签名错误时静默回退 | 不可能，已实测为编译错误 |
| 生成代码随调用点增长 | 预期内且已接受，体积不在本任务范围 |
| `auto&&` lambda 被拒 | `static_assert` 给出可操作提示 |
| 有捕获 lambda 被拒 | 属 `callable_mp_static` 的固有限制，写入文档 |
| `file_transfer` 的额外参数 | 辅助函数改为参数包 |
| 编辑器目标也编译 `utils.h` | 需验证 `gd_eos_editor` 仍能构建 |

---

## 验证方案

1. `scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json`
   —— 运行时库**与**编辑器库都要通过。
2. 编译探针，覆盖每种可调用形式：完全显式、`const auto&`、`auto`、`auto&`、函数指针、
   `std::function`、有捕获 lambda（须以预期 `static_assert` 失败）、
   `auto&&`（须以预期信息失败）。
3. 确认 GDScript 侧签名逐字节不变（返回 `Signal`、形参 `Callable`），现有用户不受影响。
4. 重新生成两次并比对：输出必须确定。
5. 编译一个返回枚举的回调（`EOS_PlayerDataStorage_OnReadFileDataCallback`），
   证明 `Ret` 推导对非 `void` 情形同样成立。

---

## 不在本次范围

- 绕过 `Variant` 装箱（后续任务，可能替换 `_CallbackClientData`）。
- 修改 GDScript 侧的 `Callable` API 面。
- 减小二进制体积。
- 支持有捕获 lambda。
