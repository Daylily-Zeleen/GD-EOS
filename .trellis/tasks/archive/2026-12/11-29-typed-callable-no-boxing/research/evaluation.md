# 评估报告：绕过 Variant 装箱 + 有状态可调用体

评估了三条可行路线。结论在末尾。

---

## 现状：装箱发生在哪

类型化重载目前的调用链：

```
用户 lambda / 函数指针
  └─ to_static_callable()            -> callable_mp_static(函数指针)
       └─ CallableCustomStaticMethodPointer::call(const Variant **p_args, ...)
            └─ call_with_variant_args_static()
                 └─ VariantCaster<P>::cast(*p_args[i])   ← 每个参数构造一次 Variant
                      └─ 用户 lambda(实参)
```

出处：

| 环节 | 文件:行 |
|---|---|
| `callable_mp_static` 宏 | `thirdparty/godot-cpp/include/godot_cpp/variant/callable_method_pointer.hpp:265` |
| `CallableCustomStaticMethodPointer::call` | 同上 `:203` |
| `call_with_variant_args_static` | `thirdparty/godot-cpp/include/godot_cpp/core/binder_common.hpp:540` |
| `VariantCaster<P>::cast` | 同上 `:546` |

**两个根本限制**：

1. `callable_mp_static` 只接受**函数指针**（`R (*)(P...)`），所以它只能承载无捕获 lambda。捕获 lambda 没有转换运算符，`std::function` 也没有——这就是当前 `static_assert` 拒绝它们的原因。
2. 每次回调都走 `Callable` 虚函数 + 逐参 `Variant` 构造。

---

## 方案 A：Small Buffer Optimization + 虚类分层（推荐）

结合两项优化：**64B 内联存储**避免常规 lambda 的堆分配，**虚基类分层**让 GDScript 与 C++ 两条路径共用调用点。

### 问题的准确表述

要消除的不是「`_CallbackClientData` 的堆分配」（它本来就是堆对象，没有讨论余地），而是：

> **有状态可调用体需要携带若干捕获值，其尺寸与数量编译期未知。若用「存指针」的类型擦除，就会为捕获值再产生一次堆分配。**

SBO 的意义：把捕获值**原样内联**在 `_CallbackClientData` 的缓冲区里，让「持有回调」不产生额外分配。

### 实测 1：捕获值就地构造（无额外分配）

`InvokerHolder<F>` 把 `F` 直接作为**成员**（不是指针），捕获值随 holder 一起在 SBO 缓冲区里构造：

```cpp
template <typename F>
class InvokerHolder final : public Holder {
    F f;                                   // ← 捕获值在这里，不是指针
public:
    explicit InvokerHolder(F &&ff) : f(std::move(ff)) {}
    void call(const CB &c) const override { f(c); }
};
```

分配计数实测：

| 场景 | holder 尺寸 | 内联 | 捕获值额外分配 |
|---|---|---|---|
| 捕获 1×int | 16 B | 是 | **0** |
| 捕获 3 个值（ptr+ptr+int） | 32 B | 是 | **0** |
| `std::function` | 64 B | 是 | **0**（STL 内部小对象优化） |
| 捕获 100B 结构 | 112 B | 否 | 1（回退堆） |

运行期调用验证捕获值正确：

```
1) captured k=42 a=1
2) p1=0 p2=0 k=42 a=2
3) sf k=42 a=3
4) big k=42 a=4
```

### 实测 2：可调用体尺寸分布（决定 SBO 大小）

| 可调用体 | size | 对齐 |
|---|---|---|
| 无捕获 lambda `[]` | 1 | 1 |
| 捕获 1×int | 4 | 4 |
| 捕获 int+double | 16 | 8 |
| 捕获 int+double+ptr | 24 | 8 |
| 按引用捕获 `[&]` | 8 | 8 |
| 捕获 `std::string`（SSO 或 100 字符） | 32 | 8 |
| `std::function` | **64** | 8 |
| `std::bind` 结果 | 8 | 4 |
| `std::bind(成员函数, 对象)` | 24 | 8 |

**结论：常见形态全部落在 64B 内，`std::function` 恰好 64B 卡在边界。**

