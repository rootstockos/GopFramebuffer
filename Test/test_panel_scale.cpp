// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host test of NativePanelScale.h: c++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined Test/test_panel_scale.cpp -o /tmp/t && /tmp/t
#include "../NativePanelScale.h"
#include <cstdio>
#include <cstdlib>
#include <set>
using namespace native_panel_scale;
#define CHECK(x) do{if(!(x)){printf("line %d: %s\n",__LINE__,#x);exit(1);}++checks;}while(0)
static unsigned checks;
int main() {
    const Size panel={1080,2392};Size s={7,7};
    // Off, out of range and the panel's own width leave the size alone.
    for(uint32_t p:{0u,1u,319u,521u,4000u,0xffffffffu})CHECK(!canvas(p,3,panel,&s));
    for(uint32_t k:{0u,1u,4u,0xffffffffu})CHECK(!canvas(428,k,panel,&s));
    CHECK(!canvas(360,3,panel,&s) && s.w==7 && s.h==7);
    CHECK(!canvas(390,3,{2392,1080},&s) && !canvas(390,3,{0,0},&s));
    struct {uint32_t points,scale,w,h;} known[]={{390,3,1170,2592},{406,3,1218,2700},{428,3,1284,2844},{428,2,856,1896},{360,2,720,1596}};
    for(auto &k:known)CHECK(canvas(k.points,k.scale,panel,&s) && s.w==k.w && s.h==k.h);
    unsigned sizes=0;
    for(uint32_t points=320;points<=520;++points)for(uint32_t scale=2;scale<=3;++scale) {
        if(!canvas(points,scale,panel,&s))continue;
        ++sizes;
        CHECK(s.w==points*scale && s.h%(2*scale)==0);
        CHECK(uint64_t(s.w+64)*4*s.h<=32u<<20);                  // a frame fits one 32 MiB window of the display's SMMU, padded rows too
        const double want=double(s.w)*panel.h/panel.w;
        CHECK(s.h>=want-scale-1e-6 && s.h<=want+scale+1e-6);     // within one point of the panel's aspect
        uint32_t v[kRegisters];registers(s,panel,0,0,v);
        auto at=[&](unsigned off){for(unsigned i=0;i<kRegisters;++i)if(kOffset[i]==off)return v[i];abort();};
        // The last output pixel and its right neighbour's weight stay inside the source; no more than one source pixel is left over.
        const uint64_t lastX=uint64_t(at(0xa10))*(panel.w-1),lastY=uint64_t(at(0xa14))*(panel.h-1);
        CHECK((lastX>>21)<s.w && (lastY>>21)<s.h);
        if(s.w>panel.w)CHECK((lastX>>21)+2>=s.w && (lastY>>21)+2>=s.h);
        CHECK(at(0xa10)<=0xffffff && at(0xa10)==at(0xa18) && at(0xa14)==at(0xa1c));
        CHECK(at(0)==pack(s.w,s.h) && at(0x0c)==pack(1080,2392) && at(0xa48)==at(0x0c));
        for(unsigned off:{0x108u,0x118u,0x128u,0xa40u,0xa44u})CHECK(at(off)==at(0));
        CHECK(nearest(0,s.w,panel.w)<=1 && nearest(panel.w-1,s.w,panel.w)<s.w && nearest(panel.h-1,s.h,panel.h)<s.h);
        for(uint32_t i=1;i<panel.h;++i)if(nearest(i,s.h,panel.h)<nearest(i-1,s.h,panel.h))CHECK(false);
    }
    CHECK(sizes>250);
    // 428@3, every register by hand.
    uint32_t v[kRegisters];registers({1284,2844},panel,0x5,0,v);
    const uint32_t S=2844u<<16|1284,D=2392u<<16|1080;
    const uint32_t hand[kRegisters]={S,0,D,0,0,0,S,0,0,S,0,0,S,0,0,0,0,0x260b60,0x260bfc,0x260b60,0x260bfc,0x02040204,S,S,D,0x80034001,0x80000005};
    for(unsigned i=0;i<kRegisters;++i)CHECK(v[i]==hand[i]);
    registers({1284,2844},panel,0,(1u<<8)|(1u<<14),v);CHECK(v[25]==(0x80030001|(1u<<10)|(1u<<29)));
    std::set<unsigned> seen(kOffset,kOffset+kRegisters);CHECK(seen.size()==kRegisters);
    for(unsigned off:{0x14u,0x24u,0x30u,0x44u})CHECK(!seen.count(off));   // address, stride, format and UBWC are not the scaler's
    CHECK(kOffset[kSourceSize]==0 && kOffset[kSourceAt]==8 && kOffset[kOutputSize]==0xc && kOffset[kOutputAt]==0x10 && kOffset[kPipeMode]==0x38);
    // Clocks: the panel's real 2520 lines need 326.6, 353.9 and 388.3 MHz; the rule's 6 % is a little above, below the next step (402 MHz).
    CHECK(clockNeededKHz(panel,panel,120)>=326592 && clockNeededKHz(panel,panel,120)<330000);
    CHECK(clockNeededKHz({1170,2592},panel,120)>=353898 && clockNeededKHz({1170,2592},panel,120)<358000);
    CHECK(clockNeededKHz({1284,2844},panel,120)>=388306 && clockNeededKHz({1284,2844},panel,120)<392000);
    CHECK(clockNeededKHz({856,1896},panel,120)==clockNeededKHz(panel,panel,120));
    // PLL 0 for 535 MHz through divider 3 (field 5): 1605 MHz = 19.2 * 83.59375.
    CHECK(clockKHz(1u<<8|5,83,0x9800)==535000 && clockKHz(1u<<8|5,62,0xd000)==402000 && clockKHz(1u<<8|5,53,0x7000)==342000);
    CHECK(clockKHz(1u<<8|5,0xff000000u|83,0x9800)==535000);      // calibration bits above L
    CHECK(clockKHz(0,0,0)==19200 && clockKHz(1u<<8|5,0,0)==0 && clockKHz(4u<<8|1,83,0)==0 && clockKHz(6u<<8|1,83,0)==0);
    // Every state between two writes, on and off, for a larger and a smaller picture: the pipe's fetch stays inside the memory it points at.
    for(uint32_t points:{390u,428u})for(uint32_t scale:{2u,3u}) {
        CHECK(canvas(points,scale,panel,&s));
        const uint32_t stride=(s.w*4+63)&~63u,boot=0xe3940000,surface=0x10000000;
        uint32_t on[kRegisters],off[kRegisters]={pack(1080,2392),0,pack(1080,2392)};registers(s,panel,0,0,on);
        uint32_t address=boot,line=4320,size=off[0];unsigned writes=0;
        auto write=[&](unsigned at,uint32_t value) {
            if(at==0x14)address=value;else if(at==0x24)line=value;else if(at==0)size=value;
            ++writes;
            const uint64_t bytes=address==boot?4320ull*2392:uint64_t(stride)*s.h;
            CHECK(uint64_t(line)*((size>>16)-1)+(size&0xffff)*4<=bytes);
        };
        frame(surface,stride,on,s.h>panel.h,write);CHECK(address==surface && line==stride && size==pack(s.w,s.h) && writes==kRegisters+2);
        frame(surface,stride,nullptr,false,write);CHECK(writes==kRegisters+4);
        frame(boot,4320,off,!(s.h>panel.h),write);CHECK(address==boot && line==4320 && size==pack(1080,2392));
    }
    printf("test_panel_scale: %u checks, %u sizes, all passed\n",checks,sizes);
}
