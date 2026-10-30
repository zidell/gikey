// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atspi/atspi.h>
#include <functional>
#include <memory>
#include <vector>

// Pipeline read-only calls on the existing authenticated accessibility bus.
// Each caller bounds its chunk; every pending call is cancelled/released on
// timeout or exception. No new connection, process or persistent cache.
class AtspiBatch {
    struct Call {DBusPendingCall *pending;std::function<void(DBusMessageIter &)> parse;};
    std::vector<Call> calls;
    DBusConnection *bus=atspi_get_a11y_bus();
public:
    ~AtspiBatch(){for(auto &c:calls)if(c.pending){dbus_pending_call_cancel(c.pending);dbus_pending_call_unref(c.pending);}}
    void add(AtspiAccessible *node,const char *iface,const char *method,
             std::function<void(DBusMessage *)> arguments,std::function<void(DBusMessageIter &)> parse){
        auto object=ATSPI_OBJECT(node);if(!bus||!object->app)return;
        std::unique_ptr<DBusMessage,decltype(&dbus_message_unref)> message(dbus_message_new_method_call(object->app->bus_name,object->path,iface,method),dbus_message_unref);if(!message)return;
        if(arguments)arguments(message.get());DBusPendingCall *pending=nullptr;
        auto sent=dbus_connection_send_with_reply(bus,message.get(),&pending,120);
        if(sent&&pending)calls.push_back({pending,std::move(parse)});
        else if(pending)dbus_pending_call_unref(pending);
    }
    void finish(const std::function<void()> &check){
        auto remaining=calls.size();
        while(remaining){check();
            for(auto &c:calls)if(c.pending&&dbus_pending_call_get_completed(c.pending)){
                std::unique_ptr<DBusMessage,decltype(&dbus_message_unref)> reply(dbus_pending_call_steal_reply(c.pending),dbus_message_unref);dbus_pending_call_unref(c.pending);c.pending=nullptr;--remaining;
                if(reply){DBusMessageIter iter;
                    if(dbus_message_get_type(reply.get())==DBUS_MESSAGE_TYPE_METHOD_RETURN&&dbus_message_iter_init(reply.get(),&iter))c.parse(iter);
                }
            }
            if(remaining)dbus_connection_read_write_dispatch(bus,2);
        }
    }
};
