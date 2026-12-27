#pragma once
#include "Terminal.h"
class U8G2;
namespace Launcher {
void begin(VTermAllocatorFunctions *allocator);
void attachLocalTerminal(Terminal *localTerm);
const char *wifiStatus();
const char *clockText();
const char *batteryText();
bool batteryLow();
bool statusChanged();
void keyboardLost();
bool key(uint8_t usage,uint8_t mods,char printable);
bool pcMode();
bool canAutoSwitchInput();
enum class PcOutput : uint8_t { Human, Protocol };
bool setPcMode(bool enable,PcOutput output=PcOutput::Human);
size_t readPcFeedback(char *buf,size_t avail);
bool inStandby();
void wakeKey();
const char *inputStatus();
const char *sshBarLabel();
bool scrollBarText(char *buf,size_t len);
void poll();
void frameSent();
bool inputActive();
bool needsDraw();
void draw(U8G2 *g);
enum View { Local, Usb, Ssh, LocalShell };
View view();
Terminal &shell();
}
