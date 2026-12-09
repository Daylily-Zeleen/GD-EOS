# 代码生成器配置

import os

# 项目根目录
project_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sdk_include_dir = os.path.join(project_root, "thirdparty", "eos-sdk", "SDK", "Include")
godot_cpp_include_dir = os.path.join(project_root, "thirdparty", "godot-cpp", "gen", "include")

# godot-cpp 用于本次构建的 extension_api.json。SConstruct 传 api_version="4.3"。
#
# 仓库 pin 的 godot-cpp（submodule 指针）用带版本号的文件名
# （extension_api-4-3.json）；旧版 godot-cpp 只有单一的 extension_api.json。
# 优先取带版本号的那个，找不到才回退——回退说明 submodule 没更新到 pin，
# 打一行警告提示，避免静默用错 API 定义。
godot_cpp_api_version = "4.3"
_godot_cpp_gdextension_dir = os.path.join(project_root, "thirdparty", "godot-cpp", "gdextension")


def _find_extension_api_file() -> str:
    versioned = os.path.join(
        _godot_cpp_gdextension_dir,
        f"extension_api-{godot_cpp_api_version.replace('.', '-')}.json",
    )
    if os.path.isfile(versioned):
        return versioned

    legacy = os.path.join(_godot_cpp_gdextension_dir, "extension_api.json")
    if os.path.isfile(legacy):
        print(
            f"WARNING: 未找到 {os.path.basename(versioned)}，回退到 extension_api.json。"
            f"请确认 thirdparty/godot-cpp 已更新到仓库 pin。"
        )
        return legacy

    raise FileNotFoundError(
        f"找不到 extension_api 文件，已尝试: {versioned}, {legacy}"
    )


godot_cpp_extension_api_file = _find_extension_api_file()

# 生成代码输出目录
gen_dir = os.path.join(project_root, "gd_eos/gen/")
gen_include_dir = os.path.join(gen_dir, "include")
gen_src_dir = os.path.join(gen_dir, "src")

eos_struct_h_file = "core/eos_struct.h"


# 结构体展开阈值（运行时可变，通过 generate_config 对象共享）
class _GenerateConfig:
    min_field_count_to_expand_input_structs: int = 3
    min_field_count_to_expand_callback_structs: int = 1
    assume_only_one_local_user: bool = False
    generate_typed_callable_bindings: bool = False


generate_config = _GenerateConfig()
