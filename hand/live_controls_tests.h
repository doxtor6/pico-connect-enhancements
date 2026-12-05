#pragma once
static void liveControlsTests() {
    // Exercise the same UTF-8 snapshot parser used by the installed DLL.
    wchar_t dir[MAX_PATH]{},name[MAX_PATH]{}; GetTempPathW(MAX_PATH,dir); GetTempFileNameW(dir,L"pch",0,name);
    HANDLE file=CreateFileW(name,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
    const char* ini="[Controls]\nEnabled=1\nLeftDashboard=0\nLeftHoldMs=-10\nRightTrigger=0\nRightGrip=0\nGripIncludeIndex=0\nBlockOtherDashboard=0\nClickStabilize=0\nRevision=gui-test\n[Pose]\nTiltEnabled=1\nTiltDegrees=90\n[RayLock]\nEnabled=0\nHoldMs=500\nReturnMs=0\nLookbackMs=0\n[HandFilter]\nEnabled=0\nPositionMinCutoff=nan\nPositionBeta=1000\n";
    DWORD written=0; WriteFile(file,ini,DWORD(std::strlen(ini)),&written,nullptr); CloseHandle(file);
    ControlsIni snapshot(name); DeleteFileW(name); LiveControls c; handfilter::Config f; overlayControls(snapshot,c,f);
    check(snapshot.loaded&&!c.leftDashboard&&!c.rightTrigger&&!c.rightGrip&&!c.blockOtherDashboard&&!c.gripIncludeIndex,"INI feature toggles parsed together");
    check(c.leftHoldMs==0&&c.tiltDegrees==45&&f.positionBeta==100,"INI values are bounded including negative delays");
    check(!f.enabled&&f.positionMinCutoff==2,"nonfinite filter setting keeps fallback");
    check(c.revision==L"gui-test"&&!c.clickStabilize&&LiveControls{}.clickStabilize,"revision and click stabilization switch parsed (default on)");
    {   // A 1.3.x config may still carry [RayLock]; it must not change anything.
        std::string withoutLock(ini); auto at=withoutLock.find("[RayLock]"),until=withoutLock.find("[HandFilter]");
        withoutLock.erase(at,until-at);
        GetTempFileNameW(dir,L"pch",0,name); file=CreateFileW(name,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
        WriteFile(file,withoutLock.data(),DWORD(withoutLock.size()),&written,nullptr); CloseHandle(file);
        ControlsIni plain(name); DeleteFileW(name); LiveControls c2; handfilter::Config f2; overlayControls(plain,c2,f2);
        check(withoutLock.find("RayLock")==std::string::npos&&c2==c&&c2.revision==c.revision&&f2==f,"obsolete [RayLock] section from 1.3.x is ignored");
    }

    testLiveControls=LiveControls{}; testFilterConfig=handfilter::Config{};
    Harness h; h.arm(2);h.frame(2,h.pinch,1);check(h.input.scalars[20]==1,"trigger initially enabled");
    testLiveControls.rightTrigger=false;gestureTestNow+=1000;engine.pose(2,h.pose);engine.tick();
    check(h.input.scalars[20]==0&&!h.input.booleans[24],"disabling trigger releases held scalar and click");
    h.arm(2);h.frame(2,h.pinch,1);engine.scalar(20,1,0);
    check(h.input.scalars[20]==0,"disabled trigger blocks new and native pinch input");
    testLiveControls.rightTrigger=true;testLiveControls.rightGrip=false;gestureTestNow+=1000;engine.tick();
    h.arm(2);h.frame(2,h.pinch,1);check(h.input.scalars[20]==1,"trigger reenabled after fresh pinch");
    h.frame(2,h.four,1);check(h.input.scalars[22]==0,"grip can be disabled independently");
    testLiveControls.rightGrip=true;testLiveControls.gripIncludeIndex=false;gestureTestNow+=1000;engine.tick();
    h.frame(2,h.three,1);check(h.input.scalars[22]==1,"three-finger option works with index extended");
    testLiveControls.gripIncludeIndex=true;gestureTestNow+=1000;engine.tick();h.frame(2,h.three,1);
    check(h.input.scalars[22]==0,"four-finger option again requires index");
    testLiveControls.leftDashboard=false;gestureTestNow+=1000;engine.tick();h.arm(1);h.hold(1,h.leftPinch,1100);
    check(!h.input.booleans[11],"left Dashboard mapping disabled");
    testLiveControls.leftDashboard=true;testLiveControls.leftHoldMs=500;gestureTestNow+=1000;engine.tick();
    h.arm(1);h.hold(1,h.leftPinch,499);check(!h.input.booleans[11],"custom left hold waits for configured duration");
    h.frame(1,h.leftPinch,1);check(h.input.booleans[11],"custom left hold activates at configured duration");
    h.arm(1);testLiveControls.blockOtherDashboard=false;gestureTestNow+=1000;engine.tick();
    engine.boolean(21,true,0);check(h.input.booleans[21],"native System gestures can be restored");
    testLiveControls.blockOtherDashboard=true;gestureTestNow+=1000;engine.tick();
    check(!h.input.booleans[21],"blocking native System releases an already-held native button");
    engine.boolean(21,true,0);check(!h.input.booleans[21],"native System blocked after hot reload");
    testLiveControls.enabled=false;gestureTestNow+=1000;engine.tick();
    engine.scalar(20,.42f,0);engine.boolean(21,true,0);auto raw=validRayPose(.2,.3);raw.vecVelocity[0]=2;
    auto bypass=engine.pose(2,raw);
    check(h.input.scalars[20]==.42f&&h.input.booleans[21],"master off restores native hand inputs");
    check(std::memcmp(&raw,&bypass,sizeof(raw))==0,"master off restores exact native pose and prediction");
    engine.scalar(22,.6f,0);engine.boolean(26,true,0);
    testLiveControls=LiveControls{};testLiveControls.tiltDegrees=20;testLiveControls.tiltEnabled=true;gestureTestNow+=1000;engine.tick();
    check(h.input.scalars[20]==0&&h.input.scalars[22]==0&&!h.input.booleans[26],"reenabling master clears native held buttons before custom input takes over");
    auto tilted=engine.pose(2,raw);auto expected=handray::rotateWholeHand(raw,20);
    check(std::abs(tilted.qDriverFromHeadRotation.x-expected.qDriverFromHeadRotation.x)<1e-10,"angle can be changed live");
    testLiveControls.tiltEnabled=false;gestureTestNow+=1000;engine.tick();tilted=engine.pose(2,raw);
    check(tilted.qDriverFromHeadRotation.w==raw.qDriverFromHeadRotation.w&&tilted.qDriverFromHeadRotation.x==raw.qDriverFromHeadRotation.x,"angle can be disabled independently of filtering");

    testLiveControls=LiveControls{};RayHarness ray;ray.arm();auto start=ray.world();
    ray.pose.vecPosition[0]=.1;ray.frame(ray.pinch,10);check(ray.input.scalars[20]==1,"pinch clicks immediately");
    ray.frame(ray.pinch,70);check(ray.input.scalars[20]==1&&!matrixNear(ray.world(),start),"a clear hand movement while pinched drags the ray");
    testLiveControls=LiveControls{};testFilterConfig=handfilter::Config{};engine.stop();
}
