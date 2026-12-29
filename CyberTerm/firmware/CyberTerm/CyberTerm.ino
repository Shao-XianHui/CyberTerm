#include <SPI.h>
#include <U8g2lib.h>
#include "Keyboard.h"
#include "src/vterm/vterm.h"
#ifdef ARDUINO_ARCH_ESP32
SET_LOOP_TASK_STACK_SIZE(16 * 1024);
#endif
void startConsole();
void pollConsole();
void setup(){startConsole();}
void loop(){pollConsole();}
