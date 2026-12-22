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
        if(idle>=19 && idle<=21) {
            assert(p.sip==1 && withinRadius(p.straw,{p.cup.x+8,p.cup.y-35},.01f));
            assert(withinRadius(p.limb[0].hand,p.cup,11));
        }
    }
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
    SkinSpec s;
    std::string error;
    for(auto key:{"glance","cap","sip","cup","wavePalm"}) {
        std::string json=std::string(R"({"name":"test","formatVersion":2,"renderStyle":"pilot","palette":{"body":"#285679","paws":"#f2b635","iris":"#493024"},"partTextures":{")")+key+R"(":"not_png"}})";
        assert(!SkinSpec::parse(json,s,error) && error.find(key)!=std::string::npos);
    }
    puts("PASS: expressive pack validation, gaze, proximity, sip interruption and native targets");
}
