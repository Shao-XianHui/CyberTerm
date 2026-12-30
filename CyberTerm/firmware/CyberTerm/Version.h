#pragma once
#include "src/config/Board.h"

#define CT_SOFTWARE_VERSION "V2.7-dev"
#define CT_VERSION CT_SOFTWARE_VERSION "-" CT_BOARD_NAME
static_assert(sizeof(CT_VERSION)<=16,"Version must fit the backup header");
