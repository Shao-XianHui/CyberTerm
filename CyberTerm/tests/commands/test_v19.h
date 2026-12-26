#pragma once

static void typePass(const char *s) {
  for (const char *p = s; *p; ++p) key(0, 0, *p);
  key(40, 0, 0);
}

static bool testV19(const std::string &name) {
  if (name == "save" || name == "backup") {
    sdSetupHome();
    saveAccount("box1", "dev");
    auto r = execCommand((name + " snap1").c_str());
    CHECK(r.status == Status::Confirm && page == BackupSavePage);
    // Passphrase too short rejected.
    typePass("123");
    CHECK(page == BackupSavePage && backupStep == 0 && strstr(hint, "min 4"));
    // Mismatched confirm resets to step 0.
    typePass("pass1234");
    CHECK(page == BackupSavePage && backupStep == 1);
    typePass("different");
    CHECK(page == BackupSavePage && backupStep == 0 && strstr(hint, "match"));
    // Matching passphrase writes encrypted snapshot with firmware version.
    typePass("pass1234");
    CHECK(backupStep == 1);
    typePass("pass1234");
    CHECK(page == Home);
    CHECK(CT::Storage::sim().files.count("cyberterm/backups/snap1.ctbak") == 1);
    CT::Backup::Summary meta{};
    CHECK(CT::Backup::inspect("cyberterm/backups/snap1.ctbak", meta) == CT::Backup::Status::Ok);
    CHECK(!strcmp(meta.fwVersion, version) && meta.formatVer == 1 && meta.sshCount == 1);
    // Reject invalid filename characters.
    run(name + " ../bad", Status::Invalid);
  } else if (name == "load" || name == "restore") {
    sdSetupHome();
    // Empty backups folder fails cleanly.
    run(name, Status::Failed);
    // Create a snapshot directly and restore via command.
    saveAccount("lab1", "ops");
    run("hostname Source");
    CHECK(CT::Backup::save("cyberterm/backups/s1.ctbak", version, 0, "secret42") == CT::Backup::Status::Ok);
    CHECK(Profiles::factoryReset());
    CHECK(Profiles::ssh.count == 0);
    run("hostname Destination");
    auto r = execCommand((name + " s1").c_str());
    CHECK(r.status == Status::Confirm && page == BackupLoadPage);
    CHECK(!strcmp(backupMeta.fwVersion, version) && backupMeta.sshCount == 1);
    U8G2 scr;
    draw(&scr);
    CHECK(scr.text.find(std::string("From FW: ") + version) != std::string::npos);
    // Wrong passphrase leaves NVS empty.
    typePass("wrongpass");
    CHECK(page == BackupLoadPage && Profiles::ssh.count == 0);
    // Correct passphrase restores account.
    typePass("secret42");
    CHECK(page == Home && Profiles::ssh.count == 1 && Profiles::accountByAlias("lab1") == 0);
    CHECK(!strcmp(execCommand("hostname").message,"Destination"));
  } else if (name == "backup.roundtrip") {
    sdSetupHome();
    // Populate full device state: Wi-Fi, SSH, Ed25519 key, PIN, sound, power, tutor.
    Profiles::Wifi w1{}, w2{};
    strcpy(w1.name, "HomeWiFi"); strcpy(w1.password, "wifi-secret-1");
    strcpy(w2.name, "LabWiFi"); strcpy(w2.password, "wifi-secret-2");
    CHECK(Profiles::wifi.put(-1, w1));
    CHECK(Profiles::wifi.put(-1, w2));
    saveAccount("srvA", "alice");
    saveAccount("srvB", "bob");
    Profiles::DeviceKey dk{};
    strcpy(dk.pem, "FAKE-ED25519-PRIV-PEM-MATERIAL-ONLY-FOR-TEST");
    strcpy(dk.pub, "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAITestKeyMaterial cyberterm");
    strcpy(dk.finger, Remote::fingerprint());
    CHECK(Profiles::saveKey(dk));
    CHECK(Profiles::savePin("4821"));
    CHECK(Profiles::saveSound(true)); Sound::setEnabled(true);
    CHECK(Profiles::saveIdleMinutes(10));
    CHECK(Profiles::saveStandbyStyle(1));
    CHECK(Profiles::saveTutorSeen(true));

    // Save via LocalShell with auto-versioned naming (ct-001.ctbak).
    page = Home;
    run("shell");
    auto rs = execShellLine("save");
    CHECK(rs.status == Status::Confirm && page == BackupSavePage);
    CHECK(!strcmp(backupPath, "cyberterm/backups/ct-001.ctbak"));
    typePass("cross-board-pw");
    typePass("cross-board-pw");
    CHECK(page == LocalShellPage);
    CHECK(shellScreenText().find("ct-001.ctbak") != std::string::npos);
    CHECK(shellScreenText().find(version) != std::string::npos);

    // Ensure ZERO plaintext secrets exist in the encrypted .ctbak file!
    const std::string &raw = CT::Storage::sim().files["cyberterm/backups/ct-001.ctbak"];
    CHECK(raw.size() > sizeof(CT::Backup::Header) + 16);
    CHECK(raw.find("wifi-secret-1") == std::string::npos);
    CHECK(raw.find("test-only") == std::string::npos);
    CHECK(raw.find("FAKE-ED25519-PRIV") == std::string::npos);
    CHECK(raw.find("cross-board-pw") == std::string::npos);

    // Second auto-save increments to ct-002.ctbak without overwriting ct-001.ctbak!
    char path2[CT::Storage::MaxPath]{};
    CHECK(CT::Backup::resolveSavePath("", 0, path2, sizeof path2) == CT::Backup::Status::Ok);
    CHECK(!strcmp(path2, "cyberterm/backups/ct-002.ctbak"));

    // Simulate brand-new Waveshare board (blank NVS).
    CHECK(Profiles::factoryReset());
    Sound::setEnabled(false); idleMin = 5; stbStyle = 0;
    CHECK(Profiles::wifi.count == 0 && Profiles::ssh.count == 0 && !Profiles::hasKey() && !Profiles::hasPin());

    // Restore via picker list (:load with no args).
    page = Home;
    run("load");
    CHECK(page == BackupListPage && backupCount == 1);
    key(40, 0, 0); // Enter -> BackupLoadPage
    CHECK(page == BackupLoadPage && backupMeta.wifiCount == 2 && backupMeta.sshCount == 2 &&
          backupMeta.hasKey && backupMeta.hasPin);
    typePass("cross-board-pw");
    CHECK(page == Home);
    // Verify EVERY setting & credential restored identically!
    CHECK(Profiles::wifi.count == 2 && Profiles::network("HomeWiFi") >= 0 && Profiles::network("LabWiFi") >= 0);
    CHECK(Profiles::ssh.count == 2 && Profiles::accountByAlias("srvA") >= 0 && Profiles::accountByAlias("srvB") >= 0);
    CHECK(Profiles::hasKey());
    Profiles::DeviceKey restoredKey{};
    CHECK(Profiles::readKey(restoredKey) && !strcmp(restoredKey.pem, dk.pem));
    CHECK(Profiles::hasPin() && Profiles::verifyPin("4821"));
    CHECK(Sound::isEnabled() && Profiles::soundEnabled());
    CHECK(idleMin == 10 && stbStyle == 1 && Profiles::tutorSeen());
  } else if (name == "backup.tamper") {
    sdSetupHome();
    saveAccount("box1", "dev");
    CHECK(CT::Backup::save("cyberterm/backups/t.ctbak", version, 0, "pass9999") == CT::Backup::Status::Ok);
    std::string orig = CT::Storage::sim().files["cyberterm/backups/t.ctbak"];
    // Tamper 1 bit in authenticated header (fwVersion field) -> must reject!
    std::string hdrBad = orig;
    hdrBad[10] ^= 0x01;
    CT::Storage::sim().files["cyberterm/backups/t.ctbak"] = hdrBad;
    CHECK(CT::Backup::load("cyberterm/backups/t.ctbak", "pass9999") == CT::Backup::Status::AuthFailed);
    // Tamper 1 bit in ciphertext -> must reject!
    std::string ctBad = orig;
    ctBad[sizeof(CT::Backup::Header) + 2] ^= 0x80;
    CT::Storage::sim().files["cyberterm/backups/t.ctbak"] = ctBad;
    CHECK(CT::Backup::load("cyberterm/backups/t.ctbak", "pass9999") == CT::Backup::Status::AuthFailed);
    // Restore original -> succeeds!
    CT::Storage::sim().files["cyberterm/backups/t.ctbak"] = orig;
    CHECK(CT::Backup::load("cyberterm/backups/t.ctbak", "pass9999") == CT::Backup::Status::Ok);
    // Busy during active SSH session.
    onlineWifi();
    openFakeSsh("box1");
    key(69, 0, 0);
    run("save", Status::Busy);
    run("load", Status::Busy);
  } else {
    return false;
  }
  return true;
}
