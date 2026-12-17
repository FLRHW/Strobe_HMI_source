/* E05 experimental raw telemetry formats. No calibrated energy or control. */
#ifndef E05_WIRE_H
#define E05_WIRE_H
#ifdef SW_E05_LINK
#include "e05b_wire.h"
#else
#include "strobe_wire.h"
#endif
#include "e03_sync.h"
#define E05_PULSE_N 3u
#define E05_PULSE_BYTES 32u
#define E05_WAVE_N 16u
#define E05_CAP_PRE 32u
#define E05_CAP_N 128u
#define E05_CAP_CHUNK 15u
#define E05_CAP_CHUNKS ((E05_CAP_N+E05_CAP_CHUNK-1u)/E05_CAP_CHUNK)
_Static_assert(4u+E05_PULSE_N*E05_PULSE_BYTES==100u,"pulse layout");
_Static_assert(8u+E05_WAVE_N*6u==104u,"wave layout");
_Static_assert(20u+E05_CAP_CHUNK*6u==110u,"capture layout");
static inline void e05_put64(uint8_t *p,uint64_t v){
    sw_put32(p,(uint32_t)v);sw_put32(p+4,(uint32_t)(v>>32));
}
static inline uint64_t e05_get64(const uint8_t *p){
    return (uint64_t)sw_get32(p)|((uint64_t)sw_get32(p+4)<<32);
}
/* Samples are right-aligned 12-bit raw ADC codes, in BUS/I/COL rank order. */
static inline void e05_scan_put(uint8_t *p,const uint16_t *v){
    for(unsigned c=0;c<3u;++c)sw_put16(p+2u*c,v[c]);
}
static inline int e05_zero(const uint8_t *p,unsigned n){
    for(unsigned i=0;i<n;++i)if(p[i])return 0;
    return 1;
}
static inline int e05_scans_valid(const uint8_t *p,unsigned n){
    for(unsigned i=0;i<n*3u;++i)if(sw_get16(p+2u*i)>4095u)return 0;
    return 1;
}
static inline void e05_pulse_put(uint8_t *p,uint32_t id,uint32_t first,uint32_t n,
    uint16_t peak,uint16_t first_bus,uint16_t last_bus,uint16_t min_bus,
    uint16_t peak_col,uint64_t raw_product){
    sw_put32(p,id);sw_put32(p+4,first);sw_put32(p+8,n);
    sw_put16(p+12,peak);sw_put16(p+14,first_bus);sw_put16(p+16,last_bus);
    sw_put16(p+18,min_bus);sw_put16(p+20,peak_col);sw_put16(p+22,n?1u:0u);
    e05_put64(p+24,raw_product);
}
/* Copy only a completed window from the same ascending scan-index domain.
 * The window is tied to observed trigger count, not a precise edge aperture. */
static inline int e05_copy_capture(uint16_t dst[E05_CAP_N][3],
    uint16_t ring[SYNC_MIRROR][3],uint32_t anchor,uint32_t frontier){
    if(anchor<E05_CAP_PRE)return 0;
    uint32_t start=anchor-E05_CAP_PRE;
    if(frontier<start||frontier-start<E05_CAP_N||frontier-start>SYNC_MIRROR)return 0;
    for(unsigned k=0;k<E05_CAP_N;++k)
        for(unsigned c=0;c<3u;++c)dst[k][c]=ring[(start+k)&(SYNC_MIRROR-1u)][c];
    return 1;
}
static inline unsigned e05_capture_pack(uint8_t *p,uint32_t id,uint32_t pulse_id,
    uint32_t anchor,uint32_t rising,unsigned offset,uint16_t samples[E05_CAP_N][3]){
    if(offset>=E05_CAP_N||offset%E05_CAP_CHUNK)return 0;
    unsigned n=E05_CAP_N-offset;
    if(n>E05_CAP_CHUNK)n=E05_CAP_CHUNK;
    memset(p,0,110);
    sw_put32(p,id);sw_put32(p+4,pulse_id);sw_put32(p+8,anchor);
    sw_put16(p+12,(uint16_t)offset);p[14]=(uint8_t)n;p[15]=(uint8_t)(rising?1u:0u);
    sw_put16(p+16,E05_CAP_PRE);sw_put16(p+18,E05_CAP_N);
    for(unsigned k=0;k<n;++k)e05_scan_put(p+20u+6u*k,samples[offset+k]);
    return n;
}
static inline int e05_payload_valid(uint8_t type,const uint8_t *p){
    if(type==SW_PULSE){
        unsigned n=p[0];
        if(!n||n>E05_PULSE_N||!e05_zero(p+1,3))return 0;
        for(unsigned k=0;k<n;++k){
            const uint8_t *q=p+4u+k*E05_PULSE_BYTES;
            uint32_t count=sw_get32(q+8);
            if(!sw_get32(q)||!count||sw_get16(q+22)!=1u)return 0;
            for(unsigned j=12;j<22;j+=2)if(sw_get16(q+j)>4095u)return 0;
        }
        return e05_zero(p+4u+n*E05_PULSE_BYTES,(E05_PULSE_N-n)*E05_PULSE_BYTES);
    }
    if(type==SW_WAVE){
        unsigned n=p[6];
        return n&&n<=E05_WAVE_N&&sw_get16(p+4)&&!p[7]&&
            e05_scans_valid(p+8,n)&&e05_zero(p+8u+6u*n,6u*(E05_WAVE_N-n));
    }
    if(type==SW_CAPTURE){
        unsigned n=p[14],offset=sw_get16(p+12);
        if(!sw_get32(p)||!sw_get32(p+4)||
#ifndef SW_E10
           sw_get32(p+8)<E05_CAP_PRE||
#endif
           offset>=E05_CAP_N||offset%E05_CAP_CHUNK||p[15]>1u||
           sw_get16(p+16)!=E05_CAP_PRE||sw_get16(p+18)!=E05_CAP_N)return 0;
        unsigned expected=E05_CAP_N-offset;if(expected>E05_CAP_CHUNK)expected=E05_CAP_CHUNK;
        return n==expected&&e05_scans_valid(p+20,n)&&e05_zero(p+20u+6u*n,6u*(E05_CAP_CHUNK-n));
    }
    return 0;
}
#endif
