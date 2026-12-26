#pragma once
#include <stdint.h>
#include <stddef.h>

// Multi-session SSH transport. Fixed-capacity slots with a short-lived handshake
// worker per connect and a single shared select()-based I/O pump for all online
// sessions, keeping internal SRAM task stack usage bounded on ESP32-S3.
namespace Remote {
static constexpr int MaxSessions = 4;
enum Phase { Idle, Connecting, CheckKey, SigningIn, Online, Finished };

Phase phase(int id);
bool anyActive();
unsigned stackSpare();
unsigned ptyMs(int id);
struct Sample {uint32_t begin,end,rx;};
void markKey(int id);
bool sample(int id,Sample &out);
int start(const char *host,unsigned port,const char *user);
const char *fingerprint(int id);
void authenticate(int id,const char *password);
void authenticateKey(int id,const char *pem);
bool generateKey(char *pem,size_t pemLen,char *pub,size_t pubLen,char *fingerOut,size_t fingerLen);
void cancel(int id);
void setKeepaliveMs(uint32_t ms);
size_t receive(int id,void *data,size_t len);
size_t writable(int id);
size_t send(int id,const void *data,size_t len);
const char *finish(int id); // release buffers after Finished, return a static status
}
