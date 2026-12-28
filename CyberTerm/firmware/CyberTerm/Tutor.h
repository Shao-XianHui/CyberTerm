#include "TextRenderer.h"
#pragma once
#include "src/services/I18n.h"
#include <U8g2lib.h>
#include <cstdio>
#include <cstring>
#include <cctype>
#include "Fields.h"
#include "Vi.h"
#include "Sound.h"
#include "DeviceLabel.h"

// Interactive Vi Mode onboarding mission (:tutor / :vimtutor).
// Runs in a 100% isolated in-memory sandbox; never touches Wi-Fi, SSH, or NVS.
namespace Tutor {
enum Result { Stay, ExitHome, ExitWifi };

inline int exitRow=0;
inline int stage=0; // 0=Briefing, 1..5=Interactive Trials, 6=Graduation
// Trial 1: Navigate (j/k -> core-03, G -> bottom, gg -> top)
inline int t1Row=0;
inline bool t1HitMid=false,t1HitBot=false,t1HitTop=false;
// Trial 2: inspect, edit and delete a simulated login
inline bool t2Opened=false,t2Done=false;
inline Vi::Prefix prefix;
inline Field practice;
inline bool editing=false,adding=false,edited=false,added=false,confirming=false,cancelled=false,removed=false;
// Trial 3: local command line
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
inline bool reverseDraft=false,reverse=false;
inline char query[25]{};
// Shared feedback banner
inline char feedback[60]{};

inline bool isPlain(uint8_t m){return !(m&0x77);}
inline bool isShiftOnly(uint8_t m){return (m&0x22) && !(m&0x55);}

inline const char *t5LogLine(int idx){
  static const char *const logs[t5Lines]={
#if CT_RLCD_42C
    "01 [BOOT] RLCD 400x300 ST7306 OK",
#else
    "01 [BOOT] RLCD 400x300 ST7305 OK",
#endif
    "02 [BOOT] PSRAM 8192 KiB verified",
    "03 [BLE ] HID keyboard link ready",
    "04 [WIFI] Scanning 2.4 GHz band...",
    "05 [NET ] DHCP lease 192.168.1.42",
    "06 [ALERT] Battery low",
    "07 [NTP ] Clock synced UTC+8",
    "08 [SSH ] Ed25519 key fingerprint OK",
    "09 [SYS ] Battery 92% (4.03V)",
    "10 [LOG ] Heartbeat #01 nominal",
    "11 [LOG ] Heartbeat #02 nominal",
    "12 [LOG ] Relay alpha ping 4 ms",
    "13 [LOG ] Relay beta ping 7 ms",
    "14 [ALERT] Wi-Fi signal weak",
    "15 [LOG ] Telemetry frame 0x1B sent",
    "16 [LOG ] Cache hit ratio 99.4%",
    "17 [LOG ] Temp sensor nominal",
    "18 [LOG ] Queue depth 0/128",
    "19 [LOG ] Keepalive ACK received",
    "20 [LOG ] Heartbeat #03 nominal",
    "21 [ALERT] High latency",
    "22 [LOG ] Link RSSI -48 dBm",
    "23 [LOG ] Heartbeat #04 nominal",
    "24 [LOG ] Waiting for operator...",
    "25 [LOG ] Tip: press / to search",
    "26 [LOG ] Link established",
    "27 [LOG ] RX queue empty",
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
  stage=0;exitRow=0;
  t1Row=0;t1HitMid=t1HitBot=t1HitTop=false;
  t2Opened=t2Done=false;
  editing=adding=edited=added=confirming=cancelled=removed=false;
  prefix.reset();practice.clear();query[0]=0;reverseDraft=reverse=false;
  t3CmdOpen=t3Unlocked=false;t3Field.clear();
  t4Field.set("ssh mars-base CORRUPT");t4UsedCtrlW=t4Done=false;
  t5Top=t5Lines-t5Vis;t5Searching=t5Found=t5Done=false;t5MatchRow=-1;t5Search.clear();
  feedback[0]=0;
}

inline void setFeedback(const char *s){strlcpy(feedback,s,sizeof feedback);}

inline void advanceStage(){
  if(stage<6){
    prefix.reset();++stage;
    t3CmdOpen=t5Searching=editing=confirming=false;
    practice.clear();t3Field.clear();t5Search.clear();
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
    if(stage<6)setFeedback(CT_TEXT(TutorSkipped));
    return Stay;
  }

  if(stage==1){
    int n=0;
    auto action=prefix.number(k,m,c,n);
    using M=Vi::Prefix::Motion;
    if(action!=M::None){
      if(action==M::Line || action==M::Percent || action==M::Move){
        t1Row=Vi::clamp(action==M::Line?n-1:action==M::Move?t1Row+n:(n*5+99)/100-1,5);
        if(t1Row==2){t1HitMid=true;setFeedback(CT_TEXT(TutorJumpLast));}
      }else if(action==M::Overflow || action==M::Invalid)setFeedback(CT_TEXT(CountInvalid));
      return Stay;
    }
  }
  if(!t5Searching && (stage==1 || stage==5 || stage==6)){
    auto action=prefix.feed(k,m,c,true,false);
    if(action==Vi::Action::Consumed)return Stay;
    if(action==Vi::Action::First)k=74;
    if(action==Vi::Action::Last)k=77;
  }
  switch(stage){
    case 0: // Briefing
      if(enter || (isPlain(m) && k==15)){advanceStage();return Stay;}
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      return Stay;

    case 1:{ // Trial 1: j/k/gg/G
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      if(t1HitMid && t1HitBot && t1HitTop && (enter || c==' ')){advanceStage();return Stay;}
      bool moved=false;
      if(down || (isPlain(m) && k==13)){if(t1Row<4){++t1Row;moved=true;}}
      else if(up || (isPlain(m) && k==14)){if(t1Row>0){--t1Row;moved=true;}}
      else if(k==77){t1Row=4;moved=true;}
      else if(k==74){t1Row=0;moved=true;}
      if(moved){
        if(t1Row==2 && !t1HitMid){t1HitMid=true;Sound::play(Sound::Confirm);setFeedback(CT_TEXT(TutorJumpLast));}
        else if(t1HitMid && k==77 && !t1HitBot){t1HitBot=true;Sound::play(Sound::Confirm);setFeedback(CT_TEXT(TutorJumpFirst));}
        else if(t1HitBot && k==74 && !t1HitTop){t1HitTop=true;Sound::play(Sound::Confirm);setFeedback(CT_TEXT(TutorReachedFirst));}
        else Sound::play(Sound::Move);
      }
      return Stay;
    }

    case 2:{ // Trial 2: saved-login actions
      if(t2Done){
        if(editing){
          if(k==41 || enter){
            editing=false;
            if(adding)added=true;else edited=true;
            practice.clear();
          }else practice.edit(k,m,c,24);
        }else if(confirming){
          if(k==41 || enter || c=='n'){cancelled=true;confirming=false;}
          else if(isPlain(m) && c=='y'){
            confirming=false;
            if(cancelled)removed=true;
            else setFeedback(CT_TEXT(TutorCancelDelete));
          }
        }else if(removed && enter)advanceStage();
        else if(edited && added && !removed && (prefix.pending || c=='d')){
          auto action=prefix.feed(k,m,c,false,true);
          confirming=action==Vi::Action::Delete;
          feedback[0]=0;
        }else if(!removed && isPlain(m) && (c=='i' || c=='o')){
          adding=c=='o';editing=true;practice.set(adding?"":"x5-lab");
        }else if(k==41 || (isPlain(m) && c=='q'))return ExitHome;
        return Stay;
      }
      if(!t2Opened){
        if(k==41){Sound::play(Sound::Back);return ExitHome;}
        if(enter || k==79 || (isPlain(m) && k==15)){
          t2Opened=true;Sound::play(Sound::Confirm);
          setFeedback(CT_TEXT(TutorReturnList));
        }else if(isPlain(m) && k==20){Sound::play(Sound::Back);return ExitHome;}
      }else{
        if(k==41 || k==80 || (isPlain(m) && (k==11 || k==20))){
          t2Opened=false;t2Done=true;Sound::play(Sound::Confirm);
          feedback[0]=0;
        }
      }
      return Stay;
    }

    case 3:{ // Trial 3: :intro command bar
      if(t3Unlocked && !t3CmdOpen && (enter || c==' ')){advanceStage();return Stay;}
      if(t3CmdOpen){
        if(k==41){t3CmdOpen=false;t3Field.clear();Sound::play(Sound::Back);return Stay;}
        if(k==42 && !t3Field.text[0]){t3CmdOpen=false;return Stay;}
        if(enter){
          const char *cmd=t3Field.text;
          while(*cmd==' ')++cmd;
          if(!strcmp(cmd,"intro") || !strcmp(cmd,"intr") || !strcmp(cmd,"int")){
            t3CmdOpen=false;t3Unlocked=true;t3Field.clear();
            Sound::play(Sound::Confirm);
            setFeedback(CT_TEXT(TutorBeginEditing));
          }else{
            setFeedback(!strcmp(cmd,"i") || !strcmp(cmd,"in") || !strcmp(cmd,"info")?
                        CT_TEXT(TutorWrongInfoCommand):CT_TEXT(TutorTypeIntro));
            t3CmdOpen=false;t3Field.clear();
            Sound::play(Sound::Error);
          }
          return Stay;
        }
        t3Field.edit(k,m,c,32);
        return Stay;
      }
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      if(c==':' && !(m&0x55)){t3Unlocked=false;t3CmdOpen=true;t3Field.clear();feedback[0]=0;Sound::play(Sound::Move);}
      else{setFeedback(CT_TEXT(TutorOpenCommandBar));Sound::play(Sound::Error);}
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
          setFeedback(t4UsedCtrlW?CT_TEXT(TutorWordRemoved):CT_TEXT(TutorEditReady));
        }else{
          setFeedback(CT_TEXT(TutorEditTarget));
          Sound::play(Sound::Error);
        }
        return Stay;
      }
      if((m&0x11) && k==26)t4UsedCtrlW=true;
      t4Field.edit(k,m,c,40);
      return Stay;
    }

    case 5:{ // Trial 5: Time Travel (scroll & /ALERT + G)
      if(!t5Searching && t5Done && enter){advanceStage();return Stay;}
      bool repeat=!t5Searching && !(m&0x55) && (c=='n' || c=='N');
      if(t5Searching || repeat){
        if(k==41){t5Searching=false;t5Search.clear();Sound::play(Sound::Back);return Stay;}
        if(!repeat && !enter){t5Search.edit(k,m,c,24);return Stay;}
        if(!repeat){
          t5Searching=false;reverse=reverseDraft;
          if(*t5Search.text)strlcpy(query,t5Search.text,sizeof query);
        }
        bool backwards=reverse!=(repeat && c=='N');
        int start=repeat && t5MatchRow>=0?t5MatchRow:t5Top+(backwards?1:-1);
        int hit=Vi::find(t5Lines,start,backwards,[](int i){return containsNoCase(t5LogLine(i),query);});
        if(hit<0){setFeedback(CT_TEXT(TutorSearchMiss));Sound::play(Sound::Error);return Stay;}
        t5MatchRow=hit;t5Top=Vi::clamp(hit-1,t5Lines-t5Vis+1);
        t5Found=containsNoCase(query,"ALERT");
        setFeedback(t5Found?CT_TEXT(TutorRepeatSearch):CT_TEXT(TutorFindAlert));
        Sound::play(Sound::Confirm);
        return Stay;
      }
      if(k==41 || (isPlain(m) && k==20)){Sound::play(Sound::Back);return ExitHome;}
      if((c=='/' || c=='?') && !(m&0x55)){reverseDraft=c=='?';t5Searching=true;t5Search.clear();feedback[0]=0;Sound::play(Sound::Move);return Stay;}
      if(down || (isPlain(m) && k==13)){if(t5Top<t5Lines-t5Vis){++t5Top;Sound::play(Sound::Move);}}
      else if(up || (isPlain(m) && k==14)){if(t5Top>0){--t5Top;Sound::play(Sound::Move);}}
      else if(int step=Vi::pageStep(k,m,t5Vis))t5Top=Vi::clamp(t5Top+step,t5Lines-t5Vis+1);
      else if(k==74){t5Top=0;Sound::play(Sound::Move);}
      else if(k==77){
        t5Top=t5Lines-t5Vis;
        if(t5Found && !t5Done){
          t5Done=true;Sound::play(Sound::Confirm);
          setFeedback(CT_TEXT(TutorReachedEnd));
        }else Sound::play(Sound::Move);
      }
      return Stay;
    }

    case 6:
      if(k==41 || (isPlain(m) && c=='q'))return ExitHome;
      if(k==74)exitRow=0;
      else if(k==77)exitRow=2;
      else if(up || (isPlain(m) && c=='k'))exitRow=Vi::clamp(exitRow-1,3);
      else if(down || (isPlain(m) && c=='j'))exitRow=Vi::clamp(exitRow+1,3);
      else if(enter || k==79 || (isPlain(m) && c=='l')){
        if(exitRow==0)return ExitHome;
        if(exitRow==1)return ExitWifi;
        start();advanceStage();
      }
      return Stay;
  }
  return Stay;
}

