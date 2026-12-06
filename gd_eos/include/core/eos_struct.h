#pragma once

#include "utils.h"

#include <godot_cpp/classes/ref_counted.hpp>

namespace godot::eos {

class EOSStruct : public RefCounted {
    GDCLASS(EOSStruct, RefCounted)

    static bool is_valid_prop(const Dictionary &p_prop) {
        return ((int64_t)(p_prop["usage"]) & PROPERTY_USAGE_DEFAULT) == PROPERTY_USAGE_DEFAULT && p_prop["name"] != "script";
    }

protected:
    static void _bind_methods();

    void get_props(LocalVector<StringName> &r_props) const;

public:
    String _to_string() const;

public:
    Dictionary to_dict() const;

#ifdef REUSE_EOS_STRUCT_ENABLED
private:
    // 回收时要重置的属性。首次回收该类型时从 get_property_list() 提取一次，
    // 之后直接遍历这张表，避免每次都重建 Dictionary 列表。
    struct _CacheProp {
        StringName name;
        Variant::Type type;
    };

    inline static HashMap<StringName, LocalVector<EOSStruct *>> cache;
    inline static LocalVector<EOSStruct *> cache_queue;
    inline static HashMap<StringName, LocalVector<_CacheProp>> cache_props;
    static GDExtensionInstanceBindingCallbacks cache_instance_binding_callbacks;

    static const LocalVector<_CacheProp> &_get_cache_props(const StringName &p_class_name, const EOSStruct *p_instance);
    void _reset_for_cache();

    static void *_cache_create(void *p_token, void *p_instance);
    static void _cache_free(void *p_token, void *p_instance, void *p_binding);
    static GDExtensionBool _cache_reference(void *p_token, void *p_binding, GDExtensionBool p_reference);

public:
    GDExtensionInstanceBindingCallbacks callbacks;
    template <typename T, std::enable_if_t<std::is_base_of_v<EOSStruct, T>> *_dummy = nullptr>
    static _FORCE_INLINE_ Ref<T> create() {
        const StringName &class_name = T::get_class_static();
        if (cache.has(class_name)) {
            auto &pool = cache.get(class_name);
            T *ret = static_cast<T *>(pool[pool.size() - 1]);
            if (pool.size() == 1)
                cache.erase(class_name);
            else
                pool.resize(pool.size() - 1);

            cache_queue.erase(ret);
            return ret;
        }

        T *ret = memnew(T);
        ::godot::gdextension_interface::object_get_instance_binding(ret->_owner, &cache, &cache_instance_binding_callbacks);
        return ret;
    }
#else // !REUSE_EOS_STRUCT_ENABLED
public:
    template <typename T, std::enable_if_t<std::is_base_of_v<EOSStruct, T>> *_dummy = nullptr>
    static _FORCE_INLINE_ Ref<T> create() {
        return memnew(T);
    }
#endif // REUSE_EOS_STRUCT_ENABLED
};

class EOSPackedResult : public EOSStruct {
    GDCLASS(EOSPackedResult, EOSStruct)
protected:
    static void _bind_methods() {}
};

class EOSCallbackInfo : public EOSStruct {
    GDCLASS(EOSCallbackInfo, EOSStruct)
protected:
    static void _bind_methods() {}
};

class EOSOptions : public EOSStruct {
    GDCLASS(EOSOptions, EOSStruct)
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
