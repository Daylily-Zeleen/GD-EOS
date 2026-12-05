# Variant Union 转换函数代码生成器

from binding_generator.context import structs, variant_unions
from binding_generator.models import VariantUnionInfo
from binding_generator.utils.type import decay_eos_type, get_special_builtin_godot_type

# ─── 基础 C 类型 → Variant 映射规则 ────────────────────────────────────
# 每条规则: (variant_type, variant_to_eos_expr, eos_to_variant_expr)
#   variant_to_eos_expr: {field} = 联合体字段名
#   eos_to_variant_expr: {field} = 联合体字段名

_BASIC_C_TYPE_RULES: dict[str, tuple[str, str, str]] = {
    "int64_t": ("Variant::INT", "p_union.{field} = p_gd;", "return p_union.{field};"),
    "uint64_t": ("Variant::INT", "p_union.{field} = p_gd;", "return p_union.{field};"),
    "int32_t": ("Variant::INT", "p_union.{field} = p_gd;", "return p_union.{field};"),
    "uint32_t": ("Variant::INT", "p_union.{field} = p_gd;", "return p_union.{field};"),
    "double": ("Variant::FLOAT", "p_union.{field} = p_gd;", "return p_union.{field};"),
    "float": ("Variant::FLOAT", "p_union.{field} = p_gd;", "return p_union.{field};"),
    "EOS_Bool": ("Variant::BOOL", "p_union.{field} = p_gd;", "return p_union.{field} != EOS_FALSE;"),
    "const char*": (
        "Variant::STRING",
        "r_str_cache = String(p_gd).utf8(); p_union.{field} = r_str_cache.size() == 1 ? nullptr : r_str_cache.ptr();",
        "return String::utf8(p_union.{field});",
    ),
    # EOS_AntiCheatCommon_ClientHandle 在 SDK 里是 void*，但与结构体字段保持一致，
    # 一律用 handle_int_t 以整数形式暴露。
    "EOS_AntiCheatCommon_ClientHandle": (
        "Variant::INT",
        "p_union.{field} = ::godot::eos::int_to_handle<decltype(p_union.{field})>(p_gd);",
        "return ::godot::eos::handle_to_int(p_union.{field});",
    ),
}

_GODOT_TYPE_RULES: dict[str, tuple[str, str, str]] = {
    # 映射到 Godot 内置类型的特殊 EOS 内置类型的规则
    # 以 Godot 类型名称为键（通过 remap_type 发现），而非 EOS 类型名称
    # 这避免了在生成器中硬编码特定的 EOS 类型名称
    "Vector3": (
        "Variant::VECTOR3",
        "to_eos_type_out<Vector3, decltype(p_union.{field})>(Vector3(p_gd), p_union.{field});",
        "return Vector3{{ p_union.{field}.x, p_union.{field}.y, p_union.{field}.z }};",
    ),
    "Quaternion": (
        "Variant::QUATERNION",
        "to_eos_type_out<Quaternion, decltype(p_union.{field})>(Quaternion(p_gd), p_union.{field});",
        "return Quaternion{{ p_union.{field}.x, p_union.{field}.y, p_union.{field}.z, p_union.{field}.w }};",
    ),
}


def _infer_struct_rule(c_type: str) -> tuple[str, str, str] | None:
    # 根据结构体字段组成自动检测转换规则
    #
    # 检测策略:
    # 1. 如果结构体在 structs 字典中，分析其字段:
    #    - 3 个 float 字段 (x, y, z) → Vector3
    #    - 4 个 float 字段 (w, x, y, z) → Quaternion
    # 2. 如果类型是特殊内置类型（不在 structs 字典中），
    #    通过 get_special_builtin_godot_type() 和 _GODOT_TYPE_RULES 使用 Godot 类型映射
    decayed = decay_eos_type(c_type)

    # 策略 1: 从 structs 字典分析结构体字段
    if decayed in structs:
        fields = structs[decayed].fields
        field_names = list(fields.keys())
        field_types = [fields[f].type for f in field_names]

        if all(ft == "float" for ft in field_types):
            if len(field_names) == 3 and set(field_names) == {"x", "y", "z"}:
                to_eos = "to_eos_type_out<Vector3, decltype(p_union.{field})>(Vector3(p_gd), p_union.{field});"
                to_variant = "return Vector3{{ p_union.{field}.x, p_union.{field}.y, p_union.{field}.z }};"
                return ("Variant::VECTOR3", to_eos, to_variant)

            if len(field_names) == 4 and set(field_names) == {"w", "x", "y", "z"}:
                to_eos = "to_eos_type_out<Quaternion, decltype(p_union.{field})>(Quaternion(p_gd), p_union.{field});"
                to_variant = "return Quaternion{{ p_union.{field}.x, p_union.{field}.y, p_union.{field}.z, p_union.{field}.w }};"
                return ("Variant::QUATERNION", to_eos, to_variant)

    # 策略 2: 对特殊内置类型使用 Godot 类型映射
    gd_type = get_special_builtin_godot_type(decayed)
    if gd_type is not None and gd_type in _GODOT_TYPE_RULES:
        variant_type, to_eos, to_variant = _GODOT_TYPE_RULES[gd_type]
        return (variant_type, to_eos, to_variant)

    return None


