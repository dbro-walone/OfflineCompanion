#include "BipedRig.hpp"
#include <cassert>
using namespace biped;
int main() {
    for(bool ninja:{true,false}) {
        Input q;
        q.ninja=ninja;
        q.contact[0]={78,258}; q.contact[1]={278,248};
        q.weight[0]=q.weight[1]=1;
        auto p=solve(q);
        for(int k:{0,1}) assert(withinRadius(p.limb[k].hand,q.contact[k],.01f));
        assert(hit(p,p.head)==1 && hit(p,p.chest)==2 && hit(p,{0,0})==0);
        q.weight[0]=q.weight[1]=0;
        q.wave=q.greet=1;
        p=solve(q);
        assert(ninja ? p.limb[1].hand.x<200 : p.limb[1].hand.x>250);
        assert(hit(p,p.limb[1].hand)>0);
        q.greet=0;
        q.sleep=1;
        p=solve(q);
        assert(ninja ? p.limb[0].foot.x>160 : p.angle>.6f);
        q.drag=1;
        for(int i=0;i<100;i++) {
            q.time=i/20.f; q.swing=std::sin(q.time);
            p=solve(q);
            assert(p.limb[0].foot.y>p.chest.y+60 && std::isfinite(p.limb[0].elbow.x));
        }
    }
    assert(std::isfinite(joint({0,0},{0,0},31,1).x));
}
