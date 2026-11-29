# 执行计划：类型化 Callable 回调绑定

本文件记录实际执行顺序、验证命令与回滚点。对应验收标准见 `prd.md`，技术设计见 `design.md`。

## 状态

已完成。两态（开关关闭 / 开启）均通过全量重编。

## 改动清单

| 文件 | 改动 |
|---|---|
| `tools/binding_generator/config.py` | 新增 `generate_typed_callable_bindings`（默认 `False`） |
| `tools/gd_eos.py` | 新增 SCons `BoolVariable` 并写入 `generate_config` |
| `tools/binding_generator/generator/handle_generator.py` | 回调方法体改为 `template <bool EmitSignal = true>`；生成类型化重载；`_gen_callback` 增加 `emit_param` |
| `tools/binding_generator/generator/interface_generator.py` | 接口头引入 EOS C 头；仅文件传输接口引入 `file_transfer.inl` |
| `tools/binding_generator/generator/struct_generator.py` | `BitField` 初始化加 `int64_t(...)` |
| `tools/binding_generator/generator/packed_result_generator.py` | 同上 |
| `gd_eos/include/core/utils.h` | `to_static_callable`、`fail_return`；三个回调宏加 `EmitSignal` 首参 |
| `gd_eos/include/core/file_transfer.inl` | 完成回调加 `bool EmitSignal = true` 模板参数 |
| `README.md` / `README.zh.md` | 记录 `generate_typed_callable_bindings` 选项 |

## 执行顺序

1. **确认语言标准** — `thirdparty/godot-cpp/tools/common_compiler_flags.py` 固定 `/std:c++17`，据此排除 concepts，采用 `enable_if`。
2. **回调形参与返回类型推导** — 从 EOS 回调 typedef 读取，展开型的枚举字段映射为 `int64_t`（`callable_mp_static` 的 `VariantCaster` 对枚举无特化）。
3. **单份方法体** — 方法体只写一次，用 `template <bool EmitSignal = true>` 参数化，宏内 `if constexpr` 决定是否发信号。
4. **返回类型随模板参数推导** — `auto` + `if constexpr`：`<true>` 得 `Signal`，`<false>` 得 `void`。
5. **提前返回处理** — `ERR_FAIL_*_V(..., {})` 在 `<false>` 下是 `void`，替换为 `fail_return<EmitSignal>()`。
6. **方法体内联进头文件** — 模板重载必须看得见方法体，故有回调的方法体从 `.cpp` 移到头文件。
7. **命名空间隔离** — 头文件禁止全局 `using namespace`，改为函数块作用域。
8. **加开关** — 上述生成行为由 `generate_typed_callable_bindings` 控制，默认关闭。

## 验证命令

```bash
# 默认（关闭）
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json

# 开启
scons platform=windows arch=x86_64 target=template_release build_profile=./build_profile.json generate_typed_callable_bindings=yes

# 强制全量（排除增量缓存假象）
find gd_eos/gen gd_eos_editor/gen -name "*.obj" -delete
rm -f .sconsign.dblite

# 生成确定性
python -c "import sys; sys.path.insert(0,'tools'); import binding_generator.main as m; m.generate_bindings(3,1,False)"
md5sum gd_eos/gen/include/interfaces/*.h | md5sum
```

## 验证结果

| 项 | 关闭 | 开启 |
|---|---|---|
| 全量重编 | 零错误 | 零错误 |
| 类型化重载数量 | 0 | 141 |
| 生成物模板痕迹 | 0 | — |
| 全局 `using namespace` | 0 | 0 |
| 两次生成哈希 | 一致 | — |

交叉检查（两态均执行）：宏调用实参数 vs 宏定义参数、`enable_if` 签名 vs `to_static_callable` 模板实参、孤立 `template<>` 行、`auto` 方法内残留 `{}`、重复定义、绑定符号无声明 —— 全部为 0。

## 回滚点

| 回滚到 | 操作 |
|---|---|
| 关闭特性 | 不传 `generate_typed_callable_bindings`（默认即关闭），重新生成并编译 |
| 完全回退 | `git revert` 本次提交；生成目录 `gd_eos/gen/` 已在 `.gitignore` 中，无需清理 |

## 已知边界

- 有捕获 lambda 与 `[](auto &&)` 无法转换为函数指针，编译期报错，属 `callable_mp_static` 固有约束。
- `EOSNotification::set_callback` 未加重载：它只存值，实际调用走变参 `notify(ARGS...)`，接收端无法约束签名。
- 该特性依赖 C++17，不可用 concepts / `requires`。