def _find_rule(c_type: str) -> tuple[str, str, str] | None:
    # 查找 C 类型的转换规则
    rule = _BASIC_C_TYPE_RULES.get(c_type)
    if rule is not None:
        return rule
    return _infer_struct_rule(c_type)


# ─── C 类型优先级（用于优先选择）──────────────────────────────────
# 当多个 C 类型在 variant_to_eos_union 中映射到相同的 Variant 类型时，
# 选择优先级最高的那个，避免重复的 switch case 标签

_C_TYPE_PRIORITY: dict[str, int] = {
    "int64_t": 40,
    "uint64_t": 30,
    "int32_t": 20,
    "uint32_t": 10,
    "double": 20,
    "float": 10,
}


# ─── Variant 类型穿透情况 ─────────────────────────────────────────

_STRING_VARIANT_TYPES = ["Variant::STRING", "Variant::STRING_NAME", "Variant::NODE_PATH"]
_VECTOR3_VARIANT_TYPES = ["Variant::VECTOR3", "Variant::VECTOR3I"]


# ─── 按联合体类型分组 ───────────────────────────────────────────────


def _union_type_expr(info: VariantUnionInfo) -> str:
    # 结构体的匿名 union 各自的独立 C++ 类型，用它作为 `if constexpr` 的判据。
    # 不能用枚举类型作判据：EOS_ELobbyAttributeType / EOS_ESessionAttributeType
    # 只是 EOS_EAttributeType 的 typedef，三者是同一个类型，无法区分。
    return f"decltype({info.struct_name}::{info.union_field_name})"


def _group_by_union_type() -> list[tuple[str, VariantUnionInfo]]:
    # 同一 union 类型可能被多条记录指向（多个字段引用同一结构体字段，
    # 或同一枚举的多个 typedef 指向同一结构体），合并为一个生成单元。
    groups: dict[str, VariantUnionInfo] = {}
    for info in variant_unions.values():
        key: str = _union_type_expr(info)
        existing: VariantUnionInfo | None = groups.get(key)
        if existing is None:
            groups[key] = VariantUnionInfo(
                struct_name=info.struct_name,
                union_field_name=info.union_field_name,
                type_field_name=info.type_field_name,
                enum_type=info.enum_type,
                fields=list(info.fields),
            )
            continue

        seen: set[tuple[str, str]] = {(f.enum_member, f.union_field_name) for f in existing.fields}
        for vf in info.fields:
            k: tuple[str, str] = (vf.enum_member, vf.union_field_name)
            if k in seen:
                continue
            seen.add(k)
            existing.fields.append(vf)

    # 排序保证生成结果与文件遍历顺序无关
    return sorted(groups.items(), key=lambda kv: kv[1].struct_name)


# ─── 生成 variant_to_eos_union ───────────────────────────────────────────


def _alias_name(info: VariantUnionInfo) -> str:
    # 每个匿名联合体一个具名别名，避免函数签名里反复出现 decltype(...)
    return f"_VU_{info.struct_name}_{info.union_field_name}"


def _gen_variant_to_eos_cases(info: VariantUnionInfo) -> list[str]:
    # 为一个联合体生成 variant→eos 方向的 switch 分支
    #
    # 每个 Variant 类型只生成一个 case（C++ switch 不允许重复的 case 标签），
    # 同类型多个字段时按 _C_TYPE_PRIORITY 选一个。
    lines: list[str] = []

    # variant_type → [(enum_member, to_eos_line, c_type)]
    variant_groups: dict[str, list[tuple[str, str, str]]] = {}

    for vf in info.fields:
        rule = _find_rule(vf.c_type)
        if rule is None:
            print(f"[union_generator] 警告: C 类型 '{vf.c_type}' 没有映射规则 (枚举成员: {vf.enum_member})")
            continue
        variant_type, to_eos_expr, _ = rule
        variant_groups.setdefault(variant_type, []).append(
            (vf.enum_member, to_eos_expr.format(field=vf.union_field_name), vf.c_type)
        )

    for variant_type, members in variant_groups.items():
        enum_member, to_eos_line, _ = max(members, key=lambda m: _C_TYPE_PRIORITY.get(m[2], 0))

        if variant_type == "Variant::STRING":
            for svt in _STRING_VARIANT_TYPES:
                lines.append(f"        case {svt}:")
            lines.append("        {")
        elif variant_type == "Variant::VECTOR3":
            for svt in _VECTOR3_VARIANT_TYPES:
                lines.append(f"        case {svt}:")
            lines.append("        {")
        else:
            lines.append(f"        case {variant_type}: {{")

        lines.append(f"            r_union_type = {info.enum_type}::{enum_member};")
        lines.append(f"            {to_eos_line}")
        lines.append("        } break;")

    return lines


