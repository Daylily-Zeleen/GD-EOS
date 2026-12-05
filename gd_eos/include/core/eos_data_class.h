#pragma once

#include "utils.h"

#include <godot_cpp/classes/ref_counted.hpp>

namespace godot::eos {

class EOSDataClass : public RefCounted {
    GDCLASS(EOSDataClass, RefCounted)

    static bool is_valid_prop(const Dictionary &p_prop) {
        return ((int64_t)(p_prop["usage"]) & PROPERTY_USAGE_STORAGE) != 0 &&
                ((String)(p_prop["name"])) != "print_options" && p_prop["name"] != "script";
    }

protected:
    static void _bind_methods();

    LocalVector<StringName> get_props() const;

public:
    String _to_string() const;

public:
    Dictionary to_dict() const;
};

class EOSPackedResult : public EOSDataClass {
    GDCLASS(EOSPackedResult, EOSDataClass)
protected:
    static void _bind_methods() {}
};

class EOSCallbackInfo : public EOSDataClass {
    GDCLASS(EOSCallbackInfo, EOSDataClass)
protected:
    static void _bind_methods() {}
};

class EOSOptions : public EOSDataClass {
    GDCLASS(EOSOptions, EOSDataClass)
protected:
    static void _bind_methods() {}
};

class EOSIntegratedPlatformInitOptions : public EOSOptions {
    GDCLASS(EOSIntegratedPlatformInitOptions, EOSOptions)

protected:
    static void _bind_methods() {}

public:
    virtual void *to_eos_ptr() { return nullptr; }
};

}; //namespace godot::eos
