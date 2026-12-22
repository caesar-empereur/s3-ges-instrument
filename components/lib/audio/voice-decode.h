#pragma once
#include <stdint.h>
#include <stddef.h>

// IMA ADPCM, high nibble first. Predictor and index restart for each phrase.
typedef struct {
    const uint8_t *src;
    unsigned n, length;
    int predicted, index;
} voice_reader_t;

static inline int voice_sample(voice_reader_t *r)
{
    static const int8_t adjust[]={-1,-1,-1,-1,2,4,6,8};
    static const int16_t steps[]={
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,
        50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,
        253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,
        1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,
        3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,
        10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,
        27086,29794,32767
    };
    if(r->n>=r->length) return 0;
    unsigned n=r->n++;
    int v=(r->src[n/2] >> ((n&1)?0:4))&15;
    int step=steps[r->index];
    int d=(step>>3)+((v&4)?step:0)+((v&2)?step>>1:0)+((v&1)?step>>2:0);
    r->index+=adjust[v&7];
    if(r->index<0) r->index=0;
    if(r->index>88) r->index=88;
    r->predicted+=(v&8)?-d:d;
    if(r->predicted>32767) r->predicted=32767;
    if(r->predicted< -32768) r->predicted=-32768;
    return r->predicted;
}

// 12 kHz mono to the board's shared 16 kHz stereo codec clock.
static inline void voice_frame(voice_reader_t *r,int16_t *pcm)
{
    for(int i=0;i<160;i+=4){
        int a=r->predicted,b=voice_sample(r),c=voice_sample(r),d=voice_sample(r);
        pcm[i]=a;
        pcm[i+1]=(a+3*b)/4;
        pcm[i+2]=(b+c)/2;
        pcm[i+3]=(3*c+d)/4;
    }
}
