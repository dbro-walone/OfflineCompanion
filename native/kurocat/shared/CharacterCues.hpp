#pragma once
#include <algorithm>
#include <cmath>

namespace biped {
// Track the native target instead of returning to the resting joint after
// every character. No key data is retained, only the last target coordinates.
struct HandHover {
    float x=0, y=0, vx=0, vy=0, tx=0, ty=0;
    float amount=0, wait=0;
    bool mouse=false, valid=false;
    bool beganOnMouse=false;
    float clearance=0, clearanceSpeed=0;
    float mouseBlend=0;

    void step(float dt,bool down,bool onMouse,float targetX,float targetY,bool otherTyping=false) {
        if(down) {
            mouse=onMouse;
            wait=mouse ? 0.f : .32f;
            amount=std::min(1.f,amount+dt/(mouse ? .22f : .135f));
            tx=targetX;
            ty=targetY;
            if(!valid) { x=tx; y=ty; valid=true; beganOnMouse=mouse; }
        } else if(valid) {
            wait=otherTyping && !mouse && amount>=.9f ? .32f : std::max(0.f,wait-dt);
            if(wait<=0) amount=std::max(0.f,amount-dt/.26f);
            if(amount==0) { *this={}; return; }
        } else return;

        // Move the shoulder gradually even when a held key hands off to
        // the mouse in one tick. Input contacts keep their original timing.
        const float targetMouse=mouse ? 1.f : 0.f;
        mouseBlend+=std::clamp(targetMouse-mouseBlend,-dt/.18f,dt/.18f);

        // Close keys are traversed quickly. Long reaches use a slower spring
        // so changing between the board and the mouse doesn't fling an arm.
        const float gy=ty-(down || mouse ? 0.f : 8.f);
        const float omega=std::clamp(55.f-.46f*std::hypot(tx-x,gy-y),19.f,46.f);
        const float decay=std::exp(-omega*dt);
        auto follow=[&](float& v,float& speed,float target) {
            const float gap=v-target;
            const float impulse=(speed+omega*gap)*dt;
            v=target+(gap+impulse)*decay;
            speed=(speed-omega*impulse)*decay;
        };
        follow(x,vx,tx);
        follow(y,vy,gy);
        // Separate just the lift on release. The height of the next row
        // must still follow the same spring as horizontal movement.
        follow(clearance,clearanceSpeed,ty-gy);
    }
};

// Snapshot the gesture just before contact, never the key. Keep the start
// fixed through repeats and chords while the destination follows live input.
struct DeskRelease {
    float age=0, greeting=0, phase=-1, drink=0;
};

// Runtime-only state. All assets are optional; the pack contains no commands.
struct CharacterCues {
    HandHover hover[2]{};
    DeskRelease release{};
    float drink = 0;
    bool curious = false;
    int gaze = 0;
    double capUntil = 0, nextCap = 0;
    bool nearby = false;
    float look = 0, capBlend = 0;
    float wavePhase = -1;
    float stroke[2]{}, speed[2]{};
    double previous = -1, waveStart = 0;
    bool waving = false;

    // A key imparts velocity, never a discontinuous change of wrist position.
    void strike(int side) {
        speed[side] = std::min(560.f, std::max(0.f,speed[side])+395.f);
    }

    void advance(float dt, double now, bool wave, float greeting=0) {
        if(!hover[0].valid)
            release={0,greeting,wavePhase,std::min(drink,1-hover[1].amount)};
        release.age=std::min(.5f,release.age+dt);
        if(wave && !waving) waveStart = now;
        // Keep the phase on interruption. The native greeting spring winds down
        // the raised arm from its actual angle, even before the first oscillation.
        if(wave) wavePhase = std::clamp(float((now-waveStart)/1.75),0.f,1.f);
        waving = wave;

        // Exact damped spring, stable under variable refresh and repeated taps.
        // The first crest lifts the hand, the first trough lands on the key.
        const float decay=std::exp(-20.f*dt);
        const float c=decay*std::cos(41.f*dt), s=decay*std::sin(41.f*dt)/41.f;
        for(int k=0;k<2;k++) {
            const float x=stroke[k], v=speed[k];
            stroke[k]=x*c+(v+20*x)*s;
            speed[k]=v*c-(20*v+2081*x)*s;
            if(std::abs(stroke[k])<.001f && std::abs(speed[k])<.05f)
                stroke[k]=speed[k]=0;
        }
    }

    void update(double now, double idle, float radius, float eyeX, bool blocked) {
        const float dt=previous<0 || now<previous ? 1.f/60 : float(now-previous);
        previous=now;
        // Hysteresis keeps eye textures stable at the center and near the head.
        if(std::abs(eyeX)<.16f) gaze=0;
        if(std::abs(eyeX)>.31f) gaze=eyeX>0 ? 1 : -1;
        const bool entering=!nearby && radius<86;
        if(radius>120) nearby=false;
        else if(entering) nearby=true;
        if(blocked) capUntil=0;
        else if(entering && now>=nextCap) {
            capUntil=now+1.8;
            nextCap=now+6;
        }
        curious=!blocked && (now<capUntil || (idle>=6 && idle<8));
        auto approach=[dt](float current,float target,float rate) {
            const float delta=(target-current)*std::exp(-rate*dt);
            return std::abs(delta)<.001f ? target : target-delta;
        };
        look=approach(look,float(gaze),24);
        capBlend=approach(capBlend,curious ? 1.f : 0.f,17);
        // Use the entire idle beat. A user interruption shortens the return
        // instead of making the prop and holding arm disappear on one frame.
        const float target=!blocked && !curious && idle>18 && idle<22
            ? float(std::min({1.,(idle-18)/.91,(22-idle)/.96})) : 0;
        drink=std::clamp(target,std::max(0.f,drink-6*dt),std::min(1.f,drink+1.6f*dt));
    }
};
}
