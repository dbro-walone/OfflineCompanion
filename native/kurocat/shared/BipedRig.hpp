#pragma once
#include <cmath>
#include <algorithm>
#include "CharacterCues.hpp"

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
    float wavePhase=-1, stroke[2]{};
    bool strawOnFace=false;
    HandHover hover[2]{};
    bool desk=false;
    DeskRelease release{};
    bool tablet=false;
};
struct Limb { V shoulder, elbow, hand, hip, knee, foot, cuff; };
struct Pose {
    V head, chest;
    float angle=0, radius=0, roll=0;
    Limb limb[2];
    V cup{}, straw{};
    float sip=0, palm=0, wrist=0;
    float press[2]{};
    bool desk=false;
    float lift=0;
    float gripFade=1, parkedCup=0;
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
inline float mouseLean(const Input& q) {
    const auto& h=q.hover[0];
    if(q.tablet || !h.valid) return 0;
    // Follow the moving hand through a key/mouse handoff. A key at the far
    // edge of the keyboard must not pull the body towards the mouse.
    return smooth(std::min(h.amount,h.mouseBlend))*
        (1-smooth(q.drag))*(1-smooth(q.sleep))*(1-unit(q.cover));
}
// Desk characters sit just behind the native input deck. Targets are still
// fingertip locations on that deck. The arm ends at a separate wrist pivot.
inline void solveDesk(const Input& q, Pose& p, float d,float z,float reach,float follow,
                      float raise,float beat,float floatY) {
    p.desk=true;
    const float cover=unit(q.cover);
    p.lift=raise*(1-.25f*unit(q.weight[0]));
    const float mouse=mouseLean(q);
    const float x=184+q.shift+std::clamp(.16f*follow,-10.f,10.f)+22*d*q.swing-3*p.sip-7*mouse;
    const float y=208+floatY-2*p.lift+3*reach+7*z-7*d+4*mouse;
    p.chest={x,y};
    p.roll=.78f*q.lean+.36f*d*q.swing+.12f*z-.035f*p.lift-.028f*p.sip;
    p.radius=81*q.headScale;
    p.angle=.78f*q.tilt+.55f*p.roll+.33f*z;
    p.head={x+40*p.roll+7*q.yaw+14*z,
            y-99+q.nod*.62f+5*q.pitch+17*z+2*reach};
    const float sip=p.sip;
    const float swallow=.5f-.5f*std::cos(5.6f*q.time);
    p.head.y+=sip*(2.5f*swallow-3)+11*sip*(1-sip);
    p.angle+=sip*(.04f+.024f*swallow);
    const float c=std::cos(p.angle),sn=std::sin(p.angle);
    const V lip={p.head.x+2*p.radius*(-.24f*c-.335f*sn),
                 p.head.y+2*p.radius*(-.24f*sn+.335f*c)};
    for(int k=0;k<2;k++) {
        const float s=k?1.f:-1.f;
        auto& a=p.limb[k];
        const float contact=unit(q.weight[k]);
        const float w=(.54f*contact+.46f*smooth(contact))*(1-z)*(1-d);
        const float lift=k?0:p.lift;
        a.shoulder={x+s*51*q.width*std::clamp(q.shoulders,.87f,1.12f),
                    y-17+s*30*p.roll-5*lift};
        a.shoulder.x+=w*std::clamp(.14f*(q.contact[k].x-a.shoulder.x),-9.f,9.f);
        a.shoulder.y+=4*w;
        if(!k) a.shoulder.y+=4*mouse;
        // Pivot the wrist around the elbow on the way up. Interpolating the
        // two endpoints separately collapses the forearm mid-wave.
        V elbow={x+s*(88+11*lift),y+13-23*lift+s*p.roll*18};
        // As the hand passes in front of the shoulder, let the elbow
        // flare and foreshorten the projected forearm by a few pixels.
        const float sweep=4*lift*(1-lift);
        a.shoulder.x+=8*sweep;
        elbow.x-=5*sweep;
        const float arc=.18f-lift*(2.02f-.16f*beat);
        const float radius=39-6*sweep;
        const float settle=k ? 1.f : (1-smooth(lift/.34f))*(1-sip);
        V cuff={elbow.x-s*radius*std::cos(arc),elbow.y+radius*std::sin(arc)};
        elbow.x-=4*s*settle;
        elbow.y-=6*settle;
        if(!k) {
            const float path=4*sip*(1-sip);
            elbow.x-=18*sip+7*path;
            elbow.y-=21*sip;
            cuff=mix(cuff,{lip.x-33,lip.y+44},sip);
            cuff.x-=8*path;
            cuff.y+=13*path;
        }
        cuff=mix(cuff,{x+s*37+13,y+9},z);
        if(!k) {
            elbow.x+=17*z;
            elbow.y+=6*z;
            a.shoulder.x+=12*z;
        }
        cuff=mix(cuff,{x+s*68,y+31+6*std::sin(q.time*4+s)},d);
        // An open palm is anchored at its cuff. A key is anchored at the index pad.
        V rest={cuff.x-s*4,cuff.y+19};
        a.hand=mix(rest,q.contact[k],w);
        a.hand.y-=(9*w*(1-w)+q.stroke[k]*(.35f+.65f*w))*(1-z)*(1-d);
        a.hand=mix(a.hand,{p.head.x+s*32,p.head.y+8},cover);
        a.cuff={a.hand.x+s*4,a.hand.y-19};
        if(!k && sip>0) {
            p.cup={a.cuff.x+20,a.cuff.y-4};
            p.straw={p.cup.x+13,p.cup.y-40};
        }
        // Outward elbow pole. Dampen the bend for short reaches, and keep
        // the shoulder from changing sides as a finger lifts off a near key.
        const float dx=a.cuff.x-a.shoulder.x,dy=a.cuff.y-a.shoulder.y;
        const float span=std::hypot(dx,dy);
        const float r=43*std::clamp(q.reach,.93f,1.1f);
        const float bow=std::sqrt(std::max(100.f,r*r-.25f*span*span));
        const float turn=std::atan2(-s*dx,std::max(29.f,dy));
        const V bent={a.shoulder.x+.5f*dx+s*bow*std::cos(turn),
                      a.shoulder.y+.5f*dy+bow*std::sin(turn)};
        a.elbow=mix(elbow,bent,w);
        // The forearm points towards the viewer when resting on a mouse.
        // Keep the elbow close to the ribcage, leaving the fingertip fixed.
        if(!k && mouse>0) {
            const V tucked={a.shoulder.x+.5f*dx-16,a.shoulder.y+.5f*dy-9.5f};
            a.elbow=mix(a.elbow,tucked,mouse);
        }
        a.elbow=mix(a.elbow,{x+62*s,p.head.y+48},cover);
    }
}
inline Pose basePose(Input q) {
    Pose p;
    const bool n=q.ninja;
    const float d=smooth(q.drag), z=smooth(q.sleep)*(1-d);
    const bool grounded=q.grounded && !n;
    if(grounded) for(int k=0;k<2;++k) {
        if(q.hover[k].valid) {
            q.contact[k]={q.hover[k].x,q.hover[k].y};
            q.weight[k]=q.hover[k].amount;
        }
        p.press[k]=smooth((q.weight[k]-.08f)/.8f)*(1-z)*(1-d)*(1-unit(q.cover));
    }
    const float floatY=grounded ? std::sin(q.time*2.6f)*1.35f*(1-z) :
        std::sin(q.time*(n?2.8f:1.9f))*(n?1.4f:5.5f)*(1-z);
    // Follow reaches with the shoulders before extending the forearms.
    const float free=(1-z)*(1-d)*(1-unit(q.cover));
    const float wl=unit(q.weight[0])*free, wr=unit(q.weight[1])*free;
    float follow=((q.contact[0].x-156)*wl+(q.contact[1].x-212)*wr)/std::max(1.f,wl+wr);
    float reach=std::max(wl,wr);
    // Time the wave from the action onset. Lift the elbow, unfurl the hand,
    // then trail the forearm by a fraction of a cycle at the wrist.
    const float u=q.wavePhase<0 ? .5f : unit(q.wavePhase);
    const float raise=grounded ? unit(q.greet)*smooth(u/.28f)*smooth((1-u)/.27f)*free : 0;
    const float swing=14.5f*(u-.27f);
    const float beat=std::sin(swing);
    p.palm=smooth((raise-.15f)/.68f)*(1-wl);
    p.wrist=p.palm*(.38f*std::sin(swing-.54f)-.12f);
    // The drink cue winds down on input. For the desk pose, avoid
    // accelerating that return by multiplying two decay envelopes.
    const float sip=q.desk ? std::min(q.drink,1-reach) : q.drink*(1-reach);
    p.sip=grounded ? smooth(sip)*free : 0;
    if(grounded && q.desk) {
        solveDesk(q,p,d,z,reach,follow,raise,beat,floatY);
        return p;
    }

    // Feet stay planted. Let shoulder reach and the native shift spring do
    // most of the work so alternating taps don't bounce the entire torso.
    const float balance=grounded ? std::clamp(.13f*follow,-10.f,10.f) :
        std::clamp(.46f*follow,-33.f,33.f);
    const float mouse=grounded ? mouseLean(q) : 0;
    const float x=184+q.shift+q.swing*28*d+balance-2.6f*raise-3*p.sip-24*mouse;
    const float y=grounded ? 155+floatY+z*25-d*7+smooth(reach)*4-2*raise+11*mouse :
        (n?177.f:165.f)+floatY+z*(n?9:21)-d*21+reach*(n?16:23);
    p.chest={x,y};
    p.roll=q.lean+q.swing*d*.42f+(n?0:.31f)*z+q.dizzy*.14f*std::sin(8*q.time)
        -.026f*raise-.032f*p.sip-.14f*mouse;
    p.head={x+p.roll*40+q.yaw*8+(n?0:24)*z,
            y-(n?60:63)+q.nod*.76f+q.pitch*5+z*(n?5:28)};
    p.angle=q.tilt+p.roll*.52f+z*(n?-.06f:.53f);
    p.radius=(n?54.f:grounded && !q.strawOnFace?60.f:58.f)*q.headScale;
    if(p.sip>0) {
        // A small nod follows the cup. Its final position is solved from
        // the rotated lip socket, including each swallow during the hold.
        const float swallow=.5f-.5f*std::cos(5.6f*q.time);
        p.head.y+=p.sip*(1.8f*swallow-3.f)+9.f*p.sip*(1-p.sip);
        p.angle+=(.06f+.023f*swallow)*p.sip;
        const float c=std::cos(p.angle), t=std::sin(p.angle);
        const V lip=q.strawOnFace ? V{-.31f,.43f} : V{-.24f,.335f};
        const V tip={p.head.x+2*p.radius*(lip.x*c-lip.y*t),
                     p.head.y+2*p.radius*(lip.x*t+lip.y*c)};
        p.straw=q.strawOnFace ? V{8,-35} : V{11,-36};
        p.cup={tip.x-p.straw.x,tip.y-p.straw.y};
    }
    for(int k=0;k<2;k++) {
        auto& a=p.limb[k];
        const float s=k?1.f:-1.f;
        const float kick=std::sin(q.time*4+s)*d;
        a.hip={x+s*16*q.width,y+21-(grounded?4:11)*reach};
        a.knee=mix({x+s*(n?43.f:34.f)*q.width,y+(n?22.f:32.f)+floatY*s-16*reach},
                   {x+s*17+kick*9,y+46},d);
        a.foot=mix({x+s*(n?51.f:38.f)*q.width,y+(n?48.f:55.f)+s*floatY*.65f-reach*(n?16:23)},
                   {x+s*(20+kick*9)+q.swing*18,y+73+kick*5},d);
        if(grounded) {
            a.knee=mix(a.knee,{184+.56f*(x-184)+s*22,y+43-4*reach-9*mouse},1-d);
            a.foot=mix(a.foot,{184+s*23-23*mouse,219},1-d);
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
                const float w=unit(q.weight[k]);
                a.shoulder.x+=std::clamp((q.contact[k].x-a.shoulder.x)*.10f,-5.f,5.f)*w*free;
                a.shoulder.y+=3.f*w*free;
                if(!k) {
                    a.shoulder.x+=5*mouse;
                    a.shoulder.y+=7*mouse;
                }
                rest={x+s*40,y+31+std::sin(q.time*2+s)*1.5f};
                if(!k) {
                    // Outward rather than through the chest on the way up.
                    a.shoulder.y-=raise*4;
                    rest=mix(rest,{x-75+8*beat,y-44-3*std::cos(2*swing)},raise);
                    rest.x-=47*raise*(1-raise);
                    rest=mix(rest,{p.cup.x-10,p.cup.y+4},p.sip);
                    const float arc=4*p.sip*(1-p.sip);
                    rest.x-=14*arc;
                    rest.y+=11*arc;
                } else {
                    rest.x-=4*raise+6*p.sip;
                    rest.y-=6*raise+3*p.sip;
                }
            } else if(k) rest=mix(rest,{x+78+12*std::sin(10*q.time),y-38-21*q.wave},greet);
            rest=mix(rest,{x+24+s*20,218},z);
        }
        rest=mix(rest,{x+s*(42+kick*9)+q.swing*22,y+44+kick*5},d);
        const float contact=unit(q.weight[k]);
        const float blend=grounded ? .46f*smooth(contact)+.54f*contact : contact;
        a.hand=mix(rest,q.contact[k],blend*(1-d)*(1-z));
        if(grounded) {
            const float lift=4*contact*(1-contact);
            a.hand.x+=s*3.5f*lift*free;
            a.hand.y-=(4*lift+q.stroke[k]*(.4f+.6f*blend))*free;
        }
        a.hand=mix(a.hand,{p.head.x+s*21,p.head.y+3},unit(q.cover));
        if(!k && p.sip>0) {
            // Carry the can even through the outward arc and interruption.
            p.cup={a.hand.x+10,a.hand.y-4};
            p.straw={p.cup.x+p.straw.x,p.cup.y+p.straw.y};
        }
        float span=std::hypot(a.hand.x-a.shoulder.x,a.hand.y-a.shoulder.y);
        const float length=(n?31.f:34.f)*q.reach;
        a.elbow=joint(a.shoulder,a.hand,std::max(length,.51f*span),s);
        if(grounded) {
            // Keep elbows under the shoulders when waving through the horizontal.
            // The normal IK bend can otherwise flip above the eyes on a short reach.
            V relaxed=mix(a.shoulder,a.hand,.52f);
            relaxed.x+=s*10;
            relaxed.y+=15*z-3;
            if(!k) {
                relaxed=mix(relaxed,{x-62+beat*2,y-3},raise);
                relaxed.x-=6*p.sip;
                relaxed.y+=8*p.sip;
            }
            a.elbow=mix(relaxed,a.elbow,unit(blend*(1-z)*(1-d)+q.cover));
            if(!k && mouse>0) {
                const V wrist={a.hand.x-3.1f,a.hand.y-18.5f};
                V bent=mix(a.shoulder,wrist,.5f);
                bent.x-=9;
                bent.y-=5;
                a.elbow=mix(a.elbow,bent,mouse);
            }
        }
    }
    return p;
}
// Short acceleration and braking ramps leave room for a steady traverse.
inline float travel(float t) {
    constexpr float ramp=.16f;
    t=unit(t);
    if(t<ramp) return t*t/(2*ramp*(1-ramp));
    if(t>1-ramp) return 1-(1-t)*(1-t)/(2*ramp*(1-ramp));
    return (t-.5f*ramp)/(1-ramp);
}
inline Pose solve(Input q) {
    auto& hand=q.hover[0];
    const auto& start=q.release;
    if(!q.desk || q.ninja || !q.grounded || !hand.valid || q.cover>0 || q.drag>.01f ||
       q.sleep>.01f || (start.greeting<.01f && start.drink<.01f)) return basePose(q);

    Input source=q;
    source.greet=start.greeting;
    source.wavePhase=start.phase;
    source.drink=start.drink;
    for(int i=0;i<2;i++) {
        source.hover[i]={};
        source.weight[i]=source.stroke[i]=0;
    }
    q.greet=q.drink=0;
    if(start.age>.34f) return basePose(q);
    const Pose from=basePose(source);
    const float rampTime=hand.beganOnMouse?.22f:.135f;
    const float duration=std::max(rampTime,.135f+.11f*from.lift+.010f*from.sip);
    const float t=travel(start.age/duration);
    // On a quick tap the normal eight-pixel hover can start before a raised
    // hand has landed. Follow the current key, then release into that hover.
    const float landing=1-smooth((start.age-duration-.016f)/.075f);
    const float dx=hand.tx-hand.x, dy=hand.ty-hand.y-hand.clearance;
    const float pad=hand.mouse ? 0 : .85f*(1-smooth(std::hypot(dx,dy)/14));
    hand.x+=landing*pad*dx;
    hand.y+=landing*(hand.clearance+pad*dy);
    Pose p=basePose(q);
    // Put the can down behind the keyboard. After release it has its own
    // path, so it cannot follow the fingers across a row of keys.
    if(from.sip>.001f) {
        const float lower=travel(start.age/.11f);
        p.gripFade=1-smooth((start.age-.016f)/.047f);
        p.parkedCup=smooth(from.sip*4)*smooth(start.age/.045f)*(1-smooth((start.age-.18f)/.15f));
        p.cup=mix(from.cup,{from.cup.x+10,238},lower);
        p.straw={p.cup.x+13-7*lower,p.cup.y-40};
    }
    if(t>=1) return p;

    Input goal=q;
    // The flight already animates the reach. Do not apply the native
    // rest-to-contact envelope a second time to its moving destination.
    goal.hover[0].amount=unit(hand.amount/std::max(.001f,unit(start.age/rampTime)));
    const auto end=basePose(goal).limb[0];
    const auto& begin=from.limb[0];
    auto& a=p.limb[0];
    a.shoulder=mix(begin.shoulder,end.shoulder,t);
    a.cuff=mix(begin.cuff,end.cuff,t);
    const V u={begin.cuff.x-begin.elbow.x,begin.cuff.y-begin.elbow.y};
    const V v={end.cuff.x-end.elbow.x,end.cuff.y-end.elbow.y};
    const float angle=std::atan2(u.y,u.x)*(1-t)+std::atan2(v.y,v.x)*t;
    const float length=std::hypot(u.x,u.y)*(1-t)+std::hypot(v.x,v.y)*t;
    // Share the arc between elbow and cuff. On the way to the mouse
    // there is less space on the outside of the upper arm.
    const V polar={a.cuff.x-length*std::cos(angle),a.cuff.y-length*std::sin(angle)};
    const V straight=mix(begin.elbow,end.elbow,t);
    const float outside=unit((130-end.cuff.x)/50);
    a.elbow=mix(straight,polar,.55f-.2f*outside);
    const float arc=.115f+.39f*outside;
    a.cuff.x+=arc*(straight.x-polar.x);
    a.cuff.y+=arc*(straight.y-polar.y);
    a.hand={a.cuff.x+4,a.cuff.y+19};
    p.lift=from.lift*(1-t);
    p.palm=from.palm*(1-t);
    p.wrist=from.wrist*(1-t);
    p.sip=from.sip*(1-t);
    p.head=mix(from.head,p.head,t);
    p.angle=from.angle+(p.angle-from.angle)*t;
    return p;
}
inline bool withinRadius(V a,V b,float r) { return std::hypot(a.x-b.x,a.y-b.y)<=r; }
inline bool onLink(V v,V a,V b,float r) {
    float x=b.x-a.x,y=b.y-a.y;
    return withinRadius(v,mix(a,b,unit(((v.x-a.x)*x+(v.y-a.y)*y)/std::max(.01f,x*x+y*y))),r);
}
inline float deskPalmAngle(const Pose& p) {
    return p.wrist+1.065f*(1-smooth((p.lift-.35f)/.65f));
}
inline int hit(const Pose& p,V v) {
    if(p.desk) {
        for(int k=0;k<2;k++) {
            const auto& a=p.limb[k];
            if(withinRadius(v,a.cuff,17)) return 2;
            if(!k && p.lift>.23f) {
                const float angle=deskPalmAngle(p);
                const V palm={a.cuff.x+19*std::sin(angle),a.cuff.y-19*std::cos(angle)};
                if(withinRadius(v,palm,22)) return 2;
            } else if(withinRadius(v,a.hand,14)) return 2;
        }
        if((p.sip>.08f || p.parkedCup>.2f) && withinRadius(v,p.cup,27)) return 2;
        if(withinRadius(v,p.head,p.radius*.94f)) return 1;
        if(withinRadius(v,p.chest,59)) return 2;
        for(const auto& a:p.limb)
            if(onLink(v,a.shoulder,a.elbow,17)||onLink(v,a.elbow,a.cuff,17)) return 2;
        if(v.y>=232 && v.y<=296 && v.x>=58 && v.x<=294) return v.x<118 ? 4 : 3;
        return 0;
    }
    if(withinRadius(v,p.head,p.radius)) return 1;
    if(withinRadius(v,p.chest,42)) return 2;
    for(const auto& a:p.limb)
        if(onLink(v,a.shoulder,a.elbow,13)||onLink(v,a.elbow,a.hand,14)||
           onLink(v,a.hip,a.knee,15)||onLink(v,a.knee,a.foot,16)) return 2;
    if(v.y>=232 && v.y<=296 && v.x>=58 && v.x<=294) return v.x<118 ? 4 : 3;
    return 0;
}
} // namespace biped
