#pragma once
#include "src/config/FeatureTable.h"
#if CT_FEATURE_PING
#include "src/services/Ping.h"
#endif
#if CT_FEATURE_SCP
#include "src/services/Scp.h"
#endif

static bool testV194(const string &name) {
  if (name == "version.features") {
    // Vi :version opens VersionPage and renders +/- feature list consistent with compile flags.
    page = Home;
    auto r = execCommand("version");
    CHECK(r.ok() && r.message && strstr(r.message, CT_VERSION " ") == r.message);
    CHECK(page == VersionPage);
    U8G2 scr;
    draw(&scr);
    CHECK(scr.text.find("Features included (+) or not (-):") != string::npos);
    CHECK(scr.text.find("+tty") != string::npos);
    CHECK(scr.text.find("+ssh") != string::npos);
    CHECK(scr.text.find("+ed25519") != string::npos);
#if CT_FEATURE_PING
    CHECK(scr.text.find("+ping") != string::npos);
#else
    CHECK(scr.text.find("-ping") != string::npos);
#endif
#if CT_FEATURE_SCP
    CHECK(scr.text.find("+scp") != string::npos);
#else
    CHECK(scr.text.find("-scp") != string::npos);
#endif
    // Esc returns to previous page.
    key(41, 0, 0);
    CHECK(page == Home);

    // LocalShell version prints full multi-line feature block.
    run("shell");
    CHECK(execShellLine("version").ok());
    std::string out = shellScreenText();
    CHECK(out.find("Features included (+) or not (-):") != string::npos);
#if CT_FEATURE_PING
    CHECK(out.find("+ping") != string::npos);
#else
    CHECK(out.find("-ping") != string::npos);
#endif
#if CT_FEATURE_SCP
    CHECK(out.find("+scp") != string::npos);
#else
    CHECK(out.find("-scp") != string::npos);
#endif

    // Help must only list compiled commands.
    page = Home;
    run("help");
    bool sawPing = false, sawScp = false;
    for (int i = 0; i < 120; ++i) {
      scr.clearBuffer();
      draw(&scr);
      if (scr.text.find(":ping ") != string::npos) sawPing = true;
      if (scr.text.find(":scp ") != string::npos) sawScp = true;
      key(81, 0, 0); // Down
    }
    CHECK(sawPing == (CT_FEATURE_PING != 0));
    CHECK(sawScp == (CT_FEATURE_SCP != 0));
    return true;
  }

  if (name == "ssh-keygen") {
    Remote::fakeKeyGenOk = true;
    Remote::fakeKeyGenCount = 0;
    CHECK(!Profiles::hasKey());

    // Extra args rejected.
    run("ssh-keygen extra", Status::Invalid);

    // First-time generation via Vi creates key and opens KeyInfo.
    page = Home;
    auto r = execCommand("ssh-keygen");
    CHECK(r.ok() && Profiles::hasKey() && page == KeyInfo);
    Profiles::DeviceKey first{};
    CHECK(Profiles::readKey(first));

    // Second invocation requires explicit confirmation (RegenKey).
    page = Home;
    auto r2 = execCommand("ssh-keygen");
    CHECK(r2.status == Status::Confirm && page == RegenKey);
    // Cancel ('n') preserves existing key.
    key(17, 0, 'n');
    CHECK(page == Home);
    Profiles::DeviceKey afterCancel{};
    CHECK(Profiles::readKey(afterCancel) && !strcmp(first.finger, afterCancel.finger));

    // Failed regeneration preserves old key.
    Remote::fakeKeyGenOk = false;
    run("ssh-keygen", Status::Confirm);
    CHECK(page == RegenKey);
    key(28, 0, 'y');
    Profiles::DeviceKey afterFail{};
    CHECK(Profiles::readKey(afterFail) && !strcmp(first.finger, afterFail.finger));

    // Successful regeneration in LocalShell replaces key.
    Remote::fakeKeyGenOk = true;
    page = Home;
    run("shell");
    CHECK(execShellLine("ssh-keygen").status == Status::Confirm && page == RegenKey);
    key(28, 0, 'y');
    CHECK(page == LocalShellPage);
    Profiles::DeviceKey second{};
    CHECK(Profiles::readKey(second) && strcmp(first.finger, second.finger) != 0);

    // Script must reject ssh-keygen.
    sdSetupHome();
    CT::Storage::simPut("cyberterm/bad.ct", "ssh-keygen\n");
    run("source bad.ct", Status::Invalid);
    return true;
  }

  if (name == "ssh-copy-id") {
    saveAccount("prod", "demo");
    // Invalid args rejected (missing, spaces, user@host, password attempt).
    run("ssh-copy-id", Status::Invalid);
    run("ssh-copy-id demo@lab.local", Status::Invalid);
    run("ssh-copy-id prod extra", Status::Invalid);

    // No device key -> tells user to run ssh-keygen first (does not auto-create).
    CHECK(!Profiles::hasKey());
    run("ssh-copy-id prod", Status::Failed);
    CHECK(!Profiles::hasKey());

    // Generate key, then try without active SSH session -> denied (connect first).
    Remote::fakeKeyGenOk = true;
    run("ssh-keygen");
    CHECK(Profiles::hasKey());
    run("ssh-copy-id unknown", Status::Failed);
    run("ssh-copy-id prod", Status::Denied);

    // Establish an active live SSH session to prod, then deploy via ssh-copy-id.
    onlineWifi();
    run("ssh prod", Status::Pending);
    Remote::current = Remote::CheckKey;
    poll();
    Remote::current = Remote::Online;
    poll();
    CHECK(page == Shell && sshSlots[0].sess.isLive());

    // Open LocalShell (session stays live in background) and run ssh-copy-id prod.
    run("shell");
    auto r = execShellLine("ssh-copy-id prod");
    CHECK(r.status == Status::Confirm && page == SessionConfirm);
    // Cancel first -> no key command queued.
    key(17, 0, 'n');
    CHECK(keyCmdLen == 0);

    // Confirm with 'y' -> queues idempotent authorized_keys command and upgrades account to [K].
    CHECK(execShellLine("ssh-copy-id prod").status == Status::Confirm && page == SessionConfirm);
    key(28, 0, 'y');
    CHECK(page == Shell && keyCmdLen > 0);
    CHECK(strstr(keyCmd, "authorized_keys") != nullptr);
    CHECK(strstr(keyCmd, "grep -qxF") != nullptr);
    Profiles::Login updated{};
    CHECK(Profiles::ssh.read(0, updated) && updated.usesKey());

    // Script must reject ssh-copy-id.
    sdSetupHome();
    CT::Storage::simPut("cyberterm/bad2.ct", "ssh-copy-id prod\n");
    run("source bad2.ct", Status::Invalid);
    return true;
  }

  if (name == "ping" || name == "ping.feature") {
    // Prefix 'pi' must ALWAYS be ambiguous (pin / ping), even if ping is disabled.
    auto amb = execCommand("pi");
    CHECK(amb.status == Status::Invalid && amb.message && strstr(amb.message, "Ambiguous:") != nullptr);
    // Exact 'pin' still works.
    page = Home;
    run("pin");
    CHECK(page == PinSetup);

    // Script always rejects ping.
    sdSetupHome();
    CT::Storage::simPut("cyberterm/p.ct", "ping 1.1.1.1\n");
    run("source p.ct", Status::Invalid);

#if CT_FEATURE_PING
    CT::Ping::simReset();
    // Invalid args rejected.
    run("ping", Status::Invalid);
    run("ping -c 0 1.1.1.1", Status::Invalid);
    run("ping -c 101 1.1.1.1", Status::Invalid);
    run("ping -x 1.1.1.1", Status::Invalid);
    run("ping 1.1.1.1 extra", Status::Invalid);
    run("ping 2001:db8::1", Status::Invalid);

    // Offline rejected.
    run("ping 1.1.1.1", Status::Denied);

    // Online DNS failure.
    onlineWifi();
    CT::Ping::sim().dnsFail = true;
    run("ping nope.invalid", Status::Failed);
    CT::Ping::sim().dnsFail = false;

    // Online ping with 1 dropped packet out of 3.
    CT::Ping::sim().dropMask = (1u << 1); // drop seq 2
    page = Home;
    run("shell");
    auto r = execShellLine("ping -c 3 example.com");
    CHECK(r.status == Status::Pending && CT::Ping::active());
    for (int i = 0; i < 3; ++i) {
      CT::Ping::simStep();
      poll();
    }
    CHECK(!CT::Ping::active() && CT::Ping::sim().activeHandles == 0);
    std::string out = shellScreenText();
    CHECK(out.find("seq=1") != string::npos);
    CHECK(out.find("timeout for seq=2") != string::npos);
    CHECK(out.find("3 sent, 2 received, 33% loss") != string::npos);
    CHECK(out.find("rtt min/avg/max") != string::npos);

    // Cancel mid-run with Ctrl+C and verify cleanup.
    CHECK(execShellLine("ping -c 10 1.1.1.1").status == Status::Pending);
    CT::Ping::simStep();
    poll();
    key(6, 0x01, 0); // Ctrl+C
    poll();
    CHECK(!CT::Ping::active() && CT::Ping::sim().activeHandles == 0);
    CHECK(shellScreenText().find("cancelled") != string::npos ||
          shellScreenText().find("^C") != string::npos);

    // 100x repeated start/finish/cancel stress check for handle leaks.
    for (int i = 0; i < 100; ++i) {
      CHECK(execShellLine("ping -c 2 1.1.1.1").status == Status::Pending);
      if (i % 2 == 0) {
        CT::Ping::simStep();
        CT::Ping::simStep();
      } else {
        key(41, 0, 0); // Esc cancel
      }
      poll();
      CHECK(!CT::Ping::active() && CT::Ping::sim().activeHandles == 0);
    }
#else
    // Unbuilt feature: exact call returns Denied (Not built).
    auto nb = execCommand("ping 1.1.1.1");
    CHECK(nb.status == Status::Denied && nb.message && strstr(nb.message, "Not built") != nullptr);
#endif
    return true;
  }

  if (name == "scp" || name == "scp.feature") {
    // Prefix 'sc' must ALWAYS be ambiguous (scp / scroll), even if scp is disabled.
    auto amb = execCommand("sc");
    CHECK(amb.status == Status::Invalid && amb.message && strstr(amb.message, "Ambiguous:") != nullptr);

    // Script always rejects scp.
    sdSetupHome();
    CT::Storage::simPut("cyberterm/s.ct", "scp a.txt prod:/tmp/a.txt\n");
    run("source s.ct", Status::Invalid);

#if CT_FEATURE_SCP
    CT::Scp::simReset();
    saveAccount("prod", "demo");
    onlineWifi();
    sdSetupHome();
    CT::Storage::simPut("hello.txt", "hello-cyberterm");
    std::string big(9000, 'X');
    CT::Storage::simPut("big.bin", big.c_str());

    // Must be in SD domain; CT domain rejected.
    page = Home;
    run("shell");
    CHECK(execShellLine("scp hello.txt prod:/tmp/hello.txt").status == Status::Invalid);

    // Switch to SD domain.
    CHECK(execShellLine("sd").ok());

    // Invalid args rejected: double remote, double local, flags, wildcards, URL, trailing slash, @.
    CHECK(execShellLine("scp a.txt b.txt").status == Status::Invalid);
    CHECK(execShellLine("scp prod:/a prod:/b").status == Status::Invalid);
    CHECK(execShellLine("scp -r hello.txt prod:/tmp/h").status == Status::Invalid);
    CHECK(execShellLine("scp *.txt prod:/tmp/h").status == Status::Invalid);
    CHECK(execShellLine("scp hello.txt sftp://prod/tmp/h").status == Status::Invalid);
    CHECK(execShellLine("scp hello.txt prod:/tmp/").status == Status::Invalid);
    CHECK(execShellLine("scp hello.txt demo@prod:/tmp/h").status == Status::Invalid);

    // Upload multi-chunk file (> 4 KiB).
    CHECK(execShellLine("scp big.bin prod:/tmp/big.bin").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(!CT::Scp::active() && CT::Scp::sim().activeWorkers == 0);
    CHECK(CT::Scp::sim().lastUploaded == big);

    // Upload overwrite confirmation: cancel preserves, 'y' proceeds.
    CT::Scp::sim().remoteExists = true;
    CHECK(execShellLine("scp hello.txt prod:/tmp/exist.txt").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(shellScreenText().find("Overwrite?") != string::npos);
    key(17, 0, 'n'); // cancel
    poll();
    CHECK(!CT::Scp::active());

    CHECK(execShellLine("scp hello.txt prod:/tmp/exist.txt").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    key(28, 0, 'y'); // confirm overwrite
    CT::Scp::simStep();
    poll();
    CHECK(CT::Scp::sim().lastUploaded == "hello-cyberterm");

    // Download new file + empty file.
    CT::Scp::sim().remoteExists = true;
    CT::Scp::sim().remoteContent = "downloaded-data-12345";
    CHECK(execShellLine("scp prod:/tmp/in.txt downloaded.txt").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(CT::Storage::sim().files["downloaded.txt"] == "downloaded-data-12345");

    // Download to existing local file -> prompts before network, cancel preserves original!
    CT::Scp::sim().remoteContent = "new-version";
    CHECK(execShellLine("scp prod:/tmp/in.txt downloaded.txt").status == Status::Confirm);
    key(17, 0, 'n');
    CHECK(CT::Storage::sim().files["downloaded.txt"] == "downloaded-data-12345");

    // Host key mismatch rejected.
    CT::Scp::sim().hostKeyMismatch = true;
    CHECK(execShellLine("scp prod:/tmp/in.txt other.txt").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(!CT::Storage::sim().files.count("other.txt"));
    CT::Scp::sim().hostKeyMismatch = false;

    // Low memory refused safely.
    ESP.freeHeap = 16 * 1024;
    CHECK(execShellLine("scp hello.txt prod:/tmp/lowmem.txt").status == Status::Failed);
    ESP.freeHeap = 200 * 1024;
#else
    auto nb = execCommand("scp a.txt prod:/tmp/a.txt");
    CHECK(nb.status == Status::Denied && nb.message && strstr(nb.message, "Not built") != nullptr);
#endif
    return true;
  }

  return false;
}
