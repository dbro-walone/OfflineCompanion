#pragma once
#include <cmath>
#include <algorithm>

namespace biped {
struct V { float x=0, y=0; };
inline V mix(V a, V b, float t) { return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t}; }
inline float unit(float t) { return std::clamp(t,0.f,1.f); }
inline float smooth(float t) { t=unit(t); return t*t*(3-2*t); }
struct Input {
    bool ninja=false;
    float time=0, shift=0, lean=0, tilt=0, yaw=0, pitch=0, nod=0;
    float drag=0, swing=0, sleep=0, wave=0, greet=0, cover=0, dizzy=0;
    float width=1, headScale=1, reach=1, shoulders=1;
    V contact[2]{};
    float weight[2]{};
    bool grounded=false;
    float drink=0;
};
struct Limb { V shoulder, elbow, hand, hip, knee, foot; };
struct Pose {
    V head, chest;
    float angle=0, radius=0, roll=0;
    Limb limb[2];
    V cup{}, straw{};
    float sip=0;
};
// Project a two-link arm onto its target. Increase reach for distant keys,
// keeping the wrist exactly on the input target and the elbow on its own side.
inline V joint(V a,V b,float segment,float side) {
    float dx=b.x-a.x,dy=b.y-a.y;
    const float d=std::hypot(dx,dy);
    const float bow=std::sqrt(std::max(0.f,segment*segment-d*d*.25f));
    const float f=side*bow/std::max(12.f,d);
    return {(a.x+b.x)*.5f+dy*f,(a.y+b.y)*.5f-dx*f};
}
inline Pose solve(const Input& q) {
    Pose p;
    const bool n=q.ninja;
    const float d=smooth(q.drag), z=smooth(q.sleep)*(1-d);
    const bool grounded=q.grounded && !n;
    const float floatY=grounded ? std::sin(q.time*2.6f)*1.35f*(1-z) :
        std::sin(q.time*(n?2.8f:1.9f))*(n?1.4f:5.5f)*(1-z);
    // Follow reaches with the shoulders before extending the forearms.
    const float free=(1-z)*(1-d)*(1-unit(q.cover));
    const float wl=unit(q.weight[0])*free, wr=unit(q.weight[1])*free;
    float follow=((q.contact[0].x-156)*wl+(q.contact[1].x-212)*wr)/std::max(1.f,wl+wr);
    float reach=std::max(wl,wr);
    const float x=184+q.shift+q.swing*28*d+std::clamp(.46f*follow,-33.f,33.f);
    const float y=grounded ? 155+floatY+z*25-d*7+reach*13 :
        (n?177.f:165.f)+floatY+z*(n?9:21)-d*21+reach*(n?16:23);
    p.chest={x,y};
    p.roll=q.lean+q.swing*d*.42f+(n?0:.31f)*z+q.dizzy*.14f*std::sin(8*q.time);
    p.head={x+p.roll*40+q.yaw*8+(n?0:24)*z,
            y-(n?60:63)+q.nod*.76f+q.pitch*5+z*(n?5:28)};
    p.angle=q.tilt+p.roll*.52f+z*(n?-.06f:.53f);
    p.radius=(n?54.f:58.f)*q.headScale;
    // The drinking head's straw ends at (19%, 93%) in its square texture.
    // Rotate that point with the face, then solve the wrist against the cup.
    p.sip=grounded ? smooth(q.drink)*free*(1-reach) : 0;
    if(p.sip>0) {
        p.angle+=.065f*p.sip;
        const float c=std::cos(p.angle), t=std::sin(p.angle);
        const float scale=116*q.headScale;
        p.straw={p.head.x+scale*(-.31f*c-.43f*t),p.head.y+scale*(.43f*c-.31f*t)};
        p.cup=mix({x-55,y+31},{p.straw.x-8,p.straw.y+35},p.sip);
    }
    for(int k=0;k<2;k++) {
        auto& a=p.limb[k];
        const float s=k?1.f:-1.f;
        const float kick=std::sin(q.time*4+s)*d;
        a.hip={x+s*16*q.width,y+21-11*reach};
        a.knee=mix({x+s*(n?43.f:34.f)*q.width,y+(n?22.f:32.f)+floatY*s-16*reach},
                   {x+s*17+kick*9,y+46},d);
        a.foot=mix({x+s*(n?51.f:38.f)*q.width,y+(n?48.f:55.f)+s*floatY*.65f-reach*(n?16:23)},
                   {x+s*(20+kick*9)+q.swing*18,y+73+kick*5},d);
        if(grounded) {
            a.knee=mix(a.knee,{x+s*22,y+43-11*reach},1-d);
            a.foot=mix(a.foot,{x+s*23,219},1-d);
        }
        a.foot=mix(a.foot,{x+s*(n?10.f:42.f),223-s*3},z);
        a.shoulder={x+s*(n?26.f:32.f)*q.width*q.shoulders,y-9+p.roll*s*22};
        V rest={x+s*(n?28.f:46.f),y+(n?25.f:29.f)+std::sin(q.time*2+s)*2};
        float greet=unit(q.greet);
        if(n) {
            // A two-handed seal, then a low seated meditation.
            rest=mix(rest,{x+s*10,y+1-q.wave*9},greet);
            rest=mix(rest,{x+s*32,199},z);
        } else {
            if(grounded) {
                rest={x+s*40,y+31+std::sin(q.time*2+s)*1.5f};
                if(!k) {
                    rest=mix(rest,{x-75+9*std::sin(10*q.time),y-31-19*q.wave},greet);
                    rest=mix(rest,{p.cup.x-10,p.cup.y+4},p.sip);
                }
            } else if(k) rest=mix(rest,{x+78+12*std::sin(10*q.time),y-38-21*q.wave},greet);
            rest=mix(rest,{x+24+s*20,218},z);
        }
        rest=mix(rest,{x+s*(42+kick*9)+q.swing*22,y+44+kick*5},d);
        a.hand=mix(rest,q.contact[k],unit(q.weight[k])*(1-d)*(1-z));
        a.hand=mix(a.hand,{p.head.x+s*21,p.head.y+3},unit(q.cover));
        float span=std::hypot(a.hand.x-a.shoulder.x,a.hand.y-a.shoulder.y);
        const float length=(n?31.f:34.f)*q.reach;
        a.elbow=joint(a.shoulder,a.hand,std::max(length,.51f*span),s);
        if(grounded) {
            // Keep elbows under the shoulders when waving through the horizontal.
            // The normal IK bend can otherwise flip above the eyes on a short reach.
            V relaxed=mix(a.shoulder,a.hand,.52f);
            relaxed.x+=s*(9+5*p.sip);
            relaxed.y+=4+z*8;
            if(!k) relaxed=mix(relaxed,{x-64,y+6},greet*(1-d));
            a.elbow=mix(relaxed,a.elbow,unit(q.weight[k]+q.cover));
        }
    }
    return p;
}
inline bool withinRadius(V a,V b,float r) { return std::hypot(a.x-b.x,a.y-b.y)<=r; }
inline bool onLink(V v,V a,V b,float r) {
    float x=b.x-a.x,y=b.y-a.y;
    return withinRadius(v,mix(a,b,unit(((v.x-a.x)*x+(v.y-a.y)*y)/std::max(.01f,x*x+y*y))),r);
}
inline int hit(const Pose& p,V v) {
    if(withinRadius(v,p.head,p.radius)) return 1;
    if(withinRadius(v,p.chest,42)) return 2;
    for(const auto& a:p.limb)
        if(onLink(v,a.shoulder,a.elbow,13)||onLink(v,a.elbow,a.hand,14)||
           onLink(v,a.hip,a.knee,15)||onLink(v,a.knee,a.foot,16)) return 2;
    if(v.y>=232 && v.y<=296 && v.x>=58 && v.x<=294) return v.x<118 ? 4 : 3;
    return 0;
}
} // namespace biped
