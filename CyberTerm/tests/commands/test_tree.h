#pragma once
static bool testTree(const string &test){
  namespace T=CT::Tree;
  using E=T::Error;
  auto &db=Profiles::db;
  if(test=="tree.paths"){
    saveAccount("Prod");saveAccount("","legacy");
    CHECK(!db.isKey("tree1"));
    Profiles::begin();
    CHECK(!db.isKey("tree1") && T::resolve(0,"Prod")==17 && T::resolve(0,"prod")==-1);
    CHECK(T::mkdir(0,"Prod")==E::Exists && T::mkdir(0,"..")==E::Invalid);
    CHECK(T::mkdir(0,"work/")==E::Ok && T::mkdir(0,"work")==E::Exists);
    int work=T::resolve(0,"/work");
    CHECK(work==1 && T::resolve(work,"..//.././work/")==work && T::resolve(work,"..//.././Work/")==-1);
    CHECK(T::move(17,0,"work")==E::Ok);
    CHECK(T::resolve(work,"./Prod")==17 && T::resolve(0,"Prod")==-1);
    CHECK(T::resolve(work,"Prod/")==-1 && T::resolve(work,"Prod/..")==-1);
    CHECK(T::resolve(work,(string(129,'/')+"Prod").c_str())==-1);
    CHECK(T::mkdir(work,"Prod")==E::Exists && T::mkdir(0,"Prod")==E::Ok);
    CHECK(T::mkdir(work,"sub")==E::Ok && T::move(work,0,"work/sub")==E::Invalid);
    CHECK(T::remove(0)==E::Invalid && T::remove(work)==E::NotEmpty);
    CHECK(T::move(17,0,"/")==E::Exists);
    CHECK(T::rename(18,"Prod")==E::Exists);
    CHECK(T::move(work,0,"Team")==E::Ok);
    Profiles::begin();char path[T::Path];
    CHECK(T::path(17,path) && !strcmp(path,"/Team/Prod"));
    CHECK(T::remove(T::resolve(work,"sub"))==E::Ok);
    CHECK(Profiles::factoryReset() && !T::groups() && !db.isKey("tree1"));
  }else if(test=="tree.capacity"){
    for(int i=0;i<16;i++){
      auto alias="a"+std::to_string(i);
      saveAccount(alias.c_str(),alias.c_str());
      CHECK(T::mkdir(i<4?i:0,("d"+std::to_string(i)).c_str())==E::Ok);
    }
    CHECK(T::groups()==16 && T::mkdir(0,"full")==E::Full);
    CHECK(T::move(1,0,"d4")==E::Invalid && T::resolve(0,"d0")==1);
    CHECK(T::remove(16)==E::Ok && T::mkdir(4,"deep")==E::Invalid);
    CHECK(T::move(17,4,"renamed")==E::Ok && T::parent(17)==4);
    Profiles::Login t{};CHECK(Profiles::ssh.read(0,t) && !Profiles::ssh.put(-1,t));
    Profiles::begin();CHECK(T::resolve(0,"/d0/d1/d2/d3/renamed")==17);
  }else if(test=="tree.power"){
    saveAccount("box");db.writesLeft=0;
    CHECK(T::mkdir(0,"work")==E::Storage);
    Profiles::begin();CHECK(!T::groups() && !db.isKey("tree1"));
    db.writesLeft=-1;CHECK(T::mkdir(0,"work")==E::Ok);
    const auto base=db.bytes;
    for(int cut=0;cut<=2;cut++){
      db.bytes=base;Profiles::begin();db.writesLeft=cut;
      CHECK(T::move(17,0,"work/dev")== (cut<2?E::Storage:E::Ok));
      Profiles::begin();
      CHECK(!T::damaged && T::resolve(0,cut<2?"box":"work/dev")==17);
      Profiles::Login t{};CHECK(Profiles::ssh.read(0,t) && !strcmp(t.password,"test-only"));
    }
    db.writesLeft=0;CHECK(T::remove(17)==E::Storage);
    Profiles::begin();CHECK(T::resolve(0,"work/dev")==17);
    db.writesLeft=1;CHECK(T::remove(17)==E::Ok);
    Profiles::begin();CHECK(!Profiles::ssh.count && !T::damaged);
    db.writesLeft=-1;saveAccount("reuse");Profiles::begin();
    CHECK(T::resolve(0,"reuse")==17 && T::resolve(0,"work/reuse")==-1);
    db.bytes["tree1"][17]^=1;const auto bad=db.bytes;Profiles::begin();
    CHECK(T::damaged && Profiles::accountByAlias("reuse")==0);
    CHECK(T::mkdir(0,"x")==E::Storage && T::remove(17)==E::Storage && db.bytes==bad);
  }else return false;
  return true;
}
