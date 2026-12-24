#ifndef PAV_NET_H
#define PAV_NET_H

#include <stddef.h>
#include <stdint.h>
#include "pav_auth.h"

/* Opaque handle to a server's net thread. Created by pav_net_server_for. */
typedef struct PavNetServer PavNetServer;

/* Start all net subsystem resources. Returns 0, or -1. */
int pav_net_start(void);

/* Stop all net threads and flush queued requests. */
void pav_net_stop(void);

/* Wake every server thread blocked in curl_multi_poll. Safe from another thread. */
void pav_net_wakeup(void);

/* Mark every queued and in-flight request cancelled and wake the server
   threads. A request submitted after this is finished as cancelled and is
   not sent. Cleared on the next pav_net_start from a stopped net. */
void pav_net_cancel_all(void);

/* Get or create the net thread for the endpoint (scheme+host+port) of url. */
PavNetServer *pav_net_server_for(const char *url);

/* Submit a request to the server thread for url. The net thread sets
   req->status_code, req->resp_headers, and req->body_out, then calls
   req->on_done(req, req->user). The caller reads the output and frees
   req->body_out with pav_net_free. Returns 0, or -1. */
int pav_net_request(PavReq *req);

/* Free a body_out buffer handed out by the net thread. */
void pav_net_free(void *p);

/* Attempts per request. A caller that wants one attempt presets
   req->retry_count to PAV_NET_RETRY_MAX - 1. */
#define PAV_NET_RETRY_MAX 8

/* Default in-flight caps (M Lock). Settings → Limits stores the live values. */
#define PAV_NET_PER_SERVER_CAP 6
#define PAV_NET_PER_ACCOUNT_CAP 2
#define PAV_NET_CAP_MIN 1
#define PAV_NET_CAP_MAX 32

/* per_server and per_account are clamped to 1..32, and the account cap is
   never stored above the server cap. Safe from any thread. */
void pav_net_set_flight_caps(int per_server, int per_account);
void pav_net_flight_caps(int *per_server, int *per_account);

/* The account cap, or the server cap when no other account has queued or
   in-flight work on that endpoint. An unknown endpoint is the server cap. */
int pav_net_effective_account_cap(const char *url, const char *account_id);

/* Set the optional overall in-flight cap across all servers. 0 or negative
   means no limit (the default). Returns the previous value. */
int pav_net_set_overall_cap(int cap);

/* Release an account from a server thread. When the last account on a server
   has no in-flight or queued requests, the server thread may exit. Returns 0,
   or -1. */
int pav_net_release_account(PavNetServer *s, const char *account_id);

/* Long-lived EventSource. The net thread owns the transfer. on_event and
   on_done run on that thread. The caller keeps PavPush until on_done. */
typedef struct PavPush {
    const char *url;
    const char *account_id;
    const char *keyring_user;
    const char *username;
    const char *auth_method;
    const char *ca_file;
    void (*on_event)(struct PavPush *p, const char *event, const char *data, void *user);
    void (*on_done)(struct PavPush *p, int status, int auth_rc, void *user);
    void *user;
    int cancelled;
    int status_code;
    int auth_rc;
} PavPush;

/* Queue a stream on the endpoint of url. 0, or -1. */
int pav_net_push_open(PavPush *push);

/* Mark the stream cancelled and wake its server thread. */
void pav_net_push_close(PavPush *push);

/* Silence that counts as a drop. Default 120000. Below 1000 is raised. */
void pav_net_set_push_silence_ms(int64_t ms);

#endif
