#pragma once
#include "CompanionFaces.hpp"
#include "../../shared/BipedRig.hpp"

namespace biped {
inline Pose poseFor(const CatPhysics& ph, const SkinSpec& skin) {
    Input q;
    q.ninja=skin.renderStyle==SkinRenderStyle::Ninja;
    const bool canDrink=skin.hasPartTexture("sip") && skin.hasPartTexture("cup");
    q.grounded=!q.ninja && (skin.hasPartTexture("wavePalm") || canDrink);
    q.strawOnFace=!skin.hasPartTexture("grip");
    q.desk=skin.partTextureOptions.deskPose && !q.ninja &&
        skin.hasPartTexture("helmet") && skin.hasPartTexture("jacket") &&
        skin.hasPartTexture("upperArm") && skin.hasPartTexture("forearm") &&
        skin.hasPartTexture("press") && skin.hasPartTexture("wavePalm") &&
        (!canDrink || !q.strawOnFace);
    q.wavePhase=ph.characterCues.wavePhase;
    q.release=ph.characterCues.release;
    q.tablet=ph.isTabletActive;
    for(int k=0;k<2;k++) {
        q.stroke[k]=ph.characterCues.stroke[k];
        q.hover[k]=ph.characterCues.hover[k];
    }
    if(canDrink && !ph.passwordFieldFocused && !ph.pluginPrivacyCover)
        q.drink=ph.characterCues.drink;
    q.time=ph.time;
    q.shift=ph.bodyShiftX.value;
    q.lean=ph.bodyTilt.value;
    q.tilt=ph.headTilt.value;
    q.yaw=ph.headYaw.value;
    q.pitch=ph.headPitch.value;
    q.nod=ph.headOffsetY.value;
    q.drag=ph.scruffDrag.value;
    q.swing=ph.scruffSwing.value;
    q.sleep=ph.lieIntensity.value;
    q.wave=ph.waveAmount.value;
    q.greet=ph.greeting.value;
    q.cover=ph.pluginFrontPawCoverProgress;
    q.dizzy=ph.dizzyIntensity.value;
    q.width=skin.shape.bodyWidth;
    q.headScale=skin.shape.headScale;
    q.shoulders=skin.shape.armSpacing;
    q.reach=skin.shape.armLength;
    q.weight[0]=ph.contactLeft.value;
    q.weight[1]=ph.contactRight.value;
    const auto l=ph.leftPaw.point(), r=ph.rightPaw.point();
    q.contact[0]={l.x,l.y};
    q.contact[1]={r.x,r.y};
    if(ph.leftPawOnMouse) q.contact[0].y+=3*std::max({ph.mousePressLeft.value,ph.mousePressRight.value,ph.mousePressMiddle.value});
    if(ph.holdsGamepad()) {
        const kuropad::Board board(ph.gamepad,ph.time,184+q.shift);
        for(int i=0;i<2;++i) {
            auto v=kuropad::paw(board,ph.gamepad,!i,i?ph.gamepad.rightLift:ph.gamepad.leftLift,184+q.shift,226.f);
            q.contact[i]={v.x,v.y};
            q.weight[i]=1;
        }
    }
    return solve(q);
}

// All drawing is in the same 360 x 320 logical coordinate space as input.
class Painter {
    using G=Gdiplus::Graphics;
    using Tone=unsigned;
    using Decoder=Gdiplus::Bitmap*(*)(const SkinPartTexture&);
    G& g;
    const CatPhysics& ph;
    const SkinSpec& skin;
    Decoder decode;
    const bool ninja;
    const Pose pose;
    static constexpr Tone ink=0x142038, shadow=0x354565, pearl=0xf8fbff, gold=0xffcc60;
    const Tone cloth,accent,iris;
    static Tone rgb(const SkinColor& c) {
        return (Tone(c.r*255+.5)<<16)|(Tone(c.g*255+.5)<<8)|Tone(c.b*255+.5);
    }
    static Gdiplus::Color color(Tone c) { return Gdiplus::Color(0xff000000u|c); }
    void oval(Tone c,float x,float y,float rx,float ry) {
        Gdiplus::SolidBrush b(color(c));
        g.FillEllipse(&b,x-rx,y-ry,2*rx,2*ry);
    }
    void line(Tone c,float w,V a,V b) {
        Gdiplus::Pen pen(color(c),w);
        pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&pen,a.x,a.y,b.x,b.y);
    }
    void poly(Tone c,std::initializer_list<Gdiplus::PointF> pts) {
        Gdiplus::SolidBrush b(color(c));
        g.FillPolygon(&b,pts.begin(),int(pts.size()));
    }
    void star(float x,float y,float r,Tone c) {
        poly(c,{{x,y-r},{x+r*.25f,y-r*.25f},{x+r,y},{x+r*.25f,y+r*.25f},
                {x,y+r},{x-r*.25f,y+r*.25f},{x-r,y},{x-r*.25f,y-r*.25f}});
    }
    // Cropped passes stay in the original local coordinate system. This
    // lets a hem pass behind the near rim of a shoe or a knitted wristband.
    bool layer(const char* key,float w,float h,float alpha=1,float top=0,float bottom=1) {
        if(auto* tex=skin.partTexture(key)) {
            if(auto* bitmap=decode(*tex)) {
                if(alpha>=.999f && top==0 && bottom==1) g.DrawImage(bitmap,-w/2,-h/2,w,h);
                else if(alpha>.001f) {
                    // Fade decoded layers directly, without allocating a per-frame bitmap.
                    Gdiplus::ColorMatrix cm={};
                    cm.m[0][0]=cm.m[1][1]=cm.m[2][2]=cm.m[4][4]=1.f;
                    cm.m[3][3]=alpha;
                    Gdiplus::ImageAttributes attrs;
                    attrs.SetColorMatrix(&cm,Gdiplus::ColorMatrixFlagsDefault,Gdiplus::ColorAdjustTypeBitmap);
                    const float pixels=float(bitmap->GetHeight());
                    g.DrawImage(bitmap,Gdiplus::RectF(-w/2,(top-.5f)*h,w,(bottom-top)*h),
                                0.f,top*pixels,float(bitmap->GetWidth()),(bottom-top)*pixels,
                                Gdiplus::UnitPixel,&attrs);
                }
                return true;
            }
        }
        return false;
    }
    void link(V a,V b,float size,Tone clothColor,const char* key,bool reverse) {
        if(skin.hasPartTexture(key)) {
            auto state=g.Save();
            g.TranslateTransform((a.x+b.x)/2,(a.y+b.y)/2);
            g.RotateTransform(std::atan2(a.x-b.x,b.y-a.y)*57.29578f);
            if(reverse) g.ScaleTransform(-1,1);
            const bool drawn=layer(key,size+6,std::hypot(a.x-b.x,a.y-b.y)+size*.85f);
            g.Restore(state);
            if(drawn) return;
        }
        line(ink,size+5,a,b);
        line(clothColor,size,a,b);
    }
    bool fitted() const {
        return !ninja && skin.hasPartTexture("wavePalm") && skin.hasPartTexture("glove") &&
            skin.hasPartTexture("press") && skin.hasPartTexture("forearm");
    }
    void shodLeg(const Limb& a,int s) {
        // Keep the sole planted. The opening is over the heel, not over
        // the center of the shoe. Rotate it together with the boot.
        const float angle=ph.scruffDrag.value*26-11+ph.lieIntensity.value*10;
        const float c=std::cos(angle*.017453293f),sn=std::sin(angle*.017453293f);
        const V center={a.foot.x+6*s,a.foot.y};
        const V ankle={center.x+s*(-9*c+6*sn),center.y-9*sn-6*c};
        auto shoe=[&](float top) {
            const auto st=g.Save();
            g.TranslateTransform(center.x,center.y);
            g.ScaleTransform(float(s),1);
            g.RotateTransform(angle);
            layer("boot",39,29,1,top,1);
            g.Restore(st);
        };
        shoe(0);
        const auto st=g.Save();
        g.TranslateTransform(ankle.x,ankle.y);
        g.RotateTransform(std::atan2(a.hip.x-ankle.x,ankle.y-a.hip.y)*57.29578f);
        g.ScaleTransform(float(s),1);
        // Use a single continuous trouser texture with the gathered hem
        // tucked under the shoe tongue. Avoid duplicating the pocket.
        const float len=std::hypot(a.hip.x-ankle.x,a.hip.y-ankle.y)+11;
        g.TranslateTransform(0,3-len/2);
        layer("trouser",24,len);
        g.Restore(st);
        shoe(.34f);
    }
    void leg(const Limb& a,int s) {
        if(fitted() && skin.hasPartTexture("trouser") && skin.hasPartTexture("boot")) {
            shodLeg(a,s);
            return;
        }
        link(a.hip,a.knee,22,ninja?shadow:cloth,"trouser",s<0);
        link(a.knee,a.foot,19,ninja?cloth:0xacc7da,"trouser",s<0);
        const auto st=g.Save();
        g.TranslateTransform(a.foot.x,a.foot.y);
        g.ScaleTransform(float(s),1);
        g.RotateTransform(ph.scruffDrag.value*26-12+ph.lieIntensity.value*12);
        if(!layer("boot",39,30)) {
            line(ink,24,{-4,0},{9,0});
            line(ninja?shadow:cloth,18,{-4,-1},{9,-1});
            line(ink,5,{-9,8},{14,8});
            line(ninja?0x8494b7:accent,5,{-6,-6},{6,-6});
        }
        g.Restore(st);
    }
    float press(int s) const {
        if(ninja || ph.holdsGamepad() || !skin.hasPartTexture("press")) return 0;
        return pose.press[s<0 ? 0 : 1];
    }
    float turnHand(int s,float pivot) const {
        return s*((fitted()?34.f:22.f)*(1-press(s))+97*pivot);
    }
    // The sleeve follows the base of the hand. A finger can stay on the
    // current key while the palm turns, without exposing the cut wrist.
    V wrist(const Limb& a,int s) const {
        const float hold=s<0 ? smooth(pose.sip*4)*pose.gripFade : 0;
        if(pose.desk) {
            const float lift=s<0 ? pose.lift : 0;
            const float pivot=smooth(lift/.37f);
            const float angle=turnHand(s,pivot)*.017453293f;
            const float rise=11.5f-5.5f*pivot;
            const float palm=deskPalmAngle(pose);
            const V down={a.cuff.x+rise*std::sin(angle),a.cuff.y-rise*std::cos(angle)};
            const V up={a.cuff.x-6*std::sin(palm),a.cuff.y+6*std::cos(palm)};
            return mix(mix(down,up,smooth((lift-.23f)/.23f)),{pose.cup.x-32,pose.cup.y+4},hold);
        }
        const float open=s<0 ? smooth((pose.palm-.28f)/.44f) : 0;
        const float angle=pose.wrist*open;
        const float height=11.5f+7*press(s);
        const V down={a.hand.x+s*3.1f*press(s),a.hand.y-height};
        const V up={a.hand.x-7*std::sin(angle),a.hand.y+7*std::cos(angle)};
        return mix(mix(down,up,open),{pose.cup.x-25,pose.cup.y+4},hold);
    }
    void fittedSleeve(const Limb& a,int s) {
        const V end=wrist(a,s);
        const float d=std::hypot(end.x-a.elbow.x,end.y-a.elbow.y);
        const float size=pose.desk?30.f:17.f+2.5f*press(s);
        link(a.shoulder,mix(a.shoulder,a.elbow,.91f),size,cloth,"upperArm",s<0);
        const auto st=g.Save();
        g.TranslateTransform(end.x,end.y);
        g.RotateTransform(std::atan2(a.elbow.x-end.x,end.y-a.elbow.y)*57.29578f);
        if(s<0) g.ScaleTransform(-1,1);
        const float len=std::max(1.58f*size,(d+.53f*size)/.80f);
        const float edge=(d+.53f*size)/len;
        g.TranslateTransform(0,(.5f-edge)*len);
        layer("forearm",size+1,len,1,0,edge-.005f);
        g.Restore(st);
    }
    void sleeve(const Limb& a,int s) {
        if(fitted()) { fittedSleeve(a,s); return; }
        if(pose.desk) {
            // Overlap the rounded UV ends through the bend without moving the wrist.
            const float overlap=7.f/std::max(25.f,std::hypot(a.cuff.x-a.elbow.x,a.cuff.y-a.elbow.y));
            link(a.shoulder,mix(a.shoulder,a.elbow,.89f),31,cloth,"upperArm",s<0);
            link(mix(a.elbow,a.cuff,-overlap),a.cuff,30,cloth,"forearm",s<0);
            return;
        }
        const bool slim=ninja || skin.hasPartTexture("wavePalm");
        V cuff=a.hand;
        cuff.y-=14*press(s);
        if(s<0 && skin.hasPartTexture("grip")) cuff.x-=9*pose.sip;
        link(a.shoulder,a.elbow,slim?17:21,cloth,"upperArm",s<0);
        link(a.elbow,cuff,slim?15:18,ninja?shadow:cloth,"forearm",s<0);
    }
    void deskHand(const Limb& a,int s) {
        const float lift=s<0 ? pose.lift : 0;
        const float open=smooth((lift-.23f)/.23f);
        const float pivot=smooth(lift/.37f);
        const float hold=s<0 ? smooth(pose.sip*4)*pose.gripFade : 0;
        if(hold>.999f) return;
        const auto state=g.Save();
        g.TranslateTransform(a.cuff.x,a.cuff.y);
        if(open<.999f) {
            auto relaxed=g.Save();
            g.RotateTransform(turnHand(s,pivot));
            g.ScaleTransform(float(s)*(1-.22f*pivot),1);
            g.TranslateTransform(0.f,3.8f+4.f*pivot);
            layer("press",37,35,unit(2*(1-open))*(1-hold));
            if(fitted()) layer("glove",33,40,unit(2*(1-open))*(1-hold),0,.27f);
            g.Restore(relaxed);
        }
        if(open>.001f) {
            // Rotate the palm at its base so the cuff stays on the sleeve.
            g.RotateTransform(deskPalmAngle(pose)*57.29578f);
            g.TranslateTransform(0.f,-15.f);
            g.ScaleTransform(float(s)*(.67f+.33f*smooth((lift-.35f)/.65f)),1);
            layer("wavePalm",43,51,open);
        }
        g.Restore(state);
    }
    void hand(const Limb& a,int s) {
        if(pose.desk) { deskHand(a,s); return; }
        const auto st=g.Save();
        g.TranslateTransform(a.hand.x,a.hand.y);
        const float open=!ninja && s<0 && skin.hasPartTexture("wavePalm") ? smooth((pose.palm-.28f)/.44f) : 0;
        const float typing=press(s);
        const float hold=s<0 && skin.hasPartTexture("grip") ? smooth(pose.sip*4) : 0;
        if(open>0) g.RotateTransform(pose.wrist*57.29578f);
        g.ScaleTransform(float(s),1);
        if(hold>=.999f) { g.Restore(st); return; }
        const bool natural=skin.hasPartTexture("press");
        const auto relaxed=g.Save();
        if(natural && open>0) g.RotateTransform(180.f*open);
        if(natural) g.TranslateTransform(3.1f*typing,-11*typing);
        if(!layer("glove",natural?23.f:30.f,natural?29.f:32.f,
                  unit(3*(1-std::max({open,typing,hold}))))) {
            const float greeting=unit(ph.greeting.value);
            if(ninja && greeting>0) {
                line(ink,9,{-5,0},{-5,-23*greeting});
                line(0xffd1a0,5,{-5,0},{-5,-22*greeting});
            }
            const Tone glove=ninja?0x485778:pearl;
            oval(ink,0,0,14,14);
            oval(glove,0,0,11,11);
            oval(ink,-9,2,6,7);
            oval(glove,-8,2,4,5);
            line(accent,4,{-4,-5},{6,-5});
            if(ninja) line(0x8b99b1,2,{-4,3},{5,3});
        }
        g.Restore(relaxed);
        if(open>.001f) {
            auto palm=g.Save();
            g.TranslateTransform(0.f,-8*open);
            layer("wavePalm",32,38,open);
            g.Restore(palm);
        }
        if(typing>.001f) {
            // Index fingertip rather than the palm center meets the physical key.
            g.TranslateTransform(3.1f,-11*typing);
            layer("press",25,25,typing*(1-hold));
            if(fitted()) layer("glove",21,26,typing*(1-hold),0,.27f);
        }
        g.Restore(st);
    }
    void eyes(float spacing,float y) {
        const float shut=unit(ph.effectiveEyeClosure());
        const auto gaze=ph.eyeGaze.point();
        for(int s:{-1,1}) {
            float x=s*spacing;
            if(shut>.78f) {
                float arch=ph.isHappyClosedEyes()?-3.f:2.f;
                line(iris,3,{x-7,y},{x,y+arch});
                line(iris,3,{x,y+arch},{x+7,y});
            } else {
                float h=(1-shut)*(ninja?9.f:11.f);
                x+=gaze.x*5;
                float cy=y+gaze.y*4;
                oval(iris,x,cy,6.7f,h);
                oval(pearl,x+1,cy-h*.43f,2.3f,h*.24f);
                if(ninja) line(cloth,4,{x-s*9,cy-h+1},{x+s*9,cy-h-4});
            }
        }
    }
    void hood() {
        float flutter=std::sin(5*ph.time)*5+ph.scruffSwing.value*14;
        poly(accent,{{-27,-25},{-76,-33+flutter},{-103,-14+flutter},{-81,-17+flutter},{-89,-6+flutter},{-35,-10}});
        poly(accent,{{-44,-19},{-77,1+flutter},{-81,21+flutter},{-65,7+flutter},{-31,-4}});
        oval(ink,-12,-53,20,18);
        oval(cloth,-12,-54,16,14);
        line(accent,7,{-25,-44},{-1,-46});
        oval(ink,0,0,57,52);
        oval(cloth,0,0,54,49);
        oval(ink,0,6,49,31);
        poly(accent,{{-52,-25},{-26,-31},{17,-30},{51,-24},{54,-10},{2,-14},{-53,-9}});
        float cx=ph.headYaw.value*11;
        oval(ink,cx,-22,13,13);
        star(cx,-22,11,gold);
        oval(ink,cx,-22,2,2);
        eyes(20,6);
        poly(shadow,{{-42,23},{0,17},{43,23},{20,36},{-20,36}});
        poly(cloth,{{-42,26},{0,20},{43,26},{18,40},{-18,40}});
        line(0x607299,2,{-8,26},{-2,29});
        line(0x607299,2,{0,25},{6,28});
        poly(accent,{{-39,33},{6,39},{39,31},{39,44},{0,51},{-39,45}});
        poly(accent,{{24,39},{40,41},{53,65+flutter},{40,60+flutter},{35,69+flutter}});
        oval(ink,32,42,8,8); star(32,42,6,gold);
    }
    void helmet() {
        line(ink,5,{39,-26},{52,-58});
        oval(ink,52,-58,8,8); oval(accent,52,-58,5,5);
        for(int s:{-1,1}) {
            line(ink,25,{56.f*s,-11},{56.f*s,13});
            line(accent,19,{56.f*s,-11},{56.f*s,13});
        }
        oval(ink,0,0,62,58);
        oval(cloth,0,0,59,55);
        oval(0x98b5ce,0,4,54,47);
        oval(ink,0,1,52,46);
        oval(0x173653,0,3,47,41);
        if(skin.builtIn && companion::portrait && !ph.passwordFieldFocused && ph.sleepiness<.6f) {
            auto state=g.Save();
            Gdiplus::GraphicsPath path;
            path.AddEllipse(-42.f,-40.f,84.f,84.f);
            g.SetClip(&path,Gdiplus::CombineModeIntersect);
            g.DrawImage(companion::portrait.get(),-43.f,-41.f,86.f,86.f);
            g.Restore(state);
        } else {
            eyes(17,0);
            if(ph.sleepiness<.6f && !ph.passwordFieldFocused) {
                line(accent,3,{-5,15},{0,18}); line(accent,3,{0,18},{5,15});
                for(float x:{-31.f,31.f}) oval(0xff8f8c,x,11,5,2.7f);
            }
        }
        line(pearl,5,{-36,-24},{-28,-31});
        oval(pearl,-20,-35,3,2.4f);
        line(accent,5,{-10,50},{10,50});
    }
    // Authored intermediate expressions remain aligned to the same head socket.
    // Cross only adjacent expressions, and skip the inactive ones completely.
    void facePair(const char* from,const char* to,float mixAmount,bool reflect=false,V offset={}) {
        const float size=pose.radius*2;
        const float t=smooth(mixAmount);
        const bool next=skin.hasPartTexture(to);
        // Match the eye line during a turn. The face moves continuously
        // between sockets while the high-contrast iris changes over quickly.
        const float opacity=(offset.x!=0 || offset.y!=0) ? smooth((t-.36f)/.28f) : t;
        if(!next || t<.999f) {
            const float alpha=next ? unit(4*(1-opacity)) : 1.f;
            const auto st=g.Save();
            if(next && t>0) g.TranslateTransform(size*offset.x*t,size*offset.y*t);
            if(!layer(from,size,size,alpha)) layer("helmet",size,size,alpha);
            g.Restore(st);
        }
        if(next && t>.001f) {
            const auto st=g.Save();
            if(t<1) g.TranslateTransform(size*offset.x*(t-1),size*offset.y*(t-1));
            if(reflect) g.ScaleTransform(-1.f,1.f);
            if(!layer(to,size,size,opacity)) layer("helmet",size,size);
            g.Restore(st);
        }
    }
    void sequence(const char* middle,const char* last,float amount) {
        if(!skin.hasPartTexture(middle)) facePair("helmet",last,amount);
        else if(amount<.5f) facePair("helmet",middle,amount*2);
        else facePair(middle,last,2*amount-1);
    }
    void expression() {
        const auto& cues=ph.characterCues;
        const float joy=std::max({ph.officeCue.smile,pose.palm,unit(ph.greeting.value)*.48f,unit(ph.petHeadIntensity*1.9f)});
        const float closure=unit(ph.effectiveEyeClosure());
        float activity=std::max(press(-1),press(1));
        if(ph.leftPawOnMouse || cues.hover[0].mouse) activity=press(1);
        activity=std::max(activity,ph.officeCue.focus);
        const bool typing=pose.desk && activity>.75f && skin.hasPartTexture("focus");
        if(ph.passwordFieldFocused || ph.pluginPrivacyCover) {
            facePair("helmet","blink",1);
        } else if(ph.sleepiness>.22f) {
            if(ph.sleepiness<.44f && skin.hasPartTexture("blink"))
                facePair("helmet","blink",unit(ph.sleepiness/.44f));
            else facePair("blink","sleep",(ph.sleepiness-.44f)/.16f);
        } else if(joy>.025f && skin.hasPartTexture("happy")) {
            if(typing && joy<.5f && skin.hasPartTexture("smile"))
                facePair("focus","smile",joy*2,false,{0,-.065f});
            else sequence("smile","happy",joy);
        } else if(pose.sip>.001f) {
            if(!skin.hasPartTexture("turn")) facePair("helmet","sip",(pose.sip-.55f)/.22f);
            else if(pose.sip<.4f && typing) facePair("focus","turn",pose.sip/.4f,false,{-.075f,-.035f});
            else if(pose.sip<.4f) facePair("helmet","turn",(pose.sip-.12f)/.27f,false,{-.04f,.025f});
            else if(!skin.hasPartTexture("purse")) facePair("turn","sip",(pose.sip-.59f)/.13f);
            else if(pose.sip<.68f) facePair("turn","purse",(pose.sip-.41f)/.25f,false,{-.045f,-.015f});
            else facePair("purse","sip",(pose.sip-.71f)/.19f,false,{-.02f,0});
        } else if(cues.capBlend>.001f && skin.hasPartTexture("cap")) {
            const auto state=g.Save();
            if(cues.look>.1f) g.ScaleTransform(-1.f,1.f);
            facePair(std::abs(cues.look)>.6f ? "glance" : "helmet","cap",cues.capBlend);
            g.Restore(state);
        } else if(activity>.001f && skin.hasPartTexture("focus")) {
            if(closure>.02f && activity>.85f) facePair("focus","blink",closure);
            else facePair("helmet","focus",activity);
        } else if(closure>.02f && skin.hasPartTexture("blink")) {
            if(std::abs(cues.look)>.6f && skin.hasPartTexture("glance")) {
                const auto state=g.Save();
                if(cues.look>0) g.ScaleTransform(-1.f,1.f);
                facePair("glance","blink",closure);
                g.Restore(state);
            } else facePair("helmet","blink",closure);
        } else {
            facePair("helmet","glance",std::abs(cues.look),cues.look>0);
        }
    }
    void head() {
        auto st=g.Save();
        g.TranslateTransform(pose.head.x,pose.head.y);
        g.RotateTransform(pose.angle*57.29578f);
        if(!ninja && skin.hasPartTexture("helmet") && skin.hasPartTexture("wavePalm")) {
            expression();
        } else {
            g.ScaleTransform(skin.shape.headScale,skin.shape.headScale);
            bool drawn=false;
            if(ph.sleepiness>.55f) drawn=layer("sleep",116,116);
            else if(ph.petHeadIntensity>.28f) drawn=layer("happy",116,116);
            else if(ph.effectiveEyeClosure()>.65f) drawn=layer("blink",116,116);
            else if(pose.sip>.84f) drawn=layer("sip",116,116);
            else if(!ph.passwordFieldFocused) {
                auto face=g.Save();
                if(ph.characterCues.gaze>0) g.ScaleTransform(-1.f,1.f);
                if(ph.characterCues.curious) drawn=layer("cap",116,116);
                if(!drawn && ph.characterCues.gaze) drawn=layer("glance",116,116);
                g.Restore(face);
            }
            if(!drawn && !layer("helmet",116,116)) {
                if(ninja) hood(); else helmet();
            }
        }
        g.Restore(st);
    }
    void straw(float opacity) {
        if(opacity<=.01f) return;
        Gdiplus::Pen pen(Gdiplus::Color((Tone(255*opacity)<<24)|pearl),pose.desk?4.4f:3.5f);
        g.DrawLine(&pen,pose.cup.x,pose.cup.y-(pose.desk?22.f:17.f),pose.straw.x,pose.straw.y);
    }
public:
    Painter(G& graphics,const CatPhysics& physics,const SkinSpec& spec,Decoder decoder,Tone eye):
        g(graphics),ph(physics),skin(spec),decode(decoder),ninja(spec.renderStyle==SkinRenderStyle::Ninja),
        pose(poseFor(ph,spec)),cloth(rgb(spec.palette.body)),accent(rgb(spec.palette.paws)),iris(eye) {}
    void body() {
        const auto st=g.Save();
        g.TranslateTransform(pose.chest.x,pose.chest.y);
        // Custom torsos own the backpack / sword silhouette.
        if(ninja && !skin.hasPartTexture("jacket")) {
            line(ink,12,{-52,24},{66,-65});
            line(shadow,6,{-52,24},{65,-65});
            line(gold,5,{42,-60},{55,-42});
            line(accent,4,{54,-54},{64,-62});
        } else if(!skin.hasPartTexture("jacket")) {
            line(ink,61,{-27,-4},{27,-4});
            line(0x7499b4,55,{-27,-4},{27,-4});
        }
        g.Restore(st);
        if(!pose.desk) for(int k=0;k<2;k++) leg(pose.limb[k],2*k-1);
        auto state=g.Save();
        g.TranslateTransform(pose.chest.x,pose.chest.y);
        g.RotateTransform(pose.roll*57.29578f);
        g.ScaleTransform(skin.shape.bodyWidth,1);
        if(!layer("jacket",pose.desk?132.f:78.f,pose.desk?107.f:76.f)) {
            oval(ink,0,-1,37,39); oval(cloth,0,-1,34,36);
            if(ninja) {
                line(shadow,10,{-22,-19},{9,20});
                line(ink,10,{22,-19},{-13,20});
                line(ink,11,{-28,17},{28,17});
                line(accent,5,{-28,17},{28,17});
                oval(gold,0,17,6,6);
            } else {
                line(ink,20,{-11,8},{11,8});
                line(0x486181,15,{-11,8},{11,8});
                line(accent,5,{-11,8},{-3,8});
                oval(gold,9,8,3,3);
                line(ink,6,{-22,23},{22,23});
            }
        }
        g.Restore(state);
        if(pose.parkedCup>.001f) {
            straw(pose.parkedCup);
            const auto cupState=g.Save();
            g.TranslateTransform(pose.cup.x,pose.cup.y);
            layer("cup",33,51,pose.parkedCup);
            g.Restore(cupState);
        }
    }
    void front() {
        // Hands can cover a sleeping face or a privacy pose, but never erase the keyboard deck.
        const bool sleevesBehind=!ninja && (skin.hasPartTexture("wavePalm") || pose.sip>0);
        if(sleevesBehind) for(int k=0;k<2;k++) sleeve(pose.limb[k],2*k-1);
        head();
        if(pose.sip>.001f && pose.gripFade>.001f) {
            const auto state=g.Save();
            const float opacity=smooth(pose.sip*4)*pose.gripFade;
            straw(opacity);
            g.TranslateTransform(pose.cup.x,pose.cup.y);
            if(skin.hasPartTexture("grip")) {
                g.TranslateTransform(pose.desk?-10.f:-8.f,0.f);
                layer("grip",pose.desk?56.f:44.f,pose.desk?60.f:47.f,opacity);
            } else layer("cup",29,44,opacity);
            g.Restore(state);
        }
        for(int k=0;k<2;k++) {
            if(!sleevesBehind) sleeve(pose.limb[k],2*k-1);
            hand(pose.limb[k],2*k-1);
        }
        if(ph.dizzyIntensity.value>.15f || ph.scruffDizzyIntensity.value>.15f)
            for(int i=0;i<3;i++) {
                float a=ph.dizzyPhase+i*2.0944f;
                star(pose.head.x+std::cos(a)*39,pose.head.y-59+std::sin(a)*7,6,gold);
            }
    }
};
} // namespace biped
