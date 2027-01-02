#pragma once
#include <stddef.h>
#include <stdint.h>

namespace CT::Identity {
bool init();
uint64_t nodeId();
const char *name();
bool setName(const char *value);
bool formatHardwareId(char *out,size_t size);
bool formatNodeId(char *out,size_t size);
bool formatShortId(char *out,size_t size);
bool formatNetworkHostname(char *out,size_t size);
}
