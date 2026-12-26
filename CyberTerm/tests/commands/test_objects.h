#pragma once
static bool testObjects(const string &name){
  namespace T=CT::Tree;
  namespace S=CT::Storage;
  using Domain=CT::Namespace;
  if(name=="ct" || name=="cd" || name=="pwd"){
    run("ct");CHECK(page==Accounts);
    run("mkdir work");run("cd WORK");
    CHECK(!strcmp(execCommand("pwd").message,"/work"));
    run("cd missing",Status::Failed);CHECK(ctDir==1);
    run("cd /");CHECK(!ctDir);
  }else if(name=="objects.shell"){
    sdSetupHome();saveAccount("box");run("shell");
    auto sh=[](const char *s){return execShellLine(s);};
    CHECK(sh("mkdir work").ok() && sh("mv box work").ok());
    CHECK(sh("rm box").status==Status::Failed);
    CHECK(sh("cd work").ok() && !strcmp(sh("pwd").message,"/work"));
    CHECK(sh("ls").ok() && shellScreenText().find("box")!=string::npos);
    CHECK(sh("sd").ok() && shellDomain==Domain::SD && sh("mkdir work").ok());
    CHECK(sh("cd work").ok() && sh("touch box").ok());
    CHECK(sh("mv box \"file one\"").ok() && sh("mv \"file one\" box").ok());
    CHECK(!sh("mv \"box broken").ok() && !sh("rm box/").ok());
    CHECK(sh("add denied").status==Status::Denied);
    CHECK(sh("rm box").status==Status::Confirm && page==SdDeleteConfirm);
    S::unmount();viText("y");CHECK(S::sim().files.count("work/box"));
    CHECK(shellDomain==Domain::CT);
    CHECK(sh("sd").ok() && sh("rm box").status==Status::Confirm);viText("y");
    CHECK(!S::sim().files.count("work/box") && Profiles::ssh.count==1);
    CHECK(sh("exit").ok() && page==LocalShellPage && shellDomain==Domain::CT);
    CHECK(!strcmp(sh("pwd").message,"/work"));
    CHECK(sh("sd").ok() && !strcmp(sh("pwd").message,"/work"));
    viText("\x04");CHECK(page==LocalShellPage && shellDomain==Domain::CT);
    CHECK(sh("rm box").status==Status::Confirm);viText("n");CHECK(Profiles::ssh.count==1);
    CHECK(sh("rm box").status==Status::Confirm);
    CHECK(T::remove(17)==T::Error::Ok);saveAccount("new");viText("y");
    CHECK(Profiles::accountByAlias("new")==0);
  }else if(name=="objects.count"){
    for(int i=0;i<12;i++)run("mkdir g"+std::to_string(i));
    run("ct");viText("10j");CHECK(row==10);
    viText("10k");CHECK(row==0);
    viText("10G");CHECK(row==9);
    viText("50%");CHECK(row==5);
    viText("9999j");CHECK(row==11);
    viText("101%");CHECK(row==11);
    viText("99999");CHECK(strstr(hint,"9999"));
    viText("10dd");CHECK(page==Accounts && T::groups()==12);
    viText("10i3o");CHECK(page==Accounts);
    viText("23");U8G2 screen;draw(&screen);CHECK(screen.text.find("23")!=string::npos);
    viText("\x1b");CHECK(page==Accounts);
    viText("ggl");CHECK(ctDir==1);
    viText("dd");CHECK(page==Accounts && T::groups()==12);
    viText("h");CHECK(!ctDir && row==0);
    viText("i\x15work\r");CHECK(T::resolve(0,"work")==1 && row==11);
    viText("l");run("add demo");CHECK(page==Address && !strcmp(alias.text,"demo"));
    viText("\x1b");run("mkdir sub");viText("G");
    viText("l");CHECK(ctDir!=1);viText("h");CHECK(ctDir==1 && row==1);
    viText("dd");CHECK(page==Forget);viText("y");CHECK(T::groups()==12);
    viText("10");key(69,0,0);run("ct");viText("o");CHECK(page==Address);
  }else if(name=="objects.viewer"){
    sdSetupHome();S::simPut("cyberterm/f","a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n");
    run("sd ~");viText("gg");CHECK(sdRow==-1);
    viText("dd");CHECK(page==SdBrowser);
    viText("2Gl");CHECK(page==SdViewer);
    viText("10G");CHECK(viewOffset==18);viText("50%");CHECK(viewOffset==8);
    viText("10k");CHECK(!viewOffset);viText("10j");CHECK(viewOffset==18);
    viText("q");S::simPut("cyberterm/large",string(5000,'X').c_str());
    run("view large");viText("50%");CHECK(!viewOffset && strstr(hint,"NG"));
    viText("100G");CHECK(viewOffset==32*46);for(int i=0;i<4;i++)poll();
    CHECK(viewOffset==99*46);
  }else if(name=="objects.sessions"){
    onlineWifi();saveAccount("a","a");saveAccount("b","b");
    openFakeSsh("a");openFakeSsh("b");key(69,0,0);run("ps");CHECK(page==Sessions);
    viText("2G50%\r");CHECK(page==Shell && fgSlot==0);
  }else if(name=="objects.ssh"){
    sdSetupHome();onlineWifi();saveAccount("prod");
    run("mkdir work");run("mv prod work");run("cd work");
    run("ssh /missing",Status::Failed);
    run("shell");CHECK(execShellLine("sd").ok());
    CHECK(execShellLine("ssh ./prod").status==Status::Pending && !strcmp(alias.text,"prod"));
    run("mkdir denied",Status::Busy);run("add wrong",Status::Busy);
  }else return false;
  return true;
}
