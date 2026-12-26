#pragma once
#include "Operation.h"
#include "../../Networks.h"
namespace CT {
struct Wireless {
  enum class Task { Idle, Scan, Join };
  Task task=Task::Idle;
  Operation op;
  int count=0;

  Result scan(uint32_t now){
    if(op.active())return {Status::Busy,"Wi-Fi busy"};
    if(!Net::scan()){Net::off();return {Status::Failed,"Wi-Fi scan failed"};}
    task=Task::Scan;
    return op.begin(now);
  }
  Result join(const char *ssid,const char *password,uint32_t now){
    if(op.active())return {Status::Busy,"Wi-Fi busy"};
    Net::join(ssid,password,true);
    task=Task::Join;
    return op.begin(now);
  }
  void cancel(){
    op.update(op.serial,Status::Cancelled);
    task=Task::Idle;
    Net::off();
  }
  Net::Event poll(bool allowAuto,uint32_t now){
    auto event=Net::poll(allowAuto && task==Task::Idle);
    if(task==Task::Join){
      if(event==Net::Joined){
        op.update(op.serial,Net::saved?Status::Ok:Status::Unsaved);
      }else if(event==Net::Failed){
        op.update(op.serial,op.expired(now,20000)?Status::Timeout:Status::Failed,
                  "Join failed. Check password and signal.");
      }
    }else if(task==Task::Scan){
      int n=WiFi.scanComplete();
      if(n>=0){
        count=n>255?255:n;
        op.update(op.serial,Status::Ok);
      }else if(n==WIFI_SCAN_FAILED || op.expired(now,16000)){
        Net::off();
        op.update(op.serial,n==WIFI_SCAN_FAILED?Status::Failed:Status::Timeout,
                  n==WIFI_SCAN_FAILED?"Wi-Fi scan failed":"Wi-Fi scan timed out");
      }
    }
    if(!op.active())task=Task::Idle;
    return event;
  }
};
}
