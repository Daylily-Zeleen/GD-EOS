#pragma once

#include <godot_cpp/classes/object.hpp>

namespace godot::eos {

class EOSInterfaces : public Object {
    GDCLASS(EOSInterfaces, Object)
protected:
    static void _bind_methods() {}
};

}; //namespace godot::eos