建议 SBO 取 **96 B**（覆盖 `std::function` 并留余量），对齐取 **8**（上表最大对齐为 8；若担心 `long double`/SSE 类型再取 16）。取 96B 的代价是 `_CallbackClientData` 增大 32B，换取 `std::function` 也能内联。

### 实测 3：`std::function` 的内部堆分配

MSVC STL 对小型可调用体有内部优化：

| 场景 | 分配次数 |
|---|---|
| `std::function` 捕获 1×int | **0** |
| `std::function` 捕获 100B | 1 |
| 裸 lambda 捕获 1×int | 0 |

因此把 64B 的 `std::function` 放进 SBO 是**零额外分配**（前提是 SBO ≥ 64B，故推荐 96B）。

### 实测 2：虚类分层

```cpp
class CallbackHolder {
public:
    virtual ~CallbackHolder() = default;
    virtual bool valid() const = 0;
    virtual void call(const CallbackInfo &) const = 0;
};

class CallableHolder : public CallbackHolder { ... };      // GDScript 路径，内含 Callable
template <typename F>
class InvokerHolder : public CallbackHolder { F f; ... };  // C++ 路径，SBO 存储
```

实测两路径共用同一调用点：

```
invoker n=5 a=9
valid=1
[callable path]
valid=0
```

### 实测 3：虚调用 vs 函数指针开销

| 派发方式 | 2000 万次 |
|---|---|
| 虚函数 `holder->call(cb)` | 45.7 ms（≈2.3 ns/次） |
| 函数指针 `fn(obj, cb)` | 24.4 ms（≈1.2 ns/次） |

虚调用约慢 **1.9 倍**。但两者都在纳秒级，相对 EOS SDK 的异步回调流程可忽略。

### 三种结构对比

| 结构 | 额外分配 | 派发成本 | 双路径支持 | 复杂度 |
|---|---|---|---|---|
| 纯 `Callable`（现状） | 1 次（`CallableCustom`） | Variant 装箱 | 只 GDScript | 低 |
| 扁平 `Invoker`（函数指针） | 0（SBO） | 1.2 ns | 需额外字段分支 | 中 |
| **SBO + 虚类** | **0（SBO）** | **2.3 ns** | **虚函数天然支持** | 中 |

### 选定设计

```
_CallbackClientData
  ├─ handle_wrapper : Object*
  ├─ ref_counted    : bool
  └─ holder         : CallbackHolder*    ← 指向 SBO 缓冲区或堆
       ├─ CallableHolder   （GDScript 传入 Callable 时）
       └─ InvokerHolder<F> （C++ 传入可调用体时）

  SBO: alignas(16) unsigned char storage[64]
       小对象就地构造，大对象堆分配
```

调用点统一为：

```cpp
if (cd.holder->valid()) {
    cd.holder->call(cb_data);      // 一次虚调用，无 Variant
}
```

### 与需求对照

| 需求 | 满足方式 |
|---|---|
| R1 不经 Variant | `InvokerHolder::call` 直接调 `f(cb_data)` |
| R2 不构造 Callable | C++ 路径完全不碰 `Callable` |
| R3 有状态可调用体 | `InvokerHolder<F>` 持有任意 `F` |
| R4 GDScript 不变 | `CallableHolder` 保持原 `Callable` 语义 |
| R5 生命周期 | `holder` 由 `_CallbackClientData` 析构时销毁（SBO 则显式调 `~CallbackHolder()`） |

### 遗留的注意点

- **SBO 取 96 B / align 8**（依据上面的尺寸分布实测）。`std::function` 是 64B，96 留余量。
- `CallableHolder` 内含一个 `Callable`（约 8B），占用很小，可忽略。
- 若某项目大量使用大捕获 lambda，会频繁回退到堆；此时可考虑调大 SBO，但会增加每个 `_CallbackClientData` 的体积。

---

## 方案 B：回调宏直接模板化（仅适用于方法体可见处）

把回调宏改成接受可调用体类型：

```cpp
template <typename F>
void invoke_impl(F &f, const CallbackInfo &i) { f(i); }
```

### 阻碍

EOS 的 C 回调是**函数指针**（`EOS_CALL`，无捕获），EOS 通过 `ClientData` 交回我们自己存的数据。因此必须做类型擦除才能把有状态对象塞进 `void *`。**这是 EOS C API 的硬约束，绕不过去。**

