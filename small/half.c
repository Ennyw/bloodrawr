/* Half-float helpers the compiler calls by name. Integer only, ABI: _Float16 in xmm0. */
typedef unsigned int u; typedef unsigned short h;
_Float16 __truncsfhf2(float f){ union{float f;u i;}v={f}; u s=(v.i>>16)&0x8000,e=(v.i>>23)&255,m=v.i&0x7fffff,r;
 if(e==255) r=0x7c00|(m?0x200|(m>>13):0);
 else { int x=(int)e-112; if(x>=31) r=0x7c00; else if(x<=0){ if(x<-10) r=0; else { m|=0x800000; int k=14-x; r=m>>k; u rem=m&((1u<<k)-1),half=1u<<(k-1); if(rem>half||(rem==half&&(r&1))) r++; } }
 else { r=((u)x<<10)|(m>>13); u rem=m&0x1fff; if(rem>0x1000||(rem==0x1000&&(r&1))) r++; } }
 union{h i;_Float16 f;}o={(h)(s|r)}; return o.f; }
float __extendhfsf2(_Float16 g){ union{_Float16 f;h i;}v={g}; u s=(u)(v.i&0x8000)<<16,e=(v.i>>10)&31,m=v.i&0x3ff,r;
 if(e==31) r=0x7f800000|(m<<13); else if(e) r=((e+112)<<23)|(m<<13); else if(!m) r=0; else { e=113; while(!(m&0x400)){m<<=1;e--;} r=(e<<23)|((m&0x3ff)<<13); }
 union{u i;float f;}o={s|r}; return o.f; }
