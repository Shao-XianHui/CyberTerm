#include "ST7305_U8g2.h"
#include "Keyboard.h"
#include "src/vterm/vterm.h"
void startConsole();
void pollConsole();
void setup(){startConsole();}
void loop(){pollConsole();}
