// No network. Inject a failure at each acquisition in the actual probe.
#include <winsock2.h>
#include <libssh/server.h>
#include <libssh/callbacks.h>
#include <cassert>
#include <cstring>
#include <mutex>

enum Step { Bind, Session, Config, Timeout, Duplicate, Import, BeforeFd, AfterFd,
            Callbacks, Kex, Event, Attach, Channel, Write, Success };
static Step fail;
static int refs, binds, sessions, keys, events, attached, channels, closed;
static bool imported, adopted;
static ssh_server_callbacks cb;
static ssh_key key = reinterpret_cast<ssh_key>(&keys);
static int closeFd(socket_t fd) { assert(fd==42 && !closed); ++closed; return 0; }
static int acceptFd() {
  if (fail==BeforeFd) return SSH_ERROR;
  adopted=true;
  return fail==AfterFd ? SSH_ERROR : SSH_OK;
}
static void freeSession() {
  assert(sessions==1 && !attached && !channels);
  if (adopted) closeFd(42);
  --sessions;
}
static int pollOnce() {
  auto s = reinterpret_cast<ssh_session>(&sessions);
  assert(attached && cb);
  assert(cb->auth_pubkey_function(s,"ct",key,SSH_PUBLICKEY_STATE_VALID,cb->userdata)==SSH_AUTH_SUCCESS);
  return cb->channel_open_request_session_function(s,cb->userdata) ? SSH_OK : SSH_ERROR;
}
#define ssh_init() (++refs, SSH_OK)
#define ssh_finalize() (assert(!binds && !sessions && !keys && !events && !channels), --refs, SSH_OK)
#define ssh_bind_new() (fail==Bind ? nullptr : (++binds, reinterpret_cast<ssh_bind>(&binds)))
#define ssh_new() (fail==Session ? nullptr : (++sessions, reinterpret_cast<ssh_session>(&sessions)))
#define ssh_bind_options_set(b,o,p) ((o)==SSH_BIND_OPTIONS_PROCESS_CONFIG ? (fail==Config ? SSH_ERROR : SSH_OK) : (fail==Import ? SSH_ERROR : (imported=true, SSH_OK)))
#define ssh_options_set(...) (fail==Timeout ? SSH_ERROR : SSH_OK)
#define ssh_key_dup(k) (fail==Duplicate ? nullptr : (++keys,key))
#define ssh_bind_accept_fd(...) acceptFd()
#define ssh_get_fd(s) (assert(::adopted),42)
#define ssh_set_server_callbacks(s,c) (::cb=(c), fail==Callbacks ? SSH_ERROR : SSH_OK)
#define ssh_set_auth_methods(...)
#define ssh_handle_key_exchange(s) (fail==Kex ? SSH_ERROR : SSH_OK)
#define ssh_event_new() (fail==Event ? nullptr : (++events,reinterpret_cast<ssh_event>(&events)))
#define ssh_event_add_session(...) (fail==Attach ? SSH_ERROR : (++::attached,SSH_OK))
#define ssh_event_dopoll(...) pollOnce()
#define ssh_key_cmp(...) 0
#define ssh_channel_new(s) (fail==Channel ? nullptr : (++channels,reinterpret_cast<ssh_channel>(&channels)))
#define ssh_channel_write(...) (fail==Write ? -1 : 2)
#define ssh_channel_send_eof(...)
#define ssh_channel_is_closed(...) true
#define ssh_channel_close(...)
#define ssh_channel_free(...) --channels
#define ssh_event_remove_session(...) --::attached
#define ssh_event_free(...) (assert(!::attached), --events)
#define ssh_is_connected(...) true
#define ssh_disconnect(...)
#define ssh_free(...) freeSession()
#define ssh_bind_free(...) (assert(binds==1), --binds, keys-=imported)
#define ssh_key_free(...) (assert(!imported), --keys)
#define closesocket(fd) closeFd(fd)
#define getsockopt(...) (closed ? SOCKET_ERROR : 0)
#define WSAGetLastError() WSAENOTSOCK
#include "../../experiments/ssh-reuse/CtSshProbe.h"

int main() {
  for (int i=Bind; i<=Success; ++i) {
    fail=Step(i);
    adopted=imported=false;
    closed=0;
    assert(ct_ssh_probe(42,key,key)==(i==Success ? 0 : -1));
    assert(closed==1 && refs==0 && !binds && !sessions && !keys && !events && !attached && !channels);
  }
  CT::Ssh::Lease other;
  assert(other.acquire(true)==CT::Ssh::Lease::Result::Ok);
  closed=0;
  assert(ct_ssh_probe(42,key,key)==-1 && closed==1 && refs==1);
  other.reset();
  assert(!refs);
}
