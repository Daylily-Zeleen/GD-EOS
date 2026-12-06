# 命名转换工具

import os
import re
from functools import lru_cache
from binding_generator.config import godot_cpp_include_dir
from binding_generator.utils.common import assert_condition

_SNAKE_CASE_MULTI_UNDERSCORE = re.compile(r"_+")
_VERSION_SUFFIX_PATTERN = re.compile(r"_v(\d+)$")

_OUT_PARAM_PREFIXES = ("Out", "InOut", "bOut")


def is_out_param_name(name: str) -> bool:
    return name.startswith(_OUT_PARAM_PREFIXES)


def strip_out_param_prefix(name: str) -> str:
    return name.removeprefix("InOut").removeprefix("bOut").removeprefix("Out")


_ABBREVIATION_PATTERNS = [
    (re.compile(r"(?<=_)u_r_i(?=_|$)"), "uri"),
    (re.compile(r"(?<=_)u_r_l(?=_|$)"), "url"),
    (re.compile(r"(?<=_)r_t_c(?=_|$)"), "rtc"),
    (re.compile(r"(?<=_)u_i(?=_|$)"), "ui"),
    (re.compile(r"(?<=_)k_w_s(?=_|$)"), "kws"),
    (re.compile(r"(?<=_)n_a_t(?=_|$)"), "nat"),
    (re.compile(r"(?<=_)a_p_i(?=_|$)"), "api"),
    (re.compile(r"(?<=_)i_d(?=_|$)"), "id"),
    (re.compile(r"(?<=_)e_o_s(?=_|$)"), "eos"),
    (re.compile(r"(?<=_)s_d_k(?=_|$)"), "sdk"),
    (re.compile(r"(?<=_)p2_p(?=_|$)"), "p2p"),
    (re.compile(r"^u_r_i_"), "uri_"),
    (re.compile(r"^u_r_l_"), "url_"),
    (re.compile(r"^r_t_c_"), "rtc_"),
    (re.compile(r"^u_i_"), "ui_"),
    (re.compile(r"^k_w_s_"), "kws_"),
    (re.compile(r"^n_a_t_"), "nat_"),
    (re.compile(r"^a_p_i_"), "api_"),
    (re.compile(r"^i_d_"), "id_"),
    (re.compile(r"^e_o_s_"), "eos_"),
    (re.compile(r"^s_d_k_"), "sdk_"),
    (re.compile(r"^p2_p_"), "p2p_"),
]

_HUNGARIAN_PREFIXES = ("b", "p", "n", "sz", "l", "dw", "h", "f")


def remove_backslash_of_last_line(lines: list[str]):
    assert_condition(len(lines), "[naming] 移除末尾反斜杠失败: 行列表为空")
    lines[len(lines) - 1] = lines[len(lines) - 1].removesuffix("\\")


@lru_cache(maxsize=4096)
def to_snake_case(text: str) -> str:
    text = text.split("[", 1)[0].removeprefix("b")
    snake_str: str = "".join(["_" + char.lower() if char.isupper() else char for char in text])
    result = snake_str.lstrip("_")
    result = _SNAKE_CASE_MULTI_UNDERSCORE.sub("_", result)

    for pattern, replacement in _ABBREVIATION_PATTERNS:
        result = pattern.sub(replacement, result)

    for prefix in _HUNGARIAN_PREFIXES:
        if result.startswith(prefix + "_") and len(result) > len(prefix) + 1:
            next_char = result[len(prefix) + 1]
            if next_char.islower():
                result = result[len(prefix) + 1 :]
                break

    result = result.removesuffix("_handle").replace("_handle_", "_")
    return result


def convert_handle_class_name(handle_type: str) -> str:
    if handle_type == "EOS_HUserInfo":
        return "EOSUserInfoInterface"
    text: str = handle_type.removeprefix("EOS_H")
    if text == "EOS":
        return text
    if text.startswith("EOS_"):
        text = text.replace("EOS_", "EOS")
    if not text.startswith("EOS"):
        text = "EOS" + text
    return text


_ABBREVIATIONS: set[str] = {
    "rtc",
    "p2p",
    "ui",
    "kws",
}

_SPECIAL_WORD_MAPPINGS: dict[str, str] = {
    "sdk": "Platform",
}

_WORD_BOUNDARIES: list[str] = [
    "player",
    "data",
    "storage",
    "title",
    "anti",
    "cheat",
    "server",
    "client",
    "common",
    "progression",
    "snapshot",
    "custom",
    "invites",
    "integrated",
    "platform",
    "user",
    "info",
]


