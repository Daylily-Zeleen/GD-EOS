#pragma once

#include <godot_cpp/classes/ref_counted.hpp>

namespace godot::eos {

class EOSHandle : public RefCounted {
    GDCLASS(EOSHandle, RefCounted)
protected:
    static void _bind_methods() {}
};

}; //namespace godot::eos
