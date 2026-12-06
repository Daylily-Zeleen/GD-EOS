#pragma once

#include <eos_common.h>

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>

#include <core/utils.h>

namespace godot::eos {
namespace internal {
/** EOSNotifyRemoverBase 做类型擦除 */
class EOSNotifyRemoverBase {
public:
    virtual void remove_notify(EOS_NotificationId p_notification_id) = 0;

    // NOTE: 目前只有一个平凡析构的子类，不需要虚析构。
    //      如果后续真的加入了非平凡析构的子类，必须使用虚析构
    // virtual ~EOSNotifyRemoverBase() = default;
};

template <typename THandle,
          typename TRemoveCallback,
          std::enable_if_t<std::is_pointer_v<THandle> && std::is_invocable_v<TRemoveCallback, THandle, EOS_NotificationId>> *_dummy = nullptr>
class EOSNotifyRemover : public EOSNotifyRemoverBase {
private:
    THandle owner_handle;
    TRemoveCallback remove_callback;

public:
    EOSNotifyRemover(THandle p_owner_handle, TRemoveCallback p_remove_callback) :
            owner_handle(p_owner_handle), remove_callback(p_remove_callback) {}

    virtual void remove_notify(EOS_NotificationId p_notification_id) {
        remove_callback(owner_handle, p_notification_id);
    }
};
}; //namespace internal

class EOSNotification : public RefCounted {
    GDCLASS(EOSNotification, RefCounted)
protected:
    static void _bind_methods();

public:
    virtual ~EOSNotification() override;

    template <typename THandle, typename TRemoveCallback>
    void _setup(EOS_NotificationId p_notification_id, THandle p_handle, TRemoveCallback p_remove_callback, const Callable &p_callback) {
        DEV_ASSERT(p_notification_id != EOS_INVALID_NOTIFICATIONID);
        DEV_ASSERT(p_handle);
        DEV_ASSERT(p_remove_callback);
        DEV_ASSERT(remover);

        using EOSRemover = typename internal::EOSNotifyRemover<THandle, TRemoveCallback>;

        notification_id = p_notification_id;
        remover = memnew(EOSRemover(p_handle, p_remove_callback));
        notify_callback = p_callback;
    }

    // 统一的可变参数通知：0 参发空信号，1 参直接发，多参打包成 Array。
    template <typename... ARGS>
    void notify(ARGS &&...p_args) {
        if (notify_callback.is_valid()) {
            notify_callback.call(p_args...);
        }
        if constexpr (sizeof...(p_args) == 0) {
            emit_received();
        } else if constexpr (sizeof...(p_args) == 1) {
            emit_received(Variant(p_args...));
        } else {
            emit_received(Array::make(p_args...));
        }
    }

public:
    bool is_valid() const;

    Callable get_callback() const;
    void set_callback(const Callable &p_callback);

    template <typename F>
    std::enable_if_t<is_static_callable_v<F, void, const Variant &>, void>
    set_callback(F &&p_val) {
        set_callback(to_static_callable<void, const Variant &>(std::forward<F>(p_val)));
    }

    template <typename T, typename C>
    std::enable_if_t<std::is_base_of_v<Object, T>, void>
    set_callback(T *p_object, C p_method) {
        set_callback(to_member_callable_typed<void, const Variant &>(p_object, p_method));
    }

    Signal to();

private:
    Callable notify_callback{};
    EOS_NotificationId notification_id{ EOS_INVALID_NOTIFICATIONID };
    internal::EOSNotifyRemoverBase *remover{ nullptr };

    void emit_received(const Variant &p_args = Variant());
};
}; // namespace godot::eos

#define _EOS_NOTIFY_CALLBACK(m_callback_info_ty, m_callback_identifier, m_arg_type)           \
    [](m_callback_info_ty m_callback_identifier) {                                            \
        EOSNotification *notification = (EOSNotification *)m_callback_identifier->ClientData; \
        auto cb_data = m_arg_type::from_eos(*m_callback_identifier);                          \
        notification->notify(cb_data);                                                        \
    }

#define _EOS_NOTIFY_CALLBACK_EXPANDED(m_callback_info_ty, m_callback_identifier, ...)         \
    [](m_callback_info_ty m_callback_identifier) {                                            \
        EOSNotification *notification = (EOSNotification *)m_callback_identifier->ClientData; \
        notification->notify(__VA_ARGS__);                                                    \
    }
