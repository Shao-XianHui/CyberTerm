// L3 nested-SSH loopback fixture: real outer Tunnel (frps SSH gateway client)
// -> TunnelBridge -> inner Sshd loopback (127.0.0.1 ephemeral) -> RemoteShell.
#include <winsock2.h>
#include <Arduino.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "Profiles.h"
#include "Remote.h"
#include "src/services/Storage.h"
#include "src/services/RemoteAuth.h"
#include "src/services/RemoteShare.h"
#include "src/services/Sshd.h"
#include "src/services/TunnelAuth.h"
#include "src/services/Tunnel.h"

int main() {
  WSADATA ws{};
  assert(WSAStartup(MAKEWORD(2, 2), &ws) == 0);

  Profiles::begin();
  assert(Profiles::savePin("4821"));

  CT::Storage::simReset();
  CT::Storage::sim().inserted = true;
  CT::Storage::simMkdir("cyberterm");
  CT::Storage::simMkdir("cyberterm/share");
  CT::Storage::simPut("cyberterm/share/note.txt", "Nested V3.2 payload\nEnd");
  CT::Storage::simPut("cyberterm/.history", "secret-history");
  assert(CT::RemoteShare::enable() == CT::Storage::Error::Ok);

  // Input line 1: "<gwPort> <remotePort> <gwHostFinger>"
  // Input line 2: "ssh-ed25519 <ownerPubB64> owner@test"
  unsigned gwPort = 0, remotePort = 0;
  char gwFp[64]{};
  assert(std::scanf("%u %u %63s\n", &gwPort, &remotePort, gwFp) == 3);
  char pubLine[512]{};
  assert(std::fgets(pubLine, sizeof pubLine, stdin) != nullptr);

  CT::RemoteAuth::begin();
  CT::RemoteAuth::UserKeyPreview prev{};
  assert(CT::RemoteAuth::parseOwnerPubKey(pubLine, std::strlen(pubLine), prev));
  assert(CT::RemoteAuth::saveUserKey(prev.pubB64, prev.finger));
  assert(CT::RemoteAuth::generateHostKey());

  CT::RemoteAuth::HostKey hk{};
  assert(CT::RemoteAuth::readHostKey(hk));
  const char *sp = std::strchr(hk.pub, ' ');
  assert(sp != nullptr);
  ++sp;
  char hostB64[128]{};
  size_t blen = std::strcspn(sp, " \r\n");
  std::memcpy(hostB64, sp, blen);

  CT::TunnelAuth::begin();
  assert(CT::TunnelAuth::generateClientKey());
  char tunPub[128]{};
  assert(CT::TunnelAuth::clientPublicKey(tunPub, sizeof tunPub));
  const char *tsp = std::strchr(tunPub, ' ');
  assert(tsp != nullptr);
  ++tsp;
  char tunB64[128]{};
  size_t tblen = std::strcspn(tsp, " \r\n");
  std::memcpy(tunB64, tsp, tblen);

  // Output line 1: "<deviceSshdHostPubB64> <tunnelClientPubB64>"
  std::printf("%s %s\n", hostB64, tunB64);
  std::fflush(stdout);

  // Wait for gateway ready signal ("GO")
  char go[32]{};
  assert(std::fgets(go, sizeof go, stdin) != nullptr);

  CT::TunnelAuth::Config cfg{};
  std::strcpy(cfg.host, "127.0.0.1");
  cfg.gatewayPort = uint16_t(gwPort);
  cfg.remotePort = uint16_t(remotePort);
  std::strcpy(cfg.proxyName, "ct-nested");
  std::strcpy(cfg.hostFinger, gwFp);
  assert(CT::TunnelAuth::saveConfig(cfg));

  CT::Sshd::begin();
  CT::Tunnel::begin();
  auto res = CT::Tunnel::start(true, "LabWiFi", false, millis());
  assert(res.status == CT::Status::Pending || res.status == CT::Status::Ok);

  // Wait until Online (registered with gateway + loopback SSHD up)
  for (int i = 0; i < 300 && !CT::Tunnel::isOnline(); ++i) {
    delay(25);
  }
  assert(CT::Tunnel::isOnline());
  assert(CT::Sshd::snapshot().entryMode == CT::Sshd::EntryMode::Loopback);
  assert(std::strcmp(CT::Sshd::snapshot().bindIp, "127.0.0.1") == 0);

  std::printf("ONLINE\n");
  std::fflush(stdout);

  char cmd[32]{};
  while (std::fgets(cmd, sizeof cmd, stdin) != nullptr) {
    if (std::strncmp(cmd, "STOP", 4) == 0) break;
  }

  CT::Tunnel::stop(false, "test done");
  CT::Tunnel::waitStopped();
  assert(!CT::Tunnel::isRunning() && !CT::Sshd::isRunning());
  WSACleanup();
  return 0;
}
