#include "BipedRig.hpp"
#include <cassert>
#include <cstdio>

using namespace biped;

static float lengthOf(V a,V b) { return std::hypot(a.x-b.x,a.y-b.y); }

static void interruption(int fps, bool sip, bool mouse, bool tap) {
    const float dt=1.f/fps;
    const V key=mouse?V{80,258}:V{195,282.5f};
    CharacterCues cues;
    Input q;
    q.grounded=q.desk=true;
    q.width=1.04f;
    q.headScale=1.12f;
    q.greet=sip?0.f:1.f;
    q.wavePhase=cues.wavePhase=.55f;
    q.drink=cues.drink=sip?1.f:0.f;
    Pose prev=solve(q);
    const auto init=prev.limb[0];
    if(!mouse) cues.strike(0);
    float first=-1;
    for(int i=0;i<fps/2;i++) {
        q.time=(i+1)*dt;
        cues.advance(dt,q.time,false,q.greet);
        cues.hover[0].step(dt,!tap || i*dt<.14f,mouse,key.x,key.y);
        q.release=cues.release;
        q.hover[0]=cues.hover[0];
        q.stroke[0]=cues.stroke[0];
        q.greet=q.drink=cues.drink=0;
        const auto p=solve(q);
        const auto& arm=p.limb[0];
        if(i==0) assert(!withinRadius(init.cuff,arm.cuff,.01f));
        assert(lengthOf(arm.elbow,arm.shoulder)<65);
        assert(lengthOf(arm.cuff,arm.elbow)>24);
        if(withinRadius(arm.hand,key,2) && first<0) first=i*dt;
        if(fps==60 && i<16) {
            const auto& last=prev.limb[0];
            assert(withinRadius(arm.cuff,last.cuff,16));
            assert(withinRadius(arm.elbow,last.elbow,14));
            auto direction=[](const Limb& a){
                return std::atan2(a.cuff.y-a.elbow.y,a.cuff.x-a.elbow.x);
            };
            assert(std::abs(direction(arm)-direction(last))<.35f);
        }
        if(sip && i==fps/10) {
            assert(p.parkedCup>.95f && p.gripFade==0);
            assert(p.cup.x<150 && p.cup.y>225);
        }
        if(q.time>.36f) assert(p.parkedCup==0 && !p.sip && !p.lift);
        prev=p;
    }
    assert(first>=0 && first<=(sip && !mouse?.15f:.25f));
}

static void mousePosture(bool desk) {
    Input q;
    q.grounded=true;
    q.desk=desk;
    q.width=1.04f;
    q.headScale=1.12f;
    q.shift=-10;
    q.lean=-.075f;
    auto& h=q.hover[0];
    for(int i=0;i<24;i++) {
        h.step(1.f/60,true,true,80,258);
        if(i==0) assert(mouseLean(q)>0 && mouseLean(q)<.05f);
    }
    const auto a=solve(q).limb[0];
    q.tablet=true;
    const auto unassisted=solve(q).limb[0];
    assert(withinRadius(a.hand,{80,258},.01f));
    assert(withinRadius(a.hand,unassisted.hand,.01f));
    const float span=lengthOf(a.shoulder,a.hand);
    assert(span<(desk ? 65.f : 98.f));
    assert(span+(desk ? 5 : 15)<lengthOf(unassisted.shoulder,unassisted.hand));
    q.tablet=false;
    h.step(1.f/60,true,false,165,269);
    assert(mouseLean(q)>.9f && mouseLean(q)<1);
    for(int i=0;i<28;i++) h.step(1.f/60,true,false,165,269);
    assert(mouseLean(q)==0 && withinRadius(solve(q).limb[0].hand,{165,269},.01f));
}

int main() {
    for(bool desk:{false,true}) mousePosture(desk);
    puts("PASS: shorter seated and standing mouse reach with unchanged contact points");
    for(int fps:{30,60,120,144}) for(bool sip:{false,true}) {
        interruption(fps,sip,false,false);
        interruption(fps,sip,false,true);
        interruption(fps,sip,true,false);
    }
    // Redirect the first reach to a new row. Hit tests, repeated draws and
    // the second hand must not advance or restart the animation clock.
    CharacterCues cues;
    cues.wavePhase=.55f;
    Input q;
    q.desk=q.grounded=true;
    for(int i=0;i<22;i++) {
        cues.advance(1.f/60,i/60.,false,i==0?1.f:0.f);
        cues.hover[0].step(1.f/60,true,false,i<6?195.f:162.f,i<6?282.f:264.f);
        cues.hover[1].step(1.f/60,true,false,265,264);
        q.release=cues.release;
        q.hover[0]=cues.hover[0];
        q.hover[1]=cues.hover[1];
        auto p=solve(q);
        assert(q.release.greeting==1);
        assert(withinRadius(p.limb[0].hand,solve(q).limb[0].hand,.001f));
        assert(withinRadius(p.limb[1].hand,basePose(q).limb[1].hand,.001f));
        if(i>=15) assert(withinRadius(p.limb[0].hand,{162,264},2));
    }
    puts("PASS: desk gesture interruption, taps, retargeting and mouse at 30/60/120/144 Hz");
}
