// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host test of NativeScanUbwc.h: c++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined Test/test_scan_ubwc.cpp -o /tmp/t && /tmp/t
#include "../NativeScanUbwc.h"
#include "../NativePanelScale.h"
#include <cstdio>
#include <cstdlib>
#include <set>
using namespace native_scan_ubwc;
#define CHECK(x) do{if(!(x)){printf("line %d: %s\n",__LINE__,#x);exit(1);}++checks;}while(0)
static unsigned checks;
struct Buffer {int held=0;bool refuse=false;};
static bool hold(void *b) {auto *x=static_cast<Buffer *>(b);if(x->refuse)return false;++x->held;return true;}
static void drop(void *b) {--static_cast<Buffer *>(b)->held;}
static unsigned pages(void *,uint64_t *,unsigned) {return 0;}
// The GPU's layout (NativeMetal's nm_a740_compute_ubwc4_layout): flags 64-byte pitch, 16 rows of blocks; pixels 256-byte pitch, 16 rows.
static Layout layout(uint32_t w,uint32_t h) {
    Layout l{};
    l.flagPitch=((w+15)/16+63)&~63u;l.pitch=(w*4+255)&~255u;l.w=w;l.h=h;
    l.pixels=(l.flagPitch*(((h+3)/4+15)&~15u)+4095)&~4095u;
    l.bytes=(l.pixels+l.pitch*((h+15)&~15u)+4095)&~4095u;
    return l;
}
int main() {
    // Settings: 0 and 1 give the defaults, other values only what they name.
    CHECK(staticValue(1)==0x101a && ctrl2Value(1)==2 && staticValue(0x10121)==0x1012 && ctrl2Value(0x10121)==2 && ctrl2Value(0x300001)==3);
    CHECK(versionKnown(0x40000000) && versionKnown(0x40030001) && !versionKnown(0) && !versionKnown(0x50000000) && !versionKnown(0xffffffff));
    CHECK(formatKnown(0x236ff) && formatKnown(0x237ff) && !formatKnown(0) && !formatKnown(0x236ff|2u<<30) && !formatKnown(0x276ff));
    // Every picture ui-points can make, and the panel's own: the layout is taken, surface and copy fit one window, damage is not taken.
    const native_panel_scale::Size panel={1080,2392};native_panel_scale::Size s=panel;
    unsigned sizes=0,windows=0;
    for(uint32_t points=319;points<=520;++points)for(uint32_t scale=2;scale<=3;++scale) {
        s=panel;if(points>319 && !native_panel_scale::canvas(points,scale,panel,&s))continue;
        ++sizes;
        const Layout l=layout(s.w,s.h);
        CHECK(valid(l,s.w,s.h) && !valid(l,s.w+1,s.h) && !valid(l,s.w,s.h-1));
        const uint64_t surface=(uint64_t((s.w*4+63)&~63u)*s.h+16383)&~16383ull;
        if(surface+l.bytes<=kWindow)++windows;
        else CHECK(s.w>1284);                                    // larger pictures than 428 at 3x stay linear
        Layout bad=l;bad.pixels+=64;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.pitch-=256;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.pitch=0x10000;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.flagPitch-=64;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.pixels=0;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.bytes=bad.pixels+4096;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.bytes=0xfffff000;CHECK(!valid(bad,s.w,s.h));
        bad=l;bad.pixels=0xfffff000;CHECK(!valid(bad,s.w,s.h));
    }
    CHECK(sizes>250 && windows>200);
    CHECK(!valid(layout(1080,2392),0,0) && !valid(Layout{},0,0) && !valid(Layout{},1080,2392));
    // The registers, by hand for 1080x2392: no register twice, none that the flip or the scaler's own part writes unnoticed.
    std::set<unsigned> seen(kOffset,kOffset+kRegisters);
    CHECK(seen.size()==kRegisters && !seen.count(0x14) && !seen.count(0x24) && !seen.count(0) && !seen.count(kErrorAt));
    CHECK(kOffset[kFlagsAt]==0x1c && kOffset[kFlagPitch]==0x28 && kOffset[kFormat]==0x30 && kOffset[kMode]==0x38 && kOffset[kExtension]==0x100);
    const Layout l=layout(1080,2392);
    uint32_t boot[kRegisters]={},v[kRegisters];boot[kFormat]=0x236ff;boot[kMode]=0;
    registers(l,0x10a00000,boot,0,1,v);
    const uint32_t size=2392u<<16|1080;
    const uint32_t hand[kRegisters]={0,0x10a00000,0,128,0x800236ff,0x03010002,0x80000001,0x40000000,0x00040087,0,0,size,0,0,size,0,0,size};
    for(unsigned i=0;i<kRegisters;++i)CHECK(v[i]==hand[i]);
    // The same by hand for 390 points at 3x, with the scaler: 1170x2592.
    CHECK(native_panel_scale::canvas(390,3,panel,&s) && s.w==1170 && s.h==2592);
    const Layout l390=layout(1170,2592);
    CHECK(l390.pitch==4864 && l390.flagPitch==128 && l390.pixels==0x15000 && l390.bytes==0xc1b000);
    uint32_t scaled390[native_panel_scale::kRegisters];native_panel_scale::registers(s,panel,0,0x236ff,scaled390);
    registers(l390,0x10b00000,boot,scaled390[native_panel_scale::kPipeMode],1,v);
    const uint32_t size390=2592u<<16|1170;
    const uint32_t hand390[kRegisters]={0,0x10b00000,0,128,0x800236ff,0x03010002,0x80000001,0x40000000,0x00040087,0,0,size390,0,0,size390,0,0,size390};
    for(unsigned i=0;i<kRegisters;++i)CHECK(v[i]==hand390[i]);
    // With the scaler on, its mode bits stay and its pixel extension is what a compressed picture has anyway.
    CHECK(native_panel_scale::canvas(428,3,panel,&s));
    uint32_t scaled[native_panel_scale::kRegisters];native_panel_scale::registers(s,panel,0,0x236ff,scaled);
    registers(layout(s.w,s.h),0,boot,scaled[native_panel_scale::kPipeMode],1,v);
    CHECK(v[kMode]==(scaled[native_panel_scale::kPipeMode]|1));
    unsigned shared=0;
    for(unsigned i=kExtension;i<kRegisters;++i)for(unsigned k=0;k<native_panel_scale::kRegisters;++k)
        if(kOffset[i]==native_panel_scale::kOffset[k]){++shared;CHECK(v[i]==scaled[k]);}
    CHECK(shared==kRegisters-kExtension);

    // Pairs. Three surfaces in turn, as the compositor has them; every hold is given back at the end.
    Pairs pairs{};Buffer b[8];const int one=0,two=0;
    auto mem=[&](int k){return Memory{&b[k],hold,drop,pages};};
    auto tell=[&](int k,uint32_t flags=0,bool may=true,const void *who=nullptr){
        return pairs.tell(who?who:&one,0x1000u*(k+1),0x100000u*(k+1),mem(k),l,flags,1080,2392,may);};
    CHECK(tell(0,0,false)==NotNow && !pairs.find(0x1000) && b[0].held==0);
    for(int frame=0;frame<9;++frame)CHECK(tell(frame%3)==Show);
    for(int k=0;k<3;++k)CHECK(b[k].held==1 && pairs.find(0x1000u*(k+1)) && !pairs.find(0x1000u*(k+1))->linear);
    CHECK(!pairs.find(0) && !pairs.find(0x9000));
    CHECK(tell(1,kLinearCurrent)==Show && pairs.find(0x2000)->linear && b[1].held==1 && tell(1)==Show && !pairs.find(0x2000)->linear);
    CHECK(tell(5,kLinearCurrent)==Show && !pairs.find(0x6000));  // nothing known, nothing made
    // Switched off while a frame is out: the pair stays until the surface has the picture itself.
    CHECK(tell(2,0,false)==NotNow && !pairs.find(0x3000)->linear && tell(2,kLinearCurrent,false)==Show && pairs.find(0x3000)->linear);
    // Switched off, and the surface has another copy by now: the old pair must not pass for what the surface shows.
    CHECK(pairs.tell(&one,0x3000,0xa00000,mem(3),l,0,1080,2392,false)==NotNow && !pairs.find(0x3000) && b[2].held==0 && b[3].held==0);
    CHECK(tell(2)==Show && b[2].held==1);
    // The check on the phone: the values it tries, and what it concludes from the signatures.
    CHECK(staticValue(kCheckSetting[2])==0x101a && staticValue(kCheckSetting[3])==0x1012 && staticValue(kCheckSetting[4])==0x101e);
    for(uint32_t v:kCheckSetting)CHECK(!v || ((v&kOn) && ctrl2Value(v)==kCtrl2));
    CHECK(kMisrStart==0x80000101 && kCheckWords==44);
    auto check=[](const uint32_t (&signature)[kCheckSteps],const uint32_t (&verdict)[kCheckSteps],unsigned unsettled=99) {
        uint32_t w[kCheckWords]={};
        for(unsigned i=0;i<kCheckSteps;++i){w[kCheckHead+i*kCheckStep+1]=i==unsettled?1:2;w[kCheckHead+i*kCheckStep+2]=signature[i];}
        checkVerdicts(w);
        for(unsigned i=0;i<kCheckSteps;++i)if(w[kCheckHead+i*kCheckStep+5]!=verdict[i])return false;
        return true;
    };
    CHECK(check({7,8,7,9,10,7},{Equal,Different,Equal,Different,Different,Equal}));
    CHECK(check({7,8,7,9,10,7},{Equal,Different,Equal,Unknown,Different,Equal},3));
    CHECK(check({7,7,7,9,10,7},{Equal,Equal,Unknown,Unknown,Unknown,Equal}));            // a picture of equal rows proves nothing
    CHECK(check({7,8,7,9,10,6},{Equal,Different,Unknown,Unknown,Unknown,Different}));    // it changed meanwhile
    CHECK(check({7,8,7,9,10,7},{Unknown,Unknown,Unknown,Unknown,Unknown,Unknown},0));
    {   // Only a sound "different" refuses a value, however it is asked for; the others stay usable.
        uint32_t w[kCheckWords]={};
        const uint32_t signature[kCheckSteps]={7,8,9,7,7,7};
        for(unsigned i=0;i<kCheckSteps;++i){w[kCheckHead+i*kCheckStep+1]=2;w[kCheckHead+i*kCheckStep+2]=signature[i];}
        checkVerdicts(w);
        CHECK(checkWrong(w)==1u<<2 && foundWrong(1u<<2,1) && foundWrong(1u<<2,0x101a1) && !foundWrong(1u<<2,0x10121) && !foundWrong(1u<<2,0x101e1));
        w[kCheckHead+kCheckLast*kCheckStep+2]=6;checkVerdicts(w);CHECK(!checkWrong(w) && !foundWrong(0,1));
    }
    // The display could not fetch it: never again with this copy, but with another one.
    pairs.refuse(0x1000);pairs.refuse(0);CHECK(tell(0)==Never && pairs.find(0x1000)->bad);
    CHECK(pairs.tell(&one,0x1000,0x900000,mem(3),l,0,1080,2392,true)==Show && b[0].held==0 && b[3].held==1 && !pairs.find(0x1000)->bad);
    // A wrong size, no memory.
    CHECK(pairs.tell(&one,0x8000,0x800000,mem(4),l,0,1170,2592,true)==Never && !pairs.find(0x8000));
    b[4].refuse=true;CHECK(tell(4)==Never && !pairs.find(0x5000));b[4].refuse=false;
    CHECK(pairs.tell(&one,0,0x800000,mem(4),l,0,1080,2392,true)==Never && pairs.tell(&one,0x8000,0,mem(4),l,0,1080,2392,true)==Never);
    // More surfaces than places: the one not used for longest goes. Forgetting, and another compositor.
    for(int k=1;k<8;++k)CHECK(tell(k)==Show);
    int held=0;for(const Buffer &x:b){CHECK(x.held>=0 && x.held<=1);held+=x.held;}
    CHECK(held==6 && b[7].held==1 && pairs.find(0x8000));
    CHECK(tell(7,kForget)==Show && b[7].held==0 && !pairs.find(0x8000));
    CHECK(tell(6,0,true,&two)==Show);held=0;for(const Buffer &x:b)held+=x.held;CHECK(held==1 && b[6].held==1);
    pairs.gone(&one);CHECK(b[6].held==1);pairs.gone(&two);
    for(const Buffer &x:b)CHECK(x.held==0);
    // Another compositor's first question clears what one that could not be closed has left.
    CHECK(tell(1)==Show && tell(2)==Show && b[1].held==1);pairs.others(&one);CHECK(b[1].held==1);pairs.others(&two);
    CHECK(b[1].held==0 && b[2].held==0 && !pairs.find(0x2000));
    // The pipe: a latch may come at any time, also between the look at the flush and the write. What it reads is always known.
    srand(1);
    PipeSlots pipe{};uint32_t read=0,given=0;bool flush=false;unsigned freed=0;
    auto latch=[&]{if(flush && rand()%3==0){read=given;flush=false;}};
    for(int i=0;i<200000;++i) {
        latch();
        const uint32_t next=rand()%5?1u<<(rand()%4):0;
        const bool pending=flush;latch();
        pipe.takes(next,pending);latch();
        given=next;flush=true;
        for(int k=rand()%4;k>=0;--k) {
            const bool seen=flush;
            for(uint32_t slot=1;slot<16;slot<<=1) {
                if(slot==given || slot==read)CHECK(pipe.reads(slot,seen)); else freed+=!pipe.reads(slot,seen);
            }
            latch();
        }
    }
    CHECK(freed>100000);
    printf("PASS: scan ubwc, %u checks, %u of %u sizes fit a window with their surface\n",checks,windows,sizes);
}
