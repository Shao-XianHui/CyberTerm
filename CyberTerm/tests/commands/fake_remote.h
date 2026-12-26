#pragma once
// Controlled by one process per test. The real libssh backend runs in SshTest.
const char *keyboardStatus(){return "ready";}
const char *keyboardName(){return "fixture";}
uint32_t keyboardReportAt(){return micros();}
bool keyboardReady(){return true;}
bool keyboardReconnect(){return true;}
bool keyboardForget(){return true;}
void keyboardShareRadio(bool){}
unsigned keyboardIntervalUs(){return 7500;}
namespace Remote {
Phase current=Idle;
int starts=0,cancels=0,finishes=0;
Phase phase(){return current;}
unsigned stackSpare(){return 0;}
unsigned ptyMs(){return 0;}
void markKey(){}
bool sample(Sample&){return false;}
bool start(const char*,unsigned,const char*){++starts;current=Connecting;return true;}
const char *fingerprint(){return "SHA256:0123456789012345678901234567890123456789012";}
void authenticate(const char*){current=SigningIn;}
void authenticateKey(const char*){current=SigningIn;}
bool generateKey(char*,size_t,char*,size_t,char*,size_t){return false;}
void cancel(){++cancels;}
void setKeepaliveMs(uint32_t){}
size_t receive(void*,size_t){return 0;}
size_t writable(){return 256;}
size_t send(const void*,size_t n){return n;}
const char *finish(){assert(current==Finished);++finishes;current=Idle;return "Disconnected";}
}
