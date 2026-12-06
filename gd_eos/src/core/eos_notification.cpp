#include <core/eos_notification.h>

#include <core/utils.h>

using namespace godot;
using namespace godot::eos;

namespace {
const StringName &sn_received() {
    static const StringName ret{ "received" };
    return ret;
}
}

void EOSNotification::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_callback"), static_cast<void (EOSNotification::*)(const Callable &)>(&EOSNotification::set_callback));
    ClassDB::bind_method(D_METHOD("get_callback"), &EOSNotification::get_callback);
    ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "callback"), "set_callback", "get_callback");
    ADD_SIGNAL(MethodInfo(sn_received(), PropertyInfo(Variant::NIL, "args")));
}

EOSNotification::~EOSNotification() {
    if (is_valid() && remover) {
        remover->remove_notify(notification_id);
        memdelete(remover);
    }
}

bool EOSNotification::is_valid() const {
    return notification_id != EOS_INVALID_NOTIFICATIONID;
}

Callable EOSNotification::get_callback() const {
    return notify_callback;
}

void EOSNotification::set_callback(const Callable &p_callback) {
    notify_callback = p_callback;
}

Signal EOSNotification::to() {
    return Signal(this, sn_received());
}

void EOSNotification::emit_received(const Variant &p_args) {
    emit_signal(sn_received(), p_args);
}