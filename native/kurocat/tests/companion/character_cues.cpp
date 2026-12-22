#include "CharacterCues.hpp"
#include "BipedRig.hpp"
#include "SkinSpec.hpp"
#include <cassert>
#include <cstdio>
int main() {
    using namespace biped;
    CharacterCues c;
    c.update(1,0,140,-.5f,false);
    assert(c.gaze==-1 && !c.curious);
    c.update(2,0,80,-.24f,false);
    assert(c.gaze==-1 && c.curious);
    assert(c.capBlend>.99f && c.look<-.99f);
    c.update(2.01,0,80,.4f,true);
    assert(!c.curious && c.capBlend>0 && c.capBlend<1 && c.look>-.99f && c.look<0);
    c.update(4,0,80,.05f,false);
    assert(c.gaze==0 && !c.curious);
    c.update(6,6,160,.6f,false);
    assert(c.curious && c.gaze==1);
    Input q;
    q.grounded=true;
    q.headScale=1.12f;
    for(int i=0;i<=300;i++) {
        double idle=17.5+i/60.;
        c.update(idle,idle,160,0,false);
        q.drink=c.drink;
        q.tilt=.3f;
        auto p=solve(q);
        assert(p.sip>=0 && p.sip<=1);
        if(idle<=18 || idle>=22) assert(p.sip==0);
        if(p.sip>0) {
            assert(withinRadius(p.straw,{p.cup.x+11,p.cup.y-36},.01f));
            assert(withinRadius(p.limb[0].hand,p.cup,11));
        }
        if(idle>=19 && idle<=21) {
            float ca=std::cos(p.angle),sa=std::sin(p.angle);
            V mouth={p.head.x+2*p.radius*(-.24f*ca-.335f*sa),
                     p.head.y+2*p.radius*(.335f*ca-.24f*sa)};
            assert(p.sip==1 && withinRadius(p.straw,mouth,.01f));
        }
    }
    c.update(24,19,130,0,false);
    assert(c.drink==1);
    c.update(24.016,0,130,0,true);
    assert(c.drink<1 && c.drink>0);
    c.update(25,19,130,0,true);
    assert(!c.curious && c.drink==0);
    q.drink=1;
    q.contact[0]={78,258}; q.contact[1]={245,250};
    q.weight[0]=q.weight[1]=1;
    auto p=solve(q);
    assert(!p.sip);
    for(int i=0;i<2;i++) assert(withinRadius(p.limb[i].hand,q.contact[i],.01f));
    q.weight[0]=q.weight[1]=0;
    q.sleep=1;
    assert(!solve(q).sip);
    q.sleep=0; q.drag=1;
    assert(!solve(q).sip);
    q.drag=0; q.drink=0; q.greet=1;
    assert(solve(q).limb[0].hand.y<140);
    q.grounded=false;
    assert(solve(q).limb[1].hand.y<140);
    // The shipped v1 sprite includes a visible length of straw.
    q.grounded=true; q.drink=1; q.greet=0; q.strawOnFace=true;
    auto legacy=solve(q);
    assert(withinRadius(legacy.straw,{legacy.cup.x+8,legacy.cup.y-35},.01f));
    q=Input{};
    q.grounded=true;
    q.greet=1;
    CharacterCues wave;
    Pose last;
    float high=-10,low=10;
    for(int frame=0;frame<=105;++frame) {
        double now=frame/60.;
        wave.advance(1.f/60,now,true);
        q.time=float(now);
        q.wavePhase=wave.wavePhase;
        auto w=solve(q);
        if(frame==0 || frame==105) assert(w.palm==0);
        if(frame>0) {
            assert(withinRadius(w.limb[0].hand,last.limb[0].hand,6));
            assert(withinRadius(w.limb[0].elbow,last.limb[0].elbow,5));
            assert(std::abs(w.wrist-last.wrist)<.1f);
        }
        if(frame==50) assert(w.palm==1);
        high=std::max(high,w.wrist); low=std::min(low,w.wrist);
        last=w;
    }
    assert(high-low>.7f);
    CharacterCues full,half;
    full.strike(0); half.strike(0);
    float peak=0, trough=0;
    for(int i=0;i<30;++i) {
        full.advance(1.f/60,0,false);
        half.advance(1.f/120,0,false); half.advance(1.f/120,0,false);
        assert(std::abs(full.stroke[0]-half.stroke[0])<.002f);
        peak=std::max(peak,full.stroke[0]); trough=std::min(trough,full.stroke[0]);
        assert(full.stroke[1]==0);
    }
    assert(peak>4 && peak<7 && trough<-.7f && std::abs(full.stroke[0])<.01f);
    for(int frame=0;frame<120;++frame) {
        if(frame%4==0) full.strike(1);
        full.advance(1.f/60,0,false);
        assert(std::abs(full.stroke[1])<10);
    }
    // The other hand keeps typing for a beat. Hover above the last key
    // without snapping back to the body when the first key is released.
    q=Input{};
    q.grounded=true;
    const float dt=1.f/60;
    auto& hand=q.hover[0];
    for(int i=0;i<12;++i) hand.step(dt,true,false,145,259);
    assert(withinRadius(solve(q).limb[0].hand,{145,259},.01f));
    for(int i=0;i<30;++i) hand.step(dt,false,false,0,0,true);
    for(int i=0;i<15;++i) hand.step(dt,false,false,0,0);
    assert(withinRadius(solve(q).limb[0].hand,{145,251},.01f));
    V prev=solve(q).limb[0].hand;
    for(int i=0;i<18;++i) {
        hand.step(dt,true,false,162,257);
        auto v=solve(q).limb[0].hand;
        assert(withinRadius(prev,v,7));
        prev=v;
    }
    assert(withinRadius(prev,{162,257},.01f));
    for(int i=0;i<40;++i) {
        hand.step(dt,false,false,0,0);
        auto v=solve(q).limb[0].hand;
        assert(withinRadius(prev,v,9));
        prev=v;
    }
    assert(!hand.valid && solve(q).press[0]==0);
    for(int i=0;i<20;++i) hand.step(dt,true,true,78,258);
    assert(hand.mouse && withinRadius(solve(q).limb[0].hand,{78,258},.01f));
    q.grounded=false;
    assert(solve(q).press[0]==0 && solve(q).limb[0].hand.y<210);
    Input desk;
    desk.grounded=true;
    assert(!solve(desk).desk);
    desk.desk=true;
    desk.width=1.04f;
    desk.headScale=1.12f;
    desk.greet=1;
    V previousCuff{};
    for(int frame=0;frame<=105;++frame) {
        desk.wavePhase=frame/105.f;
        const auto p=solve(desk);
        const auto& a=p.limb[0];
        assert(p.desk && hit(p,p.head)==1);
        assert(!withinRadius(a.shoulder,a.cuff,15));
        assert(withinRadius(a.elbow,a.cuff,40) && !withinRadius(a.elbow,a.cuff,32));
        if(frame) assert(withinRadius(previousCuff,a.cuff,8));
        if(p.lift>.9f) assert(hit(p,{a.cuff.x,a.cuff.y-28})==2);
        previousCuff=a.cuff;
    }
    desk.greet=0;
    desk.drink=1;
    desk.tilt=.18f;
    for(int frame=0;frame<80;frame++) {
        desk.time=frame*dt;
        const auto p=solve(desk);
        const auto c=std::cos(p.angle),sn=std::sin(p.angle);
        const V lip={p.head.x+p.radius*(-.48f*c-.67f*sn),p.head.y+p.radius*(-.48f*sn+.67f*c)};
        assert(withinRadius(p.straw,lip,.01f) && hit(p,p.cup)==2);
    }
    desk.drink=0;
    desk.sleep=1;
    for(const auto& a:solve(desk).limb) assert(withinRadius(a.cuff,a.elbow,49));
    desk.sleep=0;
    for(V target:{V{78,258},V{142,259},V{192,258}}) {
        desk.weight[0]=1;
        desk.contact[0]=target;
        const auto a=solve(desk).limb[0];
        assert(withinRadius(a.hand,target,.01f));
        assert(std::abs(a.hand.y-a.cuff.y-19)<.01f);
    }
    desk.ninja=true;
    assert(!solve(desk).desk);
    SkinSpec s;
    std::string error;
    const std::string pilot=R"({"formatVersion":2,"name":"test","renderStyle":"pilot","palette":{"body":"#285679","paws":"#f2b635","iris":"#493024"},"partTextureOptions":{"deskPose":)";
    assert(SkinSpec::parse(pilot+"true}}",s,error) && s.partTextureOptions.deskPose);
    assert(!SkinSpec::parse(pilot+"1}}",s,error) && error.find("deskPose")!=std::string::npos);
    for(auto key:{"glance","cap","sip","cup","wavePalm","smile","focus","turn","purse","press","grip"}) {
        std::string json=std::string(R"({"name":"test","formatVersion":2,"renderStyle":"pilot","palette":{"body":"#285679","paws":"#f2b635","iris":"#493024"},"partTextures":{")")+key+R"(":"not_png"}})";
        assert(!SkinSpec::parse(json,s,error) && error.find(key)!=std::string::npos);
    }
    puts("PASS: expressive pack validation, gaze, proximity, sip interruption and native targets");
}
