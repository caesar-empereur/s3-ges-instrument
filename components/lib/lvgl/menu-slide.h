#pragma once
#include <stdint.h>
#include <string.h>

// One bit per 16 x 12 tile. Only the two snapshots live in PSRAM.
// The panel keeps unchanged tiles, including flat areas of non-black pages.
namespace menu_slide {
constexpr int width=480, rows=12, tile=16, bands=width/rows;
constexpr uint32_t all=(1u<<(width/tile))-1;
inline void remember(uint16_t *cache,const uint16_t *src,int x,int y,int w,int h){
    for(int i=0;i<h;i++) memcpy(cache+(y+i)*width+x,src+i*w,w*2);
}

struct Image {
    uint32_t occupied[bands];
    uint16_t background;

    // Fuse byte swapping and occupancy detection into a single PSRAM pass.
    void prepare(uint16_t *src){
        background=uint16_t((src[0]>>8)|(src[0]<<8));
        const uint32_t flat=src[0]*0x10001u;
        for(int b=0;b<bands;b++){
            uint32_t mask=0;
            for(int y=0;y<rows;y++){
                for(int x=0;x<width;x+=tile){
                    uint32_t diff=0;
                    for(int i=0;i<tile;i+=2){
                        uint32_t pair;
                        memcpy(&pair,src+i,4);
                        diff|=pair^flat;
                        pair=((pair&0xff00ff00u)>>8)|((pair&0x00ff00ffu)<<8);
                        memcpy(src+i,&pair,4);
                    }
                    if(diff) mask|=1u<<(x/tile);
                    src+=tile;
                }
            }
            occupied[b]=mask;
        }
    }
    void scan(const uint16_t *src){
        background=src[0];
        const uint32_t flat=background*0x10001u;
        for(int b=0;b<bands;b++){
            uint32_t mask=0;
            for(int y=0;y<rows;y++){
                auto *line=src+(b*rows+y)*width;
                for(int x=0;x<width;x+=tile){
                    const uint32_t bit=1u<<(x/tile);
                    if(mask&bit) continue;
                    for(int i=0;i<tile;i+=2){
                        uint32_t pair;
                        memcpy(&pair,line+x+i,sizeof pair);
                        if(pair!=flat){ mask|=bit; break; }
                    }
                }
            }
            occupied[b]=mask;
        }
    }
};

inline uint32_t shifted(uint32_t mask,int pixels){
    unsigned distance=pixels<0?-pixels:pixels;
    unsigned n=distance/tile;
    // Cover both touched tiles when the step is not tile aligned.
    if(pixels<0){
        mask>>=n;
        if(distance%tile) mask|=mask>>1;
    }else{
        mask<<=n;
        if(distance%tile) mask|=mask<<1;
    }
    return mask&all;
}
// Keep sharp text on integer positions. Fade through the page background
// instead of drawing two overlapping sets of labels. Entry and back mirror.
struct Pose {
    int x,light;
    bool incoming;
};
constexpr int frame_count=14;
inline Pose pose(int frame,bool back){
    static constexpr int positions[]={0,-2,-4,-8,-14,-20,-28,-36,36,26,18,12,6,2,0};
    static constexpr int light[]={32,31,29,26,22,16,10,5,6,12,18,24,28,31,32};
    return {back?-positions[frame]:positions[frame],light[frame],frame>7};
}

inline uint32_t expand(uint16_t wire){
    uint32_t v=uint16_t((wire>>8)|(wire<<8));
    return (v|(v<<16))&0x07e0f81fu;
}
inline uint16_t shade(uint16_t wire,uint32_t base,unsigned light){
    uint32_t v=((expand(wire)*light+base)>>5)&0x07e0f81fu;
    v=uint16_t(v|(v>>16));
    return uint16_t((v>>8)|(v<<8));
}

struct View {
    const uint16_t *src;
    const Image &prior,&current;
    Pose before,now;
    View(const uint16_t *from,const uint16_t *to,const Image &a,const Image &b,
         Pose previous,Pose next):
         src(next.incoming?to:from),prior(previous.incoming?b:a),current(next.incoming?b:a),
         before(previous),now(next){}
    uint32_t damage(int band) const {
        if(prior.background!=current.background) return all;
        // The battery stays anchored in the top 36 pixels.
        if(band<3) return before.incoming==now.incoming?0:
            prior.occupied[band]|current.occupied[band];
        return shifted(prior.occupied[band],before.x)|shifted(current.occupied[band],now.x);
    }
    void copy(uint16_t *dst,int y,int x,int count) const {
        int shift=y<36?0:now.x;
        int light=y<36?32:now.light;
        int skip=shift>x?shift-x:0;
        if(skip>count) skip=count;
        int stop=width+shift-x;
        if(stop<skip) stop=skip;
        if(stop>count) stop=count;
        uint16_t bg=current.background;
        uint32_t base=expand(bg)*(32-light);
        for(int j=0;j<rows;j++){
            for(int i=0;i<skip;i++) dst[i]=bg;
            if(stop>skip){
                auto *line=src+(y+j)*width+(x+skip-shift);
                if(light==32) memcpy(dst+skip,line,(stop-skip)*2);
                else for(int i=skip;i<stop;i++) dst[i]=shade(*line++,base,light);
            }
            for(int i=stop;i<count;i++) dst[i]=bg;
            dst+=count;
        }
    }
};

// Merge gaps of at most two tiles to amortize SPI window changes.
inline int next_run(uint32_t &mask,int &x){
    int start=__builtin_ctz(mask);
    int end=start;
    do{
        end+=__builtin_ctz(~(mask>>end));
        mask&=all<<end;
        if(!mask || __builtin_ctz(mask)>end+2) break;
        end=__builtin_ctz(mask);
    }while(true);
    x=start*tile;
    return (end-start)*tile;
}
}
