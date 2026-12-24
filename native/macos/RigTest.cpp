#include "PetRig.h"
#include <cassert>
#include <iostream>
#include <cmath>
int main() {
    for(int desk:{0,1})for(int hz:{30,60,120,144})for(int cue:{1,2,3,4,6}){
        WZRig* r=wzCreateRig();WZFrame f{};
        wzReset(r,desk);
        wzPointer(r,-1,.3,1);
        wzCue(r,cue);
        wzPointer(r,-1,.3,0);
        auto tick=[&]{wzAdvance(r,1./hz,1,0,&f);};
        for(int i=0;i<(cue==2 ? 2*hz : hz*3/5);++i)tick();
        assert(wzHit(r,f.head.x,f.head.y)==1);
        if(cue==2)assert(f.sip>.98 && f.grip>.99);
        if(cue==1)assert(f.palm>.95);
        wzStrike(r,0,193,282.5);
        double jump=0;int landed=-1;
        for(int i=0;i<hz;++i) {
            auto a=f.left.cuff;tick();
            jump=std::max(jump,std::hypot(a.x-f.left.cuff.x,a.y-f.left.cuff.y));
            if(landed<0 && std::hypot(f.left.hand.x-193,f.left.hand.y-282.5)<2)landed=i;
        }
        assert(std::isfinite(jump));
        assert(landed>=0);assert(f.sip<.001&&f.grip<.001&&f.palm<.001);
        wzPointer(r,-3,.7,1);for(int i=0;i<hz;++i)tick();
        assert(f.left.hand.x<88&&f.left.hand.x>76);
        assert(std::hypot(f.left.shoulder.x-f.left.elbow.x,f.left.shoulder.y-f.left.elbow.y)<68);
        wzPointer(r,-3,.7,0);
        for(int i=0;i<40*hz;++i)tick();
        assert(f.sleep>.99);
        wzFocus(r,1);
        wzCue(r,4);
        wzStrike(r,1,258,258);
        wzReset(r,1-desk);
        for(int i=0;i<40*hz;++i)tick();
        assert(f.sleep==0 && f.attention>.99);
        wzFocus(r,0);
        for(int i=0;i<hz;++i)tick();
        assert(f.sleep==0 && f.attention<.01);
        wzDestroyRig(r);
    }
    std::cout << "PASS 40 gesture, click-release, focus and hand transition cases\n";
}
