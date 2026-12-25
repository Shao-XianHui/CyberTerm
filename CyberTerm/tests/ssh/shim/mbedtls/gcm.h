#pragma once
// Windows CNG stands in for the ESP32 mbedTLS API during desktop tests.
#include <bcrypt.h>
enum {MBEDTLS_CIPHER_ID_AES,MBEDTLS_GCM_ENCRYPT};
struct mbedtls_gcm_context { BCRYPT_ALG_HANDLE alg;BCRYPT_KEY_HANDLE key; };
inline void mbedtls_gcm_init(mbedtls_gcm_context *c){
  assert(!BCryptOpenAlgorithmProvider(&c->alg,BCRYPT_AES_ALGORITHM,nullptr,0));
  assert(!BCryptSetProperty(c->alg,BCRYPT_CHAINING_MODE,(PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                            sizeof(BCRYPT_CHAIN_MODE_GCM),0));
}
inline int mbedtls_gcm_setkey(mbedtls_gcm_context *c,int,uint8_t *key,int bits){
  return BCryptGenerateSymmetricKey(c->alg,&c->key,nullptr,0,key,bits/8,0);
}
inline void mbedtls_gcm_free(mbedtls_gcm_context *c){
  BCryptDestroyKey(c->key);BCryptCloseAlgorithmProvider(c->alg,0);
}
inline int gcm(mbedtls_gcm_context *c,bool seal,size_t n,uint8_t *iv,size_t ni,
               const uint8_t *aad,size_t na,uint8_t *tag,size_t nt,uint8_t *p,uint8_t *out){
  BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
  BCRYPT_INIT_AUTH_MODE_INFO(info);
  info.pbNonce=iv;info.cbNonce=ni;info.pbAuthData=(PUCHAR)aad;info.cbAuthData=na;
  info.pbTag=tag;info.cbTag=nt;
  ULONG used=0;
  return (seal?BCryptEncrypt:BCryptDecrypt)(c->key,p,n,&info,nullptr,0,out,n,&used,0);
}
inline int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context *c,int,size_t n,uint8_t *iv,size_t ni,
     const uint8_t *aad,size_t na,uint8_t *p,uint8_t *out,size_t nt,uint8_t *tag){
  return gcm(c,true,n,iv,ni,aad,na,tag,nt,p,out);
}
inline int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *c,size_t n,uint8_t *iv,size_t ni,
     const uint8_t *aad,size_t na,uint8_t *tag,size_t nt,uint8_t *p,uint8_t *out){
  return gcm(c,false,n,iv,ni,aad,na,tag,nt,p,out);
}