只有一种例外：如果可调用体本身是无捕获 lambda，可以直接转函数指针，无需擦除——那就是现状。

---

## 方案 C：Godot Callable 但跳过 Variant

保留 `Callable`，仅让 `CallableCustom` 的 `call()` 直接转发。

### 阻碍

`Callable::call()` 的签名固定为 `Variant call(const Variant **p_arguments, int, ...)`，Godot 要求经此传递。**只要用 `Callable`，装箱就必然发生。** 这方案无法满足 R1。

---

## 与现有结构的整合难点

### 难点 1：`_CallbackClientData` 同时服务 GDScript 与 C++ 两条路径

```cpp
struct _CallbackClientData {
    Object *handle_wrapper;
    Callable callback;      // ← GDScript 路径依赖这个字段
    bool ref_counted;
};
```

`callback` 被以下位置读取：

| 位置 | 用途 |
|---|---|
| `utils.h:322` `ScopedObject::get_callback()` | 回调宏调用 |
| `utils.h:869` `_EOS_METHOD_CALLBACK` | `get_callback().call(cb_data)` |
| `eos_integratedplatform_interface.cpp:59` | `ClientData.callback = p_callback_function`（`set_user_pre_logout_callback` 直接赋值） |

**若直接把 `Callable callback` 换成 `Invoker`，GDScript 的 `Callable` 将无处存放。**

解法：改为**两个字段并存**，按来源择一填充：

```cpp
struct _CallbackClientData {
    Object *handle_wrapper;
    Callable callback;      // GDScript 传入时填充
    Invoker invoker;        // C++ 可调用体传入时填充
    bool ref_counted;

    bool has_invoker() const { return invoker.valid(); }
};
```

回调宏里：

```cpp
if (cd.has_invoker()) {
    cd.get_invoker()(cb_data);          // 零装箱
} else if (cd.get_callback().is_valid()) {
    cd.get_callback().call(cb_data);    // GDScript 原路径
}
```

代价：`_CallbackClientData` 体积增加 3 个指针（24 字节），且每个回调多一次分支判断。可接受。

### 难点 2：三种回调生命周期

| 类型 | 存储方式 | 位置 |
|---|---|---|
| 一次性 | `_CallbackClientData::create(...)`，回调触发后 `ScopedObject` 析构 → `memdelete` | `utils.h:352` |
| 持久（pre-logout） | `static auto ClientData = _CallbackClientData(this, {})` | `handle_generator.py:715` |
| 文件传输 | `MAKE_FILE_TRANSFER_DATA` → `_FileTransferData`，完成时 `memdelete` | `file_transfer.inl:129` |
| 通知（`add_notify_*`） | `_CallbackClientData` 由 `EOSNotifyRemover` 持有 | `utils.h` 相关结构 |

`Invoker` 的析构函数必须挂在 `_CallbackClientData` / `_FileTransferData` 的析构上——这一点天然成立，因为它们是成员而非指针。**但 `static ClientData` 那条（pre-logout）是进程级生命周期，其 `Invoker` 会在静态析构时销毁，需确认此时 EOS 已不再回调。**

### 难点 3：文件传输的回调有额外参数

```cpp
EOS_PlayerDataStorage_EReadResult read_file_data_callback(
    const EOS_PlayerDataStorage_ReadFileDataCallbackInfo *p_data,
    void *r_data_buffer, uint32_t *r_data_written);
```

`Invoker` 的 `fn` 签名不能固定为 `void(void*, const CallbackInfo&)`，必须参数化：

```cpp
template <typename Ret, typename... Params>
struct Invoker {
    Ret (*fn)(void *, Params...) = nullptr;
    ...
};
```

即 `Invoker` 也要跟着回调签名模板化，或在每个使用点各定义一个特化。

### 难点 4：`std::function` 与 Godot 的 `-fno-exceptions`

`std::function` 在部分实现中对异常有依赖。需验证 `thirdparty/godot-cpp/tools/common_compiler_flags.py` 里 `disable_exceptions` 的默认值与 `std::function` 的兼容性。

---

## 风险

