#pragma once
#include <stdint.h>
#include <stddef.h>

// The UI is the sole caller. A short-lived worker owns all libssh objects.
namespace Remote {
enum Phase { Idle, Connecting, CheckKey, SigningIn, Online, Finished };
Phase phase();
unsigned stackSpare();
unsigned ptyMs();
struct Sample {uint32_t begin,end,rx;};
void markKey();
bool sample(Sample &out);
bool start(const char *host,unsigned port,const char *user);
const char *fingerprint();
void authenticate(const char *password);
void authenticateKey(const char *pem);
bool generateKey(char *pem,size_t pemLen,char *pub,size_t pubLen,char *fingerOut,size_t fingerLen);
void cancel();
void setKeepaliveMs(uint32_t ms);
size_t receive(void *data,size_t len);
size_t writable();
size_t send(const void *data,size_t len);
const char *finish(); // release buffers after Finished, return a static status
}
