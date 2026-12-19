#include "../components/lib/lvgl/page-slide.h"
#include <cassert>

static uint16_t old_page[480*480], new_page[480*480], row[480];

int main(){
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
