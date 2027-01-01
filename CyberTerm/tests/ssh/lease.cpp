// Deterministic failure injection at the runtime boundary. No sockets.
#include <cassert>
#include <atomic>
#include <thread>
#include <libssh/libssh.h>
static std::atomic<int> starts{0}, stops{0};
static int libRefs = 1; // pinned ESP32 library constructor
static bool failInit = true;
static int initStub() { ++starts; ++libRefs; return failInit ? SSH_ERROR : SSH_OK; }
static int finalizeStub() { assert(libRefs>1); --libRefs; ++stops; return SSH_OK; }
#define ssh_init initStub
#define ssh_finalize finalizeStub
#include "src/services/SshRuntime.h"
#undef ssh_init
#undef ssh_finalize

int main() {
  using CT::Ssh::Lease;
  using R = Lease::Result;
  Lease outbound, scp, inbound, key;
  assert(outbound.acquire(true)==R::InitFailed);
  outbound.reset();
  assert(starts==1 && stops==1 && libRefs==1);
  failInit=false;
  assert(outbound.acquire(true)==R::Ok);
  assert(outbound.acquire(true)==R::Busy);
  std::thread background([&]{
    assert(scp.acquire(true)==R::Busy);
    assert(inbound.acquire(true)==R::Busy);
    assert(key.acquire(false)==R::Ok);
    key.reset();
  });
  background.join();
  assert(starts==2 && stops==1 && libRefs==2);
  outbound.authenticated();
  assert(scp.acquire(true)==R::Ok);
  outbound.reset(); // active SCP still owns the runtime and the reservation
  outbound.reset();
  assert(stops==1 && inbound.acquire(true)==R::Busy);
  scp.reset(); // interrupted before authentication
  assert(stops==2);
  for(int i=0; i<100; ++i){
    Lease a,b;
    assert(a.acquire(true)==R::Ok);
    a.authenticated();
    assert(b.acquire(true)==R::Ok);
    if(i%2) a.reset(); else b.reset();
    assert(stops==i+2);
  }
  assert(starts==102 && stops==102 && libRefs==1);
}
