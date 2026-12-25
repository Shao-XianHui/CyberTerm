#include "Probe.h"
#include "ST7305_U8g2.h"
extern "C" {
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
void ble_store_config_init(void);
bool btInUse(void) { return true; }
}
static ST7305_U8g2 lcd(11,12,5,40,41);
static U8G2 *g;
#include "Keys.h"
#include <atomic>
#include "esp_random.h"
#include <Preferences.h>
static Preferences prefs;
static ble_addr_t saved{};
static bool haveSaved,storageOK,renewed;
static constexpr char target[]="MCHOSE K99 5.0";
enum State {INIT,SCAN,CONNECT,PAIR,PIN,HID,READY,RETRY,ERROR_STATE};
static const char *names[]={"Starting","Scanning","Connecting","Pairing","Enter PIN","Finding HID","Connected","Retrying","Error"};
struct Event {State state; int value; uint8_t bytes[9]; unsigned at; uint8_t source;};
static QueueHandle_t events;
static std::atomic<State> phase{INIT};
static std::atomic<int> lastFailure{0};
static std::atomic<State> failedAt{INIT};
static std::atomic<unsigned> dropped{0};
static uint8_t own;
static std::atomic<uint16_t> conn{BLE_HS_CONN_HANDLE_NONE};
static uint16_t first,endH,mode;
struct Char {uint16_t def,val,id,cccd;bool enabled;};
static Char chars[40];
static int total,indexH,subscriptions;
static bool boot;
// Fixed metadata only. Never queue a passkey, address or HID payload here.
struct Trace {unsigned ms; const char *tag; int rc,a,b;};
static QueueHandle_t traces;
static bool storedKey;
static void trace(const char *tag,int rc=0,int a=0,int b=0){
  Trace t{millis(),tag,rc,a,b};
  if(xQueueSend(traces,&t,0)!=pdTRUE)dropped++;
}
static void drainTrace(){
  Trace t;
  while(traces && Serial.availableForWrite()>=100 && xQueueReceive(traces,&t,0)==pdTRUE){
    char line[100];
    int n=snprintf(line,sizeof line,"BLE %lu %s rc=%d a=%d b=%d\n",(unsigned long)t.ms,t.tag,t.rc,t.a,t.b);
    if(n>0 && n<sizeof line)Serial.write((uint8_t*)line,n);
  }
}
static void show(State s,int v=0){
  trace(names[s],s==PIN?0:v);
  if(s==RETRY){
    if(phase==RETRY)return;
    failedAt=phase.load();
    lastFailure=v;
  }
  phase=s;
  Event ev{s,v,{}};
  if(xQueueSend(events,&ev,0)!=pdTRUE) dropped++;
}
static void fail(int rc){
  if(phase==RETRY || phase==SCAN)return;
  show(RETRY,rc);
  if(conn!=BLE_HS_CONN_HANDLE_NONE) trace("terminate",ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM));
}
// Only replace a stale bond for the current keyboard when the peer
// explicitly reports a missing key or requests a new pairing.
static bool renewBond(){
  ble_gap_conn_desc d{};
  if(renewed || phase!=PAIR || ble_gap_conn_find(conn,&d))return false;
  renewed=true;
  int rc=ble_store_util_delete_peer(&d.peer_id_addr);
  trace("renew",rc);
  return rc==0;
}
static int storeStatus(ble_store_status_event *e,void*){
  // FULL is a preflight warning. Do not evict other devices on this test board.
  bool full=e->event_code==BLE_STORE_EVENT_FULL;
  int rc=full?0:BLE_HS_ESTORE_CAP;
  trace("store_event",rc,e->event_code,full?e->full.obj_type:e->overflow.obj_type);
  return rc;
}
static void chooseBonding(){
  int peer=-1,local=-1;
  int a=ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC,&peer);
  int b=ble_store_util_count(BLE_STORE_OBJ_TYPE_OUR_SEC,&local);
  trace("store_peer_local",a?a:b,peer,local);
  bool space=peer<CONFIG_BT_NIMBLE_MAX_BONDS && local<CONFIG_BT_NIMBLE_MAX_BONDS;
  ble_hs_cfg.sm_bonding=storedKey || space;
  trace("bonding_capacity",0,ble_hs_cfg.sm_bonding,CONFIG_BT_NIMBLE_MAX_BONDS);
}
static int gap(struct ble_gap_event*,void*);
static void scan(){
  ble_gap_disc_params p{};
  p.itvl=80;p.window=60;
  if(phase!=SCAN)show(SCAN);
  int rc=ble_gap_disc(own,10000,&p,gap,nullptr);
  trace("scan_start",rc,haveSaved,storageOK);
  if(rc) show(RETRY,rc);
}
static void subscribe();
static int written(uint16_t,const ble_gatt_error *err,ble_gatt_attr*,void*){
  trace("subscribe",err->status,indexH,chars[indexH].id);
  if(!err->status){chars[indexH].enabled=true;subscriptions++;}
  indexH++;
  subscribe();
  return 0;
}
static int descriptor(uint16_t,const ble_gatt_error *err,uint16_t,const ble_gatt_dsc *d,void*){
  if(!err->status){
    if(ble_uuid_u16(&d->uuid.u)==0x2902) chars[indexH].cccd=d->handle;
    return 0;
  }
  uint8_t on[2]={1,0};
  if(chars[indexH].cccd && !ble_gattc_write_flat(conn,chars[indexH].cccd,on,2,written,nullptr))return 0;
  indexH++;subscribe();return 0;
}
static void subscribe(){
  for(;indexH<total;indexH++){
    Char &c=chars[indexH];
    if(c.id!=(boot?0x2a22:0x2a4d))continue;
    uint16_t stop=indexH+1<total?chars[indexH+1].def-1:endH;
    if(stop>c.val && !ble_gattc_disc_all_dscs(conn,c.val,stop,descriptor,nullptr)) return;
  }
  if(subscriptions){
    show(READY,subscriptions);
    ble_gap_conn_desc desc{};
    if(!ble_gap_conn_find(conn,&desc)){
      if(storageOK && (!haveSaved || ble_addr_cmp(&saved,&desc.peer_id_addr))){
        saved=desc.peer_id_addr;
        haveSaved=prefs.putBytes("peer",&saved,sizeof saved)==sizeof saved;
      }
      if(desc.conn_itvl<=12)return;
      ble_gap_upd_params p{};
      p.itvl_min=6;p.itvl_max=12;p.supervision_timeout=400;
      ble_gap_update_params(conn,&p);
    }
    return;
  }
  if(boot){
    uint8_t report=1;
    ble_gattc_write_no_rsp_flat(conn,mode,&report,1);
    boot=false;indexH=0;subscribe();return;
  }
  fail(-4);
}
static int characteristic(uint16_t,const ble_gatt_error *err,const ble_gatt_chr *c,void*){
  if(!err->status){
    uint16_t id=ble_uuid_u16(&c->uuid.u);
    if(total<40)chars[total++]={c->def_handle,c->val_handle,id,0,false};
    if(id==0x2a4e)mode=c->val_handle;
    if(id==0x2a22)boot=true;
  }else if(err->status==BLE_HS_EDONE){
    uint8_t b=0;
    boot=boot && mode && !ble_gattc_write_no_rsp_flat(conn,mode,&b,1);
    indexH=subscriptions=0;subscribe();
  }else fail(err->status);
  return 0;
}
static int service(uint16_t,const ble_gatt_error *err,const ble_gatt_svc *s,void*){
  if(!err->status){
    if(!first){first=s->start_handle;endH=s->end_handle;}
  }else if(err->status==BLE_HS_EDONE && first){
    total=mode=0;boot=false;
    int rc=ble_gattc_disc_all_chrs(conn,first,endH,characteristic,nullptr);
    if(rc)fail(rc);
  }else fail(-3);
  return 0;
}
static void discover(){
  if(phase==HID||phase==READY)return;
  show(HID);first=0;
  static const ble_uuid16_t hid=BLE_UUID16_INIT(0x1812);
  int rc=ble_gattc_disc_svc_by_uuid(conn,&hid.u,service,nullptr);
  if(rc)fail(rc);
}
static int gap(ble_gap_event *e,void*){
  switch(e->type){
    case BLE_GAP_EVENT_DISC:{
      ble_hs_adv_fields f{};
      if(phase!=SCAN)break;
      bool known=haveSaved && !ble_addr_cmp(&saved,&e->disc.addr) && e->disc.event_type<=1;
      if(!known){
        if(ble_hs_adv_parse_fields(&f,e->disc.data,e->disc.length_data)||!f.name)break;
        int n=f.name_len;
        while(n && (f.name[n-1]==0||f.name[n-1]==' '))n--;
        if(n!=sizeof(target)-1 || memcmp(f.name,target,n))break;
      }
      auto addr=e->disc.addr;
      trace("match",0,e->disc.rssi,known);
      show(CONNECT);ble_gap_disc_cancel();
      int rc=ble_gap_connect(own,&addr,12000,nullptr,gap,nullptr);
      trace("connect_start",rc);
      if(rc)show(RETRY,rc);
      break;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:if(phase==SCAN)scan();break;
    case BLE_GAP_EVENT_CONNECT:{
      trace("connect_result",e->connect.status);
      if(e->connect.status){show(RETRY,e->connect.status);break;}
      renewed=false;total=0;
      conn=e->connect.conn_handle;show(PAIR);
      storedKey=false;
      ble_gap_conn_desc d{};
      if(!ble_gap_conn_find(conn,&d)){
        trace("interval_latency",0,d.conn_itvl,d.conn_latency);
        ble_store_key_sec k{};k.peer_addr=d.peer_id_addr;
        ble_store_value_sec v{};
        int r=ble_store_read_peer_sec(&k,&v);
        storedKey=!r && v.ltk_present;
        trace("bond_ltk_sc",r,storedKey,v.sc);
        if(d.sec_state.encrypted){discover();break;}
      }
      chooseBonding();
      int rc=ble_gap_security_initiate(conn);
      trace("security_start",rc);
      if(rc && rc!=BLE_HS_EALREADY)fail(rc);
      break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:{
      ble_sm_io io{};
      io.action=e->passkey.params.action;
      trace("io_action",0,io.action);
      if(io.action!=BLE_SM_IOACT_DISP){fail(-2);break;}
      io.passkey=esp_random()%1000000;
      show(PIN,io.passkey);
      int rc=ble_sm_inject_io(conn,&io);
      trace("io_submit",rc);
      if(rc)fail(rc);
      break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      trace("repeat",0,e->repeat_pairing.cur_sc,e->repeat_pairing.new_sc);
      return renewBond()?BLE_GAP_REPEAT_PAIRING_RETRY:BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_ENC_CHANGE:{
      ble_gap_conn_desc desc{};
      int found=ble_gap_conn_find(conn,&desc);
      trace("enc_change",e->enc_change.status,desc.sec_state.encrypted,desc.sec_state.bonded);
      if(e->enc_change.status==BLE_HS_HCI_ERR(BLE_ERR_PINKEY_MISSING) && renewBond()){
        int rc=ble_gap_security_initiate(conn);
        trace("security_retry",rc);
        if(rc && rc!=BLE_HS_EALREADY)fail(rc);
        break;
      }
      if(!e->enc_change.status && !found && desc.sec_state.encrypted)discover();
      else fail(e->enc_change.status?e->enc_change.status:-6);
      break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
      trace("disconnect",e->disconnect.reason);
      show(RETRY,e->disconnect.reason);conn=BLE_HS_CONN_HANDLE_NONE;break;
    case BLE_GAP_EVENT_NOTIFY_RX:{
      int len=OS_MBUF_PKTLEN(e->notify_rx.om);
      for(int i=0;i<total;i++)if(chars[i].enabled && chars[i].val==e->notify_rx.attr_handle){
        Event ev{READY,-len,{},micros(),(uint8_t)i};
        if(len>0 && len<=9)os_mbuf_copydata(e->notify_rx.om,0,len,ev.bytes);
        if(len && xQueueSend(events,&ev,0)!=pdTRUE)dropped++;
        break;
      }
      break;
    }
  }
  return 0;
}
static void synced(){
  if(ble_hs_util_ensure_addr(0)||ble_hs_id_infer_auto(0,&own)){show(ERROR_STATE);return;}
  scan();
}
static void host(void*){nimble_port_run();nimble_port_freertos_deinit();}

static Keys keys;
static State screen=INIT;
static int detail;
static unsigned reports,ignored;
static bool passed;
static uint8_t previousFrame[304*50], previousBySource[40][8];
static unsigned drawUs,queueMax,frameMax,frames;
static void render(bool partial=false){
  unsigned start=micros();
  char line[64];
  g->clearBuffer();g->setDrawColor(1);
  g->setFont(u8g2_font_10x20_tf);
  g->drawStr(12,26,"CyberTerm  /  K99 BLE TEST v2.3");
  g->drawHLine(12,38,376);
  g->drawStr(12,68,target);
  g->setFont(u8g2_font_helvB18_tr);
  g->drawStr(12,108,names[screen]);
  g->setFont(u8g2_font_10x20_tf);
  if(screen==READY){
    g->drawStr(12,155,keys.last);
    g->drawHLine(12,178,376);
    g->drawStr(10,212,keys.text);
    snprintf(line,sizeof line,"Keys %u   Reports %u   Other %u",keys.count,reports,ignored);
    g->drawStr(10,275,line);
  }else if(screen==PIN){
    snprintf(line,sizeof line,"%06d",detail);
    g->setFont(u8g2_font_helvB18_tr);g->drawStr(12,161,line);
    g->setFont(u8g2_font_10x20_tf);
    g->drawStr(12,215,"Type on K99, then press Enter");
  }else{
    if(screen==SCAN){
      g->drawStr(12,160,"Switch K99 to Bluetooth.");
      g->drawStr(12,192,"Wake K99 on its original slot.");
      if(lastFailure){
        snprintf(line,sizeof line,"Last: %s (%d)",names[failedAt.load()],lastFailure.load());
        g->drawStr(12,222,line);
      }else g->drawStr(12,222,"New slot: hold Fn + 1, 2 or 3.");
    }else if(screen==RETRY){
      snprintf(line,sizeof line,"%s (%d)",names[failedAt.load()],detail);g->drawStr(12,163,line);
    }
    g->drawStr(12,275,passed?"HID decoder self-test OK":"Check startup");
  }
  // R1 uses 50 native rows of 38 tiles. Send only the changed span per row.
  auto buf=g->getBufferPtr();
  if(!partial)g->sendBuffer();
  else for(int row=0;row<50;row++){
    auto a=buf+304*row,b=previousFrame+304*row;
    if(!memcmp(a,b,304))continue;
    int lo=0,hi=37;
    while(lo<hi&&!memcmp(a+8*lo,b+8*lo,8))lo++;
    while(hi>lo&&!memcmp(a+8*hi,b+8*hi,8))hi--;
    g->updateDisplayArea(lo,row,hi-lo+1,1);
  }
  memcpy(previousFrame,buf,sizeof previousFrame);
  drawUs=micros()-start;
}
static bool selfTest(){
  Keys k;uint8_t a[8]={0,0,4},z[8]={};
  k.feed(a,8);k.feed(a,8);k.feed(z,8);a[0]=2;k.feed(a,8);
  if(strcmp(k.text,"aA")||k.count!=2)return false;
  a[0]=0;a[2]=42;k.feed(a,8);a[2]=80;k.feed(a,8);
  return !strcmp(k.text,"a")&&!strcmp(k.last,"Left");
}
void startProbe(){
  Serial.setTxBufferSize(4096);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  storageOK=prefs.begin("k99probe",false);
  haveSaved=storageOK && prefs.getBytesLength("peer")==sizeof saved &&
    prefs.getBytes("peer",&saved,sizeof saved)==sizeof saved;
  lcd.begin(0,U8G2_R1);g=lcd.getU8g2();
  events=xQueueCreate(96,sizeof(Event));
  traces=xQueueCreate(128,sizeof(Trace));
  passed=selfTest();
  if(!passed||!events||!traces||nimble_port_init()!=0){screen=ERROR_STATE;render();return;}
  render();
  ble_hs_cfg.sync_cb=synced;
  ble_hs_cfg.sm_io_cap=BLE_HS_IO_DISPLAY_ONLY;
  ble_hs_cfg.sm_bonding=1;ble_hs_cfg.sm_mitm=1;ble_hs_cfg.sm_sc=1;
  ble_hs_cfg.sm_our_key_dist=ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
  ble_store_config_init();
  ble_hs_cfg.store_status_cb=storeStatus;
  ble_svc_gap_device_name_set("CyberTerm");
  nimble_port_freertos_init(host);
}
void updateProbe(){
  drainTrace();
  static unsigned changed,logged;
  Event e;bool dirty=false,transition=false;
  unsigned oldest=0;
  for(int i=0;i<16 && events && xQueueReceive(events,&e,i?0:pdMS_TO_TICKS(10))==pdTRUE;i++){
    if(e.state==READY && e.value<0){
      if(screen!=READY)continue;
      reports++;
      unsigned wait=micros()-e.at;
      if(wait>queueMax)queueMax=wait;
      unsigned before=keys.count;
      char last[sizeof keys.last];memcpy(last,keys.last,sizeof last);
      memcpy(keys.previous,previousBySource[e.source],8);
      if(!keys.feed(e.bytes,-e.value)){ignored++;continue;}
      memcpy(previousBySource[e.source],keys.previous,8);
      if(before==keys.count && !strcmp(last,keys.last))continue;
      if(!dirty)oldest=e.at;
      dirty=true;
    }else{
      transition=dirty=true;
      screen=e.state;detail=e.value;changed=millis();
      if(screen!=READY){
        keys=Keys{};reports=ignored=queueMax=frameMax=frames=0;
        memset(previousBySource,0,sizeof previousBySource);
      }
    }
  }
  if(dirty){
    render(!transition);
    if(!transition){
      frames++;
      unsigned elapsed=micros()-oldest;
      if(elapsed>frameMax)frameMax=elapsed;
    }
  }
  if(screen==RETRY && phase==RETRY && millis()-changed>2000 && conn==BLE_HS_CONN_HANDLE_NONE)scan();
  if((screen==PAIR||screen==PIN||screen==HID) && millis()-changed>60000 && phase==screen)fail(-5);
  if(!dirty && millis()-logged>=1500){
    logged=millis();
    ble_gap_conn_desc desc{};
    if(screen==READY)ble_gap_conn_find(conn,&desc);
    char line[224];
    int n=snprintf(line,sizeof line,"K99v2.3 last=%s/%d test=%d state=%s info=%d reports=%u other=%u drop=%u frames=%u interval_us=%u latency=%u qMax_us=%u draw_us=%u frameMax_us=%u\n",names[failedAt.load()],lastFailure.load(),
        passed,names[screen],screen==RETRY||screen==READY?detail:0,reports,ignored,dropped.load(),frames,
        desc.conn_itvl*1250u,desc.conn_latency,queueMax,drawUs,frameMax);
    if(n>0 && n<sizeof line && Serial.availableForWrite()>=n)Serial.write((uint8_t*)line,n);
  }
}
