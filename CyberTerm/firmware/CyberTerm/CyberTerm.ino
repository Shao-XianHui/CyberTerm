#include <SPI.h>
#include <U8g2lib.h>
#include "Keyboard.h"
#include "src/vterm/vterm.h"
void startConsole();
void pollConsole();
void setup(){startConsole();}
void loop(){pollConsole();}
