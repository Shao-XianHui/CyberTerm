#pragma once
#include "src/config/Board.h"
#include "src/vterm/vterm.h"

// Remote content only. Keep the same packed word for live cells and history.
namespace CT::TerminalColor {
inline constexpr uint32_t RedFg=1UL<<26, RedBg=1UL<<27;
#if CT_RLCD_42C
inline bool red(const VTermColor &c){
  if(VTERM_COLOR_IS_DEFAULT_FG(&c) || VTERM_COLOR_IS_DEFAULT_BG(&c))return false;
  if(VTERM_COLOR_IS_INDEXED(&c)){
    unsigned index=c.indexed.idx;
    return index==1 || index==9 || (index>=52 && index<=196 && (index-16)%36==0);
  }
  return c.rgb.red>=128 && c.rgb.red>2*c.rgb.green && c.rgb.red>2*c.rgb.blue;
}
inline uint32_t attributes(const VTermScreenCell &c){
  return (red(c.fg)?RedFg:0) | (red(c.bg)?RedBg:0);
}
#else
inline constexpr uint32_t attributes(const VTermScreenCell &){return 0;}
#endif
}
