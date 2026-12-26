#pragma once
#include <U8g2lib.h>
#include <cstdio>
#include <cstring>
#include <cctype>
#include "Fields.h"
#include "Sound.h"

// Interactive Vi Mode onboarding mission (:tutor / :vimtutor).
// Runs in a 100% isolated in-memory sandbox; never touches Wi-Fi, SSH, or NVS.
namespace Tutor {
enum Result { Stay, ExitHome, ExitWifi };

inline int stage=0; // 0=Briefing, 1..5=Interactive Trials, 6=Graduation
// Trial 1: Navigate (j/k -> core-03, G -> bottom, g -> top)
inline int t1Row=0;
inline bool t1HitMid=false,t1HitBot=false,t1HitTop=false;
// Trial 2: Breach & Retreat (l/Enter -> inspect, h/q -> back)
inline bool t2Opened=false,t2Done=false;
// Trial 3: Command Deck (:open or :next)
inline bool t3CmdOpen=false,t3Unlocked=false;
inline Field t3Field;
// Trial 4: Surgical Edit (mars-base CORRUPT -> mars-base)
inline Field t4Field;
inline bool t4UsedCtrlW=false,t4Done=false;
// Trial 5: Time Travel (scroll & /ALERT search + G snap bottom)
static constexpr int t5Lines=28;
static constexpr int t5Vis=6;
inline int t5Top=t5Lines-t5Vis;
inline bool t5Searching=false,t5Found=false,t5Done=false;
inline int t5MatchRow=-1;
inline Field t5Search;
// Shared feedback banner
inline char feedback[60]{};

inline bool isPlain(uint8_t m){return !(m&0x77);}
inline bool isShiftOnly(uint8_t m){return (m&0x22) && !(m&0x55);}

inline const char *t5LogLine(int idx){
  static const char *const logs[t5Lines]={
    "01 [BOOT] RLCD 400x300 ST7305 OK",
    "02 [BOOT] PSRAM 8192 KiB verified",
    "03 [BLE ] HID keyboard link ready",
    "04 [WIFI] Scanning 2.4 GHz band...",
    "05 [NET ] DHCP lease 192.168.1.42",
    "06 [ALERT] SIGNAL=NEBULA  <-- TARGET!",
    "07 [NTP ] Clock synced UTC+8",
    "08 [SSH ] Ed25519 key fingerprint OK",
    "09 [SYS ] Battery 92% (4.03V)",
    "10 [LOG ] Heartbeat #01 nominal",
    "11 [LOG ] Heartbeat #02 nominal",
    "12 [LOG ] Relay alpha ping 4 ms",
    "13 [LOG ] Relay beta ping 7 ms",
    "14 [LOG ] Telemetry frame 0x1A sent",
    "15 [LOG ] Telemetry frame 0x1B sent",
    "16 [LOG ] Cache hit ratio 99.4%",
    "17 [LOG ] Temp sensor nominal",
    "18 [LOG ] Queue depth 0/128",
    "19 [LOG ] Keepalive ACK received",
    "20 [LOG ] Heartbeat #03 nominal",
    "21 [LOG ] Frame diff 12 cells",
    "22 [LOG ] Link RSSI -48 dBm",
    "23 [LOG ] Heartbeat #04 nominal",
    "24 [LOG ] Waiting for operator...",
    "25 [LOG ] Tip: press / to search",
    "26 [LOG ] Try searching: ALERT",
    "27 [LOG ] Then press G -> bottom",
    "28 [LIVE] Ready for input >_"
  };
  return (idx>=0 && idx<t5Lines)?logs[idx]:"";
}

inline bool containsNoCase(const char *hay,const char *needle){
  if(!needle || !*needle)return false;
  size_t nl=strlen(needle);
  for(const char *p=hay;*p;++p){
    size_t i=0;
    while(i<nl && p[i] && tolower((unsigned char)p[i])==tolower((unsigned char)needle[i]))++i;
    if(i==nl)return true;
  }
  return false;
}

inline void start(){
  stage=0;
  t1Row=0;t1HitMid=t1HitBot=t1HitTop=false;
  t2Opened=t2Done=false;
  t3CmdOpen=t3Unlocked=false;t3Field.clear();
  t4Field.set("ssh mars-base CORRUPT");t4UsedCtrlW=t4Done=false;
  t5Top=t5Lines-t5Vis;t5Searching=t5Found=t5Done=false;t5MatchRow=-1;t5Search.clear();
  feedback[0]=0;
}

inline void setFeedback(const char *s){strlcpy(feedback,s,sizeof feedback);}

inline void advanceStage(){
  if(stage<6){
    ++stage;
    feedback[0]=0;
    if(stage==4){t4Field.set("ssh mars-base CORRUPT");t4Done=false;}
    if(stage==5){t5Top=t5Lines-t5Vis;t5Searching=false;t5Found=t5Done=false;t5MatchRow=-1;t5Search.clear();}
    Sound::play(Sound::Confirm);
  }
}

inline Result key(uint8_t k,uint8_t m,char c){
  bool enter=(k==40 || k==88);
  bool up=(k==82),down=(k==81);
  // Ctrl+N skips current trial at any time (stages 1..5).
  if((m&0x11) && k==17 && stage>=1 && stage<=5){
    advanceStage();
    setFeedback("Skipped trial.");
    return Stay;
  }

  switch(stage){
    case 0: // Briefing
      if(enter || (isPlain(m) && k==15)){advanceStage();return Stay;}
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      return Stay;

    case 1:{ // Trial 1: j/k/g/G
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      if(t1HitMid && t1HitBot && t1HitTop && (enter || c==' ')){advanceStage();return Stay;}
      bool moved=false;
      if(down || (isPlain(m) && k==13)){if(t1Row<4){++t1Row;moved=true;}}
      else if(up || (isPlain(m) && k==14)){if(t1Row>0){--t1Row;moved=true;}}
      else if(k==77 || (!(m&0x55) && c=='G')){t1Row=4;moved=true;if(t1HitMid)t1HitBot=true;}
      else if(k==74 || (!(m&0x55) && c=='g')){t1Row=0;moved=true;if(t1HitBot)t1HitTop=true;}
      if(moved){
        if(t1Row==2 && !t1HitMid){t1HitMid=true;Sound::play(Sound::Confirm);setFeedback("Target locked! Now press G -> bottom.");}
        else if(t1HitMid && t1Row==4 && !t1HitBot){t1HitBot=true;Sound::play(Sound::Confirm);setFeedback("Deep vault reached! Now press g -> top.");}
        else if(t1HitBot && t1Row==0 && !t1HitTop){t1HitTop=true;Sound::play(Sound::Confirm);setFeedback("TRIAL 1 CLEAR! Press Enter ->");}
        else Sound::play(Sound::Move);
      }
      return Stay;
    }

    case 2:{ // Trial 2: l/Enter to open, h/q to retreat
      if(t2Done && (enter || c==' ')){advanceStage();return Stay;}
      if(!t2Opened){
        if(k==41){Sound::play(Sound::Back);return ExitHome;}
        if(enter || k==79 || (isPlain(m) && k==15)){
          t2Opened=true;Sound::play(Sound::Confirm);
          setFeedback("Dossier open! Now press h or q to back out.");
        }else if(isPlain(m) && k==20){Sound::play(Sound::Back);return ExitHome;}
      }else{
        if(k==41 || k==80 || (isPlain(m) && (k==11 || k==20))){
          t2Opened=false;t2Done=true;Sound::play(Sound::Confirm);
          setFeedback("TRIAL 2 CLEAR! Press Enter ->");
        }
      }
      return Stay;
    }

    case 3:{ // Trial 3: :open command bar
      if(t3Unlocked && (enter || c==' ')){advanceStage();return Stay;}
      if(t3CmdOpen){
        if(k==41){t3CmdOpen=false;t3Field.clear();Sound::play(Sound::Back);return Stay;}
        if(k==42 && !t3Field.text[0]){t3CmdOpen=false;return Stay;}
        if(enter){
          const char *cmd=t3Field.text;
          while(*cmd==' ')++cmd;
          if(!strcmp(cmd,"open") || !strcmp(cmd,"next") || !strcmp(cmd,"unlock")){
            t3CmdOpen=false;t3Unlocked=true;t3Field.clear();
            Sound::play(Sound::Confirm);
            setFeedback("BLAST DOOR OPEN! Press Enter ->");
          }else{
            char msg[60];
            snprintf(msg,sizeof msg,"Door ignores ':%s'. Try :open",*cmd?cmd:"");
            setFeedback(msg);
            t3CmdOpen=false;t3Field.clear();
            Sound::play(Sound::Error);
          }
          return Stay;
        }
        t3Field.edit(k,m,c,32);
        return Stay;
      }
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      if(c==':' && !(m&0x55)){t3CmdOpen=true;t3Field.clear();feedback[0]=0;Sound::play(Sound::Move);}
      else{setFeedback("Press : (colon) to open the command bar!");Sound::play(Sound::Error);}
      return Stay;
    }

    case 4:{ // Trial 4: Surgical Edit (Ctrl+W / Backspace)
      if(t4Done && enter){advanceStage();return Stay;}
      if(k==41){Sound::play(Sound::Back);return ExitHome;}
      if(enter){
        char clean[97];strlcpy(clean,t4Field.text,sizeof clean);
        size_t n=strlen(clean);
        while(n && clean[n-1]==' ')clean[--n]=0;
        if(!strcmp(clean,"ssh mars-base")){
          t4Done=true;Sound::play(Sound::Confirm);
          setFeedback(t4UsedCtrlW?"CLEAN! Ctrl+W sniper! Press Enter ->":"FIXED! Press Enter ->");
        }else{
          setFeedback("Trim to: ssh mars-base (tip: Ctrl+W)");
          Sound::play(Sound::Error);
        }
        return Stay;
      }
      if((m&0x11) && k==26)t4UsedCtrlW=true;
      t4Field.edit(k,m,c,40);
      return Stay;
    }

    case 5:{ // Trial 5: Time Travel (scroll & /ALERT + G)
      if(t5Done && (enter || c==' ')){advanceStage();return Stay;}
      if(t5Searching){
        if(k==41){t5Searching=false;t5Search.clear();Sound::play(Sound::Back);return Stay;}
        if(enter){
          t5Searching=false;
          int hit=-1;
          for(int i=0;i<t5Lines;i++){
            if(containsNoCase(t5LogLine(i),t5Search.text)){hit=i;break;}
          }
          if(hit>=0){
            t5MatchRow=hit;
            t5Top=hit>1?hit-1:0;
            if(t5Top>t5Lines-t5Vis)t5Top=t5Lines-t5Vis;
            t5Found=true;Sound::play(Sound::Confirm);
            setFeedback("Signal found! Now press G -> back to live.");
          }else{
            Sound::play(Sound::Error);
            setFeedback("Not found. Press / and type ALERT");
          }
          return Stay;
        }
        t5Search.edit(k,m,c,24);
        return Stay;
      }
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      if(c=='/' && !(m&0x55)){t5Searching=true;t5Search.clear();feedback[0]=0;Sound::play(Sound::Move);return Stay;}
      if(down || (isPlain(m) && k==13)){if(t5Top<t5Lines-t5Vis){++t5Top;Sound::play(Sound::Move);}}
      else if(up || (isPlain(m) && k==14)){if(t5Top>0){--t5Top;Sound::play(Sound::Move);}}
      else if((m&0x11) && k==24){t5Top=t5Top>4?t5Top-4:0;Sound::play(Sound::Move);}
      else if((m&0x11) && k==7){t5Top=t5Top+4<t5Lines-t5Vis?t5Top+4:t5Lines-t5Vis;Sound::play(Sound::Move);}
      else if(k==74 || (!(m&0x55) && c=='g')){t5Top=0;Sound::play(Sound::Move);}
      else if(k==77 || (!(m&0x55) && c=='G')){
        t5Top=t5Lines-t5Vis;
        if(t5Found && !t5Done){
          t5Done=true;Sound::play(Sound::Confirm);
          setFeedback("TIME TRAVEL MASTERED! Press Enter ->");
        }else Sound::play(Sound::Move);
      }
      return Stay;
    }

    case 6: // Graduation
      if(enter || k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Confirm);return ExitHome;}
      if(isPlain(m) && k==26){Sound::play(Sound::Confirm);return ExitWifi;} // w
      if(isPlain(m) && k==21){start();advanceStage();return Stay;} // r replay
      return Stay;
  }
  return Stay;
}

