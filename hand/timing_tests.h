#pragma once
static void timingTests() {
    std::array<float,4> four{0.5f,0.5f,0.5f,0.5f}, three{0,0.5f,0.5f,0.5f}, open{};
    gestures::FourFingerGrip grip;
    check(!grip.update(three,999),"index extension prevents Grip");
    check(grip.update(four,1000),"Grip activates on first four-finger frame");
    check(grip.update(four,1002),"Grip remains held with all four curled");
    check(grip.update(open,1010)&&!grip.update(open,1040),"Grip release remains 30ms");
    check(grip.update(four,1041),"Grip reactivates immediately");
    for(int finger=0;finger<4;++finger) {
        auto partial=four; partial[finger]=0; grip.reset();
        check(!grip.update(partial,2000),"each of index middle ring little is required");
    }
    gestures::IndexPinch left,right;
    gestures::IndexPinchGeometry close{0.1f,1,false}, separated{1,1,false}, middle{0.2f,0.05f,false}, fullCurlPinch{0.1f,1,true};
    for(auto p:{&left,&right}) { p->update(separated,100,true); p->update(separated,170,true); }
    check(!left.update(close,200,true)&&!left.update(close,1199,true),"left remains off until 1000ms hold");
    check(left.update(close,1200,true),"left activates at 1000ms");
    check(!left.update(close,2000,true)&&left.held,"left holding does not repeat Dashboard");
    check(right.update(close,200,true,0,false,gestures::RelaxedIndex)&&right.held,"right pinch activates on first frame");
    check(!right.update(close,2000,true,0,false,gestures::RelaxedIndex)&&right.held,"right Trigger remains held");
    right.update(fullCurlPinch,2001,true,0,false,gestures::RelaxedIndex);
    check(right.held,"right pinch stays active while fingers are curled for Grip");
    right.update(separated,2010,true,0,false,gestures::RelaxedIndex); right.update(separated,2080,true,0,false,gestures::RelaxedIndex);
    check(!right.held&&right.armed,"right release remains 70ms");
    check(right.update(fullCurlPinch,2081,true,0,false,gestures::RelaxedIndex)&&right.held,"pinching while gripping activates immediately");
    right.update(middle,2200,true,0,false,gestures::RelaxedIndex); check(!right.held,"other finger pinch cancels Trigger");
    check(!right.update(close,3000,false,0,false,gestures::RelaxedIndex)&&!right.held,"tracking loss releases Trigger");
    check(!right.update(close,4000,true,0,false,gestures::RelaxedIndex)&&!right.held,"recovery requires a new pinch");
    // Natural pinch: middle fingertip nearly as close to the thumb as the index.
    gestures::IndexPinch tie; gestures::IndexPinchGeometry nearTie{0.20f,0.18f,false}, middleCloser{0.18f,0.12f,false};
    tie.update(separated,5000,true,0,false,gestures::RelaxedIndex); tie.update(separated,5070,true,0,false,gestures::RelaxedIndex);
    check(tie.update(nearTie,5080,true,0,false,gestures::RelaxedIndex)&&tie.held,"index pinch with middle finger close still presses");
    tie.update(middleCloser,5100,true,0,false,gestures::RelaxedIndex);
    check(tie.held,"middle finger drifting close does not drop a drag");
    gestures::IndexPinch middleOnly; middleOnly.update(separated,6000,true,0,false,gestures::RelaxedIndex); middleOnly.update(separated,6070,true,0,false,gestures::RelaxedIndex);
    // Left Dashboard keeps the strict index-only rule and a wobble-tolerant hold.
    {
        auto armLeft=[&](gestures::IndexPinch& p,uint64_t t){ p.update(separated,t,true); p.update(separated,t+70,true); };
        gestures::IndexPinch relaxed; armLeft(relaxed,7000);
        for(uint64_t t=7100;t<=8300;t+=20) relaxed.update(nearTie,t,true);
        check(!relaxed.held&&relaxed.pulseUntil==0,"left: relaxed hand with middle finger as close as index never opens Dashboard");
        gestures::IndexPinch wobble; armLeft(wobble,9000); bool fired=false;
        // Measured on 2026-12-04: distance hovered 0.22-0.32 around the 0.25 threshold.
        for(uint64_t t=9100;t<10100;t+=20) fired|=wobble.update(gestures::IndexPinchGeometry{(t/100)%2?0.22f:0.29f,1,false},t,true);
        fired|=wobble.update(gestures::IndexPinchGeometry{0.22f,1,false},10100,true);
        check(fired&&wobble.held,"left: hold keeps counting while the pinch wobbles above 0.25");
        gestures::IndexPinch gap; armLeft(gap,11000); gap.update(close,11100,true);
        gap.update(gestures::IndexPinchGeometry{0.36f,1,false},11500,true); gap.update(gestures::IndexPinchGeometry{0.36f,1,false},11600,true);
        check(gap.update(close,12100,true),"left: a 100ms tracking wobble does not restart the 1s hold");
        gestures::IndexPinch lapse; armLeft(lapse,13000); lapse.update(close,13100,true);
        lapse.update(gestures::IndexPinchGeometry{0.36f,1,false},13500,true); lapse.update(gestures::IndexPinchGeometry{0.36f,1,false},13700,true);
        check(!lapse.update(close,14100,true)&&lapse.update(close,15100,true),"left: loosening for 200ms restarts the hold");
        gestures::IndexPinch opened; armLeft(opened,15000); opened.update(close,15100,true); opened.update(separated,15500,true);
        check(!opened.update(close,16100,true)&&!opened.held,"left: opening the hand cancels the hold immediately");
    }
    check(!middleOnly.update(gestures::IndexPinchGeometry{0.24f,0.10f,false},6080,true,0,false,gestures::RelaxedIndex)&&!middleOnly.held,"clear middle-finger pinch is not a trigger");
}
struct Harness {
    FakeInput input; FakeProperties props; FakeLog log;
    Bones open=hand({0,0,0,0}), pinch=fingerContact(0), three=hand({0,1.5f,1.5f,1.5f}), four=hand({1.5f,1.5f,1.5f,1.5f});
    Bones leftPinch=fingerContact(0);
    DriverPose_t pose{};
    Harness() {
        gestureTestNow=1000; engine.init(&input,&props,&log); pose.deviceIsConnected=pose.poseIsValid=true;
        pose.qRotation.w=pose.qWorldFromDriverRotation.w=pose.qDriverFromHeadRotation.w=1;
        // PICO-calibrated synthetic palm normal is local +Z. Rotate to world +Y.
        pose.qRotation={std::sqrt(.5),-std::sqrt(.5),0,0};
        for(int side=1;side<=2;++side) {
            Handle base=side*10;
            engine.record(side,"/input/trigger/value",base,Kind::Scalar);
            engine.record(side,"/input/system/click",base+1,Kind::Boolean);
            engine.record(side,"/input/grip/value",base+2,Kind::Scalar);
            engine.record(side,side==1?"/input/skeleton/left":"/input/skeleton/right",base+3,Kind::Skeleton);
            engine.record(side,"/input/trigger/click",base+4,Kind::Boolean);
            engine.record(side,"/input/trigger/touch",base+5,Kind::Boolean);
            engine.record(side,"/input/grip/click",base+6,Kind::Boolean);
            engine.record(side,"/input/grip/touch",base+7,Kind::Boolean);
        }
    }
    void frame(int side,const Bones& b,uint64_t elapsed=0) {
        gestureTestNow+=elapsed; engine.pose(side,pose);
        engine.skeleton(side*10+3,VRSkeletalMotionRange_WithoutController,b.data(),31); engine.tick();
    }
    void hold(int side,const Bones& b,uint64_t duration) {
        frame(side,b);
        while(duration) { auto step=std::min(uint64_t(20),duration); frame(side,b,step); duration-=step; }
    }
    void arm(int side) { hold(side,open,70); }
};
static void engineTests() {
    Harness h;
    h.arm(1); h.hold(1,h.leftPinch,999);
    check(!h.input.booleans[11],"Dashboard off at 999ms");
    h.frame(1,h.leftPinch,1); check(h.input.booleans[11],"Dashboard on at 1000ms");
    h.hold(1,h.leftPinch,2000); check(!h.input.booleans[11],"Dashboard does not repeat while held");
    h.arm(1); h.hold(1,h.leftPinch,200); h.arm(1);
    check(!h.input.booleans[11],"short left pinch ignored");
    for(int side=1;side<=2;++side) {
        for(int finger=1;finger<4;++finger) {
            h.arm(side); auto other=fingerContact(finger); h.hold(side,other,600);
            engine.scalar(side*10,1,0); engine.boolean(side*10+1,true,0);
            check(!h.input.booleans[side*10+1]&&h.input.scalars[side*10]==0,"other finger and legacy gestures ignored");
        }
        auto palmUp=h.open; palmUp[0].orientation={0,1,0,0}; h.hold(side,palmUp,600);
        check(!h.input.booleans[side*10+1]&&h.input.scalars[side*10]==0,"palm rotation ignored");
    }
    h.arm(2); engine.scalar(20,1,0); engine.boolean(24,true,0);
    check(h.input.scalars[20]==0&&!h.input.booleans[24],"legacy trigger ignored");
    h.frame(2,h.pinch);
    check(h.input.scalars[20]==1&&h.input.booleans[24]&&h.input.booleans[25],"right Trigger presses on first valid pinch frame");
    check(h.input.lastSkeleton==h.pinch.data(),"original skeleton forwarded unchanged");
    engine.scalar(20,0,0); engine.boolean(24,false,0);
    check(h.input.scalars[20]==1&&h.input.booleans[24],"legacy zero cannot cancel Trigger");
    h.hold(2,h.pinch,1000); check(h.input.scalars[20]==1,"Trigger stays held");
    h.arm(2); check(h.input.scalars[20]==0,"Trigger releases on separation");
    h.frame(2,h.three);
    check(h.input.scalars[22]==0&&!h.input.booleans[26]&&!h.input.booleans[27],"three fingers with index extended do not press Grip");
    h.frame(2,h.four,1);
    check(h.input.scalars[22]==1&&h.input.booleans[26]&&h.input.booleans[27],"four curled fingers press Grip immediately");
    check(h.input.scalars[20]==0,"four-finger grip alone does not press Trigger");
    engine.scalar(22,0,0); engine.boolean(26,false,0);
    check(h.input.scalars[22]==1&&h.input.booleans[26],"legacy zero cannot cancel Grip");
    auto thumbMoved=h.four; thumbMoved[5].position={{0.15f,0.05f,0.05f,1}};
    h.frame(2,thumbMoved,1); check(h.input.scalars[22]==1,"thumb position does not alter Grip");
    auto allCurled=h.four;
    h.hold(2,h.three,29); check(h.input.scalars[22]==1,"brief index extension is debounced");
    h.frame(2,h.three,1); check(h.input.scalars[22]==0,"index extension releases Grip at 30ms");
    h.frame(2,h.four,1); check(h.input.scalars[22]==1,"curling index restores Grip immediately");
    h.hold(2,h.four,70);
    auto combined=allCurled; std::array<gestures::Vec,26> positions{}; std::array<float,4> curls{};
    check(gestures::fingerCurls(combined.data(),31,curls,&positions),"combined pose geometry valid");
    auto indexTip=positions[10]; combined[5].position={{indexTip.x,indexTip.y,indexTip.z+0.006f,1}};
    gestures::IndexPinchGeometry geometry;
    check(gestures::indexPinchGeometry(combined.data(),31,geometry)&&geometry.fist,"combined pose has full curl flag");
    h.frame(2,combined,1);
    check(h.input.scalars[20]==1&&h.input.scalars[22]==1,"Trigger and four-finger Grip work together immediately");
    h.hold(2,combined,1000);
    check(h.input.scalars[20]==1&&h.input.scalars[22]==1,"combined buttons stay held");
    h.hold(2,h.four,70);
    check(h.input.scalars[20]==0&&h.input.scalars[22]==1,"release index pinch while keeping Grip held");
    for(int finger=0;finger<4;++finger) {
        std::array<float,4> bend{1.5f,1.5f,1.5f,1.5f}; bend[finger]=0;
        auto partial=hand(bend); h.hold(2,partial,30);
        check(h.input.scalars[22]==0&&!h.input.booleans[26],"extending any required finger releases Grip");
        h.frame(2,h.four,1); check(h.input.scalars[22]==1,"recurling all four fingers immediately restores Grip");
    }
    h.frame(2,combined,1); h.pose.poseIsValid=false; engine.pose(2,h.pose);
    check(h.input.scalars[20]==0&&h.input.scalars[22]==0,"tracking loss releases both buttons");
    h.pose.poseIsValid=true; h.hold(2,combined,600);
    check(h.input.scalars[20]==0,"tracking recovery does not retrigger held pinch");
    h.arm(2); h.frame(2,combined,1); gestureTestNow+=301; engine.pose(2,h.pose); engine.tick();
    check(h.input.scalars[20]==0&&h.input.scalars[22]==0,"stale skeleton releases both buttons with fresh pose");
    h.arm(1); h.hold(1,h.leftPinch,750); gestureTestNow+=301; h.frame(1,h.leftPinch); h.hold(1,h.leftPinch,1100);
    check(!h.input.booleans[11],"left hold timer cannot span tracking gap");
    h.frame(2,h.four); auto invalid=h.four; invalid[13].orientation.x=std::numeric_limits<float>::quiet_NaN();
    h.frame(2,invalid); check(h.input.scalars[20]==0&&h.input.scalars[22]==0,"invalid bones release inputs");
    engine.record(3,"/input/trigger/value",30,Kind::Scalar); engine.record(3,"/input/system/click",31,Kind::Boolean);
    engine.scalar(30,0.37f,0); engine.boolean(31,true,0);
    check(h.input.scalars[30]==0.37f&&h.input.booleans[31],"physical controller inputs unchanged");
    engine.scalar(999,0.23f,0); check(h.input.scalars[999]==0.23f,"unknown handles forwarded");
    h.arm(2); h.frame(2,combined,1); engine.stop();
    check(h.input.scalars[20]==0&&h.input.scalars[22]==0,"cleanup releases both inputs");
    engine.scalar(20,1,0); engine.scalar(22,1,0);
    check(h.input.scalars[20]==0&&h.input.scalars[22]==0,"cleanup rejects new input");
}
