// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host test of NativePictureTime.h: c++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined Test/test_picture_time.cpp -o /tmp/t && /tmp/t
// The other side is a model of what CoreAnimation does with a report (QuartzCore 24A446, read from its code: IOMFBDisplay::add_timing,
// timing_reference and _CADisplayTimerAlignPhase). It is a reading, not Apple's source: it shows what our reports do to that reading.
#include "../NativePictureTime.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
static unsigned checks=0;
#define CHECK(c) do{++checks;if(!(c)){std::printf("%s:%d: %s\n",__FILE__,__LINE__,#c);std::exit(1);}}while(0)
static constexpr uint64_t kUs=24,kPeriod=200000;   // 24 MHz, 120 Hz
struct CoreAnimation {
    uint64_t count=0,last=0,sum=0,shownCount=0,shownLast=0;uint32_t samples=0;uint64_t granularity=kPeriod;
    unsigned dropped=0,slept=0;
    uint64_t phase=0,interval=0;   // the timer's: it fires at phase + k * interval
    void frameInfo(uint64_t t,uint64_t now) {
        if(t>now && t-now<1500*kUs)++slept;            // usleep in the compositor
        else if(t>now){++dropped;return;}              // "unexpected presentation time"
        if(!last){last=t;return;}
        if(t<=last || !std::llround(double(t-last)/kPeriod)){if(last>t+(kPeriod>>14))count=last=0;return;}
        const uint64_t n=uint64_t(std::llround(double(t-last)/kPeriod)),each=(t-last)/n;
        count+=n;last=t;shownCount=count;shownLast=t;
        if((each>kPeriod?each-kPeriod:kPeriod-each)>kPeriod/16){samples=0;sum=0;return;}
        if(samples<256){sum+=each;granularity=sum/++samples;} else {sum=sum-sum/256+each;granularity=sum/256;}
    }
    void align() {                                     // at every firing of the timer
        if(!shownCount || !shownLast)return;
        const uint64_t off=interval?(shownLast>phase?(shownLast-phase)%interval:0):0,away=interval?(off<interval-off?off:interval-off):0;
        if(interval && away<granularity/128)return;
        interval=granularity;phase=shownLast%granularity;
    }
    double startAfter(uint64_t latch) const {          // us from a picture change to the timer's next firing
        const int64_t d=int64_t(phase%interval)-int64_t(latch%interval);
        return double((d%int64_t(interval)+int64_t(interval))%int64_t(interval))/kUs;
    }
};
static double distance(double a,double b){const double p=kPeriod/double(kUs),d=std::fabs(std::fmod(a-b+1.5*p,p)-p/2);return d;}
int main() {
    // 1. At every setting the timer ends up that long after the picture change, whatever the panel's exact rate and the poll's jitter.
    for(double panel: {199990.0,200000.0,200009.0}) for(uint32_t us: {1u,500u,1000u,2000u,3000u,5000u,8000u}) {
        native_picture_time::Reference r={};CoreAnimation ca;std::srand(1);
        double at=5e9;uint64_t seen=0;
        for(int i=0;i<3000;++i) {
            at+=panel*(1+(std::rand()%10==0));         // now and then a refresh without a new picture
            seen=uint64_t(at)+uint64_t(std::rand()%int(150*kUs));   // the latch is polled every 150 us
            const uint64_t now=seen+20*kUs,t=r.report(seen,kPeriod,us*kUs,now);
            CHECK(t<now);
            ca.frameInfo(t,now);ca.align();
        }
        CHECK(ca.dropped==0 && ca.slept==0);
        const double got=ca.startAfter(uint64_t(at));
        if(distance(got,us)>=250){std::printf("setting %u: starts %.0f us after\n",us,got);}
        CHECK(distance(got,us)<250);                   // 150 us of polling and the 65 us CoreAnimation tolerates
        CHECK(std::fabs(double(ca.granularity)-panel)<100);
    }
    // 2. Frames whose latch was not seen keep the phase, and none is reported ahead of time.
    {
        native_picture_time::Reference r={};CoreAnimation ca;double at=5e9;const double panel=200003;
        for(int i=0;i<400;++i){at+=panel;const uint64_t now=uint64_t(at)+20*kUs;ca.frameInfo(r.report(uint64_t(at),kPeriod,2000*kUs,now),now);ca.align();}
        const uint64_t before=ca.phase;
        for(int i=0;i<200;++i){at+=panel;const uint64_t now=uint64_t(at)+uint64_t(std::rand()%int(kPeriod)),t=r.report(0,kPeriod,2000*kUs,now);CHECK(t<=now);ca.frameInfo(t,now);ca.align();}
        CHECK(distance(ca.phase/double(kUs),before/double(kUs))<200);
        for(int i=0;i<5;++i){at+=panel;const uint64_t now=uint64_t(at)+20*kUs;ca.frameInfo(r.report(uint64_t(at),kPeriod,2000*kUs,now),now);ca.align();}
        CHECK(distance(ca.startAfter(uint64_t(at)),2000)<100);
    }
    // 3. The setting changed while in use, without a time ahead. A jump close to a whole refresh gets into CoreAnimation's average of the
    // refresh time, which forgets it over the next few hundred pictures.
    {
        native_picture_time::Reference r={};CoreAnimation ca;double at=5e9;
        for(uint32_t us: {1000u,4000u,500u,8000u,1u}) {
            for(int i=0;i<1000;++i){at+=kPeriod;const uint64_t now=uint64_t(at)+20*kUs;ca.frameInfo(r.report(uint64_t(at),kPeriod,us*kUs,now),now);ca.align();}
            CHECK(ca.dropped==0 && ca.slept==0 && distance(ca.startAfter(uint64_t(at)),us)<70);
        }
    }
    // 4. Hours with the screen off, and a panel that comes back with another phase: right again within a few pictures.
    {
        native_picture_time::Reference r={};CoreAnimation ca;double at=5e9;
        for(int i=0;i<300;++i){at+=kPeriod;const uint64_t now=uint64_t(at)+20*kUs;ca.frameInfo(r.report(uint64_t(at),kPeriod,2000*kUs,now),now);ca.align();}
        at+=8*3600.0*24e6+77777;
        uint64_t now=uint64_t(at)+30*kUs;ca.frameInfo(r.report(0,kPeriod,2000*kUs,now),now);ca.align();   // a blank frame first
        for(int i=0;i<4;++i){at+=kPeriod;now=uint64_t(at)+20*kUs;ca.frameInfo(r.report(uint64_t(at),kPeriod,2000*kUs,now),now);ca.align();}
        CHECK(distance(ca.startAfter(uint64_t(at)),2000)<100 && ca.dropped==0);
    }
    // 5. Nothing usable: no interval, a time after the refresh, a latch in the future, the first frame.
    {
        native_picture_time::Reference r={};
        CHECK(r.report(100,0,0,200)==0 && r.last==0);
        CHECK(r.report(0,kPeriod,0,5000000)==5000000);
        CHECK(r.report(6000000,kPeriod,kPeriod,6000000)==6000000);
        CHECK(r.report(9000000,kPeriod,0,6000001)<=6000001);
        CHECK(r.report(0,kPeriod,0,5)==5);             // the clock went back
    }
    std::printf("test_picture_time: %u checks, all passed\n",checks);
}