inline void drawProgress(U8G2 *g,int step,const char *name){
  // Header bar with visual 6-block progress gauge.
  g->drawBox(0,0,400,26);
  g->setDrawColor(0);
  g->setFont(u8g2_font_8x13B_tf);
  if(step==0)CT::drawDeviceLabel(g,12,18,306,CT_TEXT(TutorQuickStart));
  else{
    char hdr[48];
    snprintf(hdr,sizeof hdr,CT_TEXT(TutorProgress),step,name);
    CT::Text::draw(g,12,18,hdr,294);
  }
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
  CT::Text::draw(g,16,y,s,368);
  g->setDrawColor(1);
}

inline void draw(U8G2 *g,const char *inputText,const char *wifiText){
  g->clearBuffer();
  g->setDrawColor(1);
  const char *const names[]={"",CT_TEXT(TutorNavigation),CT_TEXT(TutorSavedLogins),CT_TEXT(TutorCommandLine),CT_TEXT(TutorEditALine),CT_TEXT(TutorScrollback),CT_TEXT(TutorQuickReference)};
  drawProgress(g,stage,names[stage]);
  const char *help=CT_TEXT(TutorSkipKeys);

  switch(stage){
    case 0:{
      g->setFont(u8g2_font_10x20_tf);
      CT::Text::draw(g,16,63,CT_TEXT(TutorMotto));
      drawLabel(g,94,CT_TEXT(TutorPracticeAccounts));
      drawLabel(g,115,CT_TEXT(TutorPracticeCommands));
      g->drawHLine(16,134,368);
      drawLabel(g,161,CT_TEXT(TutorSampleData));
      drawLabel(g,183,CT_TEXT(TutorReopen));
      drawLabel(g,224,CT_TEXT(TutorStart),true);
      help=CT_TEXT(TutorIntroKeys);
      break;
    }

    case 1:{ // Trial 1: j/k/gg/G
      const char *const nodes[]={
        CT_TEXT(TutorBeaconTop),
        "02  relay-alpha",
        CT_TEXT(TutorCoreTarget),
        "04  proxy-west",
        CT_TEXT(TutorDeepVaultBottom)
      };
      char goal[64];
      snprintf(goal,sizeof goal,CT_TEXT(TutorNavigationGoals),
               t1HitMid?'x':' ',t1HitBot?'x':' ',t1HitTop?'x':' ');
      drawLabel(g,46,goal);
      for(int i=0;i<5;i++)drawLabel(g,74+i*24,nodes[i],i==t1Row);
      if(!t1HitMid)drawLabel(g,216,CT_TEXT(TutorNavigationTask));
      help=CT_TEXT(TutorNavigationKeys);
      break;
    }

    case 2:{
      drawLabel(g,51,editing?CT_TEXT(TutorInsertPracticeLogin):
                      confirming?CT_TEXT(TutorConfirmPracticeLogin):CT_TEXT(TutorNormalSavedLoginsPractice));
      if(editing){
        drawLabel(g,88,adding?CT_TEXT(TutorNewLoginAlias):CT_TEXT(TutorEditLoginAlias));
        g->drawFrame(14,100,372,30);
        drawLabel(g,120,practice.text);
        g->drawBox(16+8*practice.pos,123,8,2);
        drawLabel(g,170,CT_TEXT(TutorEditAndCancel));
        help=CT_TEXT(TutorEditKeys);
      }else if(t2Opened){
        drawLabel(g,86,"CT  /work",true);
        drawLabel(g,104,"../    x5-lab");
        drawLabel(g,120,CT_TEXT(TutorHost));
        drawLabel(g,144,CT_TEXT(TutorUser));
        drawLabel(g,168,CT_TEXT(TutorPort));
        help=CT_TEXT(TutorDetailKeys);
      }else{
        drawLabel(g,87,!t2Done?"CT  /    work/":removed?CT_TEXT(TutorNoSavedLogins):"x5-lab       demo@lab.example",true);
        drawLabel(g,131,!t2Done?CT_TEXT(TutorOpenDetails):
                    confirming?CT_TEXT(TutorDeletePrompt):
                    removed?CT_TEXT(TutorDeleted):
                    !edited?CT_TEXT(TutorEditLogin):!added?CT_TEXT(TutorNewLogin):
                    !cancelled?CT_TEXT(TutorRequestDelete):CT_TEXT(TutorRepeatDelete));
        drawLabel(g,157,!t2Done?CT_TEXT(TutorEnterConnects):
                    confirming?(cancelled?CT_TEXT(TutorConfirmDelete):CT_TEXT(TutorCancelFirstDelete)):
                    removed?CT_TEXT(TutorNoChanges):
                    !edited || !added?CT_TEXT(TutorDiscardChanges):
                    cancelled?CT_TEXT(TutorDeleteCancelled):CT_TEXT(TutorSingleDelete));
        help=confirming?CT_TEXT(TutorConfirmKeys):CT_TEXT(TutorAccountKeys);
      }
      break;
    }
    case 3:{
      drawLabel(g,51,t3Unlocked?CT_TEXT(Intro):CT_TEXT(TutorIntroTask));
      g->drawHLine(16,68,368);
      g->setFont(u8g2_font_10x20_tf);
      g->drawStr(16,103,t3Unlocked?"CyberTerm":":intro");
      drawLabel(g,132,t3Unlocked?CT_TEXT(UsbTtySshAndLocalShell):CT_TEXT(TutorIntroDescription));
      drawLabel(g,169,CT_TEXT(TutorInfoAliases));
      drawLabel(g,191,CT_TEXT(TutorIntroAbbreviation));
      drawLabel(g,213,CT_TEXT(TutorPrefixLength));
      help=t3Unlocked?CT_TEXT(TutorNextKeys):CT_TEXT(TutorCommandKeys);
      break;
    }
    case 4:{ // Trial 4: Surgical Edit
      drawLabel(g,46,CT_TEXT(TutorCleanCommand));
      char line[45];
      unsigned col=t4Field.window(line,false);
      g->drawFrame(14,68,372,30);
      g->drawFrame(15,69,370,28);
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(22,88,line);
      g->drawBox(22+8*col,90,8,2);
      drawLabel(g,126,CT_TEXT(TutorDeleteWord));
      drawLabel(g,150,CT_TEXT(TutorEditShortcuts));
      drawLabel(g,174,CT_TEXT(TutorCheckCommand));
      help=CT_TEXT(TutorLineKeys);
      break;
    }

    case 5:{ // Trial 5: Time Travel (/ALERT + G)
      char goal[64];
      snprintf(goal,sizeof goal,CT_TEXT(TutorSearchGoals),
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
      drawLabel(g,206,CT_TEXT(TutorSearchDirections));
      help=CT_TEXT(TutorSearchKeys);
      break;
    }

    case 6:{
      drawLabel(g,48, CT_TEXT(TutorReferenceMove));
      drawLabel(g,70, CT_TEXT(TutorReferenceEdit));
      drawLabel(g,92, CT_TEXT(TutorCount));
      drawLabel(g,114,CT_TEXT(TutorDomains));
      drawLabel(g,136,CT_TEXT(TutorTerminalInput));
      drawLabel(g,155,CT_TEXT(TutorAlias));
      g->drawHLine(16,166,368);
      drawLabel(g,186,CT_TEXT(TutorHome),exitRow==0);
      drawLabel(g,207,CT_TEXT(TutorSetUpWiFi),exitRow==1);
      drawLabel(g,228,CT_TEXT(TutorPracticeAgain),exitRow==2);
      help=CT_TEXT(TutorExitKeys);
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
    g->drawStr(10,277,t3CmdOpen?":":reverseDraft?"?":"/");
    g->setFont(u8g2_font_8x13_tf);
    g->drawStr(18,277,cline);
    g->drawBox(18+8*col,279,8,2);
    g->setDrawColor(1);
  }else{
    char digits[8];
    if(prefix.count){snprintf(digits,sizeof digits,"%u",prefix.count);help=digits;}
    else if(prefix.pending)help=prefix.pending=='g'?CT_TEXT(TutorFirstPending):CT_TEXT(TutorDeletePending);
    g->drawHLine(10,256,380);
    g->setFont(u8g2_font_6x10_tf);
    CT::Text::draw(g,16,276,help,368);
  }
  g->drawBox(0,288,400,12);g->setDrawColor(0);
  g->setFont(u8g2_font_6x10_tf);
  CT::Text::small(g,6,298,inputText,268);
  CT::Text::small(g,284,298,wifiText,112);
  g->setDrawColor(1);
  g->sendBuffer();
}
}
