#pragma once
// Independent v1 writer with the frozen 332-byte login layout. Also sign
// invalid v2 trees so validation is exercised *after* GCM authentication.
static string fixtureBackup(int version,int bad=0){
  namespace B=CT::Backup;
  B::Header h{};
  memcpy(h.magic,"CTBK",4);h.formatVer=version;h.sshCount=version==1;
  strcpy(h.fwVersion,"V1.9.2");h.reserved[0]=1;
  h.payloadLen=4+(version==1?332:CT::Tree::Encoded);
  string plain(h.payloadLen,0);plain[1]=5;
  if(version==1){
    char *t=plain.data()+4;
    t[0]=1;strcpy(t+4,"host");strcpy(t+101,"user");strcpy(t+150,Remote::fingerprint());
    strcpy(t+206,"fake");t[304]=22;strcpy(t+306,"legacy");
  }else{
    CT::Tree::Layout tree{};
    strcpy(tree.groups[0].name,"work");
    if(bad==1)tree.groups[0].parent=1;
    if(bad==2)tree.groups[0].parent=2;
    if(bad==3)tree.parents[0]=1;
    CT::Tree::encode(tree,(uint8_t*)plain.data()+4);
  }
  uint8_t key[32]{},input[48]{};
  esp_fill_random(h.salt,16);esp_fill_random(h.nonce,12);
  memcpy(input,h.salt,16);memcpy(input+16,"fixture",7);
  Profiles::sha256(input,23,key);
  for(int i=0;i<4096;i++){
    memcpy(input,key,32);memcpy(input+32,h.salt,16);Profiles::sha256(input,48,key);
  }
  string blob(sizeof h+h.payloadLen+16,0);
  auto *bytes=(uint8_t*)blob.data();memcpy(bytes,&h,sizeof h);
  mbedtls_gcm_context g{};
  mbedtls_gcm_init(&g);
  CHECK(!mbedtls_gcm_setkey(&g,MBEDTLS_CIPHER_ID_AES,key,256));
  CHECK(!mbedtls_gcm_crypt_and_tag(&g,MBEDTLS_GCM_ENCRYPT,plain.size(),h.nonce,12,
        bytes,sizeof h,(uint8_t*)plain.data(),bytes+sizeof h,16,bytes+sizeof h+plain.size()));
  mbedtls_gcm_free(&g);
  return blob;
}
static bool testRestore(const string &name){
  namespace T=CT::Tree;
  namespace B=CT::Backup;
  using R=B::Status;
  const char *p="cyberterm/backups/safe.ctbak";
  auto &db=Profiles::db;
  auto &identity=Profiles::nameDb;
  if(name=="backup.compat"){
    sdSetupHome();saveAccount("old");run("shell");
    CHECK(execShellLine("cd /connections").ok() && execShellLine("mkdir dir").ok() && execShellLine("cd dir").ok() && execShellLine("exit").ok());
    run("hostname Keep");
    const auto before=db.bytes;
    auto &file=CT::Storage::sim().files[p];
    for(int i=1;i<=3;i++){
      file=fixtureBackup(2,i);
      CHECK(B::load(p,"fixture")==R::InvalidFile && db.bytes==before);
    }
    file=fixtureBackup(1);file.pop_back();
    CHECK(B::load(p,"fixture")==R::InvalidFile && db.bytes==before);
    file=fixtureBackup(1);file[4]=9;
    CHECK(B::load(p,"fixture")==R::UnsupportedVersion && db.bytes==before);
    file=fixtureBackup(1);file[29]=17;
    CHECK(B::load(p,"fixture")==R::InvalidFile && db.bytes==before);
    file=fixtureBackup(1);run("load safe",Status::Confirm);typePass("fixture");
    CHECK(ctDir==0 && !T::groups() && T::resolve(0,"legacy")==17);
    CHECK(!strcmp(Profiles::deviceName,"Keep") && CT::I18n::saved()==CT::I18n::Language::SimplifiedChinese);
    Profiles::begin();CHECK(!T::damaged && Profiles::accountByAlias("legacy")==0);
    CHECK(Profiles::factoryReset() && !Profiles::ssh.count && db.other.empty());
    identity.bytes["bank1"]=string(1,3);Profiles::begin();
    CHECK(!Profiles::ready && Profiles::hasPin() && !Profiles::verifyPin("1234"));
  }else if(name=="backup.power"){
    sdSetupHome();saveAccount("work","alice");saveAccount("home","bob");
    run("shell");
    CHECK(execShellLine("cd /connections").ok() && execShellLine("mkdir team").ok() && execShellLine("mv work team").ok() && execShellLine("exit").ok());
    run("set sound");run("set language=zh_CN");
    CHECK(Profiles::savePin("1234"));
    CHECK(B::save(p,version,0,"fixture")==R::Ok);
    CHECK(B::save(p,version,0,"other")==R::StorageErr);
    CHECK(Profiles::factoryReset());saveAccount("prior");run("hostname Keep");
    const auto before=db.bytes;
    bool done=false;
    for(int cut=-1;cut<30;cut++){
      db.writesLeft=cut;identity.failWrite=cut<0;
      R r=B::load(p,"fixture");
      db.writesLeft=-1;identity.failWrite=false;
      Profiles::begin();
      CHECK(!T::damaged && !strcmp(Profiles::deviceName,"Keep"));
      if(r==R::Ok){
        CHECK(cut>7 && Profiles::ssh.count==2 && Profiles::verifyPin("1234"));
        CHECK(T::resolve(0,"team/work")>16 && T::resolve(0,"home")>16);
        CHECK(Profiles::soundEnabled() && CT::I18n::saved()==CT::I18n::Language::SimplifiedChinese);
        done=true;break;
      }
      CHECK(r==R::NvsError && db.bytes==before && !Profiles::hasPin());
      CHECK(Profiles::accountByAlias("prior")==0 && !Profiles::soundEnabled());
    }
    CHECK(done);
    CHECK(B::load(p,"fixture")==R::Ok && Profiles::bank==0 && T::resolve(0,"team/work")>16);
  }else return false;
  return true;
}
