// Compile the firmware's UI with a simulated keyboard, Wi-Fi radio and display.
#include "src/vterm/vterm.h"
static unsigned cellReads;
#define vterm_screen_get_cell(...) (++cellReads, vterm_screen_get_cell(__VA_ARGS__))
#include "LauncherState.h"
#undef vterm_screen_get_cell
#include "SerialKeys.h"
#include "io_test.h"
#include "src/services/Scp.h"
const char *keyboardStatus(){return "BT ready";}
const char *keyboardName(){return "Generic BLE KB";}
uint32_t keyboardReportAt(){return micros();}
static bool shared;
static unsigned btForgot;
bool keyboardReady(){return fakeBleReady;}
bool keyboardReconnect(){return true;}
bool keyboardForget(){++btForgot;return true;}
void keyboardShareRadio(bool share){shared=share;}
unsigned keyboardIntervalUs(){return shared?22500:7500;}
using namespace Launcher;
static Terminal usb;
static U8G2 screen;
static void pcType(const char *s){
  static SerialKeys parser;
  assert(pcMode());
  while(*s)parser.feed(*s++,millis(),Launcher::key);
}

static void tap(uint8_t k,uint8_t m=0){
  uint8_t data[8]={m,0,k};
  usb.report(0,data,8,key);
  data[2]=0;
  usb.report(0,data,8,key);
}
static void typeText(const char *s){while(*s)key(0,0,*s++);}
static void waitFor(Page target){
  for(int i=0;i<1000;i++){
    poll();
    if(page==target)return;
    if(page==Notice)break;
    Sleep(10);
  }
  fprintf(stderr,"Page %d, expected %d, %s\n",page,target,message);
  exit(9);
}
static void loginForm(){
  tap(40); // dismiss notice
  assert(page==Accounts);tap(12); // edit saved account
  assert(page==Address);
  tap(40);tap(40);tap(40);tap(40);
}
static void submit(const char *password="loopback-only"){
  typeText(password);
  draw(&screen);
  assert(screen.text.find(password)==std::string::npos);
  tap(40);
  for(char c:secret.text)assert(!c);
}
int main(int argc,char **argv){
  assert(argc==3);
  usb.begin();
  for(int size:{2048,256,0}){
    failBufferSize=size;
    failTask=size==0;
    assert(Remote::start("127.0.0.1",22,"fixture")<0);
    assert(Remote::phase(0)==Remote::Idle && !liveBuffers);
  }
  failTask=false;
  testConsoleRouting();
  testRefresh();
  ESP.freePsram=1024;
  Launcher::online();
  assert(!Launcher::remote && Launcher::page==Closing);
  ESP.freePsram=8000000;
  Profiles::db.bytes.erase("tut1");
  Launcher::page=Splash;splashShown=false;
  Launcher::begin(nullptr);
  draw(&screen);assert(screen.text.find(string("CyberTerm")+Launcher::version)!=string::npos);
  tap(30);poll();assert(page==Splash);
  since-=3000;poll();
#if CT_RLCD_42C
  assert(page==Home && !Profiles::tutorSeen());
  execCommand("tutor");
#endif
  assert(page==TutorPage);
  draw(&screen);assert(screen.text.find("VI QUICK START")!=string::npos);
  tap(20);assert(page==Home && Profiles::tutorSeen()); // q skips to Home and marks tut1
  draw(&screen);
  assert(screen.text.find("Local TTY")!=string::npos && screen.text.find("Remote SSH")!=string::npos);
  assert(setPcMode(true));
  pcType("1");assert(page==Home && !usb.pending());
  pcType("\x1b[24~2");assert(page==Wireless);
  pcType("\r");waitFor(Networks);pcType("\r");assert(page==WifiPass);
  pcType("temp\x15" "a1!\x1b[D\x7f");
  assert(!strcmp(secret.text,"a!") && !usb.pending());
  assert(setPcMode(false) && !*secret.text && page==Home);
  puts("PASS PC mode interlock, F12 menu, Wi-Fi editing and password cleanup");
#if CT_FEATURE_SSHD
  tap(69);tap(34);assert(page==Info);tap(77);draw(&screen);
#else
  tap(69);tap(33);assert(page==Info);tap(77);draw(&screen);
#endif
  assert(screen.text.find("PSRAM")!=string::npos && screen.text.find("Generic BLE KB")!=string::npos);
  tap(41);tap(32);assert(page==Bluetooth);tap(40);assert(page==Reconnect);
  tap(28);assert(page==Bluetooth);tap(13);tap(40);assert(page==ForgetBt);
  tap(28);assert(page==Bluetooth && btForgot==1);
  tap(41);tap(31);assert(page==Wireless);
  tap(40);waitFor(Networks);tap(40);assert(page==WifiPass);
  typeText("discard");keyboardLost();
  assert(page==Wireless && !secret.text[0]);
  tap(40);waitFor(Networks);tap(40);
  typeText("example-test");draw(&screen);
  assert(screen.text.find("example-test")==std::string::npos);
  tap(40);waitFor(Network);assert(!secret.text[0]);
  assert(Profiles::wifi.count==1 && Net::saved);
  Profiles::Wifi w{};
  strlcpy(w.name,"offline",sizeof w.name);strlcpy(w.password,"example-test",sizeof w.password);
  assert(Profiles::wifi.put(-1,w));
  Profiles::begin();assert(Profiles::wifi.count==2 && Profiles::network("offline")==0);
  tap(40);Net::off();Net::idle();
  poll();assert(Net::state==Net::Joining);
  poll();poll();assert(Net::online() && !strcmp(Net::ssid,"loopback") && page==Home);
  Profiles::begin();assert(Profiles::network("loopback")==0);
  WiFi.on=false;poll();poll();poll();poll();assert(Net::online());
  tap(69);tap(31);tap(13);tap(40);assert(page==SavedWifi);
  tap(81);
  tap(7);tap(7);tap(17);assert(Profiles::wifi.count==2);
  tap(7);tap(7);tap(28);assert(Profiles::wifi.count==1 && Net::online());
  tap(41);tap(41);tap(41);assert(page==Home);
  puts("PASS splash, home, system info, Wi-Fi fallback, reconnect and deletion");
  assert(setPcMode(true));pcType("2o");assert(page==Address);pcType("\r127.0.0.1\r");
  port.set(argv[1]);tap(40);typeText("demo");tap(40);
  waitFor(Verify);
  assert(!strcmp(Remote::fingerprint(0),argv[2]));
  tap(40);assert(page==Verify);
  tap(28);assert(page==Password);
  submit();waitFor(Shell);
  assert(!WiFi.sleep && shared);
  pcType("t");poll();
  // No speculative echo, and a second key may be sent before the first echo.
  assert((shell().cell(0,0)&Terminal::Glyph)!='t');
  Sleep(12);
  pcType("op\r\n");
  for(int i=0;i<500;i++){
    poll();assert(page==Shell);
    if((shell().cell(0,1)&Terminal::Glyph)=='K')break;
    Sleep(10);
  }
  assert((shell().cell(0,0)&Terminal::Glyph)=='O');
  assert((shell().cell(0,1)&Terminal::Glyph)=='K');
  assert(!usb.pending());
  frameSent();
  assert(Profiles::ssh.count==1 && !saveFailed);
  for(const auto &kv:Profiles::db.bytes){
    assert(kv.second.find("loopback-only")==string::npos && kv.second.find("example-test")==string::npos);
  }
#if CT_FEATURE_SSHD
  pcType("\x1b[24~");assert(page==Settings);pcType("6");assert(page==MoreSettings);pcType("6");assert(page==Leave);draw(&screen);
#else
  pcType("\x1b[24~");assert(page==Settings);pcType("5");assert(page==MoreSettings);pcType("6");assert(page==Leave);draw(&screen);
#endif
  assert(screen.text.find("largest 32")!=string::npos);
  assert(screen.text.find("stack minimum")!=std::string::npos);
  assert(screen.text.find("Key to RX")!=std::string::npos);
  assert(screen.text.find("SSH write")!=std::string::npos);
  assert(screen.text.find("22.50 ms")!=std::string::npos);
  assert(waitMs>=70 && waitMs<=replyMs && dispatchMs<=replyMs);
  printf("PASS delayed echo: dispatch %u, write %u, wait %u, UI %u ms\n",
         dispatchMs,writeMs,waitMs,deliverMs);
  tap(13);tap(40);assert(!shared && !measured);
  tap(40);assert(shared);
  tap(14);tap(40);assert(WiFi.sleep);
  tap(40);assert(!WiFi.sleep);
  tap(41);tap(41);assert(page==Shell);
  // Exercise the keyboard parser and real SSH transport, not direct sendKey().
  pcType(":home\rcd -\r\x01\x05");
  for(int i=0;i<500;i++){
    poll();assert(page==Shell && !usb.pending());
    if((shell().cell(0,0)&Terminal::Glyph)=='R')break;
    Sleep(10);
  }
  assert((shell().cell(0,0)&Terminal::Glyph)=='R');
  puts("PASS raw SSH :home, cd -, Ctrl+A/E");
  pcType("\x1b[24~:q\ry");waitFor(Notice);
  assert(WiFi.sleep && !shared);

  // Same endpoint and user as a saved password login. Reuse only the host pin.
  auto beforeDirect=Profiles::db.bytes;
  tap(40);assert(page==Accounts);
  pcType(":ssh -p ");pcType(argv[1]);pcType(" demo@127.0.0.1\r");
  waitFor(Password);assert(!canSave);
  submit("temporary-only");waitFor(Shell);
  assert(!saveFailed && Profiles::db.bytes==beforeDirect);
  pcType("\x1b[24~:q\ry");waitFor(Notice);
  assert(!Remote::anyActive() && !*Remote::fingerprint(0) && Profiles::db.bytes==beforeDirect);
  puts("PASS temporary SSH -p, pinned host, interactive password and unchanged NVS");

  loginForm();waitFor(Password);submit("wrong-test-only");waitFor(Notice);
  assert(strstr(message,"authentication failed"));
  Profiles::Login record{};
  assert(Profiles::ssh.read(0,record) && !strcmp(record.password,"loopback-only"));
  loginForm();waitFor(Password);
  assert(setPcMode(false));
  typeText("discard");keyboardLost();waitFor(Notice);
  for(char c:secret.text)assert(!c);
  Profiles::begin();
  tap(40);assert(page==Accounts);
  tap(12);assert(page==Address);draw(&screen);tap(41);
  assert(screen.text.find("loopback-only")==string::npos && screen.text.find("127.0.0.1")!=string::npos);
  // Exercise the public Vi entry with the saved account, through real libssh.
  key(0,0,':');typeText("alias 1 local-fixture");tap(40);
  assert(Profiles::accountByAlias("local-fixture")==0);
  key(0,0,':');typeText("ssh local-fixture");tap(40);
  waitFor(Shell);
  keyboardLost();waitFor(Notice);
  assert(!remote && !Remote::anyActive() && !liveBuffers);
  tap(40);tap(40);waitFor(Notice);
  assert(strstr(message,"Host key changed"));
  assert(!usb.pending());
  tap(40);tap(7);tap(7);tap(17);assert(Profiles::ssh.count==1);
  tap(7);tap(7);tap(28);Profiles::begin();assert(!Profiles::ssh.count);
  // Ed25519 device key generation, QR encoding, encrypted NVS storage, and SSH public-key login.
  assert(page==Accounts);
  typeText(":key");tap(40);assert(page==KeyInfo && !keyLoaded);
  tap(10);tap(10,2);assert(!keyLoaded);tap(40);assert(keyLoaded && keyQr && keyQr->size>=37);
  draw(&screen);assert(screen.text.find("Ed25519 key")!=string::npos);
  for(const auto &kv:Profiles::db.bytes){
    assert(kv.second.find("OPENSSH PRIVATE KEY")==string::npos);
  }
  tap(41);assert(page==Accounts);
  beforeDirect=Profiles::db.bytes;
  typeText(":connect -k demo@127.0.0.1:");typeText(argv[1]);tap(40);
  waitFor(Verify);assert(!strcmp(Remote::fingerprint(0),argv[2]));
  tap(28);waitFor(Shell);
  assert(!saveFailed && !Profiles::ssh.count);
  tap(69);typeText(":q");tap(40);tap(28);waitFor(Notice);
  assert(!Remote::anyActive() && Profiles::db.bytes==beforeDirect);
  tap(40);assert(page==Accounts);
  puts("PASS temporary SSH Ed25519, explicit host verification and unchanged NVS");
  // Create a key-authenticated account and connect ("keyauth").
  tap(18);assert(page==Address);
  host.set("127.0.0.1");port.set(argv[1]);user.set("demo");
  focus=4;tap(79);assert(useKeyAuth);
  tap(40);waitFor(Verify);
  tap(28);waitFor(Shell); // Y trusts host key and immediately authenticates with Ed25519 key
  shell().sendKey(0,0,'t');shell().sendKey(0,0,'o');shell().sendKey(0,0,'p');shell().sendKey(40,0,'\r');
  for(int i=0;i<500;i++){
    poll();assert(page==Shell);
    if((shell().cell(0,1)&Terminal::Glyph)=='K')break;
    Sleep(10);
  }
  assert((shell().cell(0,0)&Terminal::Glyph)=='O' && (shell().cell(0,1)&Terminal::Glyph)=='K');
  tap(69);assert(page==Settings);
  draw(&screen);assert(screen.text.find(":key Deploy")!=string::npos);
  typeText(":key");tap(40);assert(page==SessionConfirm && !keyCmdLen);
  tap(28);assert(page==Shell && keyCmdLen>0 && strstr(keyCmd,"authorized_keys"));
  keyCmdOff=keyCmdLen=0; // don't send extra bytes into the strict loopback server fixture
  tap(69);typeText(":q");tap(40);tap(28);waitFor(Notice);
  tap(40);assert(page==Accounts && Profiles::ssh.count==1);
  tap(12);assert(page==Address);draw(&screen);tap(41);
  assert(useKeyAuth && screen.text.find("loopback-only")==string::npos);
  // Reconnect saved key account when server rejects public key ("keydenied").
  tap(15);waitFor(Notice);
  assert(strstr(message,"key authentication failed"));
  tap(40);assert(page==Accounts);
  tap(7);tap(7);tap(28);Profiles::begin();assert(!Profiles::ssh.count);
  typeText(":key");tap(40);tap(7);tap(7);tap(28);assert(!keyLoaded && !Profiles::hasKey()); // delete key
  tap(41);assert(page==Accounts);
  puts("PASS Ed25519 device key, QR code, encrypted NVS, key login and key rejection");
  for(int i=0;i<16;i++){
    snprintf(record.user,sizeof record.user,"account-%d",i);
    snprintf(record.alias,sizeof record.alias,"srv-%d",i);
    assert(Profiles::ssh.put(-1,record));
  }
  assert(!Profiles::ssh.put(-1,record));Profiles::begin();
  assert(Profiles::ssh.count==16);
  assert(Profiles::account(record.host,record.port,"account-0")==15);
  assert(Profiles::account(record.host,record.port,"account-15")==0);
  assert(Profiles::accountByAlias("srv-0")==15 && Profiles::accountByAlias("SRV-0")==-1);
  assert(Profiles::accountByAlias("srv-15")==0);
  assert(Profiles::account(record.host,record.port+1,"account-15")==-1);
  assert(Profiles::ssh.read(3,record));
  Profiles::db.failWrite=true;
  assert(!Profiles::ssh.put(3,record));
  Profiles::db.failWrite=false;
  assert(Profiles::account(record.host,record.port,"account-12")==3);
  Profiles::db.recordReads=0;
  assert(Profiles::ssh.put(3,record));
  printf("Record reads for one of sixteen SSH updates: %u\n",Profiles::db.recordReads);
  assert(Profiles::db.recordReads==1);
  Profiles::db.failRemove=true;
  assert(!Profiles::ssh.erase(0) && Profiles::ssh.count==16);
  Profiles::db.failRemove=false;
  assert(Profiles::account(record.host,record.port,"account-12")==0);
  Profiles::begin();
  assert(Profiles::account(record.host,record.port,"account-12")==0);
  assert(Profiles::ssh.erase(0));Profiles::begin();
  assert(Profiles::ssh.count==15 && Profiles::account(record.host,record.port,"account-12")==-1);
  assert(Profiles::account(record.host,record.port,"account-15")==0);
  puts("PASS 16-slot SSH capacity, host aliases, account isolation, recent order and failed update");
  tap(41);tap(30);assert(view()==Usb);tap(4);assert(usb.pending()==1);
  tap(69);tap(33);tap(41);tap(41);assert(view()==Usb && usb.pending()==1);
  for(int i=0;i<5;i++){
    snprintf(w.name,sizeof w.name,"fixture%d",i);
    assert(Profiles::wifi.put(-1,w));
  }
  assert(!Profiles::wifi.put(-1,w) && Profiles::wifi.count==6);
  assert(Profiles::wifi.erase(3));
  strlcpy(w.name,"replacement",sizeof w.name);
  Profiles::db.recordReads=0;
  assert(Profiles::wifi.put(-1,w) && Profiles::db.recordReads==1);
  assert(Profiles::wifi.count==6 && Profiles::network("replacement")==0);
  Profiles::begin();
  assert(Profiles::wifi.count==6 && Profiles::network("replacement")==0);
  assert(Profiles::network("loopback")==5);
  Net::off();poll();assert(!Net::online() && !Net::enabled);
  Profiles::db.bytes["w10"][15]^=1;Profiles::begin();
  assert(Profiles::damaged && Profiles::wifi.count==5 && Profiles::network("loopback")==-1);
  puts("PASS encrypted storage, saved sign-in, host pinning, deletion and invalid data");
  // NTP top clock: "--:--" before sync, UTC+8 HH:mm, midnight rollover, idle no-op, offline ticking.
  Clock::simReset();
  Clock::poll(false);
  assert(!strcmp(Clock::text(),"--:--") && !Clock::consumeChanged());
  Clock::poll(true);Clock::poll(true);
  assert(Clock::startCalls==1 && !strcmp(Clock::text(),"--:--"));
  // 2026-12-25 15:59:30 UTC == 2026-12-25 23:59:30 UTC+8
  Clock::simSync(1798214370);
  Clock::poll(true);
  assert(!strcmp(Clock::text(),"23:59") && Clock::consumeChanged());
  Clock::poll(true);
  assert(!Clock::consumeChanged()); // same minute must not trigger redraw
  Clock::simAdvanceSeconds(40); // cross midnight while offline
  Clock::poll(false);
  assert(!strcmp(Clock::text(),"00:00") && Clock::consumeChanged());
  Launcher::page=Launcher::Home;draw(&screen);
  assert(screen.text.find("00:00")!=string::npos);
  puts("PASS NTP top clock: unsynced placeholder, UTC+8 rollover, idle stability and offline ticking");
  // Optional operation tones: muted by default without init, persist in NVS, silent in TTY/password, error on write failure.
  Sound::simReset();
  Profiles::db.bytes.erase("snd1");
  Profiles::begin();
  Launcher::begin(nullptr);
  assert(!Sound::isEnabled() && !Sound::inited);
  Launcher::page=Launcher::Home;
  tap(69);assert(page==Settings);
#if CT_FEATURE_SSHD
  tap(35);assert(page==MoreSettings);
#else
  tap(34);assert(page==MoreSettings);
#endif
  draw(&screen);assert(screen.text.find("1   Sound: Off")!=string::npos);
  tap(30); // '1' -> enable sound, plays Confirm audition and saves to NVS
  assert(Sound::isEnabled() && Sound::inited && Sound::lastTone==Sound::Confirm && Sound::playCount==1);
  draw(&screen);assert(screen.text.find("1   Sound: On")!=string::npos);
  // Reboot preserves Sound: On.
  Sound::simReset();
  Launcher::begin(nullptr);
  assert(Sound::isEnabled());
  // Menu move & back tones; TTY typing and password typing must stay silent.
  Launcher::page=Launcher::Settings;
  unsigned beforeMove=Sound::playCount;
  tap(81);assert(Sound::lastTone==Sound::Move && Sound::playCount==beforeMove+1);
  unsigned beforePassword=Sound::playCount;
  Launcher::page=Launcher::Password;
  typeText("secret123");
  assert(Sound::playCount==beforePassword);
  secret.clear();
  Launcher::page=Launcher::Cable;
  unsigned beforeTty=Sound::playCount;
  tap(4);
  assert(Sound::playCount==beforeTty);
  // A failed write retains the running setting. Successful mute clears pending tones.
  Launcher::page=Launcher::MoreSettings;
  Profiles::db.failWrite=true;
  tap(30);
  Profiles::db.failWrite=false;
  assert(Sound::isEnabled() && strstr(hint,"not saved"));
  tap(30);
  assert(!Sound::isEnabled() && Sound::stopCount>=1 && Sound::pendingTone==Sound::None);
  // Hardware init failure degrades gracefully to silent operation.
  Sound::simReset();Sound::failed=true;
  Sound::setEnabled(true);Sound::play(Sound::Confirm);
  assert(Sound::isEnabled() && Sound::playCount==0);
  Sound::simReset();
  puts("PASS operation sound: default muted, NVS persistence, UI feedback, TTY/password silence and fault handling");
  // V1.2 Vi Normal mode, Command-line mode (:), :help, Scrollback in TTY, and Battery ADC.
  Launcher::page=Launcher::Home;selected=0;
  tap(13);assert(selected==1); // j -> down
  tap(14);assert(selected==0); // k -> up
  tap(10,2);assert(selected==15); // G -> last shortcut
  tap(10);assert(selected==15);tap(10);assert(selected==0); // gg
  key(0,0,'?');assert(page==Home);typeText(":help");tap(40);assert(page==Help);draw(&screen);
  assert(screen.text.find("NORMAL MODE")!=string::npos && screen.text.find("Edit Device Name")!=string::npos);
  tap(13);assert(helpScroll==1); // j scrolls help
  draw(&screen);assert(screen.text.find("COMMAND MODE")!=string::npos);
  tap(20);assert(page==Home); // q closes help
  // Command mode: :help, :add, :sound, :info, unknown command, history Up/Down.
  key(0,0,':');assert(cmdMode);
  typeText("add -k alice@10.0.0.5:2222");tap(40);
  assert(!cmdMode && page==Address && !strcmp(user.text,"alice") &&
         !strcmp(host.text,"10.0.0.5") && !strcmp(port.text,"2222") && useKeyAuth);
  tap(41);assert(page==Accounts);
  tap(20);assert(page==Home); // q -> back to Home
  key(0,0,':');typeText("bogus");tap(40);
  assert(strstr(hint,"Unknown command"));
  key(0,0,':');tap(82);assert(!strcmp(cmdField.text,"bogus")); // V2.7 UX-02: unknown command recallable in session RAM
  tap(41);assert(!cmdMode);
  key(0,0,':');typeText("info");tap(40);assert(page==Info);
  tap(11);assert(page==Settings); // h -> back
  tap(20);assert(page==Home); // q -> back
  key(0,0,':');tap(82);assert(!strcmp(cmdField.text,"info")); // Up recalls accepted history
  tap(41);assert(!cmdMode);
  // TTY Scrollback via F12 -> [ and Shift+PgUp.
  attachLocalTerminal(&term);
  Launcher::page=Launcher::Cable;
  for(int i=1;i<=30;i++){
    std::string ln="tty-row-"+std::to_string(i)+"\r\n";
    term.receive(ln.data(),ln.size());
  }
  tap(75,2);assert(term.inScrollMode() && term.scrollOffset()==9); // Shift+PgUp
  tap(13);assert(term.scrollOffset()==8); // j
  tap(14);assert(term.scrollOffset()==9); // k
  key(0,0,'/');typeText("tty-row-5");tap(40);
  assert(term.searchCount()==1);
  char sbar[68];assert(scrollBarText(sbar,sizeof sbar) && strstr(sbar,"SCROLL"));
  tap(20);assert(!term.inScrollMode()); // q exits scrollback
  // Battery ADC simulation: USB-only hidden, 3920mV -> 82%, 3120mV -> 10% low alert.
  Battery::simReset();
  Battery::simSetMv(1200);
  assert(!Battery::available() && !*Battery::text());
  Battery::simSetMv(3920);
  assert(Battery::available() && Battery::percent()==82 && !Battery::isLow() && !strcmp(Battery::text(),"82%"));
  Launcher::page=Launcher::Info;tap(77);draw(&screen);
  assert(screen.text.find("3.92V 82%")!=string::npos);
  Sound::simReset();Sound::setEnabled(true);
  Battery::simSetMv(3120);
  assert(Battery::isLow() && Battery::percent()==10);
  poll();
  assert(Sound::lastTone==Sound::Error);
  Battery::simReset();Sound::simReset();
  puts("PASS V1.2 Vi Normal/Command mode, :add/:help, TTY scrollback search and Battery ADC");

  // --- V1.3 Verification Suite ---
  // 1. Lossless V1.2 (s10..s14) -> V1.3 (s20..s2f) NVS migration + :alias + / filter.
  assert(Profiles::factoryReset());
  {
    Profiles::LoginV1 legacy{};
    legacy.order=7;
    strlcpy(legacy.host,"legacy.local",sizeof legacy.host);
    strlcpy(legacy.user,"ops",sizeof legacy.user);
    strlcpy(legacy.finger,"SHA256:0123456789012345678901234567890123456789012",sizeof legacy.finger);
    strlcpy(legacy.password,"oldpass",sizeof legacy.password);
    legacy.port=2200;
    Profiles::Sealed<Profiles::LoginV1> oldBlob{};
    assert(oldBlob.crypt("s10",legacy,true));
    assert(Profiles::db.putBytes("s10",&oldBlob,sizeof oldBlob)==sizeof oldBlob);
  }
  Profiles::begin();
  assert(!Profiles::db.isKey("s10") && Profiles::ssh.count==1);
  {
    Profiles::Login mig{};
    assert(Profiles::ssh.read(0,mig) && !strcmp(mig.host,"legacy.local") &&
           !strcmp(mig.user,"ops") && mig.port==2200 && !mig.alias[0]);
  }
  Launcher::page=Launcher::Home;
  key(0,0,':');typeText("alias 1 prod-box");tap(40);
  assert(Profiles::accountByAlias("prod-box")==0 && Profiles::accountByAlias("PROD-BOX")==-1);
  key(0,0,':');typeText("add -k -a lab-x5 dev@10.1.2.3:2222");tap(40);
  assert(page==Address && !strcmp(alias.text,"lab-x5") && !strcmp(user.text,"dev") && useKeyAuth);
  tap(41);assert(page==Accounts);
  key(0,0,'/');typeText("prod");tap(40);
  assert(row==0 && Profiles::ssh.count==1);
  draw(&screen);assert(screen.text.find("prod-box")!=string::npos);
  tap(20);assert(page==Home);
  puts("PASS V1.3 lossless s1x->s2x migration, :alias, :add -a and / account search");

  // 2. Standby / Desk Clock mode, Blank Standby & idle auto-sleep.
  Clock::simSync(1798214370);Clock::poll(true);
  Launcher::page=Launcher::Home;
  key(0,0,':');typeText("clock");tap(40);
  assert(page==StandbyPage && inStandby());
  draw(&screen);assert(screen.text.find("Any key to wake")!=string::npos);
  wakeKey();assert(page==Home && !inStandby());
  // Idle timeout triggers standby automatically.
  idleMin=3;lastActivity=millis()-181000u;
  poll();assert(page==StandbyPage);
  stbStyle=1;draw(&screen);assert(screen.text.find("Standby")!=string::npos);
  stbStyle=0;tap(40);assert(page==Home); // any key wakes
  puts("PASS V1.3 Desk Clock, Blank Standby, :clock and idle auto-standby");

  // 3. Optional PIN lock, wrong-PIN backoff, standby->PIN unlock, and Shift+F factory reset.
  Launcher::page=Launcher::Home;
  key(0,0,':');typeText("lock");tap(40);
  assert(page==Home && strstr(hint,"Set a PIN first"));
  key(0,0,':');typeText("pin");tap(40);assert(page==PinSetup);
  typeText("2580");tap(40); // enter new PIN
  typeText("2580");tap(40); // confirm PIN
  assert(Profiles::hasPin() && page==Notice);
  tap(40);assert(page==Settings);
  tap(20);assert(page==Home);
  // Standby -> wake must enter PinUnlock; PC keyboard toggle must stay locked and unlock via pcType!
  key(0,0,':');typeText("clock");tap(40);assert(page==StandbyPage);
  draw(&screen);assert(screen.text.find("LOCKED")!=string::npos);
  tap(40);assert(page==PinUnlock);
  assert(setPcMode(true) && page==PinUnlock);
  assert(setPcMode(false) && page==PinUnlock);
  // 3 wrong attempts trigger backoff
  typeText("1111");tap(40);assert(page==PinUnlock && pinFails==1);
  typeText("2222");tap(40);assert(page==PinUnlock && pinFails==2);
  typeText("3333");tap(40);assert(page==PinUnlock && pinFails==3 && pinLockUntil>0);
  pinLockUntil=0; // expire backoff for test
  typeText("2580");tap(40);assert(page==Home && pinFails==0);
  // Manual :lock + Shift+F factory reset wipes PIN and accounts.
  key(0,0,':');typeText("lock");tap(40);assert(page==PinUnlock);
  key(0,0,'F');assert(page==PinResetConfirm);
  tap(28);assert(page==Notice && !Profiles::hasPin() && Profiles::ssh.count==0);
  tap(40);assert(page==Home);
  puts("PASS V1.3 PIN lock setup, backoff, standby-to-PIN wake and Shift+F factory reset");

  // 4. Interactive Vi Mode Tutor (:vimtutor) full 6-trial playthrough.
  key(0,0,':');typeText("vimtutor");tap(40);assert(page==TutorPage && Tutor::stage==0);
  draw(&screen);assert(screen.text.find("VI QUICK START")!=string::npos);
  tap(40);assert(Tutor::stage==1); // Start Mission -> Trial 1 (Navigate)
  tap(13);tap(13);assert(Tutor::t1HitMid); // j, j -> core-03
  key(10,0,'G');assert(Tutor::t1HitBot && Tutor::t1Row==4); // G via PC keyboard (m=0, c='G') -> bottom!
  key(10,0,'g');assert(Tutor::t1Row==4);key(10,0,'g');assert(Tutor::t1HitTop && Tutor::t1Row==0);
  tap(40);assert(Tutor::stage==2); // Trial 2 (Breach & Retreat)
  tap(15);assert(Tutor::t2Opened); // l -> open practice folder
  tap(11);assert(Tutor::t2Done); // h -> retreat
  tap(12);assert(Tutor::editing);tap(41);
  tap(18);assert(Tutor::editing && Tutor::adding);tap(41);
  tap(7);tap(7);assert(Tutor::confirming);tap(41);
  tap(7);tap(7);tap(28);assert(Tutor::removed);
  tap(40);assert(Tutor::stage==3); // Trial 3 (Command Deck)
  key(0,0,':');typeText("intro");tap(40);assert(Tutor::t3Unlocked);
  tap(40);assert(Tutor::stage==4); // Trial 4 (Surgical Edit)
  tap(26,1);assert(Tutor::t4UsedCtrlW); // Ctrl+W snips CORRUPT
  tap(40);assert(Tutor::t4Done);
  tap(40);assert(Tutor::stage==5); // Trial 5 (Time Travel)
  key(0,0,'/');typeText("ALERT");tap(40);assert(Tutor::t5Found);
  int firstMatch=Tutor::t5MatchRow;tap(17);assert(Tutor::t5MatchRow!=firstMatch);
  tap(17,2);assert(Tutor::t5MatchRow==firstMatch);
  tap(10,2);assert(Tutor::t5Done); // G -> live bottom
  tap(40);assert(Tutor::stage==6); // Stage 6 (Graduation)
  draw(&screen);assert(screen.text.find("QUICK REFERENCE")!=string::npos);
  assert(screen.text.find("dd Delete")!=string::npos && screen.text.find("F12")!=string::npos);
  tap(13);assert(Tutor::exitRow==1);tap(14);assert(Tutor::exitRow==0);
  tap(40);assert(page==Home && Profiles::tutorSeen());
  puts("PASS Vi tutor: navigation, practice login, command, editing, search and quick reference");

  // 5. V1.9.4 SSH connection failure diagnostics (non-SSH banner -> HandshakeFailed) + real SFTP loopback!
  {
    int rid = Remote::start("127.0.0.1", unsigned(atoi(argv[1])), "demo");
    assert(rid >= 0);
    for (int i = 0; i < 400 && Remote::phase(rid) != Remote::Finished; ++i) Sleep(10);
    assert(Remote::phase(rid) == Remote::Finished);
    const char *diagMsg = Remote::finish(rid);
    assert(diagMsg && strstr(diagMsg, "handshake") != nullptr);
    puts("PASS V1.9.4 SSH handshake failure diagnostic");
  }
  {
    Profiles::Login acc{};
    strlcpy(acc.host, "127.0.0.1", sizeof acc.host);
    strlcpy(acc.user, "demo", sizeof acc.user);
    strlcpy(acc.alias, "loop", sizeof acc.alias);
    strlcpy(acc.password, "loopback-only", sizeof acc.password);
    strlcpy(acc.finger, argv[2], sizeof acc.finger);
    acc.port = unsigned(atoi(argv[1]));
    assert(Profiles::ssh.put(-1, acc));
    WiFi.on=true;Net::set(Net::Online);
    auto until=[](auto ready){
      for(int i=0;i<800 && !ready();++i){poll();Sleep(10);}
      assert(ready());
    };
    auto startLoop=[&](int mark){
      assert(execCommand("ssh loop").status==CT::Status::Pending);
      waitFor(Shell);
      until([&]{return shell().inAltScreen() && (shell().cell(0,0)&Terminal::Glyph)==unsigned('0'+mark);});
    };
    assert(execCommand("shell").ok());typeText("pwd");tap(80);
    tap(69);assert(execCommand("home").ok());
    for(int i=1;i<=4;i++){
      startLoop(i);
      if(i<4)tap(69);
    }
    for(int i=1;i<=4;i++){
      tap(69);
      char command[]="b 1";command[2]='0'+i;
      assert(execCommand(command).ok() && page==Shell && fgSlot==i-1);
      assert(shell().inAltScreen() && (shell().cell(0,0)&Terminal::Glyph)==unsigned('0'+i));
      key(0,0,'0'+i);
      if(i<4)until([&]{return (shell().cell(0,1)&Terminal::Glyph)=='!';});
    }
    tap(69);assert(execCommand("b 6").ok());
    assert(!strcmp(shellField.text,"pwd") && shellField.pos==2);
    assert(execShellLine("kill all").status==CT::Status::Confirm);
    until([]{return sshSlots[3].sess.isIdle();});
    assert(page==LocalShellPage && sshSlots[0].sess.isLive());
    for(int i=0;i<3;i++)assert(sshSlots[i].sess.isLive());
    tap(69);startLoop(5);key(0,0,'5');
    until([&]{return (shell().cell(0,1)&Terminal::Glyph)=='!';});
    tap(69);assert(execCommand("b 6").ok());tap(6,1);
    assert(execShellLine("kill 1").status==CT::Status::Confirm);tap(41);
    assert(sshSlots[0].sess.isLive() && page==LocalShellPage);
    assert(execShellLine("kill all").status==CT::Status::Confirm);tap(28);
    until([]{for(auto &s:sshSlots)if(!s.sess.isIdle() || s.term)return false;return true;});
    puts("PASS M3 four SSH alternate screens, DSR, isolated keys, cancellation and reuse");
    CT::Storage::simReset();
    CT::Storage::sim().inserted = true;
    std::string big(9000, 'A');
    CT::Storage::simPut("cyberterm/big.bin", big.c_str());
    CT::Storage::simPut("empty.bin", "");

    // Real SFTP upload (9000 B multi-chunk)
    CT::Scp::Spec spec{};
    for(auto path:{"~/literal","./literal"}){
      auto cmd=std::string("~/big.bin loop:")+path;
      assert(CT::Scp::parseArgs(cmd.c_str(), "/home", spec).ok() && !strcmp(spec.remotePath,path));
    }
    assert(CT::Scp::parseArgs("~/big.bin loop:/up_big.bin", "/home", spec).ok());
    assert(CT::Scp::start(spec, false, true, 0, 200000, 65536).status == CT::Status::Pending);
    CT::Scp::Summary sum{};
    for (int i = 0; i < 500 && !CT::Scp::finish(sum); ++i) Sleep(10);
    assert(sum.outcome == CT::Scp::Outcome::Ok && sum.bytes == 9000);

    // Real SFTP upload (empty file)
    assert(CT::Scp::parseArgs("empty.bin loop:/up_empty.bin", "/mnt/sd", spec).ok());
    assert(CT::Scp::start(spec, false, true, 0, 200000, 65536).status == CT::Status::Pending);
    for (int i = 0; i < 500 && !CT::Scp::finish(sum); ++i) Sleep(10);
    assert(sum.outcome == CT::Scp::Outcome::Ok && sum.bytes == 0);

    // Real SFTP download (9000 B back to SD and verify exact match!)
    assert(CT::Scp::parseArgs("loop:/up_big.bin down_big.bin", "/mnt/sd", spec).ok());
    assert(CT::Scp::start(spec, false, true, 0, 200000, 65536).status == CT::Status::Pending);
    for (int i = 0; i < 500 && !CT::Scp::finish(sum); ++i) Sleep(10);
    assert(sum.outcome == CT::Scp::Outcome::Ok && sum.bytes == 9000);
    assert(CT::Storage::sim().files["down_big.bin"] == big);

    // V2.7 UX-04: Real SFTP download to current directory '.' -> /mnt/sd/up_big.bin
    assert(CT::Scp::parseArgs("loop:/up_big.bin .", "/mnt/sd", spec).ok());
    assert(CT::Scp::start(spec, false, true, 0, 200000, 65536).status == CT::Status::Pending);
    for (int i = 0; i < 500 && !CT::Scp::finish(sum); ++i) Sleep(10);
    assert(sum.outcome == CT::Scp::Outcome::Ok && sum.bytes == 9000);
    assert(CT::Storage::sim().files["up_big.bin"] == big);
    namespace X=CT::Scp;
    auto &files=CT::Storage::sim().files;
    auto transfer=[&](std::string args,bool confirmed=false){
      assert(X::parseArgs(args.c_str(), "/mnt/sd", spec).ok());
      auto r=X::start(spec,confirmed,true,0,200000,65536);
      if(r.status==CT::Status::Denied)return X::Outcome::Denied;
      assert(r.status==CT::Status::Pending);
      for(int i=0;i<3000;i++){
        if(X::finish(sum))return sum.outcome;
        Sleep(10);
      }
      assert(false);return X::Outcome::Timeout;
    };
    for(unsigned n:{0u,1u,1048575u,1048576u,1048577u}){
      std::string path="boundary"+std::to_string(n);
      files["source"]=std::string(n,'B');
      bool over=n>X::Limit;
      assert(transfer("source loop:/"+path)==(over?X::Outcome::Denied:X::Outcome::Ok));
      assert(transfer("loop:/"+path+" "+path)==(over?X::Outcome::Failed:X::Outcome::Ok));
      if(over)assert(!files.count(path));
      else assert(files.at(path)==files["source"]);
    }
    for(auto fault:{"short","zero","badlen","badclose","unknownbig","growth"}){
      assert(transfer(std::string("loop:/")+fault+" reject")==X::Outcome::Failed);
      assert(!files.count("reject"));
    }
    assert(transfer("loop:/unknown unknown")==X::Outcome::Ok && files.at("unknown")=="sample");
    assert(transfer("~/big.bin loop:/changed")==X::Outcome::NeedOverwrite);
    assert(transfer("~/big.bin loop:/changed",true)==X::Outcome::Failed);
    for(auto &f:files)assert(f.first.find(".ctscp.")==std::string::npos);
    puts("PASS V1.9.5 real SFTP boundaries, unknown size, DATA, EOF, CLOSE and stale target");
  }

  puts("PASS Wi-Fi UI, masking, xterm, keyboard loss, retry, changed host key and USB isolation");
}
