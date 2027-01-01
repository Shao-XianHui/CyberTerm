#pragma once
#include "src/services/ConnectionCodec.h"
#include "src/services/ShellRedirect.h"
#include "src/services/ShellV23.h"
#include <climits>

static bool testV23(const string &name){
  namespace S=CT::Storage;
  namespace T=CT::Tree;
  namespace V=CT::Vfs;
  namespace H=CT::History;
  auto sh=[](const char *s){return execShellLine(s);};
  auto pwd=[&](){return string(sh("pwd").message);};
  auto setSensor=[](uint8_t tempHi,uint8_t humHi){
    V::sensorStatus=Status::Ok;
    V::sample[0]=tempHi;V::sample[1]=0;
    V::sample[3]=humHi;V::sample[4]=0;
    for(auto i:{0,3}){
      for(int crc=0;crc<256;++crc){
        V::sample[i+2]=uint8_t(crc);
        if(V::validWord(V::sample+i))break;
      }
    }
  };

  if(name=="tree"){
    CHECK(execCommand("tree").status==Status::Denied);
    sdSetupHome();saveAccount("alpha");
    run("shell");
    CHECK(sh("mkdir -p /connections/work/team").ok());
    CHECK(sh("mv /connections/alpha /connections/work/team").ok());
    CHECK(sh("tree /connections").ok());
    string out=shellScreenText();
    CHECK(out.find("work/")!=string::npos && out.find("team/")!=string::npos && out.find("alpha")==string::npos);
    CHECK(sh("tree -L 3 /connections").ok());
    CHECK(shellScreenText().find("alpha")!=string::npos);
    CHECK(sh("tree -L 0 /connections").status==Status::Invalid);
    CHECK(sh("tree -L 5 /connections").status==Status::Invalid);
    // Root tree must not auto-recurse into /mnt/sd or /connections internals beyond fixed top-level.
    S::simPut("deep/file.txt","hi");
    CHECK(sh("tree /").ok());
    out=shellScreenText();
    CHECK(out.find("connections/")!=string::npos && out.find("deep")==string::npos);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="less"){
    CHECK(execCommand("less /connections/alpha").status==Status::Denied);
    sdSetupHome();saveAccount("alpha");
    run("shell");
    CHECK(sh("less").status==Status::Invalid);
    CHECK(sh("less /connections/alpha").ok() && shellPager.active());
    CHECK(shellScreenText().find("CT-CONNECTION 1")!=string::npos);
    key(20,0,'q');CHECK(!shellPager.active() && page==LocalShellPage);
    // Binary & >64 KiB files rejected cleanly.
    S::sim().files["bin.dat"]=string("a\0b",3);
    CHECK(sh("less /mnt/sd/bin.dat").status==Status::Invalid && !shellPager.active());
    S::sim().files["huge.txt"]=string(65537,'A');
    CHECK(sh("less /mnt/sd/huge.txt").status==Status::Denied && !shellPager.active());
    // Search + n/N + Esc exit on multi-line SD file.
    string lines;
    for(int i=1;i<=40;++i)lines+="row-"+std::to_string(i)+(i==12||i==35?" NEEDLE":" plain")+"\n";
    S::simPut("notes.txt",lines.c_str());
    CHECK(sh("less /mnt/sd/notes.txt").ok() && shellPager.active());
    viText("/NEEDLE\r");
    CHECK(shellPager.top>0);
    int firstHit=shellPager.top;
    viText("n");CHECK(shellPager.top>firstHit);
    viText("N");CHECK(shellPager.top==firstHit);
    key(41,0,0);CHECK(!shellPager.active() && page==LocalShellPage);
    // Redirecting less is strictly denied.
    CHECK(sh("less /mnt/sd/notes.txt > /mnt/sd/out.txt").status==Status::Denied);
    CHECK(!S::sim().files.count("out.txt"));
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="head" || name=="tail"){
    CHECK(execCommand(name.c_str()).status==Status::Denied);
    sdSetupHome();saveAccount("alpha");
    S::simPut("lines.txt","L1\nL2\nL3\nL4\nL5");
    S::simPut("empty.txt","");
    run("shell");
    CHECK(sh((name+" -n 0 /mnt/sd/lines.txt").c_str()).status==Status::Invalid);
    CHECK(sh((name+" -n 1001 /mnt/sd/lines.txt").c_str()).status==Status::Invalid);
    if(name=="head"){
      CHECK(sh("head -n 2 /mnt/sd/lines.txt > /mnt/sd/h.txt").ok());
      CHECK(S::sim().files["h.txt"]=="L1\nL2\n");
      CHECK(sh("head -n 10 /mnt/sd/lines.txt > /mnt/sd/hall.txt").ok());
      CHECK(S::sim().files["hall.txt"]=="L1\nL2\nL3\nL4\nL5");
      CHECK(sh("head /mnt/sd/empty.txt > /mnt/sd/he.txt").ok());
      CHECK(S::sim().files["he.txt"].empty());
      CHECK(sh("head -n 2 /connections/alpha > /mnt/sd/hc.txt").ok());
      CHECK(S::sim().files["hc.txt"]=="CT-CONNECTION 1\nhost=lab.local\n");
    }else{
      CHECK(sh("tail -f /mnt/sd/lines.txt").status==Status::Invalid);
      CHECK(sh("tail -n 2 /mnt/sd/lines.txt > /mnt/sd/t.txt").ok());
      CHECK(S::sim().files["t.txt"]=="L4\nL5");
      CHECK(sh("tail -n 10 /mnt/sd/lines.txt > /mnt/sd/tall.txt").ok());
      CHECK(S::sim().files["tall.txt"]=="L1\nL2\nL3\nL4\nL5");
      CHECK(sh("tail /mnt/sd/empty.txt > /mnt/sd/te.txt").ok());
      CHECK(S::sim().files["te.txt"].empty());
      CHECK(sh("tail -n 2 /connections/alpha > /mnt/sd/tc.txt").ok());
      CHECK(S::sim().files["tc.txt"]=="user=demo\nauth=password\n");
    }
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="df"){
    CHECK(execCommand("df").status==Status::Denied);
    run("shell");
    CHECK(sh("df").status==Status::Failed);
    sdSetupHome();
    CHECK(sh("df").ok() && shellScreenText().find("/mnt/sd")!=string::npos);
    CHECK(sh("df /mnt/sd").ok());
    CHECK(sh("df /connections").status==Status::Denied);
    CHECK(sh("df /proc").status==Status::Denied);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="free"){
    CHECK(execCommand("free").status==Status::Denied);
    run("shell");
    CHECK(sh("free extra").status==Status::Invalid);
    CHECK(sh("free").ok());
    string out=shellScreenText();
    CHECK(out.find("RAM")!=string::npos && out.find("PSRAM")!=string::npos);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="uptime"){
    CHECK(execCommand("uptime").status==Status::Denied);
    run("shell");
    CHECK(sh("uptime extra").status==Status::Invalid);
    fakeTime=3661000;
    CHECK(sh("uptime").ok());
    CHECK(shellScreenText().find("up ")!=string::npos);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="date"){
    CHECK(execCommand("date").status==Status::Denied);
    run("shell");
    CHECK(sh("date extra").status==Status::Invalid);
    CHECK(sh("date").ok());
    CHECK(shellScreenText().find(CT_TEXT(DateUnsynced))!=string::npos);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="sha256sum"){
    CHECK(execCommand("sha256sum /mnt/sd/a").status==Status::Denied);
    sdSetupHome();saveAccount("alpha");
    S::simPut("empty","");
    S::simPut("abc","abc");
    S::simPut("cyberterm/.history","secret-history");
    run("shell");
    CHECK(sh("sha256sum").status==Status::Invalid);
    CHECK(sh("sha256sum /mnt/sd/empty > /mnt/sd/h0.txt").ok());
    CHECK(S::sim().files["h0.txt"].find("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  /mnt/sd/empty")==0);
    CHECK(sh("sha256sum /mnt/sd/abc > /mnt/sd/h1.txt").ok());
    CHECK(S::sim().files["h1.txt"].find("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  /mnt/sd/abc")==0);
    // Virtual connection digest matches its public CT-CONNECTION 1 text (never password).
    CHECK(sh("cp /connections/alpha /mnt/sd/alpha.conf").ok());
    CHECK(sh("sha256sum /connections/alpha > /mnt/sd/hc1.txt").ok());
    CHECK(sh("sha256sum /mnt/sd/alpha.conf > /mnt/sd/hc2.txt").ok());
    CHECK(S::sim().files["hc1.txt"].substr(0,64)==S::sim().files["hc2.txt"].substr(0,64));
    // Protected & oversized files rejected.
    CHECK(sh("sha256sum /mnt/sd/cyberterm/.history").status==Status::Denied);
    S::sim().files["toobig"]=string(1048577,'x');
    CHECK(sh("sha256sum /mnt/sd/toobig").status==Status::Denied);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="ip"){
    CHECK(execCommand("ip").status==Status::Denied);
    sdSetupHome();
    run("shell");
    CHECK(sh("ip extra").status==Status::Invalid);
    CHECK(sh("ip").ok() && shellScreenText().find(CT_TEXT(WifiNotConnected))!=string::npos);
    onlineWifi();
    strlcpy(Net::ssid,"lab-wifi",sizeof Net::ssid);
    WiFi.ip="10.20.30.40";
    WiFi.mask="255.255.0.0";
    WiFi.gw="10.20.0.1";
    CHECK(sh("ip").ok());
    string out=shellScreenText();
    CHECK(out.find("wlan0: UP (lab-wifi)")!=string::npos);
    CHECK(out.find("inet 10.20.30.40 mask 255.255.0.0")!=string::npos);
    CHECK(out.find("gw 10.20.0.1")!=string::npos);
    CHECK(sh("ip > /mnt/sd/ip.txt").ok());
    CHECK(S::sim().files["ip.txt"]=="wlan0: UP (lab-wifi)\ninet 10.20.30.40 mask 255.255.0.0\ngw 10.20.0.1\n");
    CHECK(liveWorkspaces==0);
    WiFi.ip="127.0.0.1";WiFi.mask="255.255.255.0";WiFi.gw="127.0.0.1";
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="v23.fs"){
    sdSetupHome();saveAccount("alpha");
    S::simPut("visible.txt","hello");
    S::simPut(".env","SECRET=1");
    S::simPut("cyberterm/.history","CTH2");
    S::simPut("cyberterm/backups/old.ctbak","BAK");
    run("shell");
    // ls -l / -a / -la / -al
    CHECK(sh("ls -l /mnt/sd > /mnt/sd/lsl.txt").ok());
    CHECK(S::sim().files["lsl.txt"].find("visible.txt")!=string::npos);
    CHECK(S::sim().files["lsl.txt"].find("5")!=string::npos);
    CHECK(S::sim().files["lsl.txt"].find(".env")==string::npos);
    CHECK(sh("ls -la /mnt/sd > /mnt/sd/lsla.txt").ok());
    CHECK(S::sim().files["lsla.txt"].find(".env")!=string::npos);
    CHECK(sh("ls -al /mnt/sd/cyberterm > /mnt/sd/lsct.txt").ok());
    CHECK(S::sim().files["lsct.txt"].find(".history")==string::npos);
    CHECK(sh("ls -l /connections > /mnt/sd/lsc.txt").ok());
    CHECK(S::sim().files["lsc.txt"].find("alpha")!=string::npos);
    CHECK(sh("ls -z /mnt/sd").status==Status::Invalid);
    // mkdir -p on SD & Connections (idempotent, file conflict, depth limit)
    CHECK(sh("mkdir -p /mnt/sd/a/b/c").ok() && S::sim().dirs.count("a/b/c"));
    CHECK(sh("mkdir -p /mnt/sd/a/b/c").ok()); // idempotent
    CHECK(sh("mkdir -p /mnt/sd/visible.txt/sub").status==Status::Failed);
    CHECK(sh("mkdir -p /connections/g1/g2/g3/g4").ok());
    CHECK(sh("mkdir -p /connections/g1/g2/g3/g4").ok());
    CHECK(sh("mkdir -p /connections/g1/g2/g3/g4/g5").status==Status::Invalid); // depth > 4
    CHECK(sh("mkdir -p /connections/alpha/sub").status==Status::Failed);
    // touch on existing file & connection does not overwrite data/password; dir rejected.
    CHECK(sh("touch /mnt/sd/visible.txt").ok() && S::sim().files["visible.txt"]=="hello");
    CHECK(sh("touch /connections/alpha").ok());
    Profiles::Login a{};CHECK(Profiles::ssh.read(Profiles::accountByAlias("alpha"),a));
    CHECK(!strcmp(a.password,"test-only") && *a.finger);
    CHECK(sh("touch /mnt/sd/a").status==Status::Failed);
    CHECK(sh("touch /connections/g1").status==Status::Failed);
    // mv into existing directory on Connections & SD; rejects cross-backend and cycles.
    CHECK(sh("mv /connections/alpha /connections/g1").ok());
    CHECK(T::resolve(0,"g1/alpha")>0);
    CHECK(sh("mv /connections/g1 /connections/g1/g2").status==Status::Invalid);
    CHECK(sh("mv /mnt/sd/visible.txt /mnt/sd/a").ok() && S::sim().files["a/visible.txt"]=="hello");
    CHECK(sh("mv /mnt/sd/a/visible.txt /connections/moved").status==Status::Denied);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="v23.cp"){
    sdSetupHome();saveAccount("lab");
    setSensor(128,128);
    run("shell");
    // T03: Connections -> SD -> new Connections alias (public fields identical, secrets/trust NOT migrated).
    CHECK(sh("cp /connections/lab /mnt/sd/lab.conf").ok());
    const string expected="CT-CONNECTION 1\nhost=lab.local\nport=22\nuser=demo\nauth=password\n";
    CHECK(S::sim().files["lab.conf"]==expected);
    CHECK(S::sim().files["lab.conf"].find("test-only")==string::npos);
    CHECK(sh("cp /mnt/sd/lab.conf /connections/lab2").ok());
    Profiles::Login src{},imp{};
    CHECK(Profiles::ssh.read(Profiles::accountByAlias("lab"),src));
    CHECK(Profiles::ssh.read(Profiles::accountByAlias("lab2"),imp));
    CHECK(!strcmp(imp.host,"lab.local") && imp.port==22 && !strcmp(imp.user,"demo"));
    CHECK(!*imp.password && !*imp.finger && !strcmp(src.password,"test-only") && *src.finger);
    // T04: Same-domain connection cp still preserves secrets & trust.
    CHECK(sh("cp /connections/lab /connections/lab3").ok());
    Profiles::Login same{};
    CHECK(Profiles::ssh.read(Profiles::accountByAlias("lab3"),same));
    CHECK(!strcmp(same.password,"test-only") && !strcmp(same.finger,src.finger));
    // Virtual /dev and /proc -> SD cp, reverse denied.
    CHECK(sh("cp /dev/temperature /mnt/sd/temp.txt").ok() && S::sim().files["temp.txt"]=="42.5\n");
    CHECK(sh("cp /proc/meminfo /mnt/sd/mem.txt").ok() && S::sim().files["mem.txt"].find("PSRAM")!=string::npos);
    CHECK(sh("cp /mnt/sd/temp.txt /dev/temperature").status==Status::Denied);
    CHECK(sh("cp /mnt/sd/mem.txt /proc/meminfo").status==Status::Denied);
    // Directory destination uses basename, rejects existing leaf & nonexistent trailing-slash dir.
    CHECK(sh("mkdir /mnt/sd/out").ok());
    CHECK(sh("cp /connections/lab /mnt/sd/out").ok() && S::sim().files["out/lab"]==expected);
    CHECK(sh("cp /connections/lab /mnt/sd/out").status==Status::Failed); // no overwrite
    CHECK(sh("cp /connections/lab /mnt/sd/missing/").status==Status::Failed);
    CHECK(sh("mkdir /connections/grp").ok());
    CHECK(sh("cp /mnt/sd/lab.conf /connections/grp").ok());
    CHECK(T::resolve(0,"grp/lab.conf")>0);
    S::simPut("bad name.conf",expected.c_str());
    CHECK(sh("cp \"/mnt/sd/bad name.conf\" /connections/grp").status==Status::Invalid);
    // T06: Strict codec validation — bad version, unknown key, bad port, control char, oversized, draft allowed.
    int beforeCount=Profiles::ssh.count;
    for(const char *bad:{
      "CT-CONNECTION 2\nhost=a\nport=22\nuser=u\nauth=password\n",
      "CT-CONNECTION 1\nhost=a\nport=0\nuser=u\nauth=password\n",
      "CT-CONNECTION 1\nhost=a\nport=65536\nuser=u\nauth=password\n",
      "CT-CONNECTION 1\nhost=a\nport=22\nuser=u\nauth=sshkey\n",
      "CT-CONNECTION 1\nhost=a\nport=22\nuser=u\nauth=password\nextra=1\n",
      "CT-CONNECTION 1\nhost=a\nuser=u\nport=22\nauth=password\n",
      "CT-CONNECTION 1\nhost=a\x07\nport=22\nuser=u\nauth=password\n"
    }){
      S::simPut("invalid.conf",bad);
      CHECK(!sh("cp /mnt/sd/invalid.conf /connections/badimp").ok());
      CHECK(Profiles::ssh.count==beforeCount);
    }
    // Draft connection import succeeds as unconfigured draft.
    S::simPut("draft.conf","CT-CONNECTION 1\nhost=\nport=22\nuser=\nauth=key\n");
    CHECK(sh("cp /mnt/sd/draft.conf /connections/draftimp").ok());
    Profiles::Login dr{};CHECK(Profiles::ssh.read(Profiles::accountByAlias("draftimp"),dr));
    CHECK(!dr.configured() && dr.usesKey() && !*dr.finger);
    // Protected files rejected.
    S::simPut("cyberterm/.history","secret");
    CHECK(sh("cp /mnt/sd/cyberterm/.history /mnt/sd/leak.txt").status==Status::Denied);
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="v23.redir"){
    sdSetupHome();saveAccount("lab");
    setSensor(128,128);
    run("shell");
    // T05: cat > matches cp byte-for-byte; cat >> appends in order; no-space syntax works.
    CHECK(sh("cp /connections/lab /mnt/sd/via_cp.conf").ok());
    CHECK(sh("cat /connections/lab > /mnt/sd/via_cat.conf").ok());
    CHECK(S::sim().files["via_cp.conf"]==S::sim().files["via_cat.conf"]);
    CHECK(sh("cat /mnt/sd/via_cat.conf > /connections/lab_redir").ok());
    Profiles::Login lr{};CHECK(Profiles::ssh.read(Profiles::accountByAlias("lab_redir"),lr));
    CHECK(!strcmp(lr.host,"lab.local") && !*lr.password && !*lr.finger);
    CHECK(sh("cat /dev/humidity >> /mnt/sd/hum.txt").ok());
    CHECK(sh("cat /dev/humidity >> /mnt/sd/hum.txt").ok());
    CHECK(S::sim().files["hum.txt"]=="50.0\n50.0\n");
    CHECK(sh("uname -a > /mnt/sd/sys.txt").ok() && S::sim().files["sys.txt"].find("CyberTerm")!=string::npos);
    CHECK(sh("ls /connections > /mnt/sd/list.txt").ok() && S::sim().files["list.txt"].find("lab")!=string::npos);
    CHECK(sh("pwd>/mnt/sd/nospace.txt").ok() && S::sim().files["nospace.txt"]=="/home\n");
    // T07: Overwrite confirmation for SD & Connections (cancel preserves, confirm replaces, tamper rejected).
    CHECK(sh("uname > /mnt/sd/nospace.txt").status==Status::Confirm);
    CHECK(sh("pwd").status==Status::Busy);
    key(17,0,'n'); // cancel
    CHECK(sh("pwd").ok() && S::sim().files["nospace.txt"]=="/home\n");
    CHECK(sh("uname > /mnt/sd/nospace.txt").status==Status::Confirm);
    key(28,0,'y'); // confirm
    CHECK(sh("pwd").ok() && S::sim().files["nospace.txt"]=="CyberTerm\n");
    // Overwrite existing connection clears old password & fingerprint.
    S::simPut("newlab.conf","CT-CONNECTION 1\nhost=new.local\nport=2222\nuser=ops\nauth=key\n");
    CHECK(sh("cat /mnt/sd/newlab.conf > /connections/lab").status==Status::Confirm);
    key(28,0,'y');
    CHECK(sh("pwd").ok());
    Profiles::Login updated{};CHECK(Profiles::ssh.read(Profiles::accountByAlias("lab"),updated));
    CHECK(!strcmp(updated.host,"new.local") && updated.port==2222 && updated.usesKey() && !*updated.finger);
    // Tamper before confirm rejected.
    CHECK(sh("uname > /mnt/sd/nospace.txt").status==Status::Confirm);
    S::sim().files["nospace.txt"]="EXTERNAL";
    key(28,0,'y');
    CHECK(sh("pwd").ok() && S::sim().files["nospace.txt"]=="EXTERNAL");
    // T07/T09: Rejections (same target, >> on connections, unsupported operators, non-redirectable, failed cmd, >64 KiB, PC protocol).
    CHECK(sh("cat /mnt/sd/nospace.txt > /mnt/sd/nospace.txt").status==Status::Denied);
    CHECK(sh("cat /mnt/sd/NOSPACE.TXT > /mnt/sd/nospace.txt").status==Status::Denied);
    CHECK(sh("cat /mnt/sd/newlab.conf >> /connections/lab").status==Status::Denied);
    CHECK(sh("uname > /dev/temperature").status==Status::Denied);
    CHECK(sh("uname > /proc/version").status==Status::Denied);
    CHECK(sh("uname > /mnt/sd/cyberterm/.history").status==Status::Denied);
    for(auto bad:{"pwd >","pwd > a > b","pwd | cat","cat < /mnt/sd/nospace.txt",
                  "pwd ; uname","pwd && uname","pwd $HOME","cat /mnt/sd/*.txt","cat \"unclosed"}){
      CHECK(!sh(bad).ok());
    }
    for(auto nonRedir:{"history > /mnt/sd/x","help > /mnt/sd/x","clear > /mnt/sd/x","cd > /mnt/sd/x"}){
      CHECK(sh(nonRedir).status==Status::Denied && !S::sim().files.count("x"));
    }
    CHECK(!sh("cat /mnt/sd/missing > /mnt/sd/nofile").ok() && !S::sim().files.count("nofile"));
    S::sim().files["big65"]=string(65537,'Z');
    CHECK(!sh("cat /mnt/sd/big65 > /mnt/sd/nofile").ok() && !S::sim().files.count("nofile"));
    // Protocol mode rejects redirection.
    CHECK(setPcMode(true,PcOutput::Protocol));
    CHECK(sh("pwd > /mnt/sd/proto.txt").status==Status::Denied && !S::sim().files.count("proto.txt"));
    CHECK(setPcMode(false));
    CHECK(sh("exit").ok());
    return true;
  }

  if(name=="v23.text"){
    sdSetupHome();
    S::simPut("f1.txt","one\n\ntwo\n");
    S::simPut("f2.txt","three\n");
    run("shell");
    // T10: cat multi-file order (no extra separator) and cat -n continuous numbering across files.
    CHECK(sh("cat /mnt/sd/f1.txt /mnt/sd/f2.txt > /mnt/sd/joined.txt").ok());
    CHECK(S::sim().files["joined.txt"]=="one\n\ntwo\nthree\n");
    CHECK(sh("cat -n /mnt/sd/f1.txt /mnt/sd/f2.txt > /mnt/sd/num.txt").ok());
    CHECK(S::sim().files["num.txt"]=="     1  one\n     2  \n     3  two\n     4  three\n");
    // tree 256-node cap fails cleanly without committing redirect.
    for(int i=0;i<260;++i)S::simPut(("many/f"+std::to_string(i)).c_str(),"x");
    CHECK(sh("tree /mnt/sd/many > /mnt/sd/tree_fail.txt").status==Status::Failed);
    CHECK(!S::sim().files.count("tree_fail.txt"));
    CHECK(sh("exit").ok());
    // ~ migration rejection in :source, :view, :load.
    S::simPut("cyberterm/run.ct","sound off\n");
    CHECK(execCommand("source ~/run.ct").status==Status::Invalid);
    CHECK(execCommand("view ~/run.ct").status==Status::Invalid);
    CHECK(execCommand("load ~/test.ctbak").status==Status::Invalid);
    return true;
  }

  if(name=="v23.sessions"){
    sdSetupHome();onlineWifi();
    saveAccount("srv1","u1");saveAccount("srv2","u2");
    run("shell");
    // Create a draft account (should be excluded from ssh Tab completion).
    CHECK(sh("touch /connections/draftonly").ok());
    auto tab=[](const char *s){shellField.set(s);key(43,0,0);return string(shellField.text);};
    CHECK(tab("ssh dra")=="ssh dra"); // draft skipped
    CHECK(tab("ssh srv1")=="ssh srv1 "); // configured completed
    // Redirection target Tab completion.
    S::simMkdir("logs");
    CHECK(tab("pwd > /mnt/sd/lo")=="pwd > /mnt/sd/logs/");
    // History isolation & numbered listing (oldest-first, no Vi commands, no secrets).
    CHECK(sh("pwd").ok() && sh("uname").ok());
    CHECK(sh("history").ok());
    string hOut=shellScreenText();
    CHECK(hOut.find("1  ")!=string::npos && hOut.find("pwd")!=string::npos && hOut.find("uname")!=string::npos);
    CHECK(sh("exit").ok());
    // Vi history is isolated from Shell history.
    run("version");page=Home;
    auto viH=execCommand("history");
    CHECK(viH.ok() && viH.message && strstr(viH.message,"version") && !strstr(viH.message,"uname"));
    // Multi-session fg (lastFgSlot vs sole live vs ambiguous >1) + kill Tab completion + active SSH guards.
    int i1=openFakeSsh("srv1");
    int i2=openFakeSsh("srv2");
    // Background i2 -> lastFgSlot == i2.
    key(69,0,0);run("bg");CHECK(page==LocalShellPage);
    CHECK(sh("ps > /mnt/sd/ps.txt").ok());
    CHECK(S::sim().files["ps.txt"].find("srv1")!=string::npos && S::sim().files["ps.txt"].find("srv2")!=string::npos);
    CHECK(tab("fg 1")=="fg 1 " && tab("fg 5")=="fg 5" && tab("fg al")=="fg al");
    CHECK(tab("kill al")=="kill all ");
    CHECK(tab("kill 1")=="kill 1 ");
    // Active SSH blocks connection cp/redirect import.
    S::simPut("imp.conf","CT-CONNECTION 1\nhost=h\nport=22\nuser=u\nauth=password\n");
    CHECK(sh("cp /mnt/sd/imp.conf /connections/blocked").status==Status::Busy);
    CHECK(sh("cat /mnt/sd/imp.conf > /connections/blocked").status==Status::Busy);
    // Bare fg returns to lastFgSlot (i2).
    CHECK(sh("fg").ok() && page==Shell && fgSlot==i2);
    // Now go back to Shell via F12 -> shell, clear lastFgSlot/fgSlot ambiguity check by finishing i2:
    key(69,0,0);run("bg");CHECK(page==LocalShellPage);
    finishFakeSsh(i2);
    // Sole live session (i1) picked automatically by bare fg.
    CHECK(sh("fg").ok() && page==Shell && fgSlot==i1);
    finishFakeSsh(i1);
    // Bilingual man coverage for all 10 new Shell commands.
    for(auto locale:{"language en_US","language zh_CN"}){
      run(locale);run("shell");
      for(auto cmd:{"tree","less","head","tail","df","free","uptime","date","sha256sum","ip"}){
        CHECK(sh((string("man ")+cmd).c_str()).ok() && shellPager.active());
        key(20,0,'q');CHECK(!shellPager.active());
      }
      CHECK(sh("exit").ok());
    }
    CHECK(liveWorkspaces==0);
    return true;
  }

  if(name=="v23.edge"){
    auto hasTempFile=[](){
      for(const auto &kv:S::sim().files){
        if(kv.first.find(".ct.")!=string::npos)return true;
      }
      return false;
    };
    sdSetupHome();saveAccount("lab");
    run("shell");

    // 1. parseRangeInt overflow & super-long digits (unit + CLI).
    {
      int v=-1;
      CHECK(!CT::ShellV23::parseRangeInt("99999999999999999999999999999",1,1000,v));
      CHECK(!CT::ShellV23::parseRangeInt("2147483648",0,INT_MAX,v));
      CHECK(CT::ShellV23::parseRangeInt("2147483647",0,INT_MAX,v) && v==INT_MAX);
      CHECK(!CT::ShellV23::parseRangeInt("99999999999999999999999",0,INT_MAX,v));
      CHECK(!CT::ShellV23::parseRangeInt("-1",0,10,v));
      CHECK(!CT::ShellV23::parseRangeInt("12a",1,100,v));
      CHECK(!CT::ShellV23::parseRangeInt("",1,100,v));
      S::simPut("lines.txt","L1\nL2\n");
      CHECK(sh("head -n 999999999999999999999 /mnt/sd/lines.txt").status==Status::Invalid);
      CHECK(sh("tail -n 999999999999999999999 /mnt/sd/lines.txt").status==Status::Invalid);
      CHECK(sh("tree -L 999999999999999999999 /connections").status==Status::Invalid);
      CHECK(liveWorkspaces==0);
    }

    // 2. 64 KiB exact boundary & overflow (>64 KiB and cat -n expansion) preserve target file.
    {
      string exact64k(65536,'A');
      string over64k(65537,'B');
      S::sim().files["exact64k"]=exact64k;
      S::sim().files["over64k"]=over64k;
      S::simPut("keep.txt","ORIGINAL");
      CHECK(sh("cat /mnt/sd/exact64k > /mnt/sd/out64k").ok());
      CHECK(S::sim().files["out64k"]==exact64k);
      CHECK(liveWorkspaces==0 && !hasTempFile());
      CHECK(sh("cat /mnt/sd/over64k > /mnt/sd/keep.txt").status==Status::Denied);
      CHECK(S::sim().files["keep.txt"]=="ORIGINAL" && liveWorkspaces==0 && !hasTempFile() && sh("pwd").ok());
      // cat -n expands 10000 short lines (~20 KiB input -> ~100 KiB output > 64 KiB): must abort & preserve keep.txt!
      string manyLines;
      for(int i=0;i<10000;++i)manyLines+="x\n";
      S::sim().files["manylines"]=manyLines;
      CHECK(sh("cat -n /mnt/sd/manylines > /mnt/sd/keep.txt").status==Status::Denied);
      CHECK(S::sim().files["keep.txt"]=="ORIGINAL" && liveWorkspaces==0 && !hasTempFile() && sh("pwd").ok());
    }

    // 3. Append (>>) 1 MiB exact boundary, +1 overflow, and I/O / diskFull / card removal failure preservation.
    {
      string base(1048570,'M');
      S::sim().files["app_ok"]=base;
      S::sim().files["app_over"]=base;
      S::simPut("six","123456");
      S::simPut("seven","1234567");
      CHECK(sh("cat /mnt/sd/six >> /mnt/sd/app_ok").ok());
      CHECK(S::sim().files["app_ok"].size()==1048576);
      CHECK(S::sim().files["app_ok"].compare(0,1048570,base)==0);
      CHECK(S::sim().files["app_ok"].substr(1048570)=="123456");
      CHECK(liveWorkspaces==0 && !hasTempFile());
      CHECK(sh("cat /mnt/sd/seven >> /mnt/sd/app_over").status==Status::Denied);
      CHECK(S::sim().files["app_over"]==base && liveWorkspaces==0 && !hasTempFile());

      // Append failure paths must preserve original file completely and leak no temp files.
      S::simPut("app_safe","KEEP_ME\n");
      S::sim().diskFull=true;
      CHECK(!sh("cat /mnt/sd/six >> /mnt/sd/app_safe").ok());
      S::sim().diskFull=false;
      CHECK(S::sim().files["app_safe"]=="KEEP_ME\n" && !hasTempFile() && liveWorkspaces==0);

      S::sim().ioError=true;
      CHECK(!sh("cat /mnt/sd/six >> /mnt/sd/app_safe").ok());
      S::sim().ioError=false;
      CHECK(S::sim().files["app_safe"]=="KEEP_ME\n" && !hasTempFile() && liveWorkspaces==0);

      S::sim().failCommit=true;
      CHECK(!sh("cat /mnt/sd/six >> /mnt/sd/app_safe").ok());
      S::sim().failCommit=false;
      CHECK(S::sim().files["app_safe"]=="KEEP_ME\n" && !hasTempFile() && liveWorkspaces==0);

      S::sim().inserted=false;S::unmount();
      CHECK(!sh("pwd >> /mnt/sd/app_safe").ok());
      S::sim().inserted=true;
      CHECK(S::sim().files["app_safe"]=="KEEP_ME\n" && !hasTempFile() && liveWorkspaces==0);
    }

    // 4. Cross-buffer UTF-8 & CRLF boundaries (256-byte and 512-byte chunk boundaries).
    {
      // 254 'a' + 3-byte UTF-8 "中" (bytes 254..256) + 254 'b' + "\r\n" (bytes 511..512) + "end\n"
      string cross=string(254,'a')+"\xE4\xB8\xAD"+string(254,'b')+"\r\nend\n";
      string expectNorm=string(254,'a')+"\xE4\xB8\xAD"+string(254,'b')+"\nend\n";
      S::sim().files["cross.txt"]=cross;
      CHECK(sh("cat /mnt/sd/cross.txt > /mnt/sd/cross_out.txt").ok());
      CHECK(S::sim().files["cross_out.txt"]==expectNorm);
      CHECK(sh("cat -n /mnt/sd/cross.txt > /mnt/sd/cross_n.txt").ok());
      CHECK(S::sim().files["cross_n.txt"]=="     1  "+string(254,'a')+"\xE4\xB8\xAD"+string(254,'b')+"\n     2  end\n");
      CHECK(sh("head -n 1 /mnt/sd/cross.txt > /mnt/sd/cross_h.txt").ok());
      CHECK(S::sim().files["cross_h.txt"]==string(254,'a')+"\xE4\xB8\xAD"+string(254,'b')+"\n");
      CHECK(sh("tail -n 1 /mnt/sd/cross.txt > /mnt/sd/cross_t.txt").ok());
      CHECK(S::sim().files["cross_t.txt"]=="end\n");
      CHECK(sh("less /mnt/sd/cross.txt").ok() && shellPager.active());
      key(20,0,'q');CHECK(!shellPager.active() && liveWorkspaces==0);

      // Invalid UTF-8 straddling byte 255 rejected without touching redirect target.
      S::sim().files["badutf8.txt"]=string(255,'x')+"\xE4\xB8Z";
      CHECK(sh("cat /mnt/sd/badutf8.txt > /mnt/sd/badutf8_out.txt").status==Status::Invalid);
      CHECK(!S::sim().files.count("badutf8_out.txt") && liveWorkspaces==0);

      // Direct RedirectSink::writeRaw cross-chunk CRLF normalization test.
      auto *sink=new CT::Shell::RedirectSink{};
      CHECK(sink->writeRaw("abc\r",4));
      CHECK(sink->writeRaw("\ndef\r",5));
      CHECK(sink->writeRaw("X\r",2));
      CHECK(sink->flushPending());
      CHECK(string(sink->data,sink->used)=="abc\ndef\rX\r");
      delete sink;
    }

    // 5. ls >64 entries truncation under redirection: must NOT write SdTruncated into file.
    {
      S::simPut("ls_keep.txt","INTACT");
      for(int i=0;i<70;++i)S::simPut(("bigdir/f"+std::to_string(i)).c_str(),"x");
      CHECK(sh("ls /mnt/sd/bigdir > /mnt/sd/ls_keep.txt").status==Status::Failed);
      CHECK(S::sim().files["ls_keep.txt"]=="INTACT" && liveWorkspaces==0 && sh("pwd").ok());
    }

    // 6. Overwrite confirmation TOCTOU: card swap, card removal, PIN lock, standby, tree change.
    {
      S::simPut("ov.txt","V1");
      // Card swap during confirm.
      CHECK(sh("uname > /mnt/sd/ov.txt").status==Status::Confirm && liveWorkspaces==1);
      ++S::sim().serial;S::unmount();
      poll();
      CHECK(liveWorkspaces==0 && sh("pwd").ok() && S::sim().files["ov.txt"]=="V1");

      // Card removal during confirm.
      CHECK(sh("uname > /mnt/sd/ov.txt").status==Status::Confirm && liveWorkspaces==1);
      S::sim().inserted=false;S::unmount();
      poll();
      CHECK(liveWorkspaces==0);
      S::sim().inserted=true;
      CHECK(sh("pwd").ok() && S::sim().files["ov.txt"]=="V1");

      // PIN lock (triggered by PC attach when PIN is set) during confirm releases redirSink immediately.
      CHECK(Profiles::savePin("4821"));
      CHECK(sh("uname > /mnt/sd/ov.txt").status==Status::Confirm && liveWorkspaces==1);
      CHECK(setPcMode(true));
      CHECK(page==PinUnlock && liveWorkspaces==0);
      drainPc();
      for(char c:string("4821"))key(0,0,c);
      key(40,0,0);
      drainPc();
      CHECK(setPcMode(false));
      CHECK(page==LocalShellPage && sh("pwd").ok() && S::sim().files["ov.txt"]=="V1");

      // Idle standby during confirm releases redirSink immediately.
      CHECK(sh("uname > /mnt/sd/ov.txt").status==Status::Confirm && liveWorkspaces==1);
      fakeTime+=600000;
      poll();
      CHECK(page==StandbyPage && liveWorkspaces==0);
      key(0,0,' '); // wake -> PIN unlock because PIN is set
      if(page==PinUnlock){for(char c:string("4821"))key(0,0,c);key(40,0,0);}
      CHECK(page==LocalShellPage && sh("pwd").ok() && S::sim().files["ov.txt"]=="V1");
      CHECK(Profiles::clearPin());

      // Connection overwrite confirm cancelled when Tree revision mutates.
      S::simPut("newlab.conf","CT-CONNECTION 1\nhost=h2.local\nport=22\nuser=u2\nauth=password\n");
      CHECK(sh("cat /mnt/sd/newlab.conf > /connections/lab").status==Status::Confirm && liveWorkspaces==1);
      ++T::revision;
      poll();
      CHECK(liveWorkspaces==0 && sh("pwd").ok());
      Profiles::Login orig{};CHECK(Profiles::ssh.read(Profiles::accountByAlias("lab"),orig));
      CHECK(!strcmp(orig.host,"lab.local") && !strcmp(orig.password,"test-only"));
    }

    // 7. makeDirP diskFull rollback & writeNewSdFromMem failCommit temp cleanup.
    {
      S::sim().diskFull=true;
      CHECK(!sh("mkdir -p /mnt/sd/d1/d2/d3").ok());
      S::sim().diskFull=false;
      CHECK(!S::sim().dirs.count("d1/d2/d3"));

      S::sim().failCommit=true;
      CHECK(!sh("cp /connections/lab /mnt/sd/failnew.conf").ok());
      S::sim().failCommit=false;
      CHECK(!S::sim().files.count("failnew.conf") && !hasTempFile() && liveWorkspaces==0);
    }

    // 8. Connection import strict edge cases, NVS write failure rollback, and NVS full (16 accounts).
    {
      int before=Profiles::ssh.count;
      string longHost="CT-CONNECTION 1\nhost="+string(97,'a')+"\nport=22\nuser=u\nauth=password\n";
      string longUser="CT-CONNECTION 1\nhost=a\nport=22\nuser="+string(49,'u')+"\nauth=password\n";
      string over1k="CT-CONNECTION 1\nhost=a\nport=22\nuser=u\nauth=password\n"+string(1024,' ');
      for(const string &bad:{
        string("CT-CONNECTION 1\nhost=a\nport=022\nuser=u\nauth=password\n"),
        string("CT-CONNECTION 1\nhost=a\nhost=b\nport=22\nuser=u\nauth=password\n"),
        string("CT-CONNECTION 1\nhost=a\nport=22\nuser=u\nauth=password\nfoo=bar\n"),
        longHost,longUser,over1k
      }){
        S::sim().files["bad2.conf"]=bad;
        CHECK(!sh("cp /mnt/sd/bad2.conf /connections/badx").ok());
        CHECK(Profiles::ssh.count==before && T::resolve(0,"badx")==T::Missing);
      }
      // Valid CRLF and valid no-trailing-LF both import cleanly.
      S::simPut("crlf.conf","CT-CONNECTION 1\r\nhost=crlf.local\r\nport=2200\r\nuser=u1\r\nauth=password\r\n");
      CHECK(sh("cp /mnt/sd/crlf.conf /connections/imp_crlf").ok());
      S::simPut("nolf.conf","CT-CONNECTION 1\nhost=nolf.local\nport=2201\nuser=u2\nauth=key");
      CHECK(sh("cp /mnt/sd/nolf.conf /connections/imp_nolf").ok());

      // NVS write failure must leave zero partial records and zero orphan tree nodes.
      before=Profiles::ssh.count;
      Profiles::db.failWrite=true;
      CHECK(!sh("cp /mnt/sd/crlf.conf /connections/nvs_fail1").ok());
      CHECK(!sh("cat /mnt/sd/crlf.conf > /connections/nvs_fail2").ok());
      Profiles::db.failWrite=false;
      CHECK(Profiles::ssh.count==before);
      CHECK(T::resolve(0,"nvs_fail1")==T::Missing && T::resolve(0,"nvs_fail2")==T::Missing);
      CHECK(liveWorkspaces==0);

      // Fill up to 16 accounts and verify 17th import via cp and > both fail cleanly.
      for(int k=Profiles::ssh.count;k<16;++k){
        string nm="slot"+std::to_string(k);
        CHECK(sh(("cp /mnt/sd/crlf.conf /connections/"+nm).c_str()).ok());
      }
      CHECK(Profiles::ssh.count==16);
      CHECK(!sh("cp /mnt/sd/crlf.conf /connections/over_cp").ok());
      CHECK(!sh("cat /mnt/sd/crlf.conf > /connections/over_redir").ok());
      CHECK(Profiles::ssh.count==16);
      CHECK(T::resolve(0,"over_cp")==T::Missing && T::resolve(0,"over_redir")==T::Missing);
      CHECK(liveWorkspaces==0);
    }

    // 9. Low PSRAM OOM paths fail cleanly without workspace leaks or file corruption.
    {
      S::simPut("oom_keep.txt","SAFE");
      ESP.freePsram=0;
      CHECK(sh("cat /mnt/sd/oom_keep.txt").status==Status::Failed);
      CHECK(sh("tree /connections").status==Status::Failed);
      CHECK(sh("less /mnt/sd/oom_keep.txt").status==Status::Failed && !shellPager.active());
      CHECK(sh("pwd > /mnt/sd/oom_keep.txt").status==Status::Failed);
      ESP.freePsram=8000000;
      CHECK(S::sim().files["oom_keep.txt"]=="SAFE" && liveWorkspaces==0 && sh("pwd").ok());
    }

    CHECK(sh("exit").ok());
    CHECK(liveWorkspaces==0);
    return true;
  }

  if(name=="v23.pc"){
    sdSetupHome();onlineWifi();saveAccount("lab");
    WiFi.ip="10.0.1.5";WiFi.mask="255.255.255.0";WiFi.gw="10.0.1.1";
    S::simPut("pc_ov.txt","BEFORE");
    CHECK(setPcMode(true));
    SerialKeys sk;
    run("shell");drainPc();

    // Device screen & PC human terminal consistency for ip, free, cat.
    feedPc(sk,"ip\r");
    string pcIp=drainPc(),devIp=shellScreenText();
    CHECK(pcIp.find("wlan0: UP")!=string::npos && devIp.find("wlan0: UP")!=string::npos);
    CHECK(pcIp.find("inet 10.0.1.5 mask 255.255.255.0")!=string::npos && devIp.find("inet 10.0.1.5 mask 255.255.255.0")!=string::npos);
    CHECK(pcIp.find("gw 10.0.1.1")!=string::npos && devIp.find("gw 10.0.1.1")!=string::npos);

    feedPc(sk,"free\r");
    string pcFree=drainPc(),devFree=shellScreenText();
    CHECK(pcFree.find("RAM")!=string::npos && pcFree.find("PSRAM")!=string::npos);
    CHECK(devFree.find("RAM")!=string::npos && devFree.find("PSRAM")!=string::npos);

    feedPc(sk,"cat /connections/lab\r");
    string pcCat=drainPc(),devCat=shellScreenText();
    CHECK(pcCat.find("CT-CONNECTION 1")!=string::npos && pcCat.find("host=lab.local")!=string::npos);
    CHECK(pcCat.find("test-only")==string::npos && devCat.find("test-only")==string::npos);

    // Overwrite confirmation over PC human terminal: cancel preserves, confirm writes exact bytes.
    feedPc(sk,"uname > /mnt/sd/pc_ov.txt\r");
    string pcAsk=drainPc();
    CHECK(liveWorkspaces==1 && sh("pwd").status==Status::Busy && pcAsk.find(CT_TEXT(RedirectOverwriteSd))!=string::npos);
    feedPc(sk,"n");
    drainPc();
    CHECK(liveWorkspaces==0 && sh("pwd").ok() && S::sim().files["pc_ov.txt"]=="BEFORE");

    feedPc(sk,"uname > /mnt/sd/pc_ov.txt\r");
    drainPc();
    CHECK(liveWorkspaces==1 && sh("pwd").status==Status::Busy);
    feedPc(sk,"y");
    string pcDone=drainPc();
    CHECK(liveWorkspaces==0 && S::sim().files["pc_ov.txt"]=="CyberTerm\n");
    CHECK(pcDone.find("~> ")!=string::npos);

    // less pager over PC human terminal exits cleanly on q.
    feedPc(sk,"less /connections/lab\r");
    drainPc();
    CHECK(shellPager.active());
    feedPc(sk,"q");
    drainPc();
    CHECK(!shellPager.active() && page==LocalShellPage && liveWorkspaces==0);

    // Bilingual help consistency on PC (full stream) & device (visible viewport, no Vi-only leak).
    for(auto locale:{"language en_US","language zh_CN"}){
      feedPc(sk,"exit\r");drainPc();
      run(locale);run("shell");drainPc();
      feedPc(sk,"help\r");
      string pcH=drainPc(),devH=shellScreenText();
      for(auto cmd:{"tree","less","head","tail","df","free","uptime","date","sha256sum","ip"}){
        CHECK(pcH.find(cmd)!=string::npos);
      }
      CHECK(devH.find("clear")!=string::npos && devH.find("exit")!=string::npos &&
            devH.find("Shift+PgUp")!=string::npos && devH.find("ssh")!=string::npos && devH.find("ip")!=string::npos);
      CHECK(pcH.find(CT_TEXT(HelpCatSessions))!=string::npos && pcH.find(CT_TEXT(ClearExitCtrlCShiftPgup))!=string::npos);
      CHECK(pcH.find(":accounts")==string::npos && devH.find(":accounts")==string::npos);
    }

    feedPc(sk,"exit\r");drainPc();
    CHECK(setPcMode(false));
    WiFi.ip="127.0.0.1";WiFi.mask="255.255.255.0";WiFi.gw="127.0.0.1";
    CHECK(liveWorkspaces==0);
    return true;
  }

  return false;
}
