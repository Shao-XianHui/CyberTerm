static bool testAccounts(const string &name){
  if(name=="alias"){
    saveAccount("lab");
    run("alias 1 office");CHECK(Profiles::accountByAlias("office")==0);
    run("alias office");CHECK(Profiles::accountByAlias("office")==-1);
  }else if(name=="alias.limit"){
    saveAccount("lab");
    run("alias 1 "+string(25,'x'),Status::Invalid);CHECK(Profiles::accountByAlias("lab")==0);
    run("alias 1 "+string(24,'y'));CHECK(Profiles::accountByAlias(string(24,'y').c_str())==0);
  }else if(name=="alias.conflict"){
    saveAccount("lab");saveAccount("other","ops");
    run("alias 1 LAB",Status::Invalid);
    CHECK(Profiles::accountByAlias("other")==0);
    Profiles::db.failWrite=true;
    run("alias 1 renamed",Status::Failed);
    CHECK(Profiles::accountByAlias("other")==0);
  }else if(name=="del" || name=="rm"){
    saveAccount("lab");
    run(name=="rm"?"rm /connections/lab":"del lab",Status::Confirm);CHECK(page==Forget && Profiles::ssh.count==1);
    key(28,0,'y');CHECK(!Profiles::ssh.count);
  }else if(name=="del.reorder" || name=="del.cancel"){
    saveAccount("lab");run("del 1",Status::Confirm);
    if(name=="del.reorder"){
      saveAccount("other","ops");key(28,0,'y');
      CHECK(Profiles::ssh.count==2 && Profiles::accountByAlias("other")==0);
    }else{
      key(41,0,0);CHECK(Profiles::ssh.count==1);
    }
  }else if(name=="add" || name=="new"){
    run(name+" -a lab ops@lab.local:2222");
    CHECK(page==Address && !strcmp(alias.text,"lab") && !strcmp(port.text,"2222"));
    CHECK(!Profiles::ssh.count && !Remote::starts);
  }else return false;
  return true;
}
