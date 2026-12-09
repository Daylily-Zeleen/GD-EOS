#pragma once

#include <eos_sdk.h>
#include <eos_version.h>

#ifndef EOS_HOTFIX_VERSION
#define EOS_HOTFIX_VERSION 0
#endif // EOS_HOTFIX_VERSION

#define _EOS_VERSION_MIN_VERSION(major, minor, patch, hotfix) (                                    \
        EOS_MAJOR_VERSION > major ||                                                               \
        (EOS_MAJOR_VERSION == major && EOS_MINOR_VERSION > minor) ||                               \
        (EOS_MAJOR_VERSION == major && EOS_MINOR_VERSION == minor && EOS_PATCH_VERSION > patch) || \
        (EOS_MAJOR_VERSION == major && EOS_MINOR_VERSION == minor && EOS_PATCH_VERSION == patch && EOS_HOTFIX_VERSION >= hotfix))

#if _EOS_VERSION_MIN_VERSION(1, 18, 0, 0)
#include <eos_presence_localized_types.h>
#endif // _EOS_VERSION_MIN_VERSION(1, 18, 0, 0)

#include "godot_cpp/classes/weak_ref.hpp"
#include "godot_cpp/templates/hash_map.hpp"
#include "godot_cpp/variant/utility_functions.hpp"
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/version.hpp>
#include <godot_cpp/templates/local_vector.hpp>
#include <godot_cpp/variant/variant.hpp>

namespace godot::eos {

#define ENABLE_IF(condition) std::enable_if_t<condition> *_dummy = nullptr

template <typename T>
using gd_arg_t = std::conditional_t<!std::is_trivial_v<T> || (sizeof(T) > 8), const T &, T>;

template <typename T>
using handle_int_t = std::conditional_t<sizeof(T) == 8, int64_t, int32_t>;

template <typename T>
T int_to_handle(handle_int_t<T> p_int) { return reinterpret_cast<T>(p_int); }

template <typename T>
handle_int_t<T> handle_to_int(T p_handle) { return reinterpret_cast<handle_int_t<T>>(p_handle); }

#define _ARG_TYPE(arg) eos::gd_arg_t<decltype(arg)>

// =====================
// 类型化回调桥接
//
// 把 C++ 调用方传入的可调用对象转成 Callable，供现有 _CallbackClientData /
// _EOS_METHOD_CALLBACK 链路复用。要求可调用对象能转换为函数指针：
// 函数指针本身、无捕获且参数可匹配的 lambda（推荐 [](const auto &)）均可；
// 有捕获 lambda 与使用 auto&& 的泛型 lambda 都无法转换。
template <typename Ret, typename... Params, typename F>
inline Callable to_static_callable(F &&p_fn) {
    using Decayed = std::decay_t<F>;
    using FnPtr = Ret (*)(Params...);

    if constexpr (std::is_pointer_v<Decayed>) {
        static_assert(std::is_convertible_v<Decayed, FnPtr>,
                      "to_static_callable: 传入的函数指针签名与 EOS 回调不符");
        return callable_mp_static(p_fn);
    } else {
        static_assert(std::is_convertible_v<Decayed, FnPtr>,
                      "to_static_callable: 可调用对象必须能转换为函数指针。"
                      "请使用函数指针，或无捕获 lambda，且形参需匹配（推荐 [](const auto &)）。"
                      "有捕获的 lambda 与使用 auto&& 的泛型 lambda 均不支持。");
        return callable_mp_static(static_cast<FnPtr>(p_fn));
    }
}

// 判定 F 是否可退化为给定签名的静态函数指针
template <typename F, typename Ret, typename... Params>
inline constexpr bool is_static_callable_v =
        std::is_convertible_v<std::decay_t<F>, Ret (*)(Params...)> &&
        !std::is_same_v<std::decay_t<F>, Callable>;

// 成员函数指针版本：Ret/Params 由调用方显式给出，T/C 由实参推导。
template <typename Ret, typename... Params, typename T, typename C>
inline Callable to_member_callable_typed(T *p_obj, Ret (C::*p_method)(Params...)) {
    static_assert(std::is_base_of_v<Object, T>, "to_member_callable_typed: p_obj 必须继承自 godot::Object");
    return callable_mp(p_obj, p_method);
}

} //namespace godot::eos

namespace godot::eos::internal {

template <typename CharStringTy, typename SizeTy, std::enable_if_t<!std::is_same_v<decltype(&CharStringTy::resize), void>> *_dummy = nullptr>
void resize_char_string(CharStringTy &p_char_string, SizeTy p_size) {
    p_char_string.resize(p_size);
}

template <typename CharStringTy, typename SizeTy, std::enable_if_t<!std::is_same_v<decltype(&CharStringTy::resize_uninitialized), void>> *_dummy = nullptr>
void resize_char_string(CharStringTy &p_char_string, SizeTy p_size) {
    p_char_string.resize_uninitialized(p_size);
}

using HandleIntPtr = std::conditional_t<sizeof(EOS_HPlatform) == sizeof(uint64_t), uint64_t, uint32_t>;

class HandleCache {
private:
    static godot::HashMap<HandleIntPtr, godot::Ref<godot::WeakRef>> m_cache;

public:
    template <typename EOSHandle, typename GDHandle>
    static _FORCE_INLINE_ godot::Ref<GDHandle> get(EOSHandle p_handle) {
        if (p_handle == nullptr) {
            return {};
        } else {
            const auto it = m_cache.find(reinterpret_cast<HandleIntPtr>(p_handle));
            if (it != m_cache.end()) {
                godot::Ref<GDHandle> ret = it->value->get_ref();
                if (ret.is_valid()) {
                    return ret;
                } else {
                    m_cache.remove(it);
                }
            }

            godot::Ref<GDHandle> ret;
            ret.instantiate();
            ret->set_handle(p_handle);

            m_cache.insert(reinterpret_cast<HandleIntPtr>(p_handle), godot::UtilityFunctions::weakref(ret));
            return ret;
        }
    }

    template <typename EOSHandle>
    static _FORCE_INLINE_ void remove(EOSHandle p_handle) {
        m_cache.erase(reinterpret_cast<HandleIntPtr>(p_handle));
    }

