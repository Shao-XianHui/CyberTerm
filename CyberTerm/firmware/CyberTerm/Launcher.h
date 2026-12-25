#pragma once
#include "Terminal.h"
class U8G2;
namespace Launcher {
void begin(VTermAllocatorFunctions *allocator);
const char *wifiStatus();
const char *clockText();
bool statusChanged();
void keyboardLost();
bool key(uint8_t usage,uint8_t mods,char printable);
bool pcMode();
bool setPcMode(bool enable);
const char *inputStatus();
void poll();
void frameSent();
bool inputActive();
bool needsDraw();
void draw(U8G2 *g);
enum View { Local, Usb, Ssh };
View view();
Terminal &shell();
}