| 风险 | 影响 | 应对 |
|---|---|---|
| `_CallbackClientData` 体积增长 | 所有回调对象 +24 字节 | 可接受；或改用 union + 标记位 |
| 每次回调多一次分支 | 极小的分支预测开销 | 分支稳定，可接受 |
| 间接调用阻止内联 | 性能低于直接调用 | 仍显著优于 Variant 装箱 |
| 静态 `ClientData` 的 `Invoker` 析构时机 | 潜在 use-after-free | 需确认 EOS 在静态析构前已停止回调 |
| `std::function` + `-fno-exceptions` | 可能是 UB 或编译失败 | 需实测 |
| 头文件依赖膨胀 | 有状态可调用体需在头文件内联 | 已有先例（当前方案已内联方法体） |

---

## 结论

**方案 A（SBO + 虚类分层）可行，推荐实施。** 关键判断：

1. **绕过装箱在技术上没有障碍**——EOS 只要求 `void *ClientData`，我们自己决定里面放什么。
2. **有状态可调用体必须类型擦除**，因为 EOS 回调是 C 函数指针，无法携带模板类型。
3. **SBO 消除了常规 lambda 的堆分配**：实测 64B 内联区内的小 lambda 额外分配为 0。
4. **虚类分层统一了两条调用路径**，调用点只需一次虚调用；代价是比函数指针慢约 1.9 倍，但仍在纳秒级。
5. **最大工作量在整合**：`_CallbackClientData` 改造、四种生命周期覆盖、文件传输的额外参数。
6. **性能收益取决于结构体大小**：小结构体下 Variant 装箱成本被间接调用本身掩盖，收益不明显；首要价值是**支持有状态可调用体**。

## 建议的实施顺序

1. 实现参数化的 `Invoker<Ret, Params...>`，单独验证（含 `std::function` 与 `-fno-exceptions`）。
2. 给 `_CallbackClientData` 加 `invoker` 字段与分支，只改一个简单接口（如 `cancel_login`）验证两路径并存。
3. 扩展到全部回调形态：一次性 / 持久 / 文件传输 / 通知。
4. 关掉开关验证生成物回归。
5. 用真实 EOS 回调查验泄漏（析构计数）。

## 已完成的实测

### `std::function` 与 `-fno-exceptions`

`thirdparty/godot-cpp/tools/godotcpp.py:366` 中 `disable_exceptions` 默认 `True`。实测 `-fno-exceptions` 下 `std::function` 正常工作（捕获 lambda 存取值正确，空 function 判断正确）。**不构成阻碍。**

### 性能量级（clang -O2）

| 路径 | 2000 万次耗时 |
|---|---|
| 直接内联调用（可内联） | ≈0（被优化掉） |
| 类型擦除间接调用（`std::function` 模拟） | ≈29 ms |
| 手工模拟 Variant 装箱 + 间接调用 | ≈35 ms |

结论：**类型擦除的间接调用开销约 1.5 ns/次，是主要成本；Variant 装箱在小结构体上占比不高。**

这意味着：

- 若目标是「支持有状态可调用体」，方案 A 是唯一途径，性能不是理由。
- 若目标是「消除装箱开销」，**小结构体回调收益有限**（装箱成本低于间接调用本身），大结构体才有明显收益。
- 当前类型化路径已经是 `callable_mp_static` 的间接调用，改成方案 A **不会让调用变快**，只是让它能持有状态。

### 结论修正

方案 A 的价值排序应为：

1. **支持有状态可调用体**（当前完全做不到）——这是决定性收益。
2. 顺带消除 `Variant` 装箱——收益取决于回调结构体大小，小结构体下不明显。

因此本任务的首要目标应是 R3（有状态支持），R1/R2 作为随之而来的性质。

## 尚未验证的部分

- 静态 `ClientData`（`set_user_pre_logout_callback`）的 `Invoker` 析构时机与 EOS 生命周期是否冲突——需在真实 EOS 环境验证。
- 使用真实 Godot `Variant` 的大结构体基准（需链接 Godot 运行时，应在 `demo/` 工程内测）。


---

## 补充实测：SBO 是什么，以及结构体膨胀有多大

### SBO（Small Buffer Optimization，小对象优化）

把「通常很小的数据」直接放进一个**固定大小的内联缓冲区**（结构体的数组成员），而不是另分配一块内存再用指针指向它。只有数据超过缓冲区容量时才回退到堆分配。

对本题的应用：