    template <typename EOSHandle, typename GDHandle>
    static _FORCE_INLINE_ void put(EOSHandle p_handle, const godot::Ref<GDHandle> &p_ref) {
        if (p_handle != nullptr && p_ref.is_valid()) {
            m_cache.insert(reinterpret_cast<HandleIntPtr>(p_handle), godot::UtilityFunctions::weakref(p_ref));
        }
    }
};

#define _BIND_ENUM_CONSTANT(enum_type_name, e, e_bind) \
    godot::ClassDB::bind_integer_constant(get_class_static(), godot::_gde_constant_get_enum_name<enum_type_name>(enum_type_name::e, e_bind), e_bind, (GDExtensionInt)enum_type_name::e);

#define _BIND_ENUM_BITFIELD_FLAG(enum_type_name, e, e_bind) \
    godot::ClassDB::bind_integer_constant(get_class_static(), godot::_gde_constant_get_bitfield_name(enum_type_name::e, e_bind), e_bind, (GDExtensionInt)enum_type_name::e, true);

#define _BIND_CONSTANT(constant, constant_bind) \
    godot::ClassDB::bind_integer_constant(get_class_static(), "", constant_bind, (GDExtensionInt)constant);

#define SNAME(sn) []() -> const StringName & {static const StringName ret{sn};return ret; }()

#ifdef _MSC_VER // Check if using Microsoft Visual Studio
#define STRNCPY_S(dest, dest_size, src, count) strncpy_s(dest, dest_size, src, count)
#else
#define STRNCPY_S(dest, dest_size, src, count) strncpy(dest, src, count)
#endif

// 回调字段：setter 额外提供「静态可调用体」与「成员函数指针」两种模板重载。
// 结构定义处需提供 set_##field 的 Callable 版本，模板在此转发。
#define _DECLARE_SETGET_CALLBACK(field, ret_type, lambda_sig)                                                 \
    Callable get_##field() const { return field; }                                                            \
    void set_##field(const Callable &p_val) { field = p_val; }                                                \
    template <typename F>                                                                                     \
    std::enable_if_t<is_static_callable_v<F, ret_type, lambda_sig>, void>                                     \
    set_##field(F &&p_val) { set_##field(to_static_callable<ret_type, lambda_sig>(std::forward<F>(p_val))); } \
    template <typename T, typename C>                                                                         \
    std::enable_if_t<std::is_base_of_v<Object, T>, void>                                                      \
    set_##field(T *p_object, C p_method) { set_##field(to_member_callable_typed<ret_type, lambda_sig>(p_object, p_method)); }

#define _DECLARE_SETGET(field)           \
    decltype(field) get_##field() const; \
    void set_##field(_ARG_TYPE(field) p_val);

#define _DEFINE_SETGET(klass, field)                                    \
    decltype(klass::field) klass::get_##field() const { return field; } \
    void klass::set_##field(_ARG_TYPE(field) p_val) { field = p_val; }

#define _DECLARE_SETGET_FLAGS(field)     \
    decltype(field) get_##field() const; \
    void set_##field(decltype(field) p_val);

#define _DEFINE_SETGET_FLAGS(klass, field)                              \
    decltype(klass::field) klass::get_##field() const { return field; } \
    void klass::set_##field(decltype(field) p_val) { field = p_val; }

#define _DECLARE_SETGET_STR(field) \
    String get_##field() const;    \
    void set_##field(const String &p_val);

#define _DEFINE_SETGET_STR(klass, field)                                                 \
    String klass::get_##field() const { return String::utf8((char *)field.get_data()); } \
    void klass::set_##field(const String &p_val) { field = p_val.utf8(); }

#define _DEFINE_SETGET_STR_SOCKET_ID(klass, field)                                                                                                                 \
    String klass::get_##field() const { return String(&(field).SocketName[0]); }                                                                                   \
    void klass::set_##field(const String &p_val) {                                                                                                                 \
        auto ascii = p_val.ascii();                                                                                                                                \
        if ((ascii).size() > (EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1) && (ascii).get(EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1) != 0) {                                   \
            ERR_PRINT(vformat("EOS: Socket name \"%s\"'s length is greater than %d (in ASCII), will be truncated.", p_val, EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1)); \
            resize_char_string((ascii), EOS_P2P_SOCKETID_SOCKETNAME_SIZE);                                                                                         \
            (ascii).set(EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1, 0);                                                                                                  \
        }                                                                                                                                                          \
        memset(&(field).SocketName[0], 0, EOS_P2P_SOCKETID_SOCKETNAME_SIZE);                                                                                       \
        memcpy(&(field).SocketName[0], ascii.get_data(), MIN(ascii.size(), EOS_P2P_SOCKETID_SOCKETNAME_SIZE));                                                     \
    }

#define _DEFINE_SETGET_STR_SOCKET_NAME(klass, field)                                                                                                               \
    String klass::get_##field() const { return String((char *)field.get_data()); }                                                                                 \
    void klass::set_##field(const String &p_val) {                                                                                                                 \
        field = p_val.ascii();                                                                                                                                     \
        if ((field).size() > (EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1) && (field).get(EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1) != 0) {                                   \
            ERR_PRINT(vformat("EOS: Socket name \"%s\"'s length is greater than %d (in ASCII), will be truncated.", p_val, EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1)); \
            resize_char_string((field), EOS_P2P_SOCKETID_SOCKETNAME_SIZE);                                                                                         \
            (field).set(EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1, 0);                                                                                                  \
        }                                                                                                                                                          \
    }

#define _DECLARE_SETGET_STR_ARR(field)     \
    PackedStringArray get_##field() const; \
    void set_##field(const PackedStringArray &p_val);

#define _DEFINE_SETGET_STR_ARR(klass, field)                            \
    PackedStringArray klass::get_##field() const {                      \
        PackedStringArray ret;                                          \
        for (const CharString &str_buffer : field) {                    \
            ret.push_back(String::utf8((char *)str_buffer.get_data())); \
        }                                                               \
        return ret;                                                     \
    }                                                                   \
    void klass::set_##field(const PackedStringArray &p_val) {           \
        field.clear();                                                  \
        for (const String &str : p_val) {                               \
            field.push_back(str.length() ? str.utf8() : CharString{});  \
        }                                                               \
    }

#define _DECLARE_SETGET_STRUCT_PTR(gd_type, field) \
    gd_type get_##field() const;                   \
    void set_##field(const gd_type &p_val);

#define _DEFINE_SETGET_STRUCT_PTR(klass, gd_type, field)                                                  \
    gd_type klass::get_##field() const { return to_godot_type<const decltype(field) &, gd_type>(field); } \
    void klass::set_##field(const gd_type &p_val) { field = to_eos_type<const gd_type &, decltype(field)>(p_val); }

#define _DECLARE_SETGET_TYPED(field, type) \
    type get_##field() const;              \
    void set_##field(eos::gd_arg_t<type> p_val);

#define _DEFINE_SETGET_TYPED(klass, field, type)      \
    type klass::get_##field() const { return field; } \
    void klass::set_##field(eos::gd_arg_t<type> p_val) { field = p_val; }

#define _DECLARE_SETGET_BOOL(field)     \
    decltype(field) is_##field() const; \
    void set_##field(_ARG_TYPE(field) p_val);

#define _DECLARE_SETGET_BOOL_NAMED(field, getter, setter) \
    decltype(field) getter() const;                       \
    void setter(_ARG_TYPE(field) p_val);

#define _DEFINE_SETGET_BOOL(klass, field)            \
    bool klass::is_##field() const { return field; } \
    void klass::set_##field(_ARG_TYPE(field) p_val) { field = p_val; }

#define _DEFINE_SETGET_BOOL_NAMED(klass, field, getter, setter) \
    bool klass::getter() const { return field; }                \
    void klass::setter(_ARG_TYPE(field) p_val) { field = p_val; }

#define _BIND_BEGIN(klass) using _BINDING_CLASS = klass;

template <class T, std::enable_if_t<std::is_enum_v<T>> *_dummy = nullptr>
static Variant::Type get_variant_type() {
    return Variant::INT;
}

template <class T, std::enable_if_t<!std::is_enum_v<T>> *_dummy = nullptr>
static Variant::Type get_variant_type() {
    return Variant(T()).get_type();
}

