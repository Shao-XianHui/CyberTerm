static bool testNetwork(const string &name){
  if(name=="wifi.cancel"){
    run("wifi scan",Status::Pending);
    key(41,0,0);poll();
    CHECK(page==Wireless && Net::state==Net::Off);
    run("wifi on");CHECK(!Net::online());
  }else if(name=="wifi.timeout" || name=="wifi.failed"){
    WiFi.scanResult=name=="wifi.timeout"?-1:WIFI_SCAN_FAILED;
    auto scan=execCommand("wifi scan");
    CHECK(scan.status==Status::Pending);
    fakeTime+=16001;poll();
    CHECK(page==Notice && Net::state==Net::Off);
    CHECK(operationResult(scan.operation).status==
          (name=="wifi.timeout"?Status::Timeout:Status::Failed));
    WiFi.scanResult=1;poll();CHECK(page==Notice);
  }else if(name=="wifi.join"){
    run("wifi scan",Status::Pending);poll();CHECK(page==Networks);
    key(40,0,0);CHECK(page==WifiPass);
    for(char c:string("example-test"))key(0,0,c);
    key(40,0,0);CHECK(page==Joining && !*secret.text);
    poll();CHECK(page==Network && Net::online());
  }else if(name=="bt.confirm"){
    run("bt reconnect",Status::Confirm);CHECK(page==Reconnect);
    key(28,0,'y');CHECK(page==Bluetooth);
    run("bt forget",Status::Confirm);CHECK(page==ForgetBt);
    key(41,0,0);CHECK(page==Bluetooth);
  }else if(name=="ssh.verify"){
    onlineWifi();
    auto request=execCommand("ssh ops@fresh.local");
    CHECK(request.status==Status::Pending);
    Remote::current=Remote::CheckKey;poll();
    CHECK(page==Verify && operationResult(request.operation).status==Status::Confirm);
    key(40,0,0);CHECK(page==Verify && Remote::current==Remote::CheckKey);
    key(41,0,0);Remote::current=Remote::Finished;poll();
    CHECK(operationResult(request.operation).status==Status::Cancelled && !Profiles::ssh.count);
  }else if(name=="ssh.offline"){
    run("ssh demo@lab.local",Status::Denied);CHECK(!Remote::starts);
  }else if(name=="ssh" || name=="connect" || name.rfind("ssh.",0)==0){
    onlineWifi();
    saveAccount("lab");
    if(name=="ssh.changed"){
      Profiles::Login rec{};
      CHECK(Profiles::ssh.read(0,rec));rec.finger[9]='X';
      CHECK(Profiles::ssh.put(0,rec));
    }
    auto login=execCommand(name=="connect"?"connect lab":"ssh lab");
    CHECK(login.status==Status::Pending && login.operation);
    CHECK(page==Connecting && Remote::starts==1);
    if(name=="ssh.cancel" || name=="ssh.timeout"){
      if(name=="ssh.cancel")key(41,0,0);
      else{fakeTime+=30001;poll();}
      CHECK(page==Closing && Remote::cancels==1 && !Remote::finishes);
      Remote::current=Remote::CheckKey;poll();CHECK(page==Closing);
      Remote::current=Remote::Finished;poll();poll();CHECK(Remote::finishes==1);
      CHECK(operationResult(login.operation).status==(name=="ssh.cancel"?Status::Cancelled:Status::Timeout));
      run("ssh lab",Status::Pending);CHECK(Remote::starts==2);
      CHECK(operationResult(login.operation).status==Status::Unknown);
      return true;
    }
    Remote::current=Remote::CheckKey;poll();
    if(name=="ssh.changed"){
      CHECK(page==Closing && Remote::cancels==1);
      Remote::current=Remote::Finished;poll();CHECK(strstr(message,"blocked"));
      CHECK(operationResult(login.operation).status==Status::Denied);
      return true;
    }
    CHECK(page==Login && Remote::current==Remote::SigningIn);
    Remote::current=Remote::Online;poll();CHECK(page==Shell && remote);
    CHECK(operationResult(login.operation).ok());
    if(name=="ssh.busy"){
      key(69,0,0);
      run("wifi off",Status::Busy);CHECK(Net::online());
      run("ssh lab",Status::Busy);CHECK(Remote::starts==1);
      run("bt forget",Status::Busy);CHECK(page==Settings);
    }
    if(name=="ssh.locked"){
      CHECK(Profiles::savePin("4821"));key(69,0,0);run("lock");
      CHECK(page==PinUnlock);
      keyboardLost();CHECK(page==PinUnlock);
    }
    Remote::current=Remote::Finished;poll();
    CHECK(!remote && Remote::finishes==1);
    if(name=="ssh.locked")CHECK(page==PinUnlock && unlockTarget==Home);
    else CHECK(page==Disconnected);
  }else return false;
  return true;
}
