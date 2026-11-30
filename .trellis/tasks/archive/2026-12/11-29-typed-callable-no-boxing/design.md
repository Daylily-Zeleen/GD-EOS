# 设计：类型化回调重载

对应 PRD：`prd.md`。

## 一、总则

**底层回调链一字不动**，只在入口增加模板重载。

```
用户可调用体
  └─ to_static_callable / to_member_callable_typed   ← 新增
       └─ Callable（原有机制）
            └─ _CallbackClientData / _EOS_METHOD_CALLBACK（不变）
                 └─ CallableCustom::call → Variant 装箱 → 调用
```

## 二、两个转换辅助

### 2.1 静态函数指针

```cpp
// gd_eos/include/core/utils.h
template <typename F, typename Ret, typename... Params>
inline constexpr bool is_static_callable_v =
        std::is_convertible_v<std::decay_t<F>, Ret (*)(Params...)> &&
        !std::is_same_v<std::decay_t<F>, Callable>;

template <typename Ret, typename... Params, typename F>
inline Callable to_static_callable(F &&p_fn) {
    using Decayed = std::decay_t<F>;
    using FnPtr = Ret (*)(Params...);
    if constexpr (std::is_pointer_v<Decayed>) {
        static_assert(std::is_convertible_v<Decayed, FnPtr>, "函数指针签名与 EOS 回调不符");
        return callable_mp_static(p_fn);
    } else {
        static_assert(std::is_convertible_v<Decayed, FnPtr>,
                      "可调用对象必须能转换为函数指针。请使用函数指针或无捕获 lambda，"
                      "形参需匹配（推荐 [](const auto &)）。有捕获的 lambda 与 auto&& 泛型 lambda 均不支持。");
        return callable_mp_static(static_cast<FnPtr>(p_fn));
    }
}
```

`is_static_callable_v` 用于 `enable_if` 约束。

### 2.2 成员函数指针

```cpp
template <typename Ret, typename... Params, typename T, typename C>
inline Callable to_member_callable_typed(T *p_obj, Ret (C::*p_method)(Params...)) {
    static_assert(std::is_base_of_v<Object, T>,
                  "to_member_callable_typed: p_obj 必须继承自 godot::Object");
    return callable_mp(p_obj, p_method);
}
```

**为什么 `Ret` / `Params` 要显式给出**：调用点是 `to_member_callable_typed<Ret, Args...>(obj, method)`。`Ret` 与 `Params...` 已由显式模板实参固定，`T` 与 `C` 从实参推导。若把 `Ret` 留给推导，当用户方法签名与期望不符时错误信息会指向 `callable_mp` 内部而非调用点。

## 三、接口方法的两个重载

在 `_gen_method` 中，当方法有唯一 `const Callable &` 形参时额外生成：

```cpp
// 重载 1：可退化为静态函数指针的可调用体
template <typename F>
std::enable_if_t<std::is_static_callable_v<F, Ret, const CbInfo &>, ReturnTy>
method(其他参数..., F &&p_delegate) {
    const Callable delegate = to_static_callable<Ret, const CbInfo &>(std::forward<F>(p_delegate));
    return method<false>(其他参数..., delegate);
}

// 重载 2：Object 派生类指针 + 成员函数指针
template <typename T, typename C>
std::enable_if_t<std::is_base_of_v<Object, T>, ReturnTy>
method(其他参数..., T *p_object, C p_method) {
    const Callable delegate = to_member_callable_typed<Ret, const CbInfo &>(p_object, p_method);
    return method<false>(其他参数..., delegate);
}
```

`Ret` 与 `CbInfo` 从 EOS 回调 typedef 推导，不硬编码。展开型回调的字段类型同样适用。

### 返回类型

模板重载的返回类型取自**方法自身**（不是回调的返回类型）：

- `Signal` 方法 → 模板重载返回 `void`（类型化路径不发射信号）
- `EOS_EResult` 方法 → 返回 `EOS_EResult`
- 其他 → 沿用

## 四、结构体回调属性

含回调字段的类（如 `EOSPlayerDataStorage_ReadFileOptions`）需要类型化 setter。

```cpp
// utils.h
#define _DECLARE_SETGET_CALLBACK(field, ret_type, lambda_sig)                                    \
    Callable get_##field() const { return field; }                                                \
    void set_##field(const Callable &p_val) { field = p_val; }                                    \
    template <typename F>                                                                         \
    std::enable_if_t<is_static_callable_v<F, ret_type, lambda_sig>, void>                          \
    set_##field(F &&p_val) { set_##field(to_static_callable<ret_type, lambda_sig>(std::forward<F>(p_val))); } \
    template <typename T, typename C>                                                             \
    std::enable_if_t<std::is_base_of_v<Object, T>, void>                                           \
    set_##field(T *p_object, C p_method) { set_##field(to_member_callable_typed<ret_type, lambda_sig>(p_object, p_method)); }
```

生成器（`struct_generator.py`）在遇到 `is_callback_type(decayed_type)` 的字段时：

```python
cb_ret      = 回调返回类型（枚举映射为 int64_t）
cb_arg_sig  = f"const Ref<{回调信息类}> &"
setget_declare_lines.append(f"\t_DECLARE_SETGET_CALLBACK({snake_field_name}, {cb_ret}, {cb_arg_sig})")
```

**注意**：宏里 `get_##field()` 与 `set_##field(const Callable &)` 直接内联定义，因此结构体**不需要**再生成 `_DECLARE_SETGET`/`_DEFINE_SETGET` 对。

### 绑定消歧

setter 有三个重载，`bind_method` 取地址有歧义，必须显式指定：

