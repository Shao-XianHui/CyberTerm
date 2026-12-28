#pragma once

// Orthogonal to FeaturesConfig.h. Never infer a board from the absence of a flag.
#if defined(CT_RLCD_MONO) == defined(CT_RLCD_42C)
#error "Select exactly one CyberTerm target: CT_RLCD_MONO=1 or CT_RLCD_42C=1"
#elif defined(CT_RLCD_MONO)
#if CT_RLCD_MONO != 1
#error "Invalid Mono selection"
#endif
#define CT_BOARD_NAME "Mono"
#define CT_CONTROLLER "ST7305"
#else
#if CT_RLCD_42C != 1
#error "Invalid 4.2C selection"
#endif
#define CT_BOARD_NAME "4.2C"
#define CT_CONTROLLER "ST7306"
#endif

namespace CT::Board {
inline constexpr int sck=11, mosi=12, dc=5, cs=40, rst=41, key=18;
inline constexpr int sda=13, scl=14, wireHz=400000;
// Home is the only place where a PC keyboard can attach automatically.
#if CT_RLCD_42C
inline constexpr bool firstRunTutor=false;
#else
inline constexpr bool firstRunTutor=true;
#endif
}
