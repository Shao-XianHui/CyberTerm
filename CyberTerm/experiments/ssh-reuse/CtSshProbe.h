// ESP32 link-only measurement. Only the Windows loopback fixture calls this.
// No listener, shell, command execution, disk keys or password authentication.
#pragma once
#include <libssh/server.h>
#include <libssh/callbacks.h>
#include <cstring>
#ifndef ARDUINO_ARCH_ESP32
#include "src/services/SshRuntime.h"
#endif

namespace CtProbe {
struct Auth {
  ssh_key allowed;
  ssh_channel channel = nullptr;
  bool signedIn = false;
  bool rejected = false;
};

static int checkKey(ssh_session, const char *user, ssh_key key, char state, void *ctx) {
  auto &a = *static_cast<Auth *>(ctx);
  if (!user || std::strcmp(user, "ct") || !key ||
      ssh_key_cmp(key, a.allowed, SSH_KEY_CMP_PUBLIC) != 0) {
    a.rejected = true;
    return SSH_AUTH_DENIED;
  }
  if (state == SSH_PUBLICKEY_STATE_NONE) return SSH_AUTH_SUCCESS; // key inquiry only
  if (state != SSH_PUBLICKEY_STATE_VALID) {
    a.rejected = true;
    return SSH_AUTH_DENIED;
  }
  a.signedIn = true;
  return SSH_AUTH_SUCCESS;
}

static ssh_channel openSession(ssh_session session, void *ctx) {
  auto &a = *static_cast<Auth *>(ctx);
  if (!a.signedIn || a.channel) return nullptr;
  return a.channel = ssh_channel_new(session);
}
}

// Caller owns keys under an outer lease. fd is consumed even on failure.
extern "C" int ct_ssh_probe(socket_t fd, ssh_key host, ssh_key allowed) {
  CT::Ssh::Lease lease;
  CtProbe::Auth auth{allowed};
  ssh_server_callbacks_struct cb{};
  ssh_callbacks_init(&cb);
  cb.userdata = &auth;
  cb.auth_pubkey_function = CtProbe::checkKey;
  cb.channel_open_request_session_function = CtProbe::openSession;
  ssh_bind bind = nullptr;
  ssh_session s = nullptr;
  ssh_event event = nullptr;
  ssh_key copy = nullptr;
  bool adopted = false, attached = false, config = false;
  int result = -1;
  long timeout = 4;
  do {
    if (!allowed || !host || lease.acquire(true) != CT::Ssh::Lease::Result::Ok) break;
    bind = ssh_bind_new();
    s = ssh_new();
    if (!bind || !s ||
        ssh_bind_options_set(bind, SSH_BIND_OPTIONS_PROCESS_CONFIG, &config) != SSH_OK ||
        ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &timeout) != SSH_OK) break;
    copy = ssh_key_dup(host);
    if (!copy || ssh_bind_options_set(bind, SSH_BIND_OPTIONS_IMPORT_KEY, copy) != SSH_OK) break;
    copy = nullptr; // bind now owns the duplicate
    int rc = ssh_bind_accept_fd(bind, s, fd);
#ifdef _WIN32
    // This fixture is the only socket creator in its process. The host DLL
    // lacks our NULL guard, so never query a partially constructed session.
    if (rc != SSH_OK) {
      ssh_free(s);
      s = nullptr;
      int opt = 0, len = sizeof opt;
      adopted = getsockopt(fd, SOL_SOCKET, SO_TYPE, reinterpret_cast<char*>(&opt), &len)
                == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK;
      break;
    }
#endif
    adopted = ssh_get_fd(s) == fd;
    if (rc != SSH_OK || ssh_set_server_callbacks(s, &cb) != SSH_OK) break;
    ssh_set_auth_methods(s, SSH_AUTH_METHOD_PUBLICKEY);
    if (ssh_handle_key_exchange(s) != SSH_OK) break;
    event = ssh_event_new();
    if (!event || ssh_event_add_session(event, s) != SSH_OK) break;
    attached = true;
    for (int i=0; i<100 && ssh_is_connected(s) && !auth.channel; ++i) {
      if (ssh_event_dopoll(event, 100) == SSH_ERROR) break;
      if (auth.signedIn) lease.authenticated();
    }
    if (auth.channel && auth.signedIn) {
      result = ssh_channel_write(auth.channel, "OK", 2) == 2 ? 0 : -1;
      ssh_channel_send_eof(auth.channel);
      // Drain peer EOF/close before disconnecting the underlying transport.
      for (int i=0; i<30 && !ssh_channel_is_closed(auth.channel); ++i) {
        if (ssh_event_dopoll(event, 100) == SSH_ERROR) break;
      }
      ssh_channel_close(auth.channel);
    } else if (auth.rejected && !auth.signedIn) result = 1;
  } while (false);
  if (attached) ssh_event_remove_session(event, s);
  if (event) ssh_event_free(event);
  if (auth.channel) ssh_channel_free(auth.channel);
  if (s) {
    if (adopted && ssh_is_connected(s)) ssh_disconnect(s);
    ssh_free(s);
  }
  if (!adopted) {
#ifdef _WIN32
    closesocket(fd);
#else
    close(fd);
#endif
  }
  if (copy) ssh_key_free(copy);
  if (bind) ssh_bind_free(bind);
  return result;
}
