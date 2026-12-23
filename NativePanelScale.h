// SPDX-License-Identifier: BSD-2-Clause-Patent
// A picture of another size than the panel's, resized by the display pipe that fetches it (Qualcomm DPU, a VIG pipe's QSEED 3 scaler): the
// sizes, the scaler's register values and the display clock it needs. Arithmetic only, no hardware access: Test/test_panel_scale.cpp.
// Register offsets and values as Linux's msm driver programs the block (bilinear, alpha bilinear, preload 4/2 from scaler 3.0 on); the same
// sequence runs on the SM8550 (UniXNU-fuxi's scripts/build-fuxi-legacy-display-27.py).
#pragma once
#include <stdint.h>
namespace native_panel_scale {
struct Size {uint32_t w,h;};
static constexpr uint32_t pack(uint32_t w,uint32_t h) {return (h<<16)|w;}
// The compositor's picture for a screen `points` wide at a whole `scale` (2 or 3): the panel's aspect, an even number of points high. False
// when the request is out of range or gives the panel's own width (nothing to scale).
static inline bool canvas(uint32_t points,uint32_t scale,Size panel,Size *out) {
    if(points<320 || points>520 || scale<2 || scale>3 || panel.w<720 || panel.w>2160 || panel.h<=panel.w || panel.h>4096)return false;
    const uint32_t w=points*scale,h=2*((points*panel.h+panel.w)/(2*panel.w))*scale;
    if(w==panel.w || w*2>panel.w*3 || w*2<panel.w)return false;    // 1/2 to 3/2 of the panel: far inside the scaler's 1/20 to 4
    *out={w,h};
    return true;
}
// The clock the pipe needs, in kHz: Linux's rule, output width * total lines * refresh, times the vertical shrink. Total lines are taken as
// the panel's height + 6 % (a video-mode panel's blanking; 2392 lines give 2535, the asteroids panel has 2520).
static inline uint32_t clockNeededKHz(Size src,Size panel,uint32_t hz) {
    uint64_t khz=uint64_t(panel.w)*(uint64_t(panel.h)*106/100)*hz/1000;
    if(src.h>panel.h)khz=khz*src.h/panel.h;
    return uint32_t(khz);
}
// The running display clock in kHz from its root generator's CFG register (bits 10:8 source, 4:0 twice the divider less one) and PLL 0's
// L and ALPHA (16-bit fraction) with a 19.2 MHz reference (SM7635's display clock controller). 0: another source, not known here.
static inline uint32_t clockKHz(uint32_t cfg,uint32_t l,uint32_t alpha) {
    const uint32_t source=(cfg>>8)&7,field=cfg&0x1f,halves=field?field+1:2;
    if(source==0)return 19200*2/halves;
    if(source!=1 || !(l&0xffff))return 0;
    const uint64_t khz=uint64_t(19200)*(((uint64_t)(l&0xffff)<<16)|(alpha&0xffff))>>16;
    return uint32_t(khz*2/halves);
}
// The pipe's registers that change, as offsets from the pipe; the scaler is at +0xa00. The two switches that turn it on come last.
static constexpr unsigned kRegisters=27;
static constexpr uint16_t kOffset[kRegisters]={
    0x000,0x008,0x00c,0x010,                                     // source size and position, output size and position
    0x100,0x104,0x108,0x110,0x114,0x118,0x120,0x124,0x128,       // pixel extension: left/right, top/bottom, requested; colors 0, 1+2, 3
    0xa90,0xa94,0xa98,0xa9c,0xa10,0xa14,0xa18,0xa1c,             // first phase and phase step, x and y, for luma/RGB and chroma
    0xa20,0xa40,0xa44,0xa48,                                     // preload, source sizes, output size
    0xa04,0x038};                                                // the scaler's mode, the pipe's mode (bit 31: use the pixel extension above)
static constexpr unsigned kSourceSize=0,kOutputSize=2,kSourceAt=1,kOutputAt=3,kPipeMode=26;
// Values for src scaled onto the whole panel. pipeMode and format are what the boot loader left in +0x38 and +0x30 of the pipe.
static inline void registers(Size src,Size panel,uint32_t pipeMode,uint32_t format,uint32_t (&v)[kRegisters]) {
    const uint32_t s=pack(src.w,src.h),d=pack(panel.w,panel.h);
    const uint32_t x=uint32_t((uint64_t(src.w)<<21)/panel.w)&0xffffff,y=uint32_t((uint64_t(src.h)<<21)/panel.h)&0xffffff;
    uint32_t mode=1u|(3u<<16)|(1u<<31);                          // on, bilinear, blend
    if(!(format&(1u<<14)))mode|=1u<<14;                          // 8 bits per color
    if(format&(1u<<8))mode|=(1u<<10)|(1u<<29);                   // alpha, bilinear
    const uint32_t all[kRegisters]={s,0,d,0, 0,0,s,0,0,s,0,0,s, 0,0,0,0,x,y,x,y, 4u|(2u<<8)|(4u<<16)|(2u<<24),s,s,d, mode,pipeMode|(1u<<31)};
    for(unsigned i=0;i<kRegisters;++i)v[i]=all[i];
}
// The next frame (its address and stride) and, when `values` is given, the registers that go with it. All of it takes effect at one refresh, by
// the pipe's flush bit. Should an earlier flush still be waiting and its refresh fall between two of these writes, the order keeps every fetch
// inside its buffer: a larger picture brings its memory first, a smaller one its size first. write(offset from the pipe, value).
template<class Write> static inline void frame(uint32_t address,uint32_t stride,const uint32_t *values,bool larger,Write write) {
    if(values && !larger)for(unsigned i=0;i<kRegisters;++i)write(kOffset[i],values[i]);
    if(larger || !values)write(0x14,address);
    write(0x24,stride&0xffff);
    if(!larger && values)write(0x14,address);
    if(values && larger)for(unsigned i=0;i<kRegisters;++i)write(kOffset[i],values[i]);
}
// The CPU's way, for a frame the pipe cannot take: output pixel i of n reads this source pixel.
static constexpr uint32_t nearest(uint32_t i,uint32_t src,uint32_t n) {return uint32_t(((uint64_t(i)*2+1)*src)/(uint64_t(n)*2));}
}
