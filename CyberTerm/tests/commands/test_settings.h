static bool testSettings(const string &name){
  if(name=="sound"){
    run("sound on");CHECK(Sound::isEnabled() && Profiles::soundEnabled());
    run("sound off");CHECK(!Sound::isEnabled() && !Profiles::soundEnabled());
    run("sound off");CHECK(!Sound::isEnabled());
    run("sound toggle");CHECK(Sound::isEnabled());
  }else if(name=="sound.storage"){
    run("sound on");
    Profiles::db.failWrite=true;
    run("sound off",Status::Unsaved);
    CHECK(Sound::isEnabled() && Profiles::soundEnabled());
    Profiles::db.failWrite=false;
    run("sound off");
    Launcher::begin(nullptr);CHECK(!Sound::isEnabled());
  }else if(name=="sound.invalid"){
    run("sound invalid",Status::Invalid);
    CHECK(!Sound::isEnabled() && !Profiles::db.isKey("snd1"));
  }else if(name=="sound.menu"){
    page=Settings;
#if CT_FEATURE_SSHD
    key(35,0,'6');CHECK(page==MoreSettings);
#else
    key(34,0,'5');CHECK(page==MoreSettings);
#endif
    key(30,0,'1');
    CHECK(Sound::isEnabled() && Profiles::soundEnabled() && Sound::playCount==1);
    run("sound off");CHECK(!Sound::isEnabled() && !Profiles::soundEnabled());
  }else if(name=="lock.unset"){
    run("lock",Status::Denied);CHECK(page==Home);
  }else if(name=="lock" || name=="pin.denied"){
    CHECK(Profiles::savePin("4821"));
    run("lock");CHECK(page==PinUnlock);
    if(name=="pin.denied"){
      run("sound on",Status::Denied);CHECK(!Sound::isEnabled());
      for(int i=0;i<3;++i){
        for(char c:string("1234"))key(0,0,c);
        key(40,0,0);
      }
      CHECK(page==PinUnlock && pinLockUntil && !*secret.text);
      fakeTime+=5001;poll();
      for(char c:string("4821"))key(0,0,c);
      key(40,0,0);CHECK(page==Home);
    }
  }else return false;
  return true;
}
