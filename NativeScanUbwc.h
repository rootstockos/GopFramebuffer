// SPDX-License-Identifier: BSD-2-Clause-Patent
// Direct scanout of a compressed (UBWC 4) screen buffer by one VIG pipe of Qualcomm's DPU 9/10: the buffer's layout, the register values and
// which buffer belongs to which screen surface. No hardware access and no locks: Test/test_scan_ubwc.cpp.
// Offsets and encodings as Linux's msm driver has them (dpu_hw_sspp.c, msm_mdss.c, registers/display/mdss.xml); the same sequence runs on the
// SM8550 (UniXNU-sheng package/ShengDpu9Backend.cpp). The swizzle has to be the GPU's, not the one of the vendor's device tree.
#pragma once
#include <stdint.h>
namespace native_scan_ubwc {
// The boot argument ubwc-scanout and the run-time switch: bit 0 on; bits 4-19 another MDSS_UBWC_STATIC, bits 20-23 another MDSS_UBWC_CTRL_2
// (0: the defaults below), for the two values no document gives for this chip.
static constexpr uint32_t kOn=1;
// Swizzle level 2 (bit 1; level 3, bit 2, is off in the GPU), bank spreading (bit 3), highest bank bit 14 (less 13, bits 4-6), macrotiles (bit 12).
static constexpr uint32_t kStatic=0x101a,kCtrl2=2,kPrediction=1;
static constexpr uint32_t staticValue(uint32_t setting) {const uint32_t v=(setting>>4)&0xffff;return v?v:kStatic;}
static constexpr uint32_t ctrl2Value(uint32_t setting) {const uint32_t v=(setting>>20)&15;return v?v:kCtrl2;}
// In the display's top block (0xae00000), the version first. Global, and used by compressed fetches only.
static constexpr uint32_t kVersionAt=0x58,kGlobalAt[3]={0x144,0x150,0x154};
static constexpr bool versionKnown(uint32_t v) {return (v>>28)==4 && v!=0xffffffff;}   // a UBWC 4.x decoder

static constexpr uint32_t kWindow=32u<<20;             // one surface's window of the display's SMMU, for both buffers
struct Layout {uint32_t pixels,pitch,flagPitch,bytes,w,h;};   // the flags (a byte for each 16x4 pixels) come first, the pixels at `pixels`
static inline bool valid(const Layout &l,uint32_t w,uint32_t h) {
    if(!w || !h || w>4096 || h>4096 || l.w!=w || l.h!=h)return false;
    if((l.pitch&63) || l.pitch>0xffff || l.pitch<w*4 || (l.flagPitch&63) || l.flagPitch>0xffff || l.flagPitch<(w+15)/16)return false;
    if((l.pixels&4095) || l.pixels<uint64_t(l.flagPitch)*((h+3)/4))return false;
    return l.bytes<=kWindow && l.pixels+uint64_t(l.pitch)*((h+3)&~3u)<=l.bytes;
}
// The pipe's registers that differ from a linear frame's, besides source address 0 (+0x14) and stride 0 (+0x24), which every flip writes.
static constexpr unsigned kRegisters=18,kFlagsAt=1,kFlagPitch=3,kFormat=4,kMode=6,kExtension=9;
static constexpr uint16_t kOffset[kRegisters]={
    0x018,0x01c,0x020,0x028,                             // source addresses 1 to 3 (2: the flags), strides 2 and 3 (the flags' in the low half)
    0x030,0x034,0x038,0x044,0x048,                       // format, component order, mode, UBWC control, fetch configuration
    0x100,0x104,0x108,0x110,0x114,0x118,0x120,0x124,0x128};   // pixel extension: none added, the picture's size requested
static constexpr uint16_t kErrorAt=0x138;                // the pipe's decoder errors since the last clear
static constexpr uint32_t kErrorClear=1u<<31;
static constexpr bool formatKnown(uint32_t boot) {return (boot&~(1u<<8))==0x000236ff;}   // linear, 8 bits per component, with or without alpha
// boot: the registers as the boot loader's linear picture has them, mode: the pipe's mode without compression (the scaler's, if it is on).
static inline void registers(const Layout &l,uint32_t base,const uint32_t (&boot)[kRegisters],uint32_t mode,uint32_t setting,uint32_t (&v)[kRegisters]) {
    const uint32_t size=(l.h<<16)|l.w;
    const uint32_t all[kRegisters]={0,base,0,l.flagPitch, boot[kFormat]|(2u<<30),0x03010002,mode|1u|(1u<<31),1u<<30,
                                    0x87u|(((staticValue(setting)>>4)&7)<<18), 0,0,size,0,0,size,0,0,size};
    for(unsigned i=0;i<kRegisters;++i)v[i]=all[i];
}

// The check a lab kernel runs on request: one frame that the surface and its compressed copy both hold, shown both ways, and what mixer 0
// signs. Signature registers as in Linux's dpu_hw_util.c and dpu_hw_lm.c, the mixer's place as in its catalog/dpu_10_2_milos.h and in the
// phone's device tree. Equal signatures: the pipe has read the same pixels. The panel and what lies between it and the mixer are not covered.
static constexpr uint32_t kMixer=0x44000,kMisrControl=0x310,kMisrClear=1u<<10,kMisrDone=1u<<9,kMisrOn=1u<<8,kMisrStart=1u|kMisrOn|1u<<31;   // the value follows
// Linear; one row lower, which must differ; compressed with each value for MDSS_UBWC_STATIC; linear again, which must be equal.
static constexpr unsigned kCheckSteps=6,kCheckMoved=1,kCheckLast=5,kCheckHead=8,kCheckStep=6,kCheckWords=kCheckHead+kCheckSteps*kCheckStep;
static constexpr uint32_t kCheckSetting[kCheckSteps]={0,0,1,0x10121,0x101e1,0};
// The words: [0] a CheckCode, [1] how many checks ran, [2] the signature control as found, [3] to [6] what CTL 0 puts on mixers 0 to 3, [7] the
// frame's number; then for each step the setting, signatures (0 none, 1 no two in a row alike, 2 two alike), the signature, decoder errors,
// 1 after an underrun, and a Verdict.
enum CheckCode {CheckDone,CheckUnavailable,CheckSwitchedOn,CheckNoFrame,CheckNoCopy,CheckRefused};
enum Verdict {Unknown,Equal,Different};
// Against the first step. The compressed ones say nothing unless both controls hold.
static inline void checkVerdicts(uint32_t *words) {
    const uint32_t *first=words+kCheckHead;
    auto compare=[&](unsigned i){const uint32_t *s=first+i*kCheckStep;return first[1]!=2 || s[1]!=2?Unknown:s[2]==first[2]?Equal:Different;};
    const bool controls=compare(kCheckMoved)==Different && compare(kCheckLast)==Equal;
    for(unsigned i=0;i<kCheckSteps;++i)words[kCheckHead+i*kCheckStep+5]=controls || !kCheckSetting[i]?compare(i):Unknown;
}

// Bit i: kCheckSetting[i] gave another picture. And whether a setting is one of those.
static inline uint32_t checkWrong(const uint32_t *words) {
    uint32_t wrong=0;
    for(unsigned i=0;i<kCheckSteps;++i)if(kCheckSetting[i] && words[kCheckHead+i*kCheckStep+5]==Different)wrong|=1u<<i;
    return wrong;
}
static inline bool foundWrong(uint32_t wrong,uint32_t setting) {
    for(unsigned i=0;i<kCheckSteps;++i)if((wrong>>i&1) && staticValue(setting)==staticValue(kCheckSetting[i]))return true;
    return false;
}

// What the GPU's driver told: which compressed buffer has the frames of a screen surface, and whether the surface is current itself.
static constexpr uint32_t kLinearCurrent=1,kForget=2,kGone=4,kAsk=8;   // kGone: from the kernel's GPU driver, the compositor's client has
// closed. kAsk: only whether the display shows this surface at all (Show) or not yet (NotNow).
// Which slots' pages the pipe may be reading: the one it was given last, and until its flush has latched every one before it. Bit k is slot k,
// no bit the boot loader's memory. pending: a flush has not latched yet, read before the pipe's registers are written.
struct PipeSlots {
    uint32_t now,before;
    void takes(uint32_t next,bool pending) {before=pending?before|now:now;now=next;}
    bool reads(uint32_t slot,bool pending) const {return (now|(pending?before:0))&slot;}
};
enum Answer {Show,NotNow,Never};                         // for the compositor's driver: nothing to copy; copy, ask again; copy, ask no more
struct Memory {                                          // the compressed buffer's memory, kept alive by hold() until as many drop()s
    void *object;
    bool (*hold)(void *);
    void (*drop)(void *);
    unsigned (*pages)(void *,uint64_t *out,unsigned most);   // its first 4 KiB pages, up to most; returns how many
};
struct Pair {uint64_t screen,twin;const void *owner;Memory memory;Layout layout;bool linear,bad;uint32_t used;};   // screen, twin: first page
class Pairs {                                            // all zero is empty
    static constexpr unsigned kPairs=6;
    Pair pair_[kPairs];
    uint32_t clock_;
    void clear(Pair &p) {if(p.screen)p.memory.drop(p.memory.object);p=Pair{};}
public:
    const Pair *find(uint64_t screen) const {
        for(const Pair &p:pair_)if(screen && p.screen==screen)return &p;
        return nullptr;
    }
    void forget(uint64_t screen) {for(Pair &p:pair_)if(p.screen==screen)clear(p);}
    void others(const void *owner) {for(Pair &p:pair_)if(p.screen && p.owner!=owner)clear(p);}   // the compositor was started again
    void gone(const void *owner) {for(Pair &p:pair_)if(p.owner==owner)clear(p);}
    // The display could not fetch this pair: its frames are copied from now on.
    void refuse(uint64_t screen) {for(Pair &p:pair_)if(screen && p.screen==screen)p.bad=true;}
    // A frame's message for a picture of w x h. may: the display shows this surface itself, and compressed scanout is on.
    Answer tell(const void *owner,uint64_t screen,uint64_t twin,const Memory &memory,const Layout &l,uint32_t flags,
                uint32_t w,uint32_t h,bool may) {
        if(!screen)return Never;
        others(owner);
        if(flags&kForget){forget(screen);return Show;}
        Pair *at=nullptr;
        for(Pair &p:pair_)if(p.screen==screen)at=&p;
        if(flags&kLinearCurrent){if(at)at->linear=true;return Show;}
        if(!twin || !valid(l,w,h) || (at && at->twin==twin && at->bad))return Never;
        if(!may){if(at && at->twin!=twin)clear(*at);return NotNow;}   // never an older copy for a surface that has a new one
        if(at && at->twin!=twin){clear(*at);at=nullptr;}
        if(!at) {
            if(!memory.hold(memory.object))return Never;
            at=&pair_[0];
            for(Pair &p:pair_)if(!p.screen || (at->screen && p.used<at->used))at=&p;
            clear(*at);
            *at={screen,twin,owner,memory,l,false,false,0};
        }
        at->layout=l;at->linear=false;at->used=++clock_;
        return Show;
    }
};
}
