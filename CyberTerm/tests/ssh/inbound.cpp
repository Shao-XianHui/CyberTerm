// Local-only server fixture. One process exercises failure and recovery.
#include <winsock2.h>
#include <cassert>
#include <cstdio>
#include <libssh/libssh.h>
#include "../../experiments/ssh-reuse/CtSshProbe.h"

int main() {
  using CT::Ssh::Lease;
  WSADATA ws{};
  assert(WSAStartup(MAKEWORD(2,2), &ws)==0);
  Lease keys;
  assert(keys.acquire(false)==Lease::Result::Ok);
  ssh_key host=nullptr, user=nullptr;
  char pub[256]{};
  assert(std::scanf("%255s",pub)==1);
  assert(ssh_pki_import_pubkey_base64(pub,SSH_KEYTYPE_ED25519,&user)==SSH_OK);
  assert(ssh_pki_generate(SSH_KEYTYPE_ED25519,0,&host)==SSH_OK);
  char *hostPub=nullptr;
  assert(ssh_pki_export_pubkey_base64(host,&hostPub)==SSH_OK);
  socket_t listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
  assert(listener!=INVALID_SOCKET);
  sockaddr_in addr{};
  addr.sin_family=AF_INET;
  addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
  int len=sizeof addr;
  assert(bind(listener,reinterpret_cast<sockaddr*>(&addr),len)==0);
  assert(getsockname(listener,reinterpret_cast<sockaddr*>(&addr),&len)==0);
  assert(listen(listener,1)==0);
  std::printf("%u %s\n",unsigned(ntohs(addr.sin_port)),hostPub);
  std::fflush(stdout);
  ssh_string_free_char(hostPub);
  CtProbe::Auth inquiry{user};
  assert(CtProbe::checkKey(nullptr,"ct",user,SSH_PUBLICKEY_STATE_NONE,&inquiry)==SSH_AUTH_SUCCESS);
  assert(!inquiry.signedIn && !CtProbe::openSession(nullptr,&inquiry));
  assert(CtProbe::checkKey(nullptr,"ct",user,SSH_PUBLICKEY_STATE_WRONG,&inquiry)==SSH_AUTH_DENIED);
  assert(!inquiry.signedIn);
  const int expected[]={-1,1,1,0,0};
  for(int result:expected){
    socket_t fd=accept(listener,nullptr,nullptr);
    assert(fd!=INVALID_SOCKET);
    assert(ct_ssh_probe(fd,host,user)==result);
    int opt=0, n=sizeof opt;
    assert(getsockopt(fd,SOL_SOCKET,SO_TYPE,reinterpret_cast<char*>(&opt),&n)==SOCKET_ERROR);
    assert(WSAGetLastError()==WSAENOTSOCK);
  }
  closesocket(listener);
  ssh_key_free(user);
  ssh_key_free(host);
  keys.reset();
  WSACleanup();
  return 0;
}
