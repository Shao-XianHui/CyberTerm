#pragma once
#include <stdint.h>
using KeySink = void (*)(unsigned source, const uint8_t *data, unsigned length);
void startKeyboard();
bool pollKeyboard(KeySink sink);
const char *keyboardStatus();
bool keyboardReady();
uint32_t keyboardReportAt();
void keyboardShareRadio(bool share);
unsigned keyboardIntervalUs();
bool keyboardReconnect();