inline void drawProgress(U8G2 *g,int step,const char *name){
  // Header bar with visual 6-block progress gauge.
  g->drawBox(0,0,400,26);
  g->setDrawColor(0);
  g->setFont(u8g2_font_8x13B_tf);
  char hdr[48];
  if(step==0)snprintf(hdr,sizeof hdr,"CYBERTERM // QUICK START");
  else snprintf(hdr,sizeof hdr,"TUTOR %d/6  %s",step,name);
  g->drawStr(12,18,hdr);
  // 6 progress segments on right of top bar
  for(int i=0;i<6;i++){
    int bx=314+i*12;
    if(i<step)g->drawBox(bx,8,9,10);
    else g->drawFrame(bx,8,9,10);
  }
  g->setDrawColor(1);
}

inline void drawLabel(U8G2 *g,int y,const char *s,bool inv=false){
  if(inv){g->drawBox(8,y-14,384,19);g->setDrawColor(0);}
  g->setFont(inv?u8g2_font_8x13B_tf:u8g2_font_8x13_tf);
  g->drawStr(16,y,s);
  g->setDrawColor(1);
}

inline void draw(U8G2 *g,const char *inputText,const char *wifiText){
  g->clearBuffer();
  g->setDrawColor(1);
  static const char *const names[]={"","NAVIGATE","BREACH","COMMANDS","EDIT","SCROLL","READY"};
  drawProgress(g,stage,names[stage]);
  const char *help="Ctrl+N Skip trial   q/Esc Exit tutor";

  switch(stage){
    case 0:{ // Briefing
      g->drawFrame(14,36,372,114);
      g->drawBox(30,52,62,34);
      g->setDrawColor(0);
      g->setFont(u8g2_font_10x20_tf);g->drawStr(42,76,">_");
      g->setDrawColor(1);
      g->setFont(u8g2_font_10x20_tf);g->drawStr(106,74,"OPERATOR BRIEFING");
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(106,96,"No mouse. No clutter. Just keys.");
      g->drawStr(30,122,"6 interactive Vi-Mode trials (~90 sec)");
      g->drawStr(30,138,"Safe sandbox - never touches your data.");

      g->drawBox(24,166,352,32);g->setDrawColor(0);
      g->setFont(u8g2_font_8x13B_tf);
      g->drawStr(94,187,"[ Enter ]  Start Mission");
      g->setDrawColor(1);
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(88,224,"q / Esc   Skip to Home (:tutor later)");
      help="Enter Start   q/Esc Skip";
      break;
    }

    case 1:{ // Trial 1: j/k/g/G
      static const char *const nodes[]={
        "01  beacon-01   (TOP)",
        "02  relay-alpha",
        "03  * core-03   <-- TARGET",
        "04  proxy-west",
        "05  deep-vault  (BOTTOM)"
      };
      char goal[64];
      snprintf(goal,sizeof goal,"[%c] j/k->03   [%c] G->Bot   [%c] g->Top",
               t1HitMid?'x':' ',t1HitBot?'x':' ',t1HitTop?'x':' ');
      drawLabel(g,46,goal);
      for(int i=0;i<5;i++)drawLabel(g,74+i*24,nodes[i],i==t1Row);
      if(!*feedback)drawLabel(g,216,"Move to core-03 using j (down) / k (up).");
      help="j Down  k Up  g Top  G Bottom  ^N Skip";
      break;
    }

    case 2:{ // Trial 2: l/Enter and h/q
      char goal[64];
      snprintf(goal,sizeof goal,"[%c] l/Enter Open    [%c] h/q Back out",
               (t2Opened||t2Done)?'x':' ',t2Done?'x':' ');
      drawLabel(g,46,goal);
      if(!t2Opened){
        g->drawFrame(14,68,372,82);
        drawLabel(g,94,t2Done?"  [NODE] x5-lab   [RETREATED OK]":"  [NODE] x5-lab   192.168.1.42",true);
        g->setFont(u8g2_font_8x13_tf);
        g->drawStr(24,124,t2Done?"Clean exit! Ready for Command Deck.":"Press  l  (or Enter) to inspect node.");
      }else{
        g->drawFrame(14,64,372,112);
        g->drawBox(14,64,372,22);g->setDrawColor(0);
        g->setFont(u8g2_font_8x13B_tf);g->drawStr(24,79,"DOSSIER // x5-lab.local");
        g->setDrawColor(1);
        g->setFont(u8g2_font_8x13_tf);
        g->drawStr(24,106,"Port: 22    Auth: Ed25519 Key");
        g->drawStr(24,126,"Key : SHA256:CyB3rT3rmV13Demo");
        g->drawStr(24,154,"Now press  h  or  q  to step back!");
      }
      help="l/Enter Open   h/q Back   ^N Skip";
      break;
    }

    case 3:{ // Trial 3: Command Deck (:open)
      drawLabel(g,46,"Press : then type  open  + Enter");
      g->drawFrame(24,62,352,96);
      if(!t3Unlocked){
        g->drawBox(24,62,352,24);g->setDrawColor(0);
        g->setFont(u8g2_font_8x13B_tf);g->drawStr(94,79,"[##] BLAST DOOR SEALED");
        g->setDrawColor(1);
        g->setFont(u8g2_font_10x20_tf);g->drawStr(126,118,"TYPE  :open");
        g->setFont(u8g2_font_6x10_tf);
        g->drawStr(62,144,"Real commands: :ssh <alias>  :wifi  :clock  :lock");
      }else{
        g->setFont(u8g2_font_10x20_tf);g->drawStr(78,108,">>> ACCESS GRANTED <<<");
        g->setFont(u8g2_font_8x13_tf);g->drawStr(96,138,"Command bar mastered!");
      }
      help=": Open command bar   ^N Skip   q Exit";
      break;
    }

    case 4:{ // Trial 4: Surgical Edit
      drawLabel(g,46,"Clean the command to:  ssh mars-base");
      char line[45];
      unsigned col=t4Field.window(line,false);
      g->drawFrame(14,68,372,30);
      g->drawFrame(15,69,370,28);
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(22,88,line);
      g->drawBox(22+8*col,90,8,2);
      drawLabel(g,126,"Pro move: press Ctrl+W to snip last word!");
      drawLabel(g,150,"Also try: ^A Start  ^E End  ^U Clear");
      drawLabel(g,174,"Press Enter when it reads: ssh mars-base");
      help="Ctrl+W Del word   Enter Check   ^N Skip";
      break;
    }

    case 5:{ // Trial 5: Time Travel (/ALERT + G)
      char goal[64];
      snprintf(goal,sizeof goal,"[%c] /ALERT Search    [%c] G Live bottom",
               t5Found?'x':' ',t5Done?'x':' ');
      drawLabel(g,44,goal);
      g->drawFrame(8,52,384,132);
      for(int i=0;i<t5Vis && t5Top+i<t5Lines;i++){
        int idx=t5Top+i;
        bool hi=(idx==t5MatchRow);
        int y=70+i*20;
        if(hi){g->drawBox(10,y-13,380,18);g->setDrawColor(0);}
        g->setFont(u8g2_font_6x10_tf);
        g->drawStr(14,y,t5LogLine(idx));
        g->setDrawColor(1);
      }
      if(!*feedback)drawLabel(g,206,"Press / and search ALERT, then press G.");
      help="/ Search   j/k ^U/^D Scroll   G Bottom";
      break;
    }

    case 6:{ // Graduation
      g->drawFrame(12,34,376,170);
      g->drawBox(12,34,376,24);g->setDrawColor(0);
      g->setFont(u8g2_font_8x13B_tf);
      g->drawStr(52,51,"* CERTIFIED CYBERTERM OPERATOR *");
      g->setDrawColor(1);
      g->setFont(u8g2_font_6x10_tf);
      char rank[48];
      snprintf(rank,sizeof rank,"Rank: %s    Replay anytime: :tutor",
               t4UsedCtrlW?"Vi Ninja (Ctrl+W!)":"Field Agent");
      g->drawStr(24,74,rank);
      g->drawHLine(20,82,360);
      g->drawStr(24,98, "j/k/g/G & h/l   Navigate all menus");
      g->drawStr(24,114,":               Command bar (:ssh :wifi :clock :lock)");
      g->drawStr(24,130,"Shift+PgUp / /  1000-line scrollback & search");
      g->drawStr(24,146,"?  /  F12       Context help & system settings");
      g->drawStr(24,162,"Host Aliases    Save up to 16 hosts, :ssh <alias>");
      g->drawBox(24,174,168,22);g->setDrawColor(0);
      g->setFont(u8g2_font_8x13B_tf);g->drawStr(36,190,"[Enter] Home");
      g->setDrawColor(1);
      g->drawFrame(204,174,172,22);
      g->setFont(u8g2_font_8x13_tf);g->drawStr(220,190,"[w] Setup Wi-Fi");
      help="Enter Home   w Wi-Fi   r Replay";
      break;
    }
  }

  if(*feedback && !t3CmdOpen && !t5Searching){
    drawLabel(g,242,feedback,true);
  }
  if(t3CmdOpen || t5Searching){
    Field &f=t3CmdOpen?t3Field:t5Search;
    char cline[45];
    unsigned col=f.window(cline,false);
    g->drawBox(0,256,400,32);g->setDrawColor(0);
    g->setFont(u8g2_font_8x13B_tf);
    g->drawStr(10,277,t3CmdOpen?":":"/");
    g->setFont(u8g2_font_8x13_tf);
    g->drawStr(18,277,cline);
    g->drawBox(18+8*col,279,8,2);
    g->setDrawColor(1);
  }else{
    g->drawHLine(10,256,380);
    g->setFont(u8g2_font_6x10_tf);
    g->drawStr(16,276,help);
  }
  g->drawBox(0,288,400,12);g->setDrawColor(0);
  g->setFont(u8g2_font_6x10_tf);
  g->drawStr(6,298,inputText);
  g->drawStr(284,298,wifiText);
  g->setDrawColor(1);
  g->sendBuffer();
}
}
