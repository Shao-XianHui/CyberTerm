// Compile the firmware's UI with a simulated keyboard, Wi-Fi radio and display.
#include "src/vterm/vterm.h"
static unsigned cellReads;
#define vterm_screen_get_cell(...) (++cellReads, vterm_screen_get_cell(__VA_ARGS__))
#include "Launcher.cpp"
#undef vterm_screen_get_cell
#include "SerialKeys.h"
#include "io_test.h"
const char *keyboardStatus(){return "BT ready";}
const char *keyboardName(){return "Generic BLE KB";}
uint32_t keyboardReportAt(){return micros();}
static bool shared;
static unsigned btForgot;
bool keyboardReady(){return true;}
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
  assert(page==Accounts);tap(8); // edit saved account
  assert(page==Address);
  tap(40);tap(40);tap(40);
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
  for(int size:{4096,256,0}){
    failBufferSize=size;
    failTask=size==0;
    assert(!Remote::start("127.0.0.1",22,"fixture"));
    assert(Remote::phase()==Remote::Idle && !liveBuffers);
  }
  failTask=false;
  testConsoleRouting();
  testRefresh();
  ESP.freePsram=1024;
  Launcher::online();
  assert(!Launcher::remote && Launcher::page==Closing);
  ESP.freePsram=8000000;
  Launcher::page=Splash;splashShown=false;
  Launcher::begin(nullptr);
  draw(&screen);assert(screen.text.find("CyberTermV1.2")!=string::npos);
  tap(30);poll();assert(page==Splash);
  since-=3000;poll();assert(page==Home);
  draw(&screen);
  assert(screen.text.find("Local TTY")!=string::npos && screen.text.find("Remote SSH")!=string::npos);
  assert(setPcMode(true));
  pcType("1");assert(page==Home && !usb.pending());
  pcType("\x1b[24~\x1b[B\r\n");assert(page==Wireless);
  pcType("s");waitFor(Networks);pcType("\r");assert(page==WifiPass);
  pcType("temp\x15" "a1!\x1b[D\x7f");
  assert(!strcmp(secret.text,"a!") && !usb.pending());
  assert(setPcMode(false) && !*secret.text && page==Home);
  puts("PASS PC mode interlock, F12 menu, Wi-Fi editing and password cleanup");
  tap(69);tap(33);assert(page==Info);draw(&screen);
  assert(screen.text.find("PSRAM")!=string::npos && screen.text.find("Generic BLE KB")!=string::npos);
  tap(41);tap(32);assert(page==Bluetooth);tap(21);assert(page==Reconnect);
  tap(28);assert(page==Bluetooth);tap(9);assert(page==ForgetBt);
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
  tap(69);tap(31);tap(16);assert(page==SavedWifi);
  tap(81);
  tap(76);tap(17);assert(Profiles::wifi.count==2);
  tap(76);tap(28);assert(Profiles::wifi.count==1 && Net::online());
  tap(41);tap(41);tap(41);assert(page==Home);
  puts("PASS splash, home, system info, Wi-Fi fallback, reconnect and deletion");
  assert(setPcMode(true));pcType("2\r");assert(page==Address);pcType("127.0.0.1\r");
  port.set(argv[1]);tap(40);typeText("demo");tap(40);
  waitFor(Verify);
  assert(!strcmp(Remote::fingerprint(),argv[2]));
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
  pcType("\x1b[24~");assert(page==Settings);pcType("1");assert(page==Leave);draw(&screen);
  assert(screen.text.find("largest 32")!=string::npos);
  assert(screen.text.find("stack minimum")!=std::string::npos);
  assert(screen.text.find("Key to RX")!=std::string::npos);
  assert(screen.text.find("SSH write")!=std::string::npos);
  assert(screen.text.find("22.50 ms")!=std::string::npos);
  assert(waitMs>=70 && waitMs<=replyMs && dispatchMs<=replyMs);
  printf("PASS delayed echo: dispatch %u, write %u, wait %u, UI %u ms\n",
         dispatchMs,writeMs,waitMs,deliverMs);
  tap(5);assert(!shared && !measured);
  tap(5);assert(shared);
  tap(15);assert(WiFi.sleep);
  tap(15);assert(!WiFi.sleep);
  tap(41);tap(41);assert(page==Shell);
  pcType("\x1b[24~d");waitFor(Notice);
  assert(WiFi.sleep && !shared);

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
  tap(12);assert(page==Details);draw(&screen);
  assert(screen.text.find("loopback-only")==string::npos && screen.text.find("127.0.0.1")!=string::npos);
  tap(40);waitFor(Shell);
  keyboardLost();waitFor(Notice);
  assert(!remote && Remote::phase()==Remote::Idle && !liveBuffers);
  tap(40);tap(40);waitFor(Notice);
  assert(strstr(message,"Host key changed"));
  assert(!usb.pending());
  tap(40);tap(76);tap(17);assert(Profiles::ssh.count==1);
  tap(76);tap(28);Profiles::begin();assert(!Profiles::ssh.count);
  // Ed25519 device key generation, QR encoding, encrypted NVS storage, and SSH public-key login.
  assert(page==Accounts);
  tap(14,2);assert(page==KeyInfo && !keyLoaded); // Shift+K -> SSH KEY
  tap(10);assert(keyLoaded && keyQr && keyQr->size>=37); // G -> generate Ed25519 key
  draw(&screen);assert(screen.text.find("Ed25519 key")!=string::npos);
  for(const auto &kv:Profiles::db.bytes){
    assert(kv.second.find("OPENSSH PRIVATE KEY")==string::npos);
  }
  tap(41);assert(page==Accounts);
  // Create a key-authenticated account and connect ("keyauth").
  tap(17);assert(page==Address);
  host.set("127.0.0.1");port.set(argv[1]);user.set("demo");
  focus=3;tap(79);assert(useKeyAuth);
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
  draw(&screen);assert(screen.text.find("Install device SSH key")!=string::npos);
  tap(14,2);assert(page==Shell && keyCmdLen>0 && strstr(keyCmd,"authorized_keys")); // F12 -> Shift+K
  keyCmdOff=keyCmdLen=0; // don't send extra bytes into the strict loopback server fixture
  tap(69);tap(7);waitFor(Notice); // F12 -> D disconnect
  tap(40);assert(page==Accounts && Profiles::ssh.count==1);
  tap(12);assert(page==Details);draw(&screen);
  assert(screen.text.find("Auth SSH Key")!=string::npos);
  // Reconnect saved key account when server rejects public key ("keydenied").
  tap(40);waitFor(Notice);
  assert(strstr(message,"key authentication failed"));
  tap(40);assert(page==Accounts);
  tap(76);tap(28);Profiles::begin();assert(!Profiles::ssh.count);
  tap(14,2);tap(76);tap(28);assert(!keyLoaded && !Profiles::hasKey()); // delete key
  tap(41);assert(page==Accounts);
  puts("PASS Ed25519 device key, QR code, encrypted NVS, key login and key rejection");
  for(int i=0;i<5;i++){
    snprintf(record.user,sizeof record.user,"account-%d",i);
    assert(Profiles::ssh.put(-1,record));
  }
  assert(!Profiles::ssh.put(-1,record));Profiles::begin();
  assert(Profiles::account(record.host,record.port,"account-0")==4);
  assert(Profiles::account(record.host,record.port,"account-4")==0);
  assert(Profiles::account(record.host,record.port+1,"account-4")==-1);
  assert(Profiles::ssh.read(3,record));
  Profiles::db.failWrite=true;
  assert(!Profiles::ssh.put(3,record));
  Profiles::db.failWrite=false;
  assert(Profiles::account(record.host,record.port,"account-1")==3);
  Profiles::db.recordReads=0;
  assert(Profiles::ssh.put(3,record));
  printf("Record reads for one of five SSH updates: %u\n",Profiles::db.recordReads);
  assert(Profiles::db.recordReads==1);
  Profiles::db.failRemove=true;
  assert(!Profiles::ssh.erase(0) && Profiles::ssh.count==5);
  Profiles::db.failRemove=false;
  assert(Profiles::account(record.host,record.port,"account-1")==0);
  Profiles::begin();
  assert(Profiles::account(record.host,record.port,"account-1")==0);
  assert(Profiles::ssh.erase(0));Profiles::begin();
  assert(Profiles::ssh.count==4 && Profiles::account(record.host,record.port,"account-1")==-1);
  assert(Profiles::account(record.host,record.port,"account-4")==0);
  puts("PASS SSH capacity, account isolation, recent order and failed password update");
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
  draw(&screen);assert(screen.text.find("5   Sound: Off")!=string::npos);
  tap(34); // '5' -> enable sound, plays Confirm audition and saves to NVS
  assert(Sound::isEnabled() && Sound::inited && Sound::lastTone==Sound::Confirm && Sound::playCount==1);
  draw(&screen);assert(screen.text.find("5   Sound: On")!=string::npos);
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
  // Muting immediately stops and clears pending tone; NVS write failure still applies with hint.
  Launcher::page=Launcher::Settings;
  Profiles::db.failWrite=true;
  tap(34);
  Profiles::db.failWrite=false;
  assert(!Sound::isEnabled() && Sound::stopCount>=1 && Sound::pendingTone==Sound::None);
  assert(strstr(hint,"not saved"));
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
  tap(10,2);assert(selected==1); // G -> bottom
  tap(10);assert(selected==0); // g -> top
  key(0,0,'?');assert(page==Help);draw(&screen);
  assert(screen.text.find("NORMAL MODE")!=string::npos && screen.text.find("COMMAND MODE")!=string::npos);
  tap(13);assert(helpScroll==1); // j scrolls help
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
  key(0,0,':');tap(82);assert(!strcmp(cmdField.text,"bogus")); // Up recalls history
  tap(41);assert(!cmdMode);
  key(0,0,':');typeText("info");tap(40);assert(page==Info);
  tap(11);assert(page==Settings); // h -> back
  tap(20);assert(page==Home); // q -> back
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
  Launcher::page=Launcher::Info;draw(&screen);
  assert(screen.text.find("3.92V 82%")!=string::npos);
  Sound::simReset();Sound::setEnabled(true);
  Battery::simSetMv(3120);
  assert(Battery::isLow() && Battery::percent()==10);
  poll();
  assert(Sound::lastTone==Sound::Error);
  Battery::simReset();Sound::simReset();
  puts("PASS V1.2 Vi Normal/Command mode, :add/:help, TTY scrollback search and Battery ADC");
  puts("PASS Wi-Fi UI, masking, xterm, keyboard loss, retry, changed host key and USB isolation");
}
