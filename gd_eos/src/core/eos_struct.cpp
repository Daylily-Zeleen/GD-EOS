#include <core/eos_struct.h>

namespace godot::eos {

void EOSStruct::_bind_methods() {
    ClassDB::bind_method(D_METHOD("to_dict"), &EOSStruct::to_dict);
}

void EOSStruct::get_props(LocalVector<StringName> &r_props) const {
    auto props = get_property_list().filter(callable_mp_static(is_valid_prop));

    r_props.reserve(props.size());
    for (int i = 0; i < props.size(); ++i) {
        r_props.push_back(props[i].operator Dictionary()["name"]);
    }
}

String EOSStruct::_to_string() const {
    return vformat("<%s#%d>", get_class_static(), get_instance_id());
}

Dictionary EOSStruct::to_dict() const {
    LocalVector<StringName> prop_names;
    get_props(prop_names);

    Dictionary ret;
    for (int i = 0; i < prop_names.size(); ++i) {
        String prop_name = prop_names[i];
        auto val = get(prop_name);
        if (auto dc = cast_to<EOSStruct>(val)) {
            val = dc->to_dict();
        } else if (val.get_type() == Variant::DICTIONARY) {
            Dictionary dict = val.operator Dictionary();
            Dictionary new_dict;

            auto keys = dict.keys();
            auto values = dict.values();

            for (auto i = 0; i < keys.size(); ++i) {
                auto key = keys[i];
                auto val = values[i];

                if (auto dc = cast_to<EOSStruct>(key)) {
                    key = dc->to_dict();
                }
                if (auto dc = cast_to<EOSStruct>(val)) {
                    val = dc->to_dict();
                }

                new_dict[key] = val;
            }

            val = new_dict;
        } else if (val.get_type() == Variant::ARRAY) {
            Array arr = val;
            Array new_arr;
            for (auto i = 0; i < arr.size(); ++i) {
                Variant v = arr[i];
                if (auto dc = cast_to<EOSStruct>(v)) {
                    new_arr.push_back(dc->to_dict());
                } else {
                    new_arr.push_back(v);
                }
            }

            val = new_arr;
        }

        ret[prop_name] = val;
    }

    return ret;
}

#ifdef REUSE_EOS_STRUCT_ENABLED
constexpr uint32_t CACHE_CAPACITY = 64;

const LocalVector<EOSStruct::_CacheProp> &EOSStruct::_get_cache_props(const StringName &p_class_name, const EOSStruct *p_instance) {
    const auto it = cache_props.find(p_class_name);
    if (it != cache_props.end()) {
        return it->value;
    }

    LocalVector<_CacheProp> props;
    for (const Dictionary &prop : p_instance->get_property_list()) {
        if (!is_valid_prop(prop)) {
            continue;
        }
        _CacheProp slot;
        slot.name = prop["name"];
        slot.type = (Variant::Type)prop["type"].operator int();
        props.push_back(slot);
    }
    return cache_props.insert(p_class_name, props)->value;
}

void EOSStruct::_reset_for_cache() {
    for (const _CacheProp &prop : _get_cache_props(get_class(), this)) {
        if (prop.type == Variant::Type::STRING || prop.type == Variant::Type::STRING_NAME || prop.type == Variant::Type::NODE_PATH) {
            // null -> String 会转为 "<null>"，因此需要特殊处理
            set(prop.name, "");
        } else {
            // 回退为默认值
            set(prop.name, UtilityFunctions::type_convert({}, prop.type));
        }
    }
}

// C++17 不支持指定初始化器，逐字段赋值。
void *EOSStruct::_cache_create(void *p_token, void *p_instance) {
    EOSStruct *binding = (EOSStruct *)::godot::gdextension_interface::object_get_instance_binding(p_instance, ::godot::gdextension_interface::token, nullptr);
    binding->reference(); // 保有 1 个引用
    return binding;
}

void EOSStruct::_cache_free(void *p_token, void *p_instance, void *p_binding) {
    EOSStruct *binding = (EOSStruct *)p_binding;
    if (binding->unreference()) { // 解引用，并按需delete
        memdelete(binding);
    }
}

GDExtensionBool EOSStruct::_cache_reference(void *p_token, void *p_binding, GDExtensionBool p_reference) {
    if (p_reference) {
        return false;
    }

    EOSStruct *binding = (EOSStruct *)p_binding;
    if (binding->get_reference_count() == 1) { // 本机制保有的1个引用
        const StringName class_name = binding->get_class();

        // 移除过期的缓存
        if (cache_queue.size() >= CACHE_CAPACITY) {
            EOSStruct *outdated = cache_queue[0];
            const StringName outdated_class_name = outdated->get_class();

            auto &pool = cache[outdated_class_name];
            pool.erase_unordered(outdated);
            godot::gdextension_interface::object_free_instance_binding(outdated->_owner, &cache);
            outdated = nullptr;

            if (outdated_class_name != class_name) {
                cache.erase(outdated_class_name);
            }

            memcpy(cache_queue.ptr(), cache_queue.ptr() + 1, CACHE_CAPACITY - 1);
            cache_queue.resize(CACHE_CAPACITY - 1);
        }

        // 加入缓存之前进行对象的数据清理。
        binding->_reset_for_cache();

        // 加入缓存
        if (!cache.has(class_name)) {
            cache.insert(class_name, {});
        }

        auto &pool = cache.get(class_name);
        pool.push_back(binding);
        cache_queue.push_back(binding);
        return false;
    }

    return binding->get_reference_count() == 0;
}

GDExtensionInstanceBindingCallbacks EOSStruct::cache_instance_binding_callbacks{
    &_cache_create,
    &_cache_free,
    &_cache_reference,
};
#endif // REUSE_EOS_STRUCT_ENABLED

} //namespace godot::eos