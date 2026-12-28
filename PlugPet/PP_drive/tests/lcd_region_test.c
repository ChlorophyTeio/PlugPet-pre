// Host test: cc -std=c11 -O2 tests/lcd_region_test.c -o lcd_region_test
#include "../main/lcd_region.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum { N=240, CAP=16*N };
static uint16_t pixels[N*N], strip[CAP+1];
static int count;

static void check(int l, int t, int r, int b)
{
    for (int angle=0; angle<360; angle+=90) for (int mask=0; mask<4; ++mask) {
        lcd_region_t a=lcd_region(N,l,t,r,b,angle,mask);
        int w=a.x1-a.x0, hits=0;
        assert(a.x0>=0 && a.x1<=N && a.y0>=0 && a.y1<=N);
        assert(w>0 && !(w%2) && a.y1>a.y0);
        for (int y=a.y0; y<a.y1; ) {
            int rows=a.y1-y;
            if (rows>CAP/w) rows=CAP/w;
            memset(strip,0xff,sizeof(strip));
            lcd_pack(strip,pixels,N,a,y,rows);
            assert(strip[rows*w]==UINT16_MAX);
            for (int i=0; i<rows*w; ++i) {
                int x=strip[i]%N, v=strip[i]/N;
                assert(v<N);
                if (x>=l && x<r && v>=t && v<b) ++hits;
                for (int d=0; d<angle; d+=90) {
                    int old=x;
                    x=N-1-v;
                    v=old;
                }
                if (mask&1) x=N-1-x;
                if (mask&2) v=N-1-v;
                assert(x==a.x0+i%w && v==y+i/w);
            }
            y+=rows;
        }
        assert(hits==(r-l)*(b-t));
        ++count;
    }
}
int main(void)
{
    for(int i=0;i<N*N;++i) pixels[i]=i;
    check(0,0,N,N);
    check(0,0,1,1);
    check(239,239,240,240);
    check(1,0,2,N);
    check(0,239,N,N);
    for(int i=0;i<500;++i) {
        int x=rand()%N,y=rand()%N;
        check(x,y,x+1+rand()%(N-x),y+1+rand()%(N-y));
    }
    printf("%d display cases passed\n",count);
}
