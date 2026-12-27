#include "security.h"
int editek_safe_copy(char *d,size_t cap,const char *s) {
    if(!d || !s || !cap) return 0;
    size_t i=0;
    while(i+1<cap && s[i]) { d[i]=s[i]; ++i; }
    if(s[i]) { d[0]=0; return 0; }
    d[i]=0; return 1;
}
int editek_constant_time_equal(const void *a,const void *b,size_t n) {
    if((!a || !b) && n) return 0;
    const volatile unsigned char *x=(const volatile unsigned char *)a;
    const volatile unsigned char *y=(const volatile unsigned char *)b;
    unsigned char diff=0;
    for(size_t i=0;i<n;++i) diff|=(unsigned char)(x[i]^y[i]);
    return diff==0;
}
void editek_secure_zero(void *memory,size_t n) {
    volatile unsigned char *p=(volatile unsigned char *)memory;
    if(!p) return;
    while(n--) *p++=0;
}
