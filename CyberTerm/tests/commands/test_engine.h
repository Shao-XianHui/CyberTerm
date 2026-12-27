static bool testEngine(const string &name){
  if(name=="engine.bounds"){
    run(string(16,'a'),Status::Invalid);
    run("sound on"+string(CT::CommandLimit-7,' '),Status::Invalid);
    CHECK(!Sound::isEnabled());
    run("sound on"+string(56,' '));CHECK(Sound::isEnabled());
    run("unknown",Status::Unknown);
  }else if(name=="engine.overflow"){
    key(0,0,':');
    for(char c:string("sound on")+string(CT::CommandLimit-7,' '))key(0,0,c);
    key(40,0,0);
    CHECK(!Sound::isEnabled() && !CT::History::count() && strstr(hint,"too long"));
  }else if(name=="engine.collision"){
    CT::CommandSpec entries[]={CT::commands.entries[0],CT::commands.entries[1]};
    CT::Registry r{entries,2};CHECK(r.valid());
    entries[1].aliases="h";CHECK(!r.valid());
    entries[1]=entries[0];CHECK(!r.valid());
  }else if(name=="engine.events"){
    CT::Operation op;
    auto id=op.begin(UINT32_MAX-5).operation;
    CHECK(op.expired(8,10));
    CHECK(op.update(id,Status::Cancelled));
    CHECK(!op.update(id,Status::Ok));
    auto next=op.begin(42).operation;
    CHECK(next!=id && !op.update(id,Status::Failed) && op.active());
    CHECK(op.update(next,Status::Ok));
  }else if(name=="help.last" || name=="env.help"){
    run("help");key(77,0,0);
    U8G2 screen;draw(&screen);
    CHECK(screen.text.find("TEXT INPUT")!=string::npos);
    bool visible=false;
    while(helpScroll>0){
      screen.clearBuffer();draw(&screen);
      visible|=screen.text.find(":env ")!=string::npos;
      key(82,0,0);
    }
    CHECK(visible==(name=="env.help"));
  }else if(name=="env.absent"){
    run("env temp",Status::Unknown);
  }else if(name=="env.temp" || name=="env.humidity"){
    auto result=execCommand(name=="env.temp"?"env temp":"env humidity");
    CHECK(result.ok() && result.unit);
    CHECK(result.value==(name=="env.temp"?24:56));
    CHECK(!strcmp(hint,name=="env.temp"?"24 C":"56 %RH"));
  }else if(name=="env.timeout")run("env timeout",Status::Timeout);
  else if(name=="env.unplugged")run("env unplugged",Status::Failed);
  else return false;
  return true;
}
