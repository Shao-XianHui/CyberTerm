#include "I18n.h"
#include "../../Profiles.h"

namespace CT::I18n {
struct Translation {const char *en,*zh;};
static constexpr Translation catalog[]={
#define CT_STRING(id,en,zh) {en,zh},
#include "Messages.h"
#undef CT_STRING
};
static_assert(sizeof catalog/sizeof *catalog==unsigned(TextId::Count));
static Language active=Language::English;
const char *tr(TextId id){
  if(id>=TextId::Count)return "";
  const auto &row=catalog[unsigned(id)];
  return active==Language::SimplifiedChinese && row.zh && *row.zh?row.zh:row.en;
}
Language language(){return active;}
Language saved(){
  uint8_t n=0;
  if(Profiles::ready && Profiles::db.isKey("lang1") &&
     Profiles::db.getBytes("lang1",&n,1)==1 && n==1)return Language::SimplifiedChinese;
  return Language::English;
}
void init(){active=saved();}
bool parse(const char *s,Language &out){
  if(!s)return false;
  if(!strcmp(s,"en_US") || !strcmp(s,"en_US.UTF-8"))out=Language::English;
  else if(!strcmp(s,"zh_CN") || !strcmp(s,"zh_CN.UTF-8"))out=Language::SimplifiedChinese;
  else return false;
  return true;
}
const char *locale(Language lang){
  return lang==Language::SimplifiedChinese?"zh_CN.UTF-8":"en_US.UTF-8";
}
bool setLanguage(Language lang,bool persist){
  if(lang!=Language::English && lang!=Language::SimplifiedChinese)return false;
  if(persist){
    if(!Profiles::ready)return false;
    const uint8_t n=uint8_t(lang);
    uint8_t check=255;
    if(!Profiles::db.isKey("lang1") || Profiles::db.getBytes("lang1",&check,1)!=1 || check!=n){
      if(Profiles::db.putBytes("lang1",&n,1)!=1 ||
         Profiles::db.getBytes("lang1",&check,1)!=1 || check!=n)return false;
    }
  }
  active=lang;
  return true;
}
}
