/* DATAC16's code (H_256_768_22, 128 unused data bits pinned to 1): BP fails -> OSD-2 on BP posterior. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "mpdecode_core.h"
#include "ldpc_codes.h"
#include "ldpc_osd.h"
#ifndef ORD
#define ORD 2   /* OSD order */
#endif
struct c_sub_node { uint16_t index, socket; float message; };
struct c_node { int degree; struct c_sub_node *subs; };
struct v_sub_node { uint16_t index, socket; float message; uint8_t sign; };
struct v_node { int degree; float initial_value; struct v_sub_node *subs; };
void init_c_v_nodes(struct c_node *, int, int, int, uint16_t *, int, int, struct v_node *, int, uint16_t *, int, int, float *);
static uint64_t s = 0x9E3779B97F4A7C15ULL;
static double ur(void){ s^=s<<13; s^=s>>7; s^=s<<17; return (s>>11)*(1.0/9007199254740992.0); }
static double ga(void){ double u=ur()+1e-300,v=ur(); return sqrt(-2*log(u))*cos(2*M_PI*v); }
static double now(void){ struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t); return t.tv_sec+1e-9*t.tv_nsec; }
int main(int argc,char**argv){
  double ebn0=argc>1?atof(argv[1]):1.0; int trials=argc>2?atoi(argv[2]):400;
  struct LDPC l; ldpc_codes_setup(&l,"H_256_768_22");
  int N=l.CodeLength,M=l.NumberParityBits,K=N-M,used=128;
  int shift=(M+l.NumberRowsHcols)-N, H1=1; if(l.NumberRowsHcols==N){H1=0;shift=0;}
  struct c_node *cn=calloc(M,sizeof *cn); struct v_node *vn=calloc(N,sizeof *vn); float *z=calloc(N,sizeof(float));
  init_c_v_nodes(cn,shift,M,l.max_row_weight,l.H_rows,H1,N,vn,l.NumberRowsHcols,l.H_cols,l.max_col_weight,l.dec_type,z);
  int *rs=malloc((M+1)*sizeof(int)), E=0; for(int j=0;j<M;j++) E+=cn[j].degree; int *rc=malloc(E*sizeof(int)); E=0;
  for(int j=0;j<M;j++){ rs[j]=E; for(int i=0;i<cn[j].degree;i++) rc[E++]=cn[j].subs[i].index; } rs[M]=E;
  double t0=now(); ldpc_osd_t *o=ldpc_osd_new(N,M,rs,rc); printf("osd_new %.1f ms, %s\n",1e3*(now()-t0),o?"ok":"NULL"); if(!o)return 1;
  unsigned char ib[256],pb[512],cw[768],out[4*768],pin[768]; float llr[768],post[768],met[4]; uint8_t dec[768];
  double rate=128.0/640, sig=sqrt(1.0/(2*rate*pow(10,ebn0/10)));
  int bpfail=0, osdok=0, osdwrong=0; double tosd=0, tmax=0;
  for(int t=0;t<trials;t++){
    for(int i=0;i<K;i++) ib[i]= i<used ? ur()<0.5 : 1;
    encode(&l,ib,pb); for(int i=0;i<N;i++) cw[i]= i<K?ib[i]:pb[i-K];
    for(int i=0;i<N;i++){ if(i>=used&&i<K){ llr[i]=-100; pin[i]=1; continue;} pin[i]=0; double y=(cw[i]?-1:1)+sig*ga(); llr[i]=(float)(2*y/(sig*sig)); }
    int pcc; run_ldpc_decoder_post(&l,dec,llr,&pcc,post);
    int ok=1; for(int i=0;i<N;i++) if(dec[i]!=cw[i]) {ok=0;break;}
    if(ok && pcc==M) continue;
    bpfail++;
    double a=now(); int n=ldpc_osd_decode(o,post,llr,pin,ORD,4,out,met); double d=now()-a; tosd+=d; if(d>tmax)tmax=d;
    int hit=0; for(int c=0;c<n;c++){ int same=!memcmp(out+c*N,cw,N); if(same){hit=1;break;} }
    if(hit) osdok++; else if(n>0) osdwrong++;
  }
  printf("Eb/N0 %.2f: %d trials, BP failed %d, OSD-2 list of 4 holds the sent codeword in %d (%.0f%%), OSD time mean %.2f ms max %.2f ms\n",
    ebn0,trials,bpfail,osdok,bpfail?100.0*osdok/bpfail:0,bpfail?1e3*tosd/bpfail:0,1e3*tmax);
  return 0;}