def _gen_eos_to_variant_cases(info: VariantUnionInfo) -> list[str]:
    # 为一个联合体生成 eos→variant 方向的 switch 分支
    lines: list[str] = []

    for vf in info.fields:
        rule = _find_rule(vf.c_type)
        if rule is None:
            continue
        lines.append(f"        case {info.enum_type}::{vf.enum_member}: {{")
        lines.append(f"            {rule[2].format(field=vf.union_field_name)}")
        lines.append("        } break;")

    return lines


# ─── 按联合体生成特化 ─────────────────────────────────────────────


def _gen_codec_spec(info: VariantUnionInfo) -> list[str]:
    # 生成一个联合体对应的 _UnionCodec 偏特化
    #
    # 必须是偏特化而非全特化：全特化的成员函数体会被急切实例化，
    # 未使用到的组合也会参与编译。多一个 Placeholder 形参后，
    # 每个特化都是偏特化，成员函数体只在被调用时实例化。
    alias: str = _alias_name(info)
    enum_ty: str = info.enum_type
    lines: list[str] = [
        "template <void *Placeholder>",
        f"struct _UnionCodec<{enum_ty}, {alias}, Placeholder> {{",
        f"    static void to_eos(const Variant &p_gd, {alias} &p_union, {enum_ty} &r_union_type, CharString &r_str_cache) {{",
        "        switch (p_gd.get_type()) {",
    ]
    lines += _gen_variant_to_eos_cases(info)
    lines += [
        "        default: {",
        '            ERR_PRINT(vformat("Unsupport variant", Variant::get_type_name(p_gd.get_type())));',
        "        } break;",
        "        }",
        "    }",
        "",
        f"    static Variant to_variant(const {alias} &p_union, {enum_ty} p_union_type) {{",
        "        switch (p_union_type) {",
    ]
    lines += _gen_eos_to_variant_cases(info)
    lines += [
        "        default: {",
        f'            ERR_FAIL_V_MSG({{}}, vformat("Unsupported {enum_ty}: ", (int)p_union_type));',
        "        } break;",
        "        }",
        "    }",
        "};",
        "",
    ]
    return lines


# ─── 主生成入口点 ─────────────────────────────────────────────


def gen_variant_union_conversions() -> str:
    # 生成 variant union 转换函数的 .inl 文件内容
    lines: list[str] = []
    lines.append("// 自动生成的 variant union 转换 - 请勿手动编辑")
    lines.append("// 由 tools/binding_generator/generator/union_generator.py 生成")
    lines.append("")

    if len(variant_unions) == 0:
        lines.append("// 未找到 variant union 类型")
        lines.append("")
        return "\n".join(lines)

    groups: list[tuple[str, VariantUnionInfo]] = _group_by_union_type()

    # 主模板只声明。第三个形参让下方每个特化成为偏特化，
    # 未被调用的组合既不实例化、也不参与编译。
    lines.append("template <typename UnionType, typename EOSUnion, void *Placeholder = nullptr>")
    lines.append("struct _UnionCodec;")
    lines.append("")

    # 对外接口保持普通函数，实参类型由调用方推导
    lines.append("template <typename UnionType, typename EOSUnion>")
    lines.append("inline void variant_to_eos_union(const Variant &p_gd, EOSUnion &p_union, UnionType &r_union_type, CharString &r_str_cache) {")
    lines.append("    _UnionCodec<UnionType, EOSUnion>::to_eos(p_gd, p_union, r_union_type, r_str_cache);")
    lines.append("}")
    lines.append("")
    lines.append("template <typename UnionType, typename EOSUnion>")
    lines.append("inline Variant eos_union_to_variant(const EOSUnion &p_union, UnionType p_union_type) {")
    lines.append("    return _UnionCodec<UnionType, EOSUnion>::to_variant(p_union, p_union_type);")
    lines.append("}")
    lines.append("")

    for _, info in groups:
        lines.append(f"// {info.struct_name}::{info.union_field_name}")
        lines.append(f"using {_alias_name(info)} = decltype({info.struct_name}::{info.union_field_name});")
        lines.append("")
        lines += _gen_codec_spec(info)

    return "\n".join(lines)
