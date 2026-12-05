#pragma once
static double quaternionAngle(handfilter::Q a,handfilter::Q b) {
    return 2*std::acos(std::clamp(std::abs(handfilter::dot(handfilter::unit(a),handfilter::unit(b))),0.0,1.0));
}
static void handFilterTests() {
    using namespace handfilter;
    PoseFilter filter;
    auto p=validRayPose(.2,.3); p.poseTimeOffset=-.01;
    for(int i=0;i<3;++i) p.vecVelocity[i]=p.vecAngularVelocity[i]=900;
    auto first=filter.update(p,1000);
    check(first.vecPosition[0]==p.vecPosition[0]&&quaternionAngle(first.qRotation,p.qRotation)<1e-6,"filter seeds at current hand without dragging from origin");
    check(first.vecVelocity[0]==0&&first.vecAngularVelocity[0]==0,"first sample does not extrapolate an unknown previous velocity");
    check(first.poseTimeOffset==p.poseTimeOffset&&first.deviceIsConnected&&first.poseIsValid,"filter preserves source timestamp and tracking flags");
    auto duplicate=p; duplicate.vecPosition[0]=.3;
    check(filter.update(duplicate,1000).vecPosition[0]==first.vecPosition[0],"duplicate tick does not apply filtering twice");
    auto cached=filter.snapshot(1020);
    check(cached.vecPosition[0]==first.vecPosition[0]&&std::abs(cached.poseTimeOffset+.03)<1e-9,"later query preserves cached measurement age");
    check(!filter.hasFresh(p,1150),"queries stop using cached pose at tracking gap");
    auto step=filter.update(duplicate,1010);
    check(step.vecPosition[0]>.2&&step.vecPosition[0]<.3,"position step is smoothed");
    auto invalid=p; invalid.poseIsValid=false; auto lost=filter.update(invalid,1020);
    check(!lost.poseIsValid,"lost tracking stays invalid");
    auto recovered=filter.update(validRayPose(1,.7),1030);
    check(recovered.vecPosition[0]==1&&recovered.vecVelocity[0]==0,"tracking recovery clears old pose and speed history");
    auto nan=validRayPose(); nan.qRotation.x=std::numeric_limits<double>::quiet_NaN();
    check(!filter.update(nan,1040).poseIsValid,"nonfinite orientation cannot enter filter state");
    nan=validRayPose(); nan.vecPosition[1]=std::numeric_limits<double>::infinity();
    check(!filter.update(nan,1050).poseIsValid,"nonfinite position cannot enter filter state");
    check(filter.update(validRayPose(.5),1060).vecPosition[0]==.5,"filter recovers after malformed samples");
    check(filter.update(validRayPose(2),1210).vecPosition[0]==2,"long callback gap restarts from new hand position");
    check(filter.update(validRayPose(3),1100).vecPosition[0]==3,"backward clock restarts without negative timestep");
    auto recentered=validRayPose(4); recentered.vecWorldFromDriverTranslation[0]=2;
    check(filter.update(recentered,1110).vecPosition[0]==4,"world recenter clears filter history");
    recentered.qWorldFromDriverRotation.w=-1;
    check(filter.hasFresh(recentered,1120),"world quaternion sign flip does not look like recenter");
    recentered.vecDriverFromHeadTranslation[0]=.03; recentered.vecPosition[0]=5;
    check(filter.update(recentered,1120).vecPosition[0]==5,"changed device offset resets filter");
    auto disabled=Config{}; disabled.enabled=false; filter.configure(disabled);
    auto bypass=filter.update(p,1130);
    check(std::memcmp(&bypass,&p,sizeof(p))==0,"disable passes original pose and prediction through exactly");
    filter.configure(Config{});
    check(filter.update(p,1140).vecPosition[0]==p.vecPosition[0],"reenable seeds without stale history");
    auto badConfig=Config{}; badConfig.positionMinCutoff=0; badConfig.rotationBeta=-1;
    badConfig.velocityCutoff=std::numeric_limits<double>::quiet_NaN(); auto safe=sanitize(badConfig);
    check(safe.positionMinCutoff==.5&&safe.rotationBeta==0&&safe.velocityCutoff==6,"invalid config has finite bounded defaults");

    auto base=Q{std::cos(.7),std::sin(.7),0,0};
    auto turned=handray::product(Q{std::cos(.01),0,0,std::sin(.01)},base);
    auto av=angularDelta(turned,base,.01);
    check(std::abs(av[0])<1e-6&&std::abs(av[1])<1e-6&&std::abs(av[2]-2)<1e-6,"angular velocity is in driver world axes for a tilted hand");
    auto antipodal=Q{-base.w,-base.x,-base.y,-base.z};
    check(length(angularDelta(antipodal,base,.01))<1e-6&&quaternionAngle(blend(base,antipodal,.5),base)<1e-6,"quaternion sign changes create neither spin nor filter flips");

    PoseFilter noise;
    double rawPos2=0,outPos2=0,predPos2=0,rawAngle2=0,outAngle2=0,predAngle2=0;
    int samples=0;
    for(int i=0;i<500;++i) {
        double t=i*.01,x=.002*std::sin(2*Pi*10*t),angle=.012*std::sin(2*Pi*13*t);
        auto raw=validRayPose(x,angle);
        if(i%2) raw.qRotation={-raw.qRotation.w,-raw.qRotation.x,-raw.qRotation.y,-raw.qRotation.z};
        raw.vecVelocity[0]=99; raw.vecAngularVelocity[1]=99;
        auto out=noise.update(raw,1000+i*10);
        double y=2*std::atan2(out.qRotation.y,out.qRotation.w);
        if(y>Pi) y-=2*Pi;
        if(y<-Pi) y+=2*Pi;
        if(i>=100) {
            rawPos2+=x*x; outPos2+=out.vecPosition[0]*out.vecPosition[0];
            double predicted=out.vecPosition[0]+out.vecVelocity[0]*.022; predPos2+=predicted*predicted;
            rawAngle2+=angle*angle; outAngle2+=y*y;
            double predictedAngle=y+out.vecAngularVelocity[1]*.022; predAngle2+=predictedAngle*predictedAngle;
            ++samples;
        }
    }
    check(outPos2<rawPos2*.15&&outAngle2<rawAngle2*.15,"adaptive filter suppresses stationary position and orientation noise");
    check(predPos2<rawPos2*.25&&predAngle2<rawAngle2*.25,"22ms prediction does not restore the original stationary jitter");
    std::cout<<"SIM stationary RMS: position "<<std::sqrt(rawPos2/samples)*1000<<" -> "<<std::sqrt(outPos2/samples)*1000
        <<" mm; orientation "<<std::sqrt(rawAngle2/samples)*180/Pi<<" -> "<<std::sqrt(outAngle2/samples)*180/Pi<<" deg\n";
    for(int period:{8,11,17,33}) {
        PoseFilter adaptive,fixed; Config slow; slow.positionBeta=slow.rotationBeta=0; fixed.configure(slow);
        DriverPose_t a{},b{}; double t=0;
        for(int i=0;i*period<=1500;++i) {
            t=i*period*.001; auto raw=validRayPose(t,2*t);
            a=adaptive.update(raw,1000+i*period); b=fixed.update(raw,1000+i*period);
        }
        double posLag=t-a.vecPosition[0],rotLag=quaternionAngle(a.qRotation,validRayPose(0,2*t).qRotation)/2;
        check(posLag<.025&&rotLag<.045,"fast translation and rotation stay responsive across 30-125Hz input");
        check(posLag<(t-b.vecPosition[0])*.5,"adaptive filter has less fast-motion lag than fixed smoothing");
        check(std::abs(a.vecVelocity[0]-1)<.03&&std::abs(a.vecAngularVelocity[1]-2)<.05,"prediction velocities converge to filtered physical motion");
        check(std::abs(dot(a.qRotation,a.qRotation)-1)<1e-9,"rotation remains normalized through long movement");
        if(period==17) std::cout<<"SIM fast-motion lag at ~60Hz: position "<<posLag*1000<<" ms; rotation "<<rotLag*1000<<" ms\n";
    }
}
static void handFilterIntegrationTests() {
    using namespace handray;
    testFilterConfig=handfilter::Config{};
    gestureTestNow=1000;
    FakeInput input; FakeProperties props; FakeLog log;
    engine.init(&input,&props,&log); PoseCaptureHost capture; HostProxy host; host.real=&capture;
    PoseSourceDevice source; source.pose=validRayPose();
    host.TrackedDeviceAdded("PICO_HAND_RIGHT",TrackedDeviceClass_Controller,&source);
    auto device=capture.added; device->Activate(2);
    host.TrackedDevicePoseUpdated(2,source.pose,sizeof(source.pose));
    gestureTestNow+=17; source.pose=validRayPose(.04,.2);
    host.TrackedDevicePoseUpdated(2,source.pose,sizeof(source.pose)); auto pushed=capture.last;
    Mat published,queried; worldPose(pushed,published); worldPose(device->GetPose(),queried);
    check(pushed.vecPosition[0]>0&&pushed.vecPosition[0]<.04,"host publishes filtered whole-hand translation");
    check(matrixNear(published,queried),"GetPose and pushed pose share one filtered sample");
    gestureTestNow+=5; auto later=device->GetPose(); worldPose(later,queried);
    check(matrixNear(published,queried)&&std::abs(later.poseTimeOffset-(pushed.poseTimeOffset-.005))<1e-9,"later GetPose query cannot advance filtering or freshen sample time");
    auto left=engine.pose(1,validRayPose(.5,.7));
    check(left.vecPosition[0]==.5,"left filter state is independent from right");
    for(uint32_t other:{0u,3u,4u}) {
        auto raw=validRayPose(.9,1); raw.vecVelocity[0]=4;
        auto out=engine.pose(other,raw);
        check(std::memcmp(&raw,&out,sizeof(raw))==0,"non-hand device pose and velocity are untouched");
    }
    device->Deactivate(); device->Activate(2); source.pose=validRayPose(1,.5);
    auto reactivated=device->GetPose();
    check(reactivated.vecPosition[0]==1&&reactivated.vecVelocity[0]==0,"reactivation cannot reuse old filtered hand pose");
    testFilterConfig.enabled=false; gestureTestNow+=1000; engine.tick();
    auto raw=validRayPose(2,.9); raw.vecVelocity[0]=3;
    auto bypass=engine.pose(2,raw),expected=rotateWholeHand(raw);
    check(std::memcmp(&bypass,&expected,sizeof(raw))==0,"runtime disable keeps 5-degree pitch while restoring original pose prediction");
    testFilterConfig.enabled=true; gestureTestNow+=1000; engine.tick();
    auto enabled=engine.pose(2,raw);
    check(enabled.vecPosition[0]==2&&enabled.vecVelocity[0]==0,"runtime enable starts with fresh filter state");
    testFilterConfig=handfilter::Config{}; testLiveControls=LiveControls{}; testLiveControls.clickStabilize=false; // filter path only
    RayHarness ray; ray.arm();
    ray.pose=validRayPose(.05,.2); ray.frame(ray.pinch,17);
    Mat world; worldPose(ray.lastOutput,world); auto first=world;
    check(ray.lastOutput.vecPosition[0]>0&&ray.lastOutput.vecPosition[0]<.05&&matrixNear(ray.input.poses.at(100),staticTip()),"pinching hand is smoothed, not held, and keeps the static local tip");
    ray.pose=validRayPose(.15,.4); ray.frame(ray.pinch,17); worldPose(ray.lastOutput,world);
    check(!matrixNear(world,first),"filtered moving hand moves the ray during a pinch");
    auto skeleton=ray.pinch; ray.frame(skeleton,17);
    check(ray.input.scalars[20]==1&&ray.input.lastSkeleton==skeleton.data(),"pose smoothing leaves immediate Trigger and finger bones intact");
    ray.pose=validRayPose(.3,.6); ray.frame(ray.pinch,151); worldPose(ray.lastOutput,world);
    check(matrixNear(ray.input.poses.at(100),staticTip()),"filter discontinuity keeps the static local tip");
    testLiveControls=LiveControls{};
}
