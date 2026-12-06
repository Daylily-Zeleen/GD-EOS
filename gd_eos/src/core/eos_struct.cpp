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

} //namespace godot::eos