```cpp
// utils.h
#define _BIND_PROP_CALLBACK(field)                                                      \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);         \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"),                                \
        static_cast<void (_BINDING_CLASS::*)(const Callable &)>(&_BINDING_CLASS::set_##field)); \
    ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, #field), "set_" #field, "get_" #field);
```

## 五、`EOSNotification`

`notify` 的实参是 `Variant` 或 `Array`（信号只能传一个值），因此 `set_callback` 的类型化重载签名为 `void(const Variant &)`：

```cpp
template <typename F>
std::enable_if_t<is_static_callable_v<F, void, const Variant &>, void>
set_callback(F &&p_val) {
    set_callback(to_static_callable<void, const Variant &>(std::forward<F>(p_val)));
}

template <typename T, typename C>
std::enable_if_t<std::is_base_of_v<Object, T>, void>
set_callback(T *p_object, C p_method) {
    set_callback(to_member_callable_typed<void, const Variant &>(p_object, p_method));
}
```

`ClassDB` 绑定同样需要 `static_cast` 消歧。

### `notify` 合并为单个变参模板

原来有两个 `notify` 重载（单参 / 变参），行为在 1 参时一致，故合并：

```cpp
template <typename... ARGS>
void notify(ARGS &&...p_args) {
    if (notify_callback.is_valid()) {
        notify_callback.call(p_args...);      // 原始参数，不打包
    }
    if constexpr (sizeof...(p_args) == 0) {
        emit_received();
    } else if constexpr (sizeof...(p_args) == 1) {
        emit_received(Variant(p_args...));
    } else {
        emit_received(Array::make(p_args...));  // 信号只能传一个值
    }
}
```

**关键**：`notify_callback.call(p_args...)` 必须收到**原始参数**，打包只发生在 `emit_received` 一侧。

### 两个通知宏

```cpp
// 单值：cb_data 已是 Ref<T>
#define _EOS_NOTIFY_CALLBACK(m_callback_info_ty, m_callback_identifier, m_arg_type)           \
    [](m_callback_info_ty m_callback_identifier) {                                            \
        EOSNotification *notification = (EOSNotification *)m_callback_identifier->ClientData; \
        auto cb_data = m_arg_type::from_eos(*m_callback_identifier);                          \
        notification->notify(cb_data);                                                        \
    }

// 展开型：逐字段透传，由 notify 内部决定打包
#define _EOS_NOTIFY_CALLBACK_EXPANDED(m_callback_info_ty, m_callback_identifier, ...)         \
    [](m_callback_info_ty m_callback_identifier) {                                            \
        EOSNotification *notification = (EOSNotification *)m_callback_identifier->ClientData; \
        notification->notify(__VA_ARGS__);                                                    \
    }
```

**不要在宏里 `Array::make` 打包**——那会让 `notify_callback` 只收到一个 `Array`，而不是用户期望的多个原始值。

## 六、生成器改动

| 文件 | 改动 |
|---|---|
| `handle_generator.py` | 为唯一 `Callable` 形参的方法生成两个模板重载 |
| `struct_generator.py` | 回调字段改用 `_DECLARE_SETGET_CALLBACK` / `_BIND_PROP_CALLBACK` |
| `interface_generator.py` | （无实质改动） |
| `utils.h` | `is_static_callable_v`、`to_member_callable_typed`、两个宏 |
| `eos_notification.h` | `set_callback` 两个模板重载；`notify` 合并；两个宏 |
| `eos_notification.cpp` | `bind_method` 对 `set_callback` 加 `static_cast` |

## 七、验证

```bash
# 开启
python -c "from binding_generator.config import generate_config; generate_config.generate_typed_callable_bindings=True; import binding_generator.main as m; m.generate_bindings(3,1,False)"
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json generate_typed_callable_bindings=yes

# 关闭
python -c "import binding_generator.main as m; m.generate_bindings(3,1,False)"
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json

# 强制全量（排除增量缓存假象）
find gd_eos/gen gd_eos_editor/gen -name "*.obj" -delete; rm -f .sconsign.dblite
```

编译探针覆盖：

```cpp
// 方法
a->auth_login(creds, scope, flags, [](const Ref<EOSAuth_LoginCallbackInfo> &i) {});  // 静态
a->auth_login(creds, scope, flags, obj, &MyObj::on_login);                          // 成员
a->auth_login(creds, scope, flags, Callable());                                     // 原有

// 结构体属性
opt->set_read_file_data_callback([](const Ref<...> &i) { return int64_t(1); });
opt->set_read_file_data_callback(obj, &MyObj::on_read);
opt->set_read_file_data_callback(Callable());

// 通知
n->set_callback([](const Variant &v) {});
n->set_callback(obj, &MyObj::on_notify);
n->set_callback(Callable());
```

## 八、已知限制

| 限制 | 原因 |
|---|---|
| 有捕获的 lambda 不支持 | `callable_mp_static` 只接受函数指针 |
| `[](auto &&)` 泛型 lambda 不支持 | 同上（转换运算符无法推导唯一目标类型） |
| `std::function` 不支持 | 同上 |
| 成员函数指针须显式给出返回值/参数类型 | 见 §2.2 |

## 九、与已废弃方案的关系

`research/evaluation.md` 记录了曾评估但未实施的方案：绕过 `Variant` 装箱、统一 `_CallbackBase` + `invoke` 函数指针、支持有状态可调用体、SBO 缓冲。结论是：

- 装箱开销实测 ≈ 0.05 ns，收益不足；
- 改动面覆盖 `_CallbackClientData`、`_FileTransferData`、`EOSNotification`、全部结构体，且需处理多处内存归属；
- 与本任务「只加模板重载」的目标不同。

故不实施，评估数据保留备查。