def _split_compound_word(word: str) -> list[str]:
    for boundary in _WORD_BOUNDARIES:
        if word.startswith(boundary) and len(word) > len(boundary):
            rest = word[len(boundary) :]
            return [boundary] + _split_compound_word(rest)
    return [word] if word else []


def _convert_word(word: str) -> str:
    if word in _ABBREVIATIONS:
        return word.upper()
    if word in _SPECIAL_WORD_MAPPINGS:
        return _SPECIAL_WORD_MAPPINGS[word]
    parts = _split_compound_word(word)
    return "".join(p.capitalize() for p in parts)


def convert_interface_class_name(interface_name_lower: str) -> str:
    if interface_name_lower in ["eos_common", "common", "e_o_s"]:
        interface_name_lower = "eos"
    if interface_name_lower == "eos":
        return "EOS"
    if interface_name_lower == "eos_userinfo":
        return "EOSUserInfoInterface"
    name_splits: list[str] = interface_name_lower.removeprefix("eos_").split("_")
    converted_parts: list[str] = [_convert_word(part) for part in name_splits]
    return "EOS" + "".join(converted_parts)


def convert_to_interface_lower(file_name: str) -> str:
    splits: list[str] = file_name.rsplit("\\", 1)
    f: str = splits[len(splits) - 1]
    if f == "eos_types.h":
        return "platform"
    if f in ["eos_init.h", "eos_logging.h"]:
        return "common"
    return f.removesuffix("_types.h").removesuffix(".h").replace("_sdk", "_platform").removeprefix("eos_")


def convert_enum_type(ori: str) -> str:
    if ori.startswith("EOS_E"):
        return ori.replace("EOS_E", "")
    elif "_E" in ori:
        splits: list[str] = ori.split("_")
        splits[2] = splits[2].removeprefix("E")
        splits.pop(0)
        return "_".join(splits)
    else:
        print(f"[naming] 不支持的类型转换: '{ori}'")
        return ori


def convert_enum_value(ori: str) -> str:
    return ori.removeprefix("EOS_")


def convert_constant_name(name: str) -> str:
    return name.removeprefix("EOS_")


def convert_constant_as_method_name(name: str) -> str:
    return f"get_{name.removeprefix('EOS_').replace('OPT_', 'ONLINE_PLATFORM_TYPE_').replace('IPT', 'INTEGRATED_PLATFORM_TYPE_')}"


def convert_to_struct_class(struct_type: str) -> str:
    return decay_eos_type(struct_type).replace("EOS_", "EOS")


_decay_eos_type_cache: dict[str, str] = {}

# 前置限定符与后置指针/引用符号；必须按关键字移除，不能用 str.lstrip，否则 "char*" 会被剥成 "har"。
_TYPE_LEADING_QUALIFIERS = re.compile(r"^(?:const\s+|struct\s+|enum\s+|class\s+|volatile\s+)+")
_TYPE_TRAILING_POINTERS = re.compile(r"[\s*&]+$")


def decay_eos_type(t: str) -> str:
    if t in _decay_eos_type_cache:
        return _decay_eos_type_cache[t]
    ret: str = _TYPE_TRAILING_POINTERS.sub("", _TYPE_LEADING_QUALIFIERS.sub("", t.strip()))
    _decay_eos_type_cache[t] = ret
    return ret


def convert_to_signal_name(callback_type: str, method_name: str = "") -> str:
    from binding_generator.context import handles

    if len(method_name) <= 0:
        for infos in handles.values():
            methods = infos.methods
            for m in methods:
                for a in methods[m].args:
                    if decay_eos_type(a.type) == callback_type:
                        assert_condition(len(method_name) == 0, f"[naming] 回调 '{callback_type}' 匹配到多个方法名: '{method_name}'")
                        method_name = m

    ret: str = to_snake_case(callback_type.rsplit("_", 1)[1])

    version_match = _VERSION_SUFFIX_PATTERN.search(ret)
    version_suffix = version_match.group(0) if version_match else ""

    if version_suffix:
        ret = ret.removesuffix(version_suffix)

    ret = ret.removesuffix("_callback") + version_suffix

    if not ret.startswith("on_"):
        ret = "on_" + ret

    if "AddNotify" in method_name:
        ret = ret.removeprefix("on_")
    elif callback_type in [
        "EOS_PlayerDataStorage_OnWriteFileCompleteCallback",
        "EOS_PlayerDataStorage_OnReadFileCompleteCallback",
        "EOS_TitleStorage_OnReadFileCompleteCallback",
    ]:
        ret = ret.removeprefix("on_") + "d"

    return ret