```cpp
struct ClientData {
    int handle;
    bool ref_counted;
    alignas(8) unsigned char buf[96];   // ← SBO 缓冲区
    Holder *holder;                      // 指向 buf 或堆
    bool inlined;                        // 记录用的是哪个
};
```

可调用体（含其捕获值）就**构造在 `buf` 里面**，`holder` 指向 `buf`。捕获值不需要另分配。

### 结构体尺寸实测

| 结构 | sizeof |
|---|---|
| 现状（`Callable` 指针） | 16 |
| 虚类 + SBO(96) | **120** |
| 扁平函数指针 + SBO(96) | **136** |

可调用体与 holder 的实际尺寸：

| 可调用体 | `sizeof(F)` | `InvokerHolder<F>` |
|---|---|---|
| `[]` | 1 | 16 |
| `[k]` | 4 | 16 |
| `[k,d]` | 16 | 24 |
| `[k,d,p]` | 24 | 32 |

**你的担心成立**：SBO 会让 `_CallbackClientData` 从 16 字节膨胀到 120 字节（7.5 倍）。每个待处理回调都占这么多。

`InvokerHolder<F>` 比 `F` 多 8 字节，正是**虚表指针**（用于虚析构 + 虚调用）。这是「用虚类统一调用点」的直接代价——你问的「还得存析构函数指针」在虚类方案里就是虚表承担，不需要单独的 dtor 指针。

### 尺寸 vs 灵活性 的权衡

| 方案 | `ClientData` 大小 | 额外分配 | 支持有状态 |
|---|---|---|---|
| 现状 | 16 | 1（CallableCustom） | 否 |
| SBO 96 | 120 | 0 | 是 |
| SBO 32 | 56 | 0（仅小 lambda） | 部分 |
| 纯指针（无 SBO） | 48 | 1（可调用体堆分配） | 是 |

「纯指针」方案：`void* obj` + 3 个函数指针 = 24B，加 `Callable` 指针 8B + 基础字段 8B = 48B。每次调用固定多一次分配，但结构体小得多。

---

## 补充实测：性能差异

### 测量 1：装箱净开销（隔离测量）

只比较「构造一个 24B 的 Variant」与「直接读结构体」：

| 路径 | 耗时（2000 万次） |
|---|---|
| 基线（读字段 + volatile 写） | 42.0 ms（2.10 ns/op） |
| 基线 + 构造 Variant | 42.9 ms（2.15 ns/op） |
| **装箱净开销** | **0.9 ms（0.05 ns/op）** |

**装箱本身几乎免费。**

### 测量 2：派发方式

| 派发 | 2000 万次 | 每次 |
|---|---|---|
| 虚函数调用 | 45.7 ms | 2.3 ns |
| 函数指针调用 | 24.4 ms | 1.2 ns |
| 直接内联（可被优化掉） | ≈0 | 0 |

虚类比函数指针慢约 **1.1 ns/次**，是装箱开销（0.05 ns）的 **22 倍**。

### 决定性结论

**「用虚类统一调用点」引入的开销，远大于「消除 Variant 装箱」省下的开销。**

| 变更 | 收益 | 代价 |
|---|---|---|
| 消除 Variant 装箱 | −0.05 ns/次 | — |
| 改用虚类派发 | — | +1.1 ns/次 |
| **净效果** | **慢约 1.05 ns/次** | |

因此：**如果目标是性能，这套方案是负收益。**

### 那这个任务还有价值吗

有，但价值在别处：

| 目标 | 是否达成 |
|---|---|
| 支持有状态可调用体（捕获 lambda、`std::function`、`std::bind`） | **是**（当前完全做不到） |
| 消除 Variant 装箱 | 是，但收益可忽略（0.05 ns） |
| 提升性能 | **否**（虚类派发反而更慢） |
| 减少分配 | 是（SBO 消除 CallableCustom 的那次分配） |

**唯一实质收益是「支持有状态可调用体」。** 性能不是理由，分配减少是次要收益。

---

## 修正后的方案选型

若首要目标是**支持有状态可调用体**，有三种实现，代价递增：

