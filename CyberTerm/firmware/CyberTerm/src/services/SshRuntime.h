#pragma once
#include <mutex>
#include <libssh/libssh.h>

namespace CT::Ssh {
// Every session, bind and key must die before its lease. The handshake
// reservation survives UI waits, but the mutex never spans a network call.
class Lease {
  struct Runtime {
    std::mutex lock;
    unsigned users = 0;
    bool busy = false;
  };
  inline static Runtime shared{ {}, 0, false };
  bool active = false;
  bool reserved = false;
public:
  Lease() = default;
  Lease(const Lease &) = delete;
  Lease &operator=(const Lease &) = delete;
  ~Lease() { reset(); }

  enum class Result { Ok, Busy, InitFailed };
  Result acquire(bool handshake) {
    auto &r = shared;
    std::lock_guard<std::mutex> guard(r.lock);
    if (active || reserved || (handshake && r.busy)) return Result::Busy;
    if (!r.users && ssh_init() != SSH_OK) {
      // Pinned libssh increments _ssh_initialized even when returning the
      // constructor's cached error. Balance our call, never the constructor.
      ssh_finalize();
      return Result::InitFailed;
    }
    ++r.users;
    active = true;
    if (handshake) r.busy = reserved = true;
    return Result::Ok;
  }
  void authenticated() {
    if (!reserved) return;
    auto &r = shared;
    std::lock_guard<std::mutex> guard(r.lock);
    r.busy = reserved = false;
  }
  void reset() {
    if (!active) return;
    auto &r = shared;
    std::lock_guard<std::mutex> guard(r.lock);
    if (reserved) r.busy = reserved = false;
    active = false;
    if (!--r.users) ssh_finalize();
  }
};
} // namespace CT::Ssh
