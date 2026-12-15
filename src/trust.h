/* Observe the peer chain without changing BearSSL's validation result. */
#include <wincrypt.h>
static int diagnosing;
static br_x509_class observer;
static BYTE peer_der[16384];
static size_t peer_len;
static void peer_start(const br_x509_class **ctx,uint32_t len){
    peer_len=0;
    br_x509_minimal_vtable.start_cert(ctx,len);
}
static void peer_chunk(const br_x509_class **ctx,const unsigned char *p,size_t len){
    if(len<=sizeof peer_der-peer_len){memcpy(peer_der+peer_len,p,len);peer_len+=len;}
    br_x509_minimal_vtable.append(ctx,p,len);
}
static void peer_end(const br_x509_class **ctx){
    br_x509_minimal_vtable.end_cert(ctx);
    PCCERT_CONTEXT cert=CertCreateCertificateContext(X509_ASN_ENCODING,peer_der,peer_len);
    if(cert){
        for(int i=0;i<2;i++){
            wchar_t name[256]={0};
            CertGetNameStringW(cert,CERT_NAME_SIMPLE_DISPLAY_TYPE,i?CERT_NAME_ISSUER_FLAG:0,NULL,name,256);
            for(wchar_t *p=name;*p;p++)if(*p<32)*p=' ';
            char *s=utf(name);display(i?"  ->  ":"  ");display(s);free(s);
        }
        display("\n");
        CertFreeCertificateContext(cert);
    }
}
static void observe(br_x509_minimal_context *ctx){
    observer=br_x509_minimal_vtable;
    observer.start_cert=peer_start;observer.append=peer_chunk;observer.end_cert=peer_end;
    ctx->vtable=&observer;
}