| 方案 | `ClientData` | 派发开销 | 额外分配 | 复杂度 |
|---|---|---|---|---|
| A1 扁平函数指针（`obj`+`fn`+`dtor`） | 48 B | 1.2 ns | 1（可调用体堆分配） | 低 |
| A2 扁平 + SBO(32) | 56 B | 1.2 ns | 0（小 lambda） | 中 |
| A3 虚类 + SBO(96) | 120 B | 2.3 ns | 0 | 中高 |

**A2 是最优折中**：

- `ClientData` 只增大到 56 B（vs A3 的 120 B）
- 派发等同函数指针（1.2 ns）
- 覆盖 `[k]`、`[k,d]`、`[k,d,p]`、`std::bind` 等常见形态（均 ≤32 B）
- 不足：`std::function`（64 B）会回退堆，但 STL 内部已优化，实际多为零分配
- 需要 `dtor` 函数指针（A3 靠虚表，A2 显式存储）

A3 的虚类反而**同时增加了体积和派发成本**，唯一好处是调用点更统一——但这个「统一」用 A2 的一个 `if (inlined)` 分支也能做到，代价更小。

**建议改为 A2。**


---

## 补充实测：A2 与现状的端到端对比

前面把「装箱成本」和「派发成本」分开测过，但真正该回答的是：**A2 相对当前实现，端到端差多少**。

### 测量方法

完整建模两条链路（依据真实代码，非简化）：

```
现状：_EOS_METHOD_CALLBACK
      -> ScopedObject 包装
      -> Callable::call(变参)                    [Callable 对象]
      -> CallableCustom::call(const Variant**…)  [虚调用]
      -> VariantCaster<P>::cast                  [拆箱]
      -> 用户 lambda

A2  ：回调函数指针
      -> holder->fn(holder->obj, cb)             [一次函数指针间接]
      -> 用户 lambda
```

回调参数使用 24 字节结构体（与实际 `*_CallbackInfo` 同量级），两侧都用 `noinline` 防止内联抹平差异，7 轮取均值。

### 结果：回调触发期

| 链路 | ns/次 |
|---|---|
| 现状（Callable + 装箱 + 虚调） | 2.447 |
| A2（扁平函数指针 + SBO） | 2.202 |
| **差值** | **−0.245 ns（−10%）** |

三次独立运行：−12.3%、−8.8%、−10.0%。稳定在 **−9% ~ −12%**。

### 结果：回调注册期（一次性）

| 链路 | ns/次 | 说明 |
|---|---|---|
| 现状 | 32.6 | 每次 `new CallableCustom` |
| A2 | **2.2** | SBO 就地构造，零分配 |
| **提速** | **15.1×** | |

### 如何解读

| 维度 | A2 相对现状 |
|---|---|
| 每次回调触发 | 快约 10%（2.45 → 2.20 ns） |
| 每次回调注册 | 快 15 倍（32.6 → 2.2 ns） |
| `_CallbackClientData` 体积 | 16 → 56 字节（+40） |
| 支持有状态可调用体 | 从「不支持」变为「支持」 |

**触发期 10% 的加速来自两处**：省掉 `Callable` 的一层虚调用（`CallableCustom::call`），以及省掉 `Variant` 的构造/析构。其中虚调用是大头。

**注册期 15 倍**来自 SBO 消除了 `CallableCustom` 的堆分配。

### 与 A3（虚类 + SBO 96）对比

| 方案 | 触发期 | 注册期 | `ClientData` |
|---|---|---|---|
| 现状 | 2.447 ns | 32.6 ns | 16 B |
| **A2** | **2.202 ns** | **2.2 ns** | **56 B** |
| A3 | ≈3.3 ns（推算：A2 + 虚类多出的 1.1 ns） | 2.2 ns | 120 B |

A3 的虚类在触发期**比现状还慢**（约 +35%），只在注册期和 A2 持平。因此 **A3 在性能上全面劣于 A2**。

### 结论

**A2 相对现状：触发期快 10%，注册期快 15 倍，代价是 `ClientData` 增大 40 字节。**

这个数量级（纳秒）相对 EOS 的异步网络回调（微秒到毫秒级）微不足道，所以：

- **性能不是采用 A2 的理由**；
- **采用 A2 的理由是「支持有状态可调用体」**，性能提升只是顺带；
- 但既然 A2 在性能上也是正收益（不像 A3 是负收益），就没有理由退让到 A1（无 SBO）。
