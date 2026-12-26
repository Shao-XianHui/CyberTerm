#include "src/services/I18n.h"
#include "Keyboard.h"
#include <Arduino.h>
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


#include <atomic>
#include "esp_random.h"
#include <Preferences.h>
static Preferences prefs;
static ble_addr_t saved{};
static bool haveSaved,storageOK,renewed;
static char peerName[33]="BLE HID keyboard";
static char candidateName[33]{};
static unsigned scanRounds=0;
#include "KeyboardEvent.h"
using namespace K99;
static constexpr CT::I18n::TextId names[]={CT::I18n::TextId::Starting,CT::I18n::TextId::Scanning,CT::I18n::TextId::Connecting,CT::I18n::TextId::Pairing,CT::I18n::TextId::EnterPin,CT::I18n::TextId::FindingHid,CT::I18n::TextId::Connected,CT::I18n::TextId::Retrying,CT::I18n::TextId::Error};
static constexpr unsigned queueDepth=96;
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
static bool storedKey;
static void show(State s,int v=0){
  if(s==RETRY){
    if(phase==RETRY)return;
    failedAt=phase.load();
    lastFailure=v;
  }
  phase=s;
  Event ev=Event::status(s,v);
  if(xQueueSend(events,&ev,0)!=pdTRUE) dropped++;
}
static void fail(int rc){
  if(phase==RETRY || phase==SCAN)return;
  show(RETRY,rc);
  if(conn!=BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM);
}
// Only replace a stale bond for the current keyboard when the peer
// explicitly reports a missing key or requests a new pairing.
static bool renewBond(){
  ble_gap_conn_desc d{};
  if(renewed || phase!=PAIR || ble_gap_conn_find(conn,&d))return false;
  renewed=true;
  int rc=ble_store_util_delete_peer(&d.peer_id_addr);
  return rc==0;
}
static int storeStatus(ble_store_status_event *e,void*){
  // FULL is a preflight warning. Do not evict other devices on this test board.
  bool full=e->event_code==BLE_STORE_EVENT_FULL;
  int rc=full?0:BLE_HS_ESTORE_CAP;
  return rc;
}
static void chooseBonding(){
  int peer=-1,local=-1;
  ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC,&peer);
  ble_store_util_count(BLE_STORE_OBJ_TYPE_OUR_SEC,&local);
  bool space=peer<CONFIG_BT_NIMBLE_MAX_BONDS && local<CONFIG_BT_NIMBLE_MAX_BONDS;
  ble_hs_cfg.sm_bonding=storedKey || space;
}
static int gap(struct ble_gap_event*,void*);
static void scan(){
  ble_gap_disc_params p{};
  p.itvl=80;p.window=60;p.passive=0;
  if(phase!=SCAN)show(SCAN);
  int rc=ble_gap_disc(own,10000,&p,gap,nullptr);
  if(rc) show(RETRY,rc);
}
static void subscribe();
static int written(uint16_t,const ble_gatt_error *err,ble_gatt_attr*,void*){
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
      if(candidateName[0])strlcpy(peerName,candidateName,sizeof peerName);
      if(storageOK && (!haveSaved || ble_addr_cmp(&saved,&desc.peer_id_addr))){
        saved=desc.peer_id_addr;
        haveSaved=prefs.putBytes("peer",&saved,sizeof saved)==sizeof saved;
        prefs.putString("name",peerName);
      }
      scanRounds=0;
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
static bool isHidKeyboardAdv(const ble_hs_adv_fields &f){
  // Exclude non-keyboard HID peripherals (mouse, joystick, gamepad).
  if(f.appearance_is_present){
    if(f.appearance==0x03C2 || f.appearance==0x03C3 || f.appearance==0x03C4)return false;
    if(f.appearance==0x03C1)return true;
  }
  for(int i=0;i<f.num_uuids16;i++){
    if(ble_uuid_u16(&f.uuids16[i].u)==0x1812)return true;
  }
  return false;
}
static int gap(ble_gap_event *e,void*){
  switch(e->type){
    case BLE_GAP_EVENT_DISC:{
      ble_hs_adv_fields f{};
      if(phase!=SCAN)break;
      bool usable=e->disc.event_type==BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                  e->disc.event_type==BLE_HCI_ADV_RPT_EVTYPE_DIR_IND ||
                  e->disc.event_type==BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
      if(!usable)break;
      bool known=haveSaved && !ble_addr_cmp(&saved,&e->disc.addr);
      int parsed=ble_hs_adv_parse_fields(&f,e->disc.data,e->disc.length_data);
      if(!known){
        // Prefer the previously saved keyboard during the first scan round;
        // if absent (or no saved keyboard), accept any generic BLE HID keyboard.
        if(haveSaved && scanRounds<1)break;
        if(parsed || !isHidKeyboardAdv(f))break;
      }
      candidateName[0]=0;
      if(!parsed && f.name && f.name_len){
        int n=f.name_len;
        while(n && (f.name[n-1]==0||f.name[n-1]==' '))n--;
        if(n>32)n=32;
        memcpy(candidateName,f.name,n);candidateName[n]=0;
      }
      auto addr=e->disc.addr;
      show(CONNECT);ble_gap_disc_cancel();
      int rc=ble_gap_connect(own,&addr,12000,nullptr,gap,nullptr);
      if(rc)show(RETRY,rc);
      break;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
      if(phase==SCAN){++scanRounds;scan();}
      break;
    case BLE_GAP_EVENT_CONNECT:{
      if(e->connect.status){show(RETRY,e->connect.status);break;}
      renewed=false;total=0;
      conn=e->connect.conn_handle;show(PAIR);
      storedKey=false;
      ble_gap_conn_desc d{};
      if(!ble_gap_conn_find(conn,&d)){
        ble_store_key_sec k{};k.peer_addr=d.peer_id_addr;
        ble_store_value_sec v{};
        int r=ble_store_read_peer_sec(&k,&v);
        storedKey=!r && v.ltk_present;
        if(d.sec_state.encrypted){discover();break;}
      }
      chooseBonding();
      int rc=ble_gap_security_initiate(conn);
      if(rc && rc!=BLE_HS_EALREADY)fail(rc);
      break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:{
      ble_sm_io io{};
      io.action=e->passkey.params.action;
      if(io.action==BLE_SM_IOACT_DISP){
        io.passkey=esp_random()%1000000;
        show(PIN,io.passkey);
      }else if(io.action==BLE_SM_IOACT_NUMCMP){
        io.numcmp_accept=1;
      }else if(io.action!=BLE_SM_IOACT_NONE){
        fail(-2);break;
      }
      int rc=ble_sm_inject_io(conn,&io);
      if(rc)fail(rc);
      break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      return renewBond()?BLE_GAP_REPEAT_PAIRING_RETRY:BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_ENC_CHANGE:{
      ble_gap_conn_desc desc{};
      int found=ble_gap_conn_find(conn,&desc);
      if(e->enc_change.status==BLE_HS_HCI_ERR(BLE_ERR_PINKEY_MISSING) && renewBond()){
        int rc=ble_gap_security_initiate(conn);
        if(rc && rc!=BLE_HS_EALREADY)fail(rc);
        break;
      }
      if(!e->enc_change.status && !found && desc.sec_state.encrypted)discover();
      else fail(e->enc_change.status?e->enc_change.status:-6);
      break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
      show(RETRY,e->disconnect.reason);conn=BLE_HS_CONN_HANDLE_NONE;break;
    case BLE_GAP_EVENT_NOTIFY_RX:{
      int len=OS_MBUF_PKTLEN(e->notify_rx.om);
      for(int i=0;i<total;i++)if(chars[i].enabled && chars[i].val==e->notify_rx.attr_handle){
        if(len!=8 && len!=9)break;
        Event ev=Event::report(i,len,micros());
        if(os_mbuf_copydata(e->notify_rx.om,0,len,ev.bytes)!=0 ||
           xQueueSend(events,&ev,0)!=pdTRUE)dropped++;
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

static State ui=INIT;
static char status[64]{};
static CT::I18n::TextId fixedStatus=CT::I18n::TextId::BtStarting;
static int uiValue;
static uint32_t changed;
void startKeyboard(){
  storageOK=prefs.begin("k99probe",false);
  haveSaved=storageOK && prefs.getBytesLength("peer")==sizeof saved &&
    prefs.getBytes("peer",&saved,sizeof saved)==sizeof saved;
  if(haveSaved){
    String n=prefs.getString("name","");
    if(n.length())strlcpy(peerName,n.c_str(),sizeof peerName);
  }
  events=xQueueCreate(queueDepth,sizeof(Event));
  if(!events||nimble_port_init()!=0){
    if(events)vQueueDelete(events);
    events=nullptr;
    fixedStatus=CT::I18n::TextId::BtInitFailed;return;
  }
  ble_hs_cfg.sync_cb=synced;
  ble_hs_cfg.sm_io_cap=BLE_HS_IO_DISPLAY_ONLY;
  ble_hs_cfg.sm_bonding=1;ble_hs_cfg.sm_mitm=1;ble_hs_cfg.sm_sc=1;
  ble_hs_cfg.sm_our_key_dist=ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
  ble_store_config_init();
  ble_hs_cfg.store_status_cb=storeStatus;
  ble_svc_gap_device_name_set("CyberTerm");
  nimble_port_freertos_init(host);
}
const char *keyboardStatus(){
  if(fixedStatus!=CT::I18n::TextId::Count)return CT::I18n::tr(fixedStatus);
  if(ui==PIN)snprintf(status,sizeof status,CT_TEXT(BtPinEnter),uiValue);
  else if(ui==SCAN && lastFailure)snprintf(status,sizeof status,CT_TEXT(BtScan),CT::I18n::tr(names[failedAt.load()]),lastFailure.load());
  else if(ui==READY)snprintf(status,sizeof status,CT_TEXT(BtState),ble_hs_cfg.sm_bonding?CT_TEXT(Ready):CT_TEXT(ReadySession));
  else snprintf(status,sizeof status,CT_TEXT(BtState),CT::I18n::tr(names[ui]));
  return status;
}
const char *keyboardName(){return peerName;}
static uint32_t reportAt;
uint32_t keyboardReportAt(){return reportAt;}
bool keyboardReady(){return ui==READY && phase==READY;}
bool keyboardReconnect(){
  // The existing disconnect handler restarts discovery without deleting bonds.
  return keyboardReady() && !ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM);
}
bool keyboardForget(){
  if(haveSaved){
    ble_store_util_delete_peer(&saved);
    if(storageOK){prefs.remove("peer");prefs.remove("name");}
    haveSaved=false;
  }
  strlcpy(peerName,"BLE HID keyboard",sizeof peerName);
  candidateName[0]=0;scanRounds=0;
  uint16_t handle=conn.load();
  if(handle!=BLE_HS_CONN_HANDLE_NONE){
    return !ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
  }
  if(phase==SCAN)ble_gap_disc_cancel();
  scan();
  return true;
}
unsigned keyboardIntervalUs(){
  ble_gap_conn_desc d{};
  return keyboardReady() && !ble_gap_conn_find(conn,&d)?d.conn_itvl*1250u:0;
}
void keyboardShareRadio(bool share){
  // Give Wi-Fi more airtime during SSH. The keyboard may reject an update.
  unsigned interval=keyboardIntervalUs();
  if(!interval)return;
  ble_gap_upd_params p{};
  p.itvl_min=share?18:6;
  p.itvl_max=share?24:12;
  p.supervision_timeout=400;
  if(interval<p.itvl_min*1250u || interval>p.itvl_max*1250u)
    ble_gap_update_params(conn,&p);
}
bool pollKeyboard(KeySink sink){
  bool dirty=false;
  Event e;
  for(int i=0;i<32 && events && xQueueReceive(events,&e,0)==pdTRUE;i++){
    if(e.length){
      if(keyboardReady()){reportAt=e.at;sink(e.source,e.bytes,e.length);}
      continue;
    }
    sink(0,nullptr,0);
    changed=millis();dirty=true;ui=e.state;
    fixedStatus=CT::I18n::TextId::Count;
    uiValue=e.value;
  }
  // A full queue can lose the disconnect notification. Recover once drained.
  if(events && ui!=RETRY && phase==RETRY && !uxQueueMessagesWaiting(events)){
    sink(0,nullptr,0);ui=RETRY;changed=millis();
    fixedStatus=CT::I18n::TextId::BtRetrying;dirty=true;
  }
  if(ui==RETRY && phase==RETRY && millis()-changed>2000 && conn==BLE_HS_CONN_HANDLE_NONE)scan();
  if((ui==PAIR||ui==PIN||ui==HID) && millis()-changed>60000 && phase==ui)fail(-5);
  if(dropped.exchange(0)){sink(0,nullptr,0);fixedStatus=CT::I18n::TextId::BtInputOverrun;dirty=true;}
  return dirty;
}


