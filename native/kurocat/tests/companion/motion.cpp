#include "CompanionMotion.hpp"
#include <cassert>
using namespace companion;
int main() {
    for (float side : {-1.f, 1.f}) {
        Motion m;
        m.update({1,0,110*side,0});
        m.update({1.04,0,65*side,0});
        assert(m.action()==Action::Dodge);
        assert(m.update({1.23,0}).shift*side < -15);
        assert(m.update({1.24,0,0,0,true}).shift==0 && !m.active());
        m.update({1.5,0,110*side,0});
        m.update({1.54,0,65*side,0});
        assert(!m.active()); // cooldown
        m.update({2,0,90*side,0});
        m.update({2.05,0,80*side,0});
        assert(!m.active()); // gentle approach
        m.update({2.1,0,20*side,0,false,true});
        assert(m.action()==Action::Nuzzle);
        assert(m.update({2.73,0,20*side,0,false,true}).shift*side > 9);
        m.update({4,0,20*side,0,false,true});
        assert(!m.active());
    }
    for (int hz : {10,20,30,60,120,144}) {
        Motion m;
        float peak = 0;
        int waves=0, stretches=0;
        for (int i=0; i<80*hz; ++i) {
            double t=double(i)/hz;
            auto before=m.action();
            Pose p=m.update({t,t});
            if (before!=m.action()) {
                waves+=m.action()==Action::Wave;
                stretches+=m.action()==Action::Stretch;
            }
            peak=std::max(peak,p.wave);
            assert(std::isfinite(p.tilt) && p.wave>=0 && p.wave<=1.001f);
            if (t>30) assert(!m.active());
        }
        assert(waves==1 && stretches==1 && peak>0.94f);
    }
    Motion m;
    m.update({12,12});
    assert(m.action()==Action::Wave);
    assert(m.update({12.4,0}).wave==0 && !m.active());
    m.update({24.5,12});
    assert(!m.active());
    m.update({38.5,26});
    assert(m.action()==Action::Stretch);
    m.update({39,26.5,0,0,true});
    assert(!m.active());
    m.update({61,12,0,0,true});
    assert(!m.active());
}
