// L3 real-LibSSH loopback fixture exercising the actual V3.1 Sshd, RemoteAuth,
// RemoteShare, RemoteSession, and RemoteShell on 127.0.0.1.
#include <winsock2.h>
#include <Arduino.h>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include "Profiles.h"
#include "Remote.h"
#include "src/services/Storage.h"
#include "src/services/RemoteAuth.h"
#include "src/services/RemoteShare.h"
#include "src/services/Sshd.h"

int main() {
  WSADATA ws{};
  assert(WSAStartup(MAKEWORD(2, 2), &ws) == 0);

  Profiles::begin();
  assert(Profiles::savePin("4821"));

  // Prepare simulated SD share directory
  CT::Storage::simReset();
  CT::Storage::sim().inserted = true;
  CT::Storage::simMkdir("cyberterm");
  CT::Storage::simMkdir("cyberterm/share");
  CT::Storage::simPut("cyberterm/share/note.txt", "V3.1 loopback file content\nLine 2");
  CT::Storage::simPut("cyberterm/.history", "local-secret-history");
  assert(CT::RemoteShare::enable() == CT::Storage::Error::Ok);

  // Read owner public key line from stdin (provided by sshd_loopback.py)
  char pubLine[512]{};
  assert(std::fgets(pubLine, sizeof pubLine, stdin) != nullptr);
  CT::RemoteAuth::begin();
  CT::RemoteAuth::UserKeyPreview prev{};
  assert(CT::RemoteAuth::parseOwnerPubKey(pubLine, std::strlen(pubLine), prev));
  assert(CT::RemoteAuth::saveUserKey(prev.pubB64, prev.finger));
  assert(CT::RemoteAuth::generateHostKey());

  CT::RemoteAuth::HostKey hk{};
  assert(CT::RemoteAuth::readHostKey(hk));
  // Extract base64 token from "ssh-ed25519 <b64> ..."
  const char *sp = std::strchr(hk.pub, ' ');
  assert(sp != nullptr);
  ++sp;
  char hostB64[128]{};
  size_t blen = std::strcspn(sp, " \r\n");
  assert(blen > 0 && blen < sizeof hostB64);
  std::memcpy(hostB64, sp, blen);

  CT::Sshd::begin();
  auto res = CT::Sshd::startLan("127.0.0.1", 0);
  assert(res.status == CT::Status::Pending || res.status == CT::Status::Ok);

  // Wait until Listening
  CT::Sshd::Snapshot ss{};
  for (int i = 0; i < 200; ++i) {
    ss = CT::Sshd::snapshot();
    if (ss.state == CT::Sshd::State::Listening && ss.port != 0) break;
    delay(20);
  }
  assert(ss.state == CT::Sshd::State::Listening && ss.port != 0);

  std::printf("%u %s\n", unsigned(ss.port), hostB64);
  std::fflush(stdout);

  // Wait for client script to signal shutdown on stdin
  char cmd[32]{};
  while (std::fgets(cmd, sizeof cmd, stdin) != nullptr) {
    if (std::strncmp(cmd, "STOP", 4) == 0) break;
  }

  CT::Sshd::stop("test done");
  CT::Sshd::waitStopped();
  assert(!CT::Sshd::isRunning());
  WSACleanup();
  return 0;
}
