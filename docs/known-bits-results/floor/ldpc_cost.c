/* scratch: CPU of one 50-iteration min-sum decode that does not converge
 * (the stock decode of a failed floor read), on noise LLRs */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "mfsk_ldpc.h"
static double cpu(void){struct timespec t;clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);return t.tv_sec+1e-9*t.tv_nsec;}
int main(void){
  static float llr[1600]; static int out[800]; unsigned s=1; int conv=0;
  mfsk_ldpc_ws_t *ws=mfsk_ldpc_ws_new();
  double t0=cpu();
  for(int k=0;k<200;k++){for(int i=0;i<1600;i++){s=s*1103515245u+12345u; llr[i]=((s>>8)%1000)/100.0f-5.0f;} conv+=mfsk_ldpc_decode_ws(ws,&mfsk_ldpc_8_16,llr,out,50);}
  printf("%.2f ms a decode (200, %d converged)\n",(cpu()-t0)*1000/200,conv);
  return 0;}
