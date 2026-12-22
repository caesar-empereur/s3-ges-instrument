#include "../components/lib/lvgl/page-slide.h"
#include <cassert>
#include "../components/lib/lvgl/menu-slide.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

static uint16_t old_page[480*480], new_page[480*480], row[480];

static uint16_t panel[480*480], strip[12*480];
static void test_menu(bool back,bool dark){
    using namespace menu_slide;
    for(int y=0;y<480;y++)for(int x=0;x<480;x++){
        int p=y*480+x;
        bool active=y>=184 && y<296 && x>=97 && x<383;
        bool side=(abs(y-80)<34 || abs(y-400)<34) && x>=135 && x<345;
        old_page[p]=active || side ? p%65534+1 : 0;
        new_page[p]=(y>=104 && y<=379 && (abs(x-144)<10 || abs(x-336)<10))
            || (y>=30 && y<=66 && abs(x-240)<80) ? 0xffff : dark ? 0x1060:0;
    }
    old_page[479]=new_page[479*480+1]=0xf00;
    Image a,b;
    a.scan(old_page);
    b.scan(new_page);
    memcpy(panel,new_page,sizeof panel);
    Image converted;
    converted.prepare(panel);
    for(int i=0;i<480*480;i++)
        assert(panel[i]==uint16_t((new_page[i]<<8)|(new_page[i]>>8)));
    assert(!memcmp(converted.occupied,b.occupied,sizeof b.occupied));
    converted.prepare(panel);
    assert(!memcmp(panel,new_page,sizeof panel) && converted.background==b.background);
    memcpy(panel,old_page,sizeof panel);
    int sent=0;
    for(int t=1;t<=frame_count;t++){
        auto before=pose(t-1,back), now=pose(t,back);
        assert(abs(now.x)<=36 && now.light>=0 && now.light<=32);
        if(before.incoming==now.incoming) assert(abs(before.x-now.x)<=10);
        View view{old_page,new_page,a,b,before,now};
        for(int band=0;band<bands;band++){
            uint32_t mask=view.damage(band);
            while(mask){
                int x;
                int w=next_run(mask,x);
                assert(x>=0 && w>0 && x+w<=480 && x%2==0 && w%2==0);
                view.copy(strip,band*rows,x,w);
                remember(panel,strip,x,band*rows,w,rows);
                sent+=w*rows;
            }
        }
        const uint16_t *src=now.incoming?new_page:old_page;
        for(int i=0;i<480*480;i++){
            int x=i%480;
            int sx=x-now.x;
            uint16_t target=sx<0 || sx>=480 ? src[0]:src[i-now.x];
            auto rgb=[](uint16_t c){return uint16_t((c>>8)|(c<<8));};
            int mixed=0;
            for(int shift:{0,5,11}){
                int mask=shift==5?63:31;
                int fg=(rgb(target)>>shift)&mask, bg=(rgb(src[0])>>shift)&mask;
                mixed|=((fg*now.light+bg*(32-now.light))/32)<<shift;
            }
            assert(panel[i]==(i<36*480?src[i]:rgb(mixed)));
        }
    }
    assert(!memcmp(panel,new_page,sizeof panel));
    assert(sent<14*480*480/2);
    printf("back=%d dark=%d pixels=%d%%\n",back,dark,100*sent/(14*480*480));
}

int main(){
    for(int flags=0;flags<4;flags++) test_menu(flags&1,flags&2);
    for(int i=0;i<480*480;i++){
        old_page[i]=i%32768;
        new_page[i]=old_page[i]+32768;
    }
    for(int duration=450;duration<=500;duration+=50){
        int last=0;
        for(int t=0;t<=duration+50;t++){
            int d=slide_distance(t,duration);
            assert(d>=last && d<=480 && d%2==0);
            if(!t) assert(d==0);
            if(t>=duration) assert(d==480);
            last=d;
        }
    }
    for(int pause=0;pause<=50;pause++){
        int prev=0;
        for(int ms=0;ms<=550;ms++){
            if(ms>=200 && ms<200+pause) continue;
            int d=reveal_next(ms,prev);
            assert(d==prev || d==prev+2);
            assert(d<=480);
            prev=d;
        }
        assert(prev==480);
    }
    for(int d=0;d<=480;d+=2){
        for(int y=0;y<480;y++){
            menu_row(row,old_page,new_page,d,y);
            for(int x=0;x<480;x++)
                assert(row[x]==(y+d<480 ? old_page[y*480+x] : new_page[(y+d-480)*480+x]));
        }
    }
    static uint16_t dma[12*480];
    for(int dir=0;dir<2;dir++){
        for(int step=2;step<=480;step+=2){
            int writes[480]={};
            int previous=0;
            while(previous<480){
                int d=previous+step;
                if(d>480) d=480;
                while(previous<d){
                    RevealBand band(static_cast<PageSlide>(dir),previous,d,12);
                    assert(band.width>0 && band.width<=12 && !(band.width%2));
                    assert(band.x>=0 && band.x+band.width<=480 && !(band.x%2));
                    assert(dir ? band.x==previous : band.x+band.width==480-previous);
                    band.copy(dma,new_page);
                    for(int x=0;x<band.width;x++){
                        ++writes[band.x+x];
                        for(int y=0;y<480;y++)
                            assert(dma[y*band.width+x]==new_page[y*480+band.x+x]);
                    }
                    previous+=band.width;
                }
            }
            for(int count:writes) assert(count==1);
        }
    }
}
