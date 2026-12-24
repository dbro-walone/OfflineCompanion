#pragma once
#ifdef __cplusplus
extern "C" {
#endif

typedef struct WZRig WZRig;
typedef struct { double x, y; } WZPoint;
typedef struct {
    WZPoint shoulder, elbow, hand, cuff, hip, foot;
    double press;
} WZArm;
typedef struct {
    WZArm left, right;
    WZPoint head, chest, cup, straw;
    double angle, roll, radius, width;
    double lift, palm, palmAngle, wrist, sip, grip, parked;
    double look, cap, joy, blink, sleep, attention, drag;
    int animated;
} WZFrame;

WZRig *wzCreateRig(void);
void wzDestroyRig(WZRig *rig);
void wzReset(WZRig *rig,int desk);
void wzFocus(WZRig *rig,int active);
void wzStrike(WZRig *rig,int side,double x,double y);
void wzPointer(WZRig *rig,double x,double y,int down);
void wzCue(WZRig *rig,int code);
void wzAdvance(WZRig *rig,double interval,int autonomous,int drag,WZFrame *frame);
int wzHit(WZRig *rig,double x,double y);

#ifdef __cplusplus
}
#endif
