#define _POSIX_C_SOURCE 200809L

#include "pav_platform.h"
#include "pavillion.h"

#include <dbus/dbus.h>
#include <pthread.h>
#include <string.h>

static pthread_mutex_t g_wake_mu = PTHREAD_MUTEX_INITIALIZER;
static void (*g_net_cb)(void *);
static void *g_net_user;
static void (*g_resume_cb)(void *);
static void *g_resume_user;
static int g_wake_on;
static int g_wake_stop;
static void *g_wake_thread;
static DBusConnection *g_wake_conn;

static void fire_net(void) {
    void (*cb)(void *);
    void *user;

    pthread_mutex_lock(&g_wake_mu);
    cb = g_net_cb;
    user = g_net_user;
    pthread_mutex_unlock(&g_wake_mu);
    if (cb != NULL) {
        cb(user);
    }
}

static void fire_resume(void) {
    void (*cb)(void *);
    void *user;

    pthread_mutex_lock(&g_wake_mu);
    cb = g_resume_cb;
    user = g_resume_user;
    pthread_mutex_unlock(&g_wake_mu);
    if (cb != NULL) {
        cb(user);
    }
}

static void handle_msg(DBusMessage *msg) {
    if (msg == NULL) {
        return;
    }
    if (dbus_message_is_signal(msg, "org.freedesktop.NetworkManager", "StateChanged")) {
        fire_net();
        return;
    }
    if (dbus_message_is_signal(msg, "org.freedesktop.DBus.Properties", "PropertiesChanged")) {
        const char *iface = NULL;
        DBusMessageIter it;

        if (dbus_message_iter_init(msg, &it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
            dbus_message_iter_get_basic(&it, &iface);
        }
        if (iface != NULL && strcmp(iface, "org.freedesktop.NetworkManager") == 0) {
            fire_net();
        }
        return;
    }
    if (dbus_message_is_signal(msg, "org.freedesktop.login1.Manager", "PrepareForSleep")) {
        dbus_bool_t sleeping = TRUE;
        DBusMessageIter it;

        if (dbus_message_iter_init(msg, &it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_BOOLEAN) {
            dbus_message_iter_get_basic(&it, &sleeping);
        }
        if (!sleeping) {
            fire_resume();
        }
    }
}

static void *wake_main(void *arg) {
    (void)arg;
    while (!g_wake_stop && g_wake_conn != NULL) {
        DBusMessage *msg;

        dbus_connection_read_write(g_wake_conn, 200);
        while ((msg = dbus_connection_pop_message(g_wake_conn)) != NULL) {
            handle_msg(msg);
            dbus_message_unref(msg);
        }
    }
    return NULL;
}

static void wake_start(void) {
    DBusError err;

    pthread_mutex_lock(&g_wake_mu);
    if (g_wake_on) {
        pthread_mutex_unlock(&g_wake_mu);
        return;
    }
    dbus_error_init(&err);
    g_wake_conn = dbus_bus_get_private(DBUS_BUS_SYSTEM, &err);
    if (g_wake_conn == NULL) {
        pav_log("sync", PAV_DEBUG, 1, "wake hooks unavailable: %s",
                dbus_error_is_set(&err) ? err.message : "no system bus");
        dbus_error_free(&err);
        pthread_mutex_unlock(&g_wake_mu);
        return;
    }
    dbus_error_free(&err);
    dbus_bus_add_match(g_wake_conn,
                       "type='signal',interface='org.freedesktop.NetworkManager',member='StateChanged'",
                       NULL);
    dbus_bus_add_match(g_wake_conn,
                       "type='signal',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged',"
                       "path='/org/freedesktop/NetworkManager'",
                       NULL);
    dbus_bus_add_match(g_wake_conn,
                       "type='signal',interface='org.freedesktop.login1.Manager',member='PrepareForSleep'",
                       NULL);
    dbus_connection_flush(g_wake_conn);
    g_wake_stop = 0;
    if (pav_thread_create(&g_wake_thread, wake_main, NULL) != 0) {
        dbus_connection_close(g_wake_conn);
        dbus_connection_unref(g_wake_conn);
        g_wake_conn = NULL;
        pthread_mutex_unlock(&g_wake_mu);
        return;
    }
    g_wake_on = 1;
    pthread_mutex_unlock(&g_wake_mu);
}

static void wake_stop_if_idle(void) {
    void *thread = NULL;

    pthread_mutex_lock(&g_wake_mu);
    if (g_net_cb != NULL || g_resume_cb != NULL || !g_wake_on) {
        pthread_mutex_unlock(&g_wake_mu);
        return;
    }
    g_wake_stop = 1;
    thread = g_wake_thread;
    g_wake_thread = NULL;
    g_wake_on = 0;
    pthread_mutex_unlock(&g_wake_mu);
    if (thread != NULL) {
        pav_thread_join(thread);
    }
    pthread_mutex_lock(&g_wake_mu);
    if (g_wake_conn != NULL) {
        dbus_connection_close(g_wake_conn);
        dbus_connection_unref(g_wake_conn);
        g_wake_conn = NULL;
    }
    pthread_mutex_unlock(&g_wake_mu);
}

void pav_linux_on_network(void (*cb)(void *), void *user) {
    pthread_mutex_lock(&g_wake_mu);
    g_net_cb = cb;
    g_net_user = cb != NULL ? user : NULL;
    pthread_mutex_unlock(&g_wake_mu);
    if (cb != NULL) {
        wake_start();
    } else {
        wake_stop_if_idle();
    }
}

void pav_linux_on_resume(void (*cb)(void *), void *user) {
    pthread_mutex_lock(&g_wake_mu);
    g_resume_cb = cb;
    g_resume_user = cb != NULL ? user : NULL;
    pthread_mutex_unlock(&g_wake_mu);
    if (cb != NULL) {
        wake_start();
    } else {
        wake_stop_if_idle();
    }
}