# godot-cpp 中各类的继承关系。生成类的基类链由这些类型构成：
#   EOSStruct     -> RefCounted -> Object
#   EOSHandle     -> RefCounted -> Object
#   EOSInterfaces -> Object
_GODOT_CPP_BASE_CHAIN: dict[str, str | None] = {
    "Object": None,
    "RefCounted": "Object",
}


def _extract_public_methods(godot_cpp_class: str) -> set[str]:
    # 只提取 public 段里的方法名。protected/private 的同名声明不构成 API 冲突，
    # 生成类不必规避它们（例如 Object::_to_string 是 protected 的钩子）。
    header_path: str = os.path.join(
        godot_cpp_include_dir, "godot_cpp", "classes", f"{to_snake_case(godot_cpp_class)}.hpp"
    )
    if not os.path.isfile(header_path):
        return set()

    with open(header_path, "r", encoding="utf-8") as f:
        lines = f.read().split("\n")

    method_pattern = re.compile(r"^\t(?:static\s+|virtual\s+)?(?:const\s+)?[A-Za-z_][\w:<>,\s\*&]*?\s+([a-z_]\w*)\s*\(")
    _KEYWORDS = {"for", "if", "while", "return", "else", "switch", "sizeof"}

    names: set[str] = set()
    access: str = "private"   # class 默认 private
    for line in lines:
        stripped = line.strip()
        if stripped in ("public:", "protected:", "private:"):
            access = stripped.rstrip(":")
            continue
        if access != "public":
            continue
        m = method_pattern.match(line)
        if m and m.group(1) not in _KEYWORDS:
            names.add(m.group(1))
    return names


@lru_cache(maxsize=None)
def get_native_method_names(godot_cpp_class: str = "Object") -> frozenset[str]:
    # 返回某个 godot-cpp 类**及其全部基类**的 public 方法名。
    # 结果按类缓存，避免重复解析头文件。
    names: set[str] = set()
    current: str | None = godot_cpp_class
    while current is not None:
        names |= _extract_public_methods(current)
        current = _GODOT_CPP_BASE_CHAIN.get(current)
    return frozenset(names)


def get_native_methods_of_gd_base(eos_gd_base: str) -> frozenset[str]:
    # 把生成类的基类映射到 godot-cpp 的根，再取该根的完整方法集合。
    # EOSStruct / EOSHandle 走 RefCounted；EOSInterfaces 只到 Object。
    return get_native_method_names("Object" if eos_gd_base == "EOSInterfaces" else "RefCounted")


def convert_method_name(method_name: str, handle_type: str = "") -> str:
    from binding_generator.context import handles

    if method_name == "EOS_Logging_SetCallback":
        return "set_logging_callback"
    elif method_name == "EOS_Platform_Create":
        return "platform_create"
    else:
        if len(handle_type) <= 0:
            for h in handles:
                for m in handles[h].methods:
                    if m == method_name:
                        handle_type = h
                        break
                if len(handle_type):
                    break
        assert_condition(len(handle_type) != 0, f"[naming] 找不到方法 '{method_name}' 对应的句柄类型")

        from binding_generator.utils.type import get_base_class

        native_names: frozenset[str] = get_native_methods_of_gd_base(get_base_class(handle_type))

        def _is_taken(candidate: str) -> bool:
            # 两类占用，判定方式不同，但都意味着 candidate 不能用：
            #  1) 同句柄内另一个方法解析后同名（末段完全相等才算，不能用 endswith）
            #  2) 与基类的 public 方法同名（会隐藏而非覆写基类版本）
            for m in handles[handle_type].methods:
                if m != method_name and m.rsplit("_", 1)[1] == candidate:
                    return True
            resolved: str = to_snake_case(candidate).removeprefix("e_")
            return resolved in native_names

        # 从最后一段开始，冲突时把起始位置向前移一段重新拼接，直到不再冲突。
        # 命名段为 EOS_<A>_<B>_<C>...，去掉 EOS 前缀后按段滑动。
        segments: list[str] = method_name.split("_")[1:]
        begin: int = len(segments) - 1
        candidate_method_name: str = "".join(segments[begin:])
        while _is_taken(candidate_method_name) and begin > 0:
            begin -= 1
            candidate_method_name = "".join(segments[begin:])

        return to_snake_case(candidate_method_name).removeprefix("e_")


def convert_prefix_tab(line: str) -> str:
    return line.replace("\t", "    ")


def convert_result_type(method_name: str) -> str:
    return "EOS" + method_name.split("_", 1)[1] + "Result"
