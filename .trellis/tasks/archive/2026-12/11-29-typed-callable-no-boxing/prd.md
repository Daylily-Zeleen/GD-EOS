# 类型化回调：为 Callable 接口提供模板重载

## Goal

在不改变底层 `Callable` 回调机制的前提下，为所有接收 `const Callable &` 的公开接口（方法、结构体属性、`EOSNotification`）提供类型化模板重载，使 C++ 调用方可以直接传入可调用体，无需手工构造 `Callable`。

## 背景

底层回调链路保持原样：

```
可调用体 -> 转 Callable -> _CallbackClientData -> _EOS_METHOD_CALLBACK
        -> CallableCustom::call -> Variant 装箱 -> VariantCaster 拆箱 -> 调用
```

本任务**不触碰这条链路**，只在其入口处增加接受可调用体的重载。绕过 Variant 装箱、支持有状态可调用体等目标不属于本任务范围（见「不在本次范围」）。

## Requirements

### R1 只新增模板重载，不改变底层机制

底层仍使用 `Callable`。类型化重载负责把可调用体转成 `Callable`，再走原有链路。

### R2 支持两种可调用体形式

类型化重载接受：

1. **可退化为静态函数指针的可调用体** —— 函数指针、无捕获 lambda，经 `callable_mp_static` 转换。
2. **`godot::Object` 派生类指针 + 成员函数指针** —— 经 `callable_mp` 转换。

不支持有捕获的 lambda 与 `std::function`（`callable_mp_static` 的固有限制）。

### R3 覆盖范围

| 位置 | 说明 |
|---|---|
| 接口方法 | `gen/include/interfaces/*.h` 与 `handles/*.handles.h` 中所有带 `const Callable &` 的方法 |
| 结构体回调属性 | `EOSPlayerDataStorage_ReadFileOptions` 等含回调字段的类，其 `set_*` 提供类型化重载 |
| `EOSNotification::set_callback` | 回调实参形态为 `Variant` |

### R4 原 Callable 接口保持不变

- 所有 `Callable` 版本的重载仍然存在且行为不变。
- GDScript 侧的签名、`bind_method` 注册、信号定义不变。
- `get_callback` / `get_*` 仍返回 `Callable`。

### R5 受既有开关控制

生成行为受 `generate_typed_callable_bindings` 控制（默认关闭）。

### R6 头文件不污染调用方命名空间

不得在头文件的全局或类作用域引入 `using namespace`。

## Acceptance Criteria

- [x] 接口方法的类型化重载可用：无捕获 lambda、成员函数指针、`Callable` 三种形式均可编译（`auth_login` 实测）。
- [x] 结构体回调属性的 `set_*` 支持上述三种形式（`ReadFileOptions::set_read_file_data_callback` 实测）。
- [x] `EOSNotification::set_callback` 支持上述三种形式。
- [x] `bind_method` 对含多个重载的 setter 用 `static_cast` 消歧（`EOSNotification` 1 处、结构体 6 处）。
- [x] `bind_method` 总数 771，与基线一致。
- [x] 生成头文件中全局 `using namespace` 出现次数为 0。
- [x] 删除全部 `.obj` 与 `.sconsign.dblite` 后全量重编，开启态与关闭态均零错误。
- [x] 关闭 `generate_typed_callable_bindings` 时生成产物与基线一致（`bind_method` 数量比对等）。

## Constraints

- C++17（`thirdparty/godot-cpp/tools/common_compiler_flags.py` 固定），不可使用 concepts / `requires`。
- 不得修改 GDScript 侧的 API 面。

## 不在本次范围

- 绕过 `Variant` 装箱 / `VariantCaster` 拆箱。
- 不构造 `Callable`。
- 支持有状态可调用体（捕获 lambda、`std::function`、`std::bind` 结果）。

以上三项曾作为独立方案探索（见 `research/evaluation.md` 的评估记录），结论是收益不足以支撑改动面，故不实施。

## Notes

- Keep `prd.md` focused on requirements, constraints, and acceptance criteria.
