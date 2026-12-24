#include "PetRig.h"
#include "../kurocat/shared/BipedRig.hpp"

// All contacts and gestures use the same 360 x 320 coordinates and damped
// hand solver as the Windows portrait renderer. No keycodes cross this ABI.
struct WZRig {
    biped::CharacterCues cues;
    biped::Input q;
    biped::Pose pose;
    biped::V target[2]{};
    double elapsed=0, idle=0, until[2]{}, mouseUntil=0;
    double cueTime=-10, nextGreeting=12, nextBlink=3.6;
    float x=0, y=0, mx=83, my=259, smile=0, focus=0, blink=0;
    int action=0;
    bool click=false, dragging=false, focusing=false;
    void interrupt() {
        action=0;
        idle=0;
        nextGreeting=12;
    }
};
static WZPoint point(biped::V p) { return {p.x,p.y}; }
static WZArm arm(const biped::Limb& a,float p) {
    return {point(a.shoulder),point(a.elbow),point(a.hand),point(a.cuff),point(a.hip),point(a.foot),p};
}
WZRig *wzCreateRig() { return new WZRig; }
void wzDestroyRig(WZRig *rig) { delete rig; }
void wzReset(WZRig *rig,int desk) {
    const bool focusing=rig->focusing;
    *rig=WZRig{};
    rig->focusing=focusing;
    auto& q=rig->q;
    q.grounded=true;
    q.desk=desk!=0;
    q.headScale=1.12f;
    q.width=desk ? 1.04f : 1.015f;
    q.shoulders=desk ? 1.f : .92f;
    q.reach=desk ? 1.f : .94f;
    rig->pose=biped::solve(q);
}
void wzFocus(WZRig *r,int active) {
    if(r->focusing==bool(active))return;
    r->focusing=active!=0;
    r->idle=0;
    r->nextGreeting=12;
}
void wzStrike(WZRig *r,int side,double x,double y) {
    if(side<0 || side>1)return;
    r->interrupt();
    r->cues.strike(side);
    r->target[side]={float(x),float(y)};
    r->until[side]=r->elapsed+.175;
    if(side==0) r->mouseUntil=0;
}
void wzPointer(WZRig *r,double x,double y,int down) {
    const float dx=std::clamp(float(x),-8.f,8.f);
    const float dy=std::clamp(float(y),-8.f,8.f);
    const bool changed=std::hypot(dx-r->x,dy-r->y)>.001f;
    r->x=dx;
    r->y=dy;
    // A menu selection or an office click may release just after its cue
    // is dispatched. Do not let that same click cancel the new gesture.
    if(r->action && r->elapsed-r->cueTime<.18 && !(down && !r->click)) {
        r->click=down!=0;
        return;
    }
    if(down && !r->click) {
        r->cues.strike(0);
        r->until[0]=0;
    }
    if(changed || down || r->click) {
        r->interrupt();
        r->mouseUntil=r->elapsed+.31;
    }
    r->click=down!=0;
}
void wzCue(WZRig *r,int code) {
    if(code<=0 || code>6)return;
    r->interrupt();
    r->cueTime=r->elapsed;
    r->mouseUntil=0;
    r->cues.capUntil=0;
    r->action=code==5 ? 0 : code;
}
int wzHit(WZRig *r,double x,double y) {
    return biped::hit(r->pose,{float(x),float(y)});
}
void wzAdvance(WZRig *r,double interval,int autonomous,int drag,WZFrame *f) {
    using namespace biped;
    const float dt=std::clamp(float(interval),.0001f,.05f);
    r->elapsed+=dt;
    r->idle+=dt;
    const double t=r->elapsed;
    auto& q=r->q;
    auto& c=r->cues;
    if(drag || r->dragging!=bool(drag))r->interrupt();
    r->dragging=drag!=0;
    const auto ease=[dt](float& v,float goal,float k) {
        v+=(goal-v)*(1-std::exp(-k*dt));
        if(std::abs(v-goal)<.0003f)v=goal;
    };
    if(r->focusing)autonomous=0;
    if(autonomous && r->idle>=r->nextGreeting) {
        r->nextGreeting=1e8;
        r->action=1;
        r->cueTime=t;
    }
    const double age=t-r->cueTime;
    if(age>(r->action==2 ? 4. : r->action==1 ? 1.75 : 1.55))r->action=0;
    const bool left=t<r->until[0], right=t<r->until[1];
    const bool mouse=!left && !drag && (r->click || t<r->mouseUntil);
    const bool blocked=left || right || mouse || drag;
    const bool wave=r->action==1 && !blocked;
    c.advance(dt,t,wave,q.greet);
    ease(q.greet,wave?1:0,wave?18:12);
    ease(q.drag,drag?1:0,13);
    ease(q.swing,drag?.25f*std::sin(6*t):0,10);
    ease(q.sleep,autonomous && r->idle>33 && !blocked ? 1:0,blocked?32:2.5f);
    ease(r->smile,r->action==3?1:0,9);
    ease(r->focus,(r->action==6 || (r->focusing && !r->action))?1:0,11);
    const float yaw=std::tanh(r->x*1.6f),pitch=std::tanh((r->y+.12f)*1.5f);
    ease(q.yaw,yaw,12);
    ease(q.pitch,pitch,12);
    ease(q.tilt,.055f*yaw+.038f*q.greet*std::sin(t*8),10);
    ease(q.lean,.033f*yaw,8);
    q.time=float(std::fmod(t,86400.));
    q.nod=1.25f*std::sin(2.55f*q.time+.2f);
    const float radius=std::hypot(360*r->x,360*r->y+55);
    const bool atMouse=mouse && radius>100;
    double beat=autonomous ? r->idle:0;
    if(r->action==2)beat=18+age;
    if(r->action==4)beat=6+age;
    c.update(t,beat,autonomous && !r->action?radius:999.f,q.yaw,drag || left || right || atMouse || wave || q.sleep>.15f);
    c.hover[0].step(dt,left || atMouse,atMouse,
        atMouse ? r->mx+4*yaw:r->target[0].x,
        atMouse ? r->my+4*pitch+(r->click?3:0):r->target[0].y,right);
    c.hover[1].step(dt,right,false,r->target[1].x,r->target[1].y,left);
    for(int i=0;i<2;i++){q.hover[i]=c.hover[i];q.stroke[i]=c.stroke[i];}
    q.release=c.release;
    q.wavePhase=c.wavePhase;
    q.drink=c.drink;
    if(t>=r->nextBlink+.19)r->nextBlink=t+3.4+std::sin(3*t);
    r->blink=smooth(float(1-std::abs(t-r->nextBlink-.09)/.09));
    const auto& p=(r->pose=solve(q));
    f->left=arm(p.limb[0],p.press[0]);
    f->right=arm(p.limb[1],p.press[1]);
    f->head=point(p.head);f->chest=point(p.chest);
    f->cup=point(p.cup);f->straw=point(p.straw);
    f->angle=p.angle;f->radius=p.radius;f->roll=p.roll;f->width=q.width;
    f->lift=p.lift;f->palm=p.palm;f->palmAngle=deskPalmAngle(p);
    f->wrist=p.wrist;f->sip=p.sip;f->grip=smooth(p.sip*4)*p.gripFade;f->parked=p.parkedCup;
    f->joy=std::max({r->smile,p.palm,q.greet*.48f});
    f->cap=c.capBlend;f->look=c.look;f->blink=r->blink;f->sleep=q.sleep;f->drag=q.drag;
    f->attention=std::max({r->focus,c.hover[0].mouse?0.f:p.press[0],p.press[1]});
    f->animated=blocked || r->action || c.hover[0].valid || c.hover[1].valid ||
        q.drag>0 || q.greet>0 || r->smile>0 || (r->focus>0 && r->focus<1) ||
        c.drink>0 || c.capBlend>0 || (q.sleep>0 && q.sleep<1) ||
        std::abs(q.yaw-yaw)>.01f || t>r->nextBlink-.09;
}
