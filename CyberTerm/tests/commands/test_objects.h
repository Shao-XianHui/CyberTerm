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