// 回调属性：setter 有多种重载，绑定必须显式指定 Callable 版签名
#define _BIND_PROP_CALLBACK(field)                                                                               \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);                                 \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"),                                                         \
                         static_cast<void (_BINDING_CLASS::*)(const Callable &)>(&_BINDING_CLASS::set_##field)); \
    ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, #field), "set_" #field, "get_" #field);

#define _BIND_PROP(field)                                                               \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);        \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field); \
    ADD_PROPERTY(PropertyInfo(get_variant_type<decltype(_BINDING_CLASS::field)>(), #field), "set_" #field, "get_" #field);

#define _BIND_PROP_BITFIELD(field, bitfield_owner, bitfield_type)                                                                      \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);                                                       \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field);                                                \
    ADD_PROPERTY(PropertyInfo(Variant::INT, #field, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_BITFIELD, \
                              #bitfield_owner "." #bitfield_type),                                                                     \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_STRUCT_PTR(field, struct_ty)                                         \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);        \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field); \
    ADD_PROPERTY(PropertyInfo(Variant(struct_ty()).get_type(), #field),                 \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_STR(field)                                                           \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);        \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field); \
    ADD_PROPERTY(PropertyInfo(Variant::STRING, #field),                                 \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_STR_ARR(field)                                                       \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);        \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field); \
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, #field),                    \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_OBJ(field, obj_ty)                                                                  \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);                       \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field);                \
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, #field, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, \
                              obj_ty::get_class_static()),                                             \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_TYPED_ARR(field, obj_ty)                                                                  \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);                             \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field);                      \
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, #field, PROPERTY_HINT_ARRAY_TYPE, obj_ty::get_class_static()), \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_ENUM(field, enum_owner, enum_type)                                                                              \
    ClassDB::bind_method(D_METHOD("get_" #field), &_BINDING_CLASS::get_##field);                                                   \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field);                                            \
    ADD_PROPERTY(PropertyInfo(Variant::INT, #field, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, \
                              #enum_owner "." #enum_type),                                                                         \
                 "set_" #field, "get_" #field);

#define _BIND_PROP_BOOL(field)                                                          \
    ClassDB::bind_method(D_METHOD("is_" #field), &_BINDING_CLASS::is_##field);          \
    ClassDB::bind_method(D_METHOD("set_" #field, "val"), &_BINDING_CLASS::set_##field); \
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, #field), "set_" #field, "is_" #field);

#define _BIND_PROP_BOOL_NAMED(field, prop, getter, setter)                   \
    ClassDB::bind_method(D_METHOD(#getter), &_BINDING_CLASS::getter);        \
    ClassDB::bind_method(D_METHOD(#setter, "val"), &_BINDING_CLASS::setter); \
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, #prop), #setter, #getter);
#define _BIND_END()

// =====================
// ClientData
struct _CallbackClientData {
    struct ScopedObject {
    private:
        _CallbackClientData *ccd;

    public:
        ScopedObject(void *p) :
                ccd((_CallbackClientData *)p) {}
        ScopedObject(_CallbackClientData *p_ccd) :
                ccd(p_ccd) {}
        ~ScopedObject() {
            memdelete(ccd);
        }

        Object *get_handle_wrapper() const { return ccd->handle_wrapper; }
        Callable &get_callback() const { return ccd->callback; }
        bool is_ref_counted() const { return ccd->ref_counted; }

        void before_emit() const {
            if (is_ref_counted()) {
                static_cast<RefCounted *>(get_handle_wrapper())->reference();
            }
        }
        void after_emit() const {
            if (is_ref_counted()) {
                callable_mp_static(ScopedObject::unref_deferred).call_deferred(get_handle_wrapper());
            }
        }

    private:
        static void unref_deferred(RefCounted *p_ref) {
            if (p_ref->unreference()) {
                memdelete(p_ref);
            }
        }
    };

    _CallbackClientData(Object *p_handle_wrapper, const Callable &p_callback = {}, bool p_ref_counted = false) :
            handle_wrapper(p_handle_wrapper), callback(p_callback), ref_counted(p_ref_counted) {}

    Object *handle_wrapper;
    Callable callback;
    bool ref_counted;

    template <typename T>
    static _CallbackClientData *create(T *p_handle_wrapper, const Callable &p_callback = {}) {
        return memnew(_CallbackClientData(p_handle_wrapper, p_callback, std::is_base_of_v<RefCounted, T>));
    }
};

template <typename From, typename To>
static To to_godot_type(From p_from) {
    static_assert(std::is_same_v<From, To>);
    return p_from;
}

template <typename From, typename To>
static To to_eos_type(From p_from) {
    static_assert(std::is_same_v<From, To>);
    return p_from;
}

// BitField
template <typename T>
inline BitField<T> to_godot_type(T p_from) {
    return { (int64_t)p_from };
}

template <typename T>
static T to_eos_type(BitField<T> p_from) {
    return (T)p_from.operator int64_t();
}

// EOS_Bool
template <>
bool to_godot_type(EOS_Bool p_from) { return p_from; }
template <>
EOS_Bool to_eos_type(bool p_from) { return p_from; }

using cstr_t = const char *;

// const char *
template <>
String to_godot_type(const cstr_t p_from) { return String::utf8(p_from); }
template <>
CharString to_godot_type(const cstr_t p_from) { return { p_from }; }
template <>
cstr_t to_eos_type<const CharString &, cstr_t>(const CharString &p_from) {
    if (p_from.size() == 0 || p_from.get(0) == 0) {
        return nullptr;
    }
    return (char *)p_from.ptr();
}
template <>
cstr_t to_eos_type<CharString, cstr_t>(CharString p_from) {
    return to_eos_type<const CharString &, cstr_t>((const CharString &)p_from);
}

// cstr_t*
template <typename Tint>
LocalVector<CharString> to_godot_type_arr(const cstr_t *p_from, Tint p_count) {
    LocalVector<CharString> ret;
    ret.reserve(p_count);
    for (int i = 0; i < p_count; ++i) {
        ret.push_back(to_godot_type<cstr_t, CharString>(p_from[i]));
    }
    return ret;
}

template <typename Tint>
cstr_t *to_eos_type_arr(const LocalVector<CharString> &p_from, Tint &r_count) {
    cstr_t *ret = (p_from.size()) ? (cstr_t *)p_from.ptr() : nullptr;
    r_count = p_from.size();
    return ret;
}

// const cstr_t*
template <typename Tint>
LocalVector<CharString> to_godot_type_arr(cstr_t *p_from, Tint p_count) {
    return to_godot_type_arr((const cstr_t *)p_from, p_count);
}

// cstr_t*
template <typename Tint>
LocalVector<CharString> to_godot_type_arr(const EOS_ProductUserId *p_from, Tint p_count) {
    LocalVector<CharString> ret;
    ret.resize(p_count);
    for (int i = 0; i < p_count; ++i) {
        ret[i] = to_godot_type<EOS_ProductUserId, CharString>(p_from[i]);
    }
    return ret;
}

template <typename Tint>
LocalVector<CharString> to_godot_type_arr(EOS_ProductUserId *p_from, Tint p_count) {
    return to_godot_type_arr((const EOS_ProductUserId *)p_from, p_count);
}

// int16_t*
template <typename Tint>
PackedInt32Array to_godot_type_arr(const int16_t *p_from, Tint p_count) {
    PackedInt32Array ret;
    ret.resize(p_count);
    for (int i = 0; i < p_count; ++i) {
        ret[i] = p_from[i];
    }
    return ret;
}

inline void _packed_int32_to_audio_frames(const PackedInt32Array &p_from, LocalVector<int16_t> &p_to) {
    p_to.clear();
    p_to.reserve(p_from.size());
    for (int32_t e : p_from) {
#ifdef DEBUG_ENABLED
        ERR_CONTINUE_MSG(e < INT16_MIN || e > INT16_MAX, "Audio Frame should be a int16_t.");
#endif // DEBUG_ENABLED
        p_to.push_back(e);
    }
}

// const int16_t*
template <typename Tint>
PackedInt32Array to_godot_type_arr(int16_t *p_from, Tint p_count) {
    return to_godot_type_arr((const int16_t *)p_from, p_count);
}

// uint8_t*
template <typename Tint>
PackedInt32Array to_godot_type_arr(const uint8_t *p_from, Tint p_count) {
    PackedInt32Array ret;
    ret.resize(p_count);
    for (int i = 0; i < p_count; ++i) {
        ret[i] = p_from[i];
    }
    return ret;
}

// uint32_t* Platform ID数组使用（不会超过int32 的正值范围）
template <typename Tint>
PackedInt32Array to_godot_type_arr(const uint32_t *p_from, Tint p_count) {
    PackedInt32Array ret;
    ret.resize(p_count);
    memcpy(ret.ptrw(), p_from, p_count);
    return ret;
}

template <typename Tint>
uint32_t *to_eos_type_arr(const PackedInt32Array &p_from, Tint &r_count) {
    r_count = p_from.size();
    return (uint32_t *)p_from.ptr();
}

// const uint32_t*
template <typename Tint>
PackedInt32Array to_godot_type_arr(uint32_t *p_from, Tint p_count) {
    return to_godot_type_arr((const uint32_t *)p_from, p_count);
}

// ===
// const void *
template <typename Tint>
PackedByteArray to_godot_type_arr(const void *p_from, Tint p_length) {
    PackedByteArray ret;
    ret.resize(p_length);
    memcpy(ret.ptrw(), p_from, p_length);
    return ret;
}

template <typename Tint>
const void *to_eos_type_arr(const PackedByteArray &p_from, Tint &r_count) {
    r_count = p_from.size();
    return (const void *)p_from.ptr();
}

static const uint8_t *to_eos_requested_channel(uint16_t p_channel) {
    if (p_channel < 0) {
        return nullptr;
    }
    ERR_FAIL_COND_V_MSG(p_channel > UINT8_MAX, nullptr, "Requested channel should be a uint8_t or -1.");

    static LocalVector<uint8_t> channels;
    auto idx = channels.find(p_channel);
    if (idx < 0) {
        channels.push_back(p_channel);
        idx = channels.size() - 1;
    }
    return channels.ptr() + idx;
}

// Hack
using eos_p2p_socketid_socked_name_t = char[EOS_P2P_SOCKETID_SOCKETNAME_SIZE];
template <>
CharString to_godot_type(const eos_p2p_socketid_socked_name_t &p_from) {
    // 长度限制？
    return CharString(&p_from[0]);
}
template <>
String to_godot_type(const eos_p2p_socketid_socked_name_t &p_from) {
    return String(&p_from[0]);
}

template <typename From, typename To>
inline void to_eos_type_out(gd_arg_t<From> p_from, To &r_to) {
    r_to = to_eos_type<gd_arg_t<From>, To>(p_from);
}

template <>
inline void to_eos_type_out<const CharString &, eos_p2p_socketid_socked_name_t>(const CharString &p_from, eos_p2p_socketid_socked_name_t &r_to) {
    if (p_from.size() > (EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1) && p_from.get(EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1) != 0) {
        WARN_PRINT(vformat("EOS: Socket name \"%s\"'s length is greater than %d (in ASCII), will be truncated.", String(p_from.ptr()), EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1));
    }
    memset(&r_to[0], 0, EOS_P2P_SOCKETID_SOCKETNAME_SIZE);
    memcpy(&r_to[0], p_from.ptr(), MIN(p_from.size(), EOS_P2P_SOCKETID_SOCKETNAME_SIZE - 1));
}
template <>
inline void to_eos_type_out<CharString, eos_p2p_socketid_socked_name_t>(const CharString &p_from, eos_p2p_socketid_socked_name_t &r_to) {
    to_eos_type_out<const CharString &, eos_p2p_socketid_socked_name_t>(p_from, r_to);
}

template <>
inline void to_eos_type_out<const String &, eos_p2p_socketid_socked_name_t>(const String &p_from, eos_p2p_socketid_socked_name_t &r_to) {
    to_eos_type_out<const CharString &, eos_p2p_socketid_socked_name_t>(p_from.ascii(), r_to);
}

template <>
EOS_AntiCheatCommon_Vec3f to_eos_type(const Vector3 &p_from) {
    return { p_from.x, p_from.y, p_from.z };
}
template <>
Vector3 to_godot_type(const EOS_AntiCheatCommon_Vec3f &p_from) {
    return { p_from.x, p_from.y, p_from.z };
}

template <>
EOS_AntiCheatCommon_Quat to_eos_type(const Quaternion &p_from) {
    return { p_from.w, p_from.x, p_from.y, p_from.z };
}

template <>
Quaternion to_godot_type(const EOS_AntiCheatCommon_Quat &p_from) {
    return { p_from.x, p_from.y, p_from.z, p_from.w };
}

// For code generator
#define _DECLTYPE_GODOT_ARG_TYPE(m_field) gd_arg_t<decltype(m_field)>

template <typename RefOut, typename In, typename InArg = std::conditional_t<std::is_pointer_v<In>, const In, const In &>, typename Out = std::remove_pointer_t<decltype(RefOut().ptr())>>
inline RefOut to_godot_data(InArg p_in) {
    if constexpr (std::is_pointer_v<InArg>) {
        return Out::from_eos(*p_in);
    } else {
        return Out::from_eos(p_in);
    }
}

template <typename RefEOSData, typename Out, typename OutT = std::remove_const_t<Out>>
inline void to_eos_data(const RefEOSData &p_in, OutT &r_out) {
    if constexpr (std::is_pointer_v<Out>) {
        r_out = p_in.is_valid() ? &p_in->to_eos() : nullptr;
    } else {
        if (p_in.is_valid()) {
            p_in->set_to_eos(r_out);
        } else {
            // 清空
            memset(&r_out, 0, sizeof(r_out));
        }
    }
}

#include <core/variant_union_conversions.inl>

template <typename EOSUnion>
inline void string_to_eos_union_account_id(const CharString &p_gd, EOSUnion &p_union, EOS_EMetricsAccountIdType p_union_type) {
    if (p_union_type == EOS_EMetricsAccountIdType::EOS_MAIT_Epic) {
        p_union.Epic = EOS_EpicAccountId_FromString((p_gd.size() == 1) ? nullptr : p_gd.ptr());
    } else if (p_union_type == EOS_EMetricsAccountIdType::EOS_MAIT_External) {
        p_union.External = (p_gd.size() == 1) ? nullptr : p_gd.ptr();
    }
}
template <typename EOSUnion>
inline String eos_union_account_id_to_string(const EOSUnion &p_union, EOS_EMetricsAccountIdType p_union_type) {
    if (p_union_type == EOS_EMetricsAccountIdType::EOS_MAIT_Epic) {
        return epic_account_id_to_string(p_union.Epic);
    } else if (p_union_type == EOS_EMetricsAccountIdType::EOS_MAIT_External) {
        return String::utf8(p_union.External);
    }
}

template <typename FromGD, typename ToUnion, typename UnionTy, std::enable_if_t<!std::is_same_v<std::decay_t<UnionTy>, EOS_EMetricsAccountIdType>> *_dummy = nullptr>
void to_eos_data_union(const FromGD &p_from, ToUnion &p_union, UnionTy &r_union_type, CharString &r_str_cache) {
    variant_to_eos_union(p_from, p_union, r_union_type, r_str_cache);
}

template <typename ToUnion>
void to_eos_data_union(const String &p_from, ToUnion &p_union, EOS_EMetricsAccountIdType p_union_type, CharString &r_str_cache) {
    r_str_cache = p_from.utf8();
    string_to_eos_union_account_id(r_str_cache, p_union, p_union_type);
}
template <typename ToUnion>
void to_eos_data_union(const CharString &p_from, ToUnion &p_union, EOS_EMetricsAccountIdType p_union_type, CharString &r_str_cache) {
    string_to_eos_union_account_id(p_from, p_union, p_union_type);
}

template <typename FromUnion, typename UnionTy, std::enable_if_t<!std::is_same_v<std::decay_t<UnionTy>, EOS_EMetricsAccountIdType>> *_dummy = nullptr>
Variant to_godot_data_union(const FromUnion &p_from, UnionTy p_union_type) {
    return eos_union_to_variant(p_from, p_union_type);
}

template <typename FromUnion>
String to_godot_data_union(const FromUnion &p_from, EOS_EMetricsAccountIdType p_union_type) {
    return eos_union_account_id_to_string(p_from, p_union_type);
}

#define _FROM_EOS_FIELD(gd_field, eos_field) \
    gd_field = to_godot_type<std::conditional_t<std::is_same_v<decltype(eos_field), eos_p2p_socketid_socked_name_t>, const eos_p2p_socketid_socked_name_t &, decltype(eos_field)>, decltype(gd_field)>(eos_field)
#define _FROM_EOS_FIELD_FLAGS(gd_field, eos_field) \
    gd_field = to_godot_type<decltype(eos_field)>(eos_field)
#define _FROM_EOS_FIELD_ARR(gd_field, eos_field, eos_field_count) \
    gd_field = to_godot_type_arr(eos_field, eos_field_count)
#define _FROM_EOS_STR_ARR(gd_field, eos_field, eos_field_count)                                 \
    gd_field.clear();                                                                           \
    for (decltype(eos_field_count) i = 0; i < eos_field_count; ++i) {                           \
        using eos_str_t = std::remove_const_t<std::remove_reference_t<decltype(eos_field[0])>>; \
        gd_field.push_back(to_godot_type<eos_str_t, CharString>(eos_field[i]));                 \
    }
#define _FROM_EOS_FIELD_STRUCT(gd_field, eos_field) \
    if (!eos_field) {                               \
        gd_field.unref();                           \
    } else {                                        \
        if (gd_field.is_null()) {                   \
            gd_field.instantiate();                 \
        }                                           \
        gd_field->set_from_eos(*eos_field);         \
    }
// gd_field = to_godot_data<decltype(gd_field), decltype(eos_field)>(eos_field);

#define _FROM_EOS_FIELD_STRUCT_ARR(gd_data_type, gd_field, eos_field, eos_filed_count) \
    gd_field.resize(eos_filed_count);                                                  \
    for (decltype(eos_filed_count) i = 0; i < eos_filed_count; ++i) {                  \
        gd_field[i] = gd_data_type::from_eos(eos_field[i]);                            \
    }
#define _FROM_EOS_FIELD_HANDLER(gd_field, gd_type_to_cast, eos_field) \
    gd_field = HandleCache::get<decltype(eos_field), gd_type_to_cast>(eos_field)

#define _FROM_EOS_FIELD_HANDLER_ARR(gd_field, gd_type, eos_field, eos_filed_count)           \
    for (decltype(eos_filed_count) i = 0; i < eos_filed_count; ++i) {                        \
        gd_field.push_back(HandleCache::get<decltype(eos_field[i]), gd_type>(eos_field[i])); \
    }
#define _FROM_EOS_FIELD_PURE_HANDLE(gd_field, eos_field) \
    gd_field = ::godot::eos::handle_to_int<decltype(eos_field)>(eos_field)
#define _FROM_EOS_FIELD_REQUESTED_CHANNEL(gd_field, eos_field) \
    static_assert(false, "不该发生")

#define _FROM_EOS_FIELD_VARIANT_UNION(gd_field, eos_field) \
    gd_field = to_godot_data_union(eos_field, eos_field##Type);

#define _FROM_EOS_FIELD_METRICS_ACCOUNT_ID_UNION(gd_field, eos_field)                                   \
    if constexpr (std::is_same_v<EOS_EMetricsAccountIdType, std::decay_t<decltype(eos_field##Type)>>) { \
        gd_field = to_godot_data_union(eos_field, eos_field##Type);                                     \
        gd_field##_type = eos_field##Type;                                                              \
    } else {                                                                                            \
    }

#define _TO_EOS_FIELD(eos_field, gd_field) \
    to_eos_type_out<_DECLTYPE_GODOT_ARG_TYPE(gd_field), decltype(eos_field)>(std::move(gd_field), eos_field)
#define _TO_EOS_FIELD_FLAGS(eos_field, gd_field) \
    eos_field = to_eos_type<decltype(eos_field)>(gd_field)
#define _TO_EOS_FIELD_ARR(eos_field, gd_field, r_eos_field_count) \
    eos_field = (decltype(eos_field))to_eos_type_arr(gd_field, r_eos_field_count)
#define _TO_EOS_STR_ARR(eos_field, gd_field, shadow_field, r_eos_field_count)                   \
    eos_field = nullptr;                                                                        \
    if (gd_field.size()) {                                                                      \
        using eos_str_t = std::remove_const_t<std::remove_reference_t<decltype(eos_field[0])>>; \
        shadow_field.resize(gd_field.size());                                                   \
        for (decltype(gd_field.size()) i = 0; i < gd_field.size(); ++i) {                       \
            shadow_field[i] = to_eos_type<const CharString &, eos_str_t>(gd_field[i]);          \
        }                                                                                       \
        eos_field = shadow_field.ptr();                                                         \
        r_eos_field_count = gd_field.size();                                                    \
    } else {                                                                                    \
        r_eos_field_count = 0;                                                                  \
    }
#define _TO_EOS_STR_ARR_FROM_PACKED_STRING_ARR(eos_field, gd_field, shadow_field, r_eos_field_count) \
    eos_field = nullptr;                                                                             \
    LocalVector<CharString> _##gd_field;                                                             \
    if (gd_field.size()) {                                                                           \
        using eos_str_t = std::remove_const_t<std::remove_reference_t<decltype(eos_field[0])>>;      \
        shadow_field.resize(gd_field.size());                                                        \
        for (decltype(gd_field.size()) i = 0; i < gd_field.size(); ++i) {                            \
            _##gd_field.push_back(gd_field[i].utf8());                                               \
            shadow_field[i] = to_eos_type<const CharString &, eos_str_t>(_##gd_field[i]);            \
        }                                                                                            \
        eos_field = shadow_field.ptr();                                                              \
        r_eos_field_count = gd_field.size();                                                         \
    } else {                                                                                         \
        r_eos_field_count = 0;                                                                       \
    }
#define _TO_EOS_FIELD_STRUCT(eos_field, gd_field) \
    to_eos_data<decltype(gd_field), decltype(eos_field)>(gd_field, eos_field)

template <typename GDFrom, typename EOSTo>
inline void _convert_to_eos_struct_vector(const TypedArray<GDFrom> &p_from, LocalVector<EOSTo> &p_to) {
    p_to.resize(p_from.size());
    for (decltype(p_from.size()) i = 0; i < p_from.size(); ++i) {
        auto casted = Object::cast_to<GDFrom>(p_from[i]);
        ERR_CONTINUE(casted == nullptr);
        casted->set_to_eos(p_to[i]);
    }
}

// 目前没有含有 LocalFieldId 的数组字段
#define _TO_EOS_FIELD_STRUCT_ARR(eos_field, gd_field, shadow_field, r_eos_field_count) \
    _convert_to_eos_struct_vector(gd_field, shadow_field);                             \
    r_eos_field_count = shadow_field.size();                                           \
    eos_field = shadow_field.ptr();
#define _TO_EOS_FIELD_HANDLER(eos_field, gd_field, gd_type_to_cast) \
    eos_field = gd_field.is_valid() ? Object::cast_to<gd_type_to_cast>(gd_field.ptr())->get_handle() : nullptr

template <typename GDFrom, typename EOSTo>
inline void _convert_to_eos_handle_vector(const TypedArray<GDFrom> &p_from, LocalVector<EOSTo> &p_to) {
    p_to.resize(p_from.size());
    for (decltype(p_from.size()) i = 0; i < p_from.size(); ++i) {
        auto casted = Object::cast_to<GDFrom>(p_from[i]);
        ERR_CONTINUE(casted == nullptr);
        p_to[i] = casted->get_handle();
    }
}
#define _TO_EOS_FIELD_HANDLER_ARR(eos_field, gd_field, shadow_field, r_eos_field_count) \
    _convert_to_eos_handle_vector(gd_field, shadow_field);                              \
    r_eos_field_count = shadow_field.size();                                            \
    eos_field = shadow_field.ptr();
#define _TO_EOS_FIELD_PURE_HANDLE(eos_field, gd_field) \
    eos_field = ::godot::eos::int_to_handle<decltype(eos_field)>(gd_field)
#define _TO_EOS_FIELD_REQUESTED_CHANNEL(eos_field, gd_field) \
    eos_field = to_eos_requested_channel(gd_field)

#define _TO_EOS_FIELD_VARIANT_UNION(eos_field, gd_field) \
    CharString cache_##gd_field;                         \
    to_eos_data_union(gd_field, eos_field, eos_field##Type, cache_##gd_field);

#define _TO_EOS_FIELD_METRICS_ACCOUNT_ID_UNION(eos_field, gd_field)            \
    CharString cache_##gd_field;                                               \
    to_eos_data_union(gd_field, eos_field, gd_field##_type, cache_##gd_field); \
    eos_field##Type = gd_field##_type;

// 绑定
#define _MAKE_PROP_INFO_OBJ(m_class, m_name) PropertyInfo(Variant::OBJECT, #m_name, {}, "", PROPERTY_USAGE_DEFAULT, m_class::get_class_static())
#define _MAKE_PROP_INFO_TYPED_ARR(m_class, m_name) PropertyInfo(Variant::ARRAY, #m_name, {}, "", PROPERTY_USAGE_DEFAULT | PROPERTY_HINT_ARRAY_TYPE, m_class::get_class_static())
#define _MAKE_PROP_INFO_ENUM(m_name, enum_owner, enum_type) PropertyInfo(Variant::INT, #m_name, {}, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, #enum_owner "." #enum_type)
#define _MAKE_PROP_INFO_BITFIELD(m_name, bitfield_owner, bitfield_type) PropertyInfo(Variant::INT, #m_name, {}, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_BITFIELD, #bitfield_owner "." #bitfield_type)

// 展开转换
template <typename GDDataClass, typename EOSArrayTy, typename TInt>
godot::TypedArray<GDDataClass> _to_godot_value_struct_arr(EOSArrayTy p_eos_arr, TInt p_count) {
    godot::TypedArray<GDDataClass> ret;
    ret.resize(p_count);
    for (decltype(p_count) i = 0; i < p_count; ++i) {
        ret[i] = to_godot_data<GDDataClass, decltype(p_eos_arr[i])>(p_eos_arr[i]);
    }
    return ret;
}

template <typename GDHandle, typename EOSHandle>
godot::Ref<GDHandle> _to_godot_handle(EOSHandle p_eos_handle) {
    return HandleCache::get<EOSHandle, GDHandle>(p_eos_handle);
}
template <typename GDDataClass, typename EOSArrayTy, typename TInt>
godot::TypedArray<GDDataClass> _to_godot_value_handle_arr(EOSArrayTy p_eos_arr, TInt p_count) {
    godot::TypedArray<GDDataClass> ret;
    ret.resize(p_count);
    for (decltype(p_count) i = 0; i < p_count; ++i) {
        ret[i] = HandleCache::get<decltype(p_eos_arr[i]), GDDataClass>(p_eos_arr[i]);
    }
    return ret;
}

template <typename EOSUnion, typename EOSUnionTypeEnum>
auto _to_godot_val_from_union(EOSUnion &p_eos_union, EOSUnionTypeEnum p_type) {
    if constexpr (std::is_same_v<EOS_EMetricsAccountIdType, std::decay_t<EOSUnionTypeEnum>>) {
        return eos_union_account_id_to_string(p_eos_union, p_type);
    } else {
        return eos_union_to_variant(p_eos_union, p_type);
    }
}

#define _EXPAND_TO_GODOT_VAL(m_gd_Ty, eos_field) to_godot_type<std::conditional_t<std::is_same_v<decltype(eos_field), eos_p2p_socketid_socked_name_t>, const eos_p2p_socketid_socked_name_t &, decltype(eos_field)>, m_gd_Ty>((eos_field))
#define _EXPAND_TO_GODOT_VAL_FLAGS(m_gd_Ty, eos_field) to_godot_type<decltype(eos_field)>((eos_field))
#define _EXPAND_TO_GODOT_VAL_ARR(m_gd_Ty, eos_field, eos_field_count) to_godot_type_arr((eos_field), (eos_field_count))
// #define _EXPAND_TO_GODOT_VAL_CLIENT_DATA(m_gd_Ty, eos_field) ((_CallbackClientData *)eos_field)->client_data
#define _EXPAND_TO_GODOT_VAL_STRUCT(m_gd_Ty, eos_field) to_godot_data<m_gd_Ty, decltype(eos_field)>(eos_field)
#define _EXPAND_TO_GODOT_VAL_STRUCT_ARR(m_gd_Ty, eos_field, eos_filed_count) _to_godot_value_struct_arr<m_gd_Ty, decltype((eos_field)), decltype((eso_field_count))>((eos_field), (eos_filed_count))
#define _EXPAND_TO_GODOT_VAL_HANDLER(m_gd_Ty, eos_field) _to_godot_handle<m_gd_Ty, decltype((eos_field))>((eos_field))
#define _EXPAND_TO_GODOT_VAL_HANDLER_ARR(m_gd_Ty, eos_field, eos_filed_count) _to_godot_value_handle_arr<m_gd_Ty, decltype((eos_field)), decltype((eso_field_count))>((eos_field), (eos_filed_count))
#define _EXPAND_TO_GODOT_VAL_PURE_HANDLE(eos_field) handle_to_int((eos_field))
#define _EXPAND_TO_GODOT_VAL_REQUESTED_CHANNEL(gd_field, eos_field) static_assert(false, "不该发生")
#define _EXPAND_TO_GODOT_VAL_UNION(m_gd_Ty, eos_field) _to_godot_val_from_union((eos_field), (eos_field##Type))

// 回调
#define _EOS_LOGGING_CALLBACK() [](const EOS_LogMessage *Message) {                                \
    if (EOS::get_log_message_callback().is_valid() && Message) {                                   \
        EOS::get_log_message_callback().call(Message->Category, Message->Message, Message->Level); \
    }                                                                                              \
}

#define _EOS_SIMPLE_NOTIFY_CALLBACK(m_callback_info_ty, m_callback_identifier, m_callback_signal, m_arg_type)       \
    [](m_callback_info_ty m_callback_identifier) {                                                                  \
        if (auto obj = godot::Object::cast_to<godot::Object>((godot::Object *)m_callback_identifier->ClientData)) { \
            obj->emit_signal(SNAME(m_callback_signal), m_arg_type::from_eos(*m_callback_identifier));               \
        }                                                                                                           \
    }

#define _EOS_SIMPLE_NOTIFY_CALLBACK_EXPANDED(m_callback_info_ty, m_callback_identifier, m_callback_signal, ...)     \
    [](m_callback_info_ty m_callback_identifier) {                                                                  \
        if (auto obj = godot::Object::cast_to<godot::Object>((godot::Object *)m_callback_identifier->ClientData)) { \
            obj->emit_signal(SNAME(m_callback_signal), ##__VA_ARGS__);                                              \
        }                                                                                                           \
    }

#define _EOS_METHOD_CALLBACK(EmitSignal, m_callback_info_ty, m_callback_identifier, m_callback_signal, m_arg_type) \
    [](m_callback_info_ty m_callback_identifier) {                                                                 \
        auto cd = _CallbackClientData::ScopedObject(m_callback_identifier->ClientData);                            \
        auto cb_data = m_arg_type::from_eos(*m_callback_identifier);                                               \
        if (cd.get_callback().is_valid()) {                                                                        \
            cd.get_callback().call(cb_data);                                                                       \
        }                                                                                                          \
        if constexpr (EmitSignal) {                                                                                \
            cd.before_emit();                                                                                      \
            cd.get_handle_wrapper()->emit_signal(SNAME(m_callback_signal), cb_data);                               \
            cd.after_emit();                                                                                       \
        }                                                                                                          \
    }

#define _EOS_METHOD_CALLBACK_EXPANDED(EmitSignal, m_callback_info_ty, m_callback_identifier, m_callback_signal, ...) \
    [](m_callback_info_ty m_callback_identifier) {                                                                   \
        auto cd = _CallbackClientData::ScopedObject(m_callback_identifier->ClientData);                              \
        if (cd.get_callback().is_valid()) {                                                                          \
            cd.get_callback().call(__VA_ARGS__);                                                                     \
        }                                                                                                            \
        if constexpr (EmitSignal) {                                                                                  \
            cd.before_emit();                                                                                        \
            cd.get_handle_wrapper()->emit_signal(SNAME(m_callback_signal), ##__VA_ARGS__);                           \
            cd.after_emit();                                                                                         \
        }                                                                                                            \
    }

#define _EOS_USER_PRE_LOGOUT_CALLBACK(EmitSignal, m_callback_info_ty, m_callback_identifier, m_callback_signal, m_arg_type)               \
    [](m_callback_info_ty m_callback_identifier) {                                                                                        \
        auto cd = (_CallbackClientData *)m_callback_identifier->ClientData;                                                               \
        auto cb_data = m_arg_type::from_eos(*m_callback_identifier);                                                                      \
        auto return_action = EOS_EIntegratedPlatformPreLogoutAction::EOS_IPLA_ProcessLogoutImmediately;                                   \
        if (cd->callback.is_valid()) {                                                                                                    \
            auto res = cd->callback.call(cb_data);                                                                                        \
            if (res.get_type() != Variant::INT || (int32_t)res != 0 || (int32_t)res != 1) {                                               \
                ERR_PRINT("Read file data callback should return a Value of IntegratedPlatform.EOS_EIntegratedPlatformPreLogoutAction."); \
            } else {                                                                                                                      \
                return_action = (EOS_EIntegratedPlatformPreLogoutAction)(res.operator int32_t());                                         \
            }                                                                                                                             \
        }                                                                                                                                 \
        if constexpr (EmitSignal) {                                                                                                       \
            cd->handle_wrapper->emit_signal(SNAME(m_callback_signal), cb_data);                                                           \
        }                                                                                                                                 \
        return return_action;                                                                                                             \
    }

#define _CODE_SNIPPET_DECLARE_LAST_RESULT_CODE()                                                       \
private:                                                                                               \
    static EOS_EResult last_result_code;                                                               \
                                                                                                       \
public:                                                                                                \
    static void _set_last_result_code(EOS_EResult p_result_code) { last_result_code = p_result_code; } \
    static EOS_EResult get_last_result_code() { return last_result_code; }                             \
                                                                                                       \
private:

#define _CODE_SNIPPET_DEFINE_LAST_RESULT_CODE() \
    EOS_EResult EOS::last_result_code = EOS_EResult::EOS_Success;

// EOS VERSION
#define _EOS_GET_VERSION() \
    static String get_eos_version() { return EOS_GetVersion(); }

#define _EOS_BING_VERSION_CONSTANTS()                                                                    \
    BIND_CONSTANT(EOS_MAJOR_VERSION)                                                                     \
    BIND_CONSTANT(EOS_MINOR_VERSION)                                                                     \
    BIND_CONSTANT(EOS_PATCH_VERSION)                                                                     \
    ClassDB::bind_static_method(get_class_static(), D_METHOD("get_eos_version"), &EOS::get_eos_version); \
    ClassDB::bind_static_method(get_class_static(), D_METHOD("get_last_result_code"), &EOS::get_last_result_code);

// Platform tick
#define _EOS_PLATFORM_SETUP_TICK()                                                                                                                                                     \
protected:                                                                                                                                                                             \
    void tick_internal() {                                                                                                                                                             \
        if (m_handle) {                                                                                                                                                                \
            EOS_Platform_Tick(m_handle);                                                                                                                                               \
        }                                                                                                                                                                              \
    }                                                                                                                                                                                  \
    void setup_tick() {                                                                                                                                                                \
        MainLoop *main_loop = godot::Engine::get_singleton()->get_main_loop();                                                                                                         \
        ERR_FAIL_COND_MSG(main_loop == nullptr || !main_loop->has_signal("process_frame"), "EOS warning: Can't tick automatically, please call \"EOSPlatform::tick()\" by yourself."); \
        ERR_FAIL_COND(main_loop->connect("process_frame", callable_mp(this, &EOSPlatform::tick_internal)) != OK);                                                                      \
    }                                                                                                                                                                                  \
    void _notification(int p_what) {                                                                                                                                                   \
        if (p_what == NOTIFICATION_POSTINITIALIZE) {                                                                                                                                   \
            callable_mp(this, &EOSPlatform::setup_tick).call_deferred();                                                                                                               \
        }                                                                                                                                                                              \
    }

// Memory
static void *EOS_MEMORY_CALL _memallocate(size_t SizeInBytes, size_t Alignment) {
    return Memory::alloc_static(SizeInBytes);
}
static void *EOS_MEMORY_CALL _memreallocate(void *Pointer, size_t SizeInBytes, size_t Alignment) {
    return Memory::realloc_static(Pointer, SizeInBytes);
}
static void EOS_MEMORY_CALL _memrelease(void *Pointer) {
    Memory::free_static(Pointer);
}

// MyRefCounted
template <typename T>
class _SharedPtr {
    T *sharable = nullptr;

public:
    _SharedPtr() = default;
    ~_SharedPtr() { unref(); }

    static _SharedPtr make_shared() {
        _SharedPtr ret;
        ret.ref(memnew(T));
        return ret;
    }

    _SharedPtr(T *p_sharable) { ref(p_sharable); }
    _SharedPtr &operator=(T *p_sharable) {
        ref(p_sharable);
        return *this;
    }
    // Copy
    _SharedPtr(const _SharedPtr &p_other) {
        ref(p_other.sharable);
    }
    _SharedPtr &operator=(const _SharedPtr &p_other) {
        ref(p_other.sharable);
        return *this;
    }
    // Move
    _SharedPtr(_SharedPtr &&p_other) {
        ref(p_other.sharable);
        p_other.unref();
    }
    _SharedPtr &operator=(_SharedPtr &&p_other) {
        ref(p_other.sharable);
        p_other.unref();
        return *this;
    }

    inline void unref() {
        if (!sharable) {
            return;
        }
        sharable->refcount--;
        if (sharable->refcount <= 0) {
            memdelete(sharable);
        }
        sharable = nullptr;
    }

    inline void ref(T *p_sharable) {
        ERR_FAIL_NULL(p_sharable);
        unref();

        sharable = p_sharable;
        sharable->refcount++;
    }

    _FORCE_INLINE_ bool is_valid() { return sharable; }
    _FORCE_INLINE_ bool is_null() { return sharable = nullptr; }

    // Operators
    _FORCE_INLINE_ bool operator==(const _SharedPtr &p_other) { return sharable == p_other.sharable; }
    _FORCE_INLINE_ bool operator!=(const _SharedPtr &p_other) { return sharable != p_other.sharable; }
    _FORCE_INLINE_ operator bool() { return sharable; }
    _FORCE_INLINE_ T *operator*() const { return sharable; }
    _FORCE_INLINE_ T *operator->() const { return sharable; }
    _FORCE_INLINE_ T *ptr() const { return sharable; }
};

class _Sharable {
    int refcount = 0;

    template <typename T>
    friend class _SharedPtr;
};

} //namespace godot::eos::internal

namespace godot::eos {

// 回调方法的失败返回值随 EmitSignal 变化：发信号版返回空 Signal，不发信号版返回 void。
// 用于 ERR_FAIL_*_V(..., {}) 这类提前返回，使同一份方法体在两种实例化下都合法。
template <bool EmitSignal>
static auto fail_return() {
    if constexpr (EmitSignal) {
        return Signal();
    }
}

void *get_platform_specific_options();

void *get_system_initialize_options();

} //namespace godot::eos

#define _CODE_SNIPPET_LOCAL_ID_DECLARE(gd_id_type)                                                                              \
private:                                                                                                                        \
    static Ref<gd_id_type> local_user_id;                                                                                       \
    ~gd_id_type() {                                                                                                             \
        if (m_handle) {                                                                                                         \
            internal::HandleCache::remove(m_handle);                                                                            \
        }                                                                                                                       \
    }                                                                                                                           \
                                                                                                                                \
public:                                                                                                                         \
    _FORCE_INLINE_ static auto get_local() { return local_user_id; }                                                            \
                                                                                                                                \
    _FORCE_INLINE_ static void _set_local(decltype(gd_id_type::m_handle) p_other) {                                             \
        if (p_other) {                                                                                                          \
            local_user_id = internal::HandleCache::get<decltype(gd_id_type::m_handle), gd_id_type>(p_other);                    \
        } else {                                                                                                                \
            local_user_id.unref();                                                                                              \
        }                                                                                                                       \
    }                                                                                                                           \
    _FORCE_INLINE_ static auto _get_local_native() { return local_user_id.is_valid() ? local_user_id->get_handle() : nullptr; } \
    _FORCE_INLINE_ static bool _is_valid_local_id(decltype(gd_id_type::m_handle) p_other) { return local_user_id.is_null() || local_user_id->get_handle() == nullptr || local_user_id->get_handle() == p_other; }

#define _CODE_SNIPPET_LOCAL_ID_DEFINE(eos_id_type) \
    Ref<eos_id_type> eos_id_type::local_user_id;

#define _CODE_SNIPPET_BINE_GET_LOCAL_ID(eos_id_type) \
    ClassDB::bind_static_method(get_class_static(), D_METHOD("get_local"), &eos::eos_id_type ::get_local);

#define _CODE_SNIPPET_LOGIN_STATUS_CHANGED_CALLBACK(gd_id_type, m_callback_info_ty, m_callback_identifier, m_callback_signal, m_arg_type)                                                                                         \
    [](m_callback_info_ty m_callback_identifier) {                                                                                                                                                                                \
        ERR_FAIL_COND_MSG(gd_id_type::_get_local_native() != nullptr && gd_id_type::_get_local_native() != m_callback_identifier->LocalUserId, "Unexpected: Receive login status changed event which not relate to local user."); \
        if (m_callback_identifier->CurrentStatus != EOS_ELoginStatus::EOS_LS_NotLoggedIn) {                                                                                                                                       \
            if (gd_id_type::_get_local_native() != m_callback_identifier->LocalUserId) {                                                                                                                                          \
                gd_id_type::_set_local(nullptr);                                                                                                                                                                                  \
            }                                                                                                                                                                                                                     \
            gd_id_type::_set_local(m_callback_identifier->LocalUserId);                                                                                                                                                           \
        } else {                                                                                                                                                                                                                  \
            gd_id_type::_set_local(nullptr);                                                                                                                                                                                      \
        }                                                                                                                                                                                                                         \
                                                                                                                                                                                                                                  \
        if (auto obj = godot::Object::cast_to<godot::Object>((godot::Object *)m_callback_identifier->ClientData)) {                                                                                                               \
            obj->emit_signal(SNAME(m_callback_signal), m_arg_type::from_eos(*m_callback_identifier));                                                                                                                             \
        }                                                                                                                                                                                                                         \
    }
