# 代码生成器配置

import os

# 项目根目录
project_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sdk_include_dir = os.path.join(project_root, "thirdparty", "eos-sdk", "SDK", "Include")
godot_cpp_include_dir = os.path.join(project_root, "thirdparty", "godot-cpp", "gen", "include")

# godot-cpp 用于本次构建的 extension_api.json。SConstruct 传 api_version="4.3"，
# 与 thirdparty/godot-cpp/tools/godotcpp.py::_get_api_file 的选择规则一致。
godot_cpp_api_version = "4.3"
godot_cpp_extension_api_file = os.path.join(
    project_root, "thirdparty", "godot-cpp", "gdextension",
    f"extension_api-{godot_cpp_api_version.replace('.', '-')}.json",
)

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
