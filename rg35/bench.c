#include "../megachess.h"
static inline int sys3(int n,int a,int b,int c){register int r7 __asm__("r7")=n;register int r0 __asm__("r0")=a,r1 __asm__("r1")=b,r2 __asm__("r2")=c;__asm__ volatile("svc 0":"+r"(r0):"r"(r7),"r"(r1),"r"(r2):"memory");return r0;}
static void pr(const char *s, unsigned v){char b[40];int n=0,i;char t[12];int k=0;while(s[n])b[n]=s[n],n++;if(!v)t[k++]='0';while(v){t[k++]='0'+v%10;v/=10;}for(i=k-1;i>=0;i--)b[n++]=t[i];b[n++]='\n';sys3(4,1,(int)b,n);}
void cmain(void){
  MC_Move m; int lv;
  for(lv=3;lv<=4;lv++){
    init_engine(lv);
    mc_set_node_scale(10);   /* node budget x10 */
    m=get_ai_move();
    pr("level",lv); pr("nodes",mc_last_nodes); pr("depth",mc_last_depth); pr("move",m.from*64+m.to);
  }
  sys3(248,0,0,0);
}
__asm__(".text\n.global _start\n_start:\n bic sp, sp, #7\n bl cmain\n");
