#pragma once
#include "valve_left_reference.h"
static void palmGestureTests() {
    using namespace gestures;
    auto bones=fingerContact(0);IndexPinchGeometry geometry;std::array<Vec,26> model{};
    check(indexPinchGeometry(bones.data(),31,geometry,&model),"index pinch exports validated palm geometry");
    auto pose=validRayPose();float dot=0;
    pose.qRotation={std::sqrt(.5),-std::sqrt(.5),0,0};
    check(leftPalmUpDot(model,pose,dot)&&dot>.999f,"PICO-calibrated left palm up has positive dot");
    pose.qRotation={std::sqrt(.5),std::sqrt(.5),0,0};
    check(leftPalmUpDot(model,pose,dot)&&dot<-.999f,"v21 accepted orientation now rejected as PICO palm down");
    pose=validRayPose();check(leftPalmUpDot(model,pose,dot)&&std::abs(dot)<.001f,"sideways palm has zero upward dot");
    pose.qWorldFromDriverRotation={std::sqrt(.5),-std::sqrt(.5),0,0};
    check(leftPalmUpDot(model,pose,dot)&&dot>.999f,"world-from-driver rotation participates in palm orientation");
    pose=validRayPose();pose.qDriverFromHeadRotation={std::sqrt(.5),-std::sqrt(.5),0,0};
    check(leftPalmUpDot(model,pose,dot)&&dot>.999f,"original raw device offset participates in palm orientation");
    auto reference=valveLeftReference();std::array<float,4> curls{};
    check(fingerCurls(reference.data(),31,curls,&model),"actual Valve left reference skeleton fixture is valid");
    auto normal=cross(model[7]-model[1],model[22]-model[1]);normal=normal*(1/length(normal));
    check(normal.x>.95f,"Valve reference geometry retained; its sign alone does not calibrate PICO");
    pose=validRayPose();pose.qRotation={std::sqrt(.5),0,0,-std::sqrt(.5)};
    check(leftPalmUpDot(model,pose,dot)&&dot>.95f,"PICO-corrected sign also transforms on reference skeleton geometry");
    pose.qRotation.z=-pose.qRotation.z;check(leftPalmUpDot(model,pose,dot)&&dot<-.95f,"opposite reference orientation is rejected after PICO correction");
    pose.poseIsValid=false;check(!leftPalmUpDot(model,pose,dot),"invalid pose cannot pass palm gate");
    model[22]=model[7];pose.poseIsValid=true;check(!leftPalmUpDot(model,pose,dot),"degenerate palm geometry rejected");
    PalmUpGate gate;
    auto cosine=[](double angle){return float(std::cos(angle*3.14159265358979323846/180));};
    check(!gate.update(cosine(60),true)&&gate.update(cosine(50),true),"palm must enter the 55-degree upward cone");
    check(gate.update(cosine(60),true)&&!gate.update(cosine(70),true),"10-degree hysteresis absorbs orientation boundary noise");
    check(!gate.update(0,true)&&!gate.update(-1,true),"sideways and down cannot pass palm-up gate");
    gate.update(1,true);check(!gate.update(1,false)&&!gate.up,"tracking loss resets palm gate");

    testLiveControls=LiveControls{};Harness h;
    auto up=h.pose;h.pose.qRotation={std::sqrt(.5),std::sqrt(.5),0,0};
    h.arm(1);h.hold(1,h.leftPinch,1500);
    check(!h.input.booleans[11],"left index pinch while palm down cannot open Dashboard");
    h.pose=validRayPose();h.hold(1,h.leftPinch,1500);
    check(!h.input.booleans[11],"left index pinch while palm sideways cannot open Dashboard");
    h.pose=up;h.hold(1,h.leftPinch,999);check(!h.input.booleans[11],"turning an already pinched hand up starts a fresh full timer");
    h.frame(1,h.leftPinch,1);check(h.input.booleans[11],"palm-up index pinch opens Dashboard at one second");
    h.hold(1,h.leftPinch,1000);check(!h.input.booleans[11],"continued palm-up pinch does not repeatedly toggle Dashboard");
    h.pose=validRayPose();h.hold(1,h.leftPinch,100);h.pose=up;h.hold(1,h.leftPinch,1500);
    check(!h.input.booleans[11],"turning down and up without releasing cannot repeat a completed pinch");
    h.arm(1);h.hold(1,h.leftPinch,700);h.pose=validRayPose();h.frame(1,h.leftPinch,1);h.pose=up;
    h.hold(1,h.leftPinch,999);check(!h.input.booleans[11],"turning palm sideways interrupts an incomplete hold");
    h.frame(1,h.leftPinch,1);check(h.input.booleans[11],"a new full hold can complete after palm returns upward");
    h.arm(1);h.hold(1,h.open,1500);check(!h.input.booleans[11],"palm up without pinch never opens Dashboard");
    for(int finger=1;finger<4;++finger) {
        h.arm(1);h.hold(1,fingerContact(finger),1200);check(!h.input.booleans[11],"other finger pinches cannot open Dashboard even when palm is up");
    }
    h.arm(1);h.hold(1,fiveFingerContact(),1200);check(!h.input.booleans[11],"five-finger convergence is no longer the left Dashboard gesture");
    testLiveControls.tiltDegrees=45;gestureTestNow+=1000;engine.tick();h.arm(1);h.hold(1,h.leftPinch,1000);
    check(h.input.booleans[11],"rendered controller pitch does not alter real palm-up detection");
    testLiveControls.leftPalmUpAngle=25;gestureTestNow+=1000;engine.tick();
    h.pose.qRotation={std::cos(3.14159265358979323846/6),-std::sin(3.14159265358979323846/6),0,0};
    h.arm(1);h.hold(1,h.leftPinch,1200);check(!h.input.booleans[11],"narrow live palm angle rejects a 30-degree slant");
    testLiveControls.leftPalmUpAngle=45;gestureTestNow+=1000;engine.tick();h.arm(1);h.hold(1,h.leftPinch,1000);
    check(h.input.booleans[11],"live angle adjustment accepts the same slanted palm");
    h.pose=validRayPose();h.arm(2);h.frame(2,h.pinch,1);check(h.input.scalars[20]==1,"right index Trigger does not require palm-up orientation");
    testLiveControls=LiveControls{};engine.stop();
}
