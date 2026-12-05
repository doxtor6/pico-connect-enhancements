#pragma once
// Right-hand ray: /pose/tip channel, live device pose and fallbacks.
static DriverPose_t validRayPose(double x=0,double yaw=0) {
    DriverPose_t p{}; p.deviceIsConnected=p.poseIsValid=true;
    p.qWorldFromDriverRotation.w=p.qDriverFromHeadRotation.w=1;
    p.qRotation={std::cos(yaw/2),0,std::sin(yaw/2),0}; p.vecPosition[0]=x;
    return p;
}
static bool matrixNear(const handray::Mat& a,const handray::Mat& b,float tolerance=0.0001f) {
    for(int i=0;i<3;++i) for(int j=0;j<4;++j) if(std::abs(a.m[i][j]-b.m[i][j])>tolerance) return false;
    return true;
}
struct RayHarness {
    FakeInput input; RayTestProperties props; HandRayProperties proxy; FakeLog log;
    PoseCaptureHost host;
    DriverPose_t pose=validRayPose(),lastOutput=pose;
    Bones open=hand({0,0,0,0}),pinch=fingerContact(0);
    RayHarness(bool failCreate=false,bool api=true) {
        gestureTestNow=1000; input.failPoseCreate=failCreate;
        proxy.real=&props;
        host.events=&input.events;
        engine.init(&input,&props,&log,api?&input:nullptr,&proxy,&host);
        for(int side=1;side<=3;++side) {
            PropertyWrite_t batch[]={rayString(Prop_SerialNumber_String,side==1?"PICO_HAND_LEFT":side==2?"PICO_HAND_RIGHT":"PICO_CONTROLLER_RIGHT"),
                rayString(Prop_RenderModelName_String,side==1?"{pico}/rendermodels/pico_4s_leftcontroller":"{pico}/rendermodels/pico_4s_rightcontroller"),
                rayString(Prop_InputProfilePath_String,"{pico}/input/pico_4s_controller_profile.json")};
            proxy.WritePropertyBatch(side,batch,3);
            engine.record(side,"/input/trigger/value",side*10,Kind::Scalar);
            engine.record(side,"/input/system/click",side*10+1,Kind::Boolean);
            engine.record(side,"/input/grip/value",side*10+2,Kind::Scalar);
            engine.record(side,"/input/skeleton/right",side*10+3,Kind::Skeleton);
        }
    }
    void frame(const Bones& b,uint64_t dt=0) {
        gestureTestNow+=dt; engine.submitPose(2,pose,&host);
        engine.skeleton(23,VRSkeletalMotionRange_WithoutController,b.data(),31); engine.tick();
        lastOutput=host.last;
    }
    void arm() { frame(open); frame(open,70); }
    handray::Mat world() { handray::Mat m; handray::worldPose(host.last,m); return m; }
};
using handray::Mat; using handray::worldPose;
static void rayEngineTests() {
    // Raw ray path; click stabilization has its own tests (click_stabilizer_tests.h).
    testLiveControls=LiveControls{}; testLiveControls.clickStabilize=false;
    RayHarness h;
    check(h.input.poseContainers==std::vector<Container>{2},"only right hand gets dynamic pose component");
    check(h.input.posePaths==std::vector<std::string>{"/pose/tip"},"standard aim path used without a custom pose");
    check(h.props.strings[{2,Prop_InputProfilePath_String}]=="{pico}/input/pico_4s_controller_profile.json","right hand keeps original input profile and bindings");
    check(h.props.strings[{1,Prop_InputProfilePath_String}]=="{pico}/input/pico_4s_controller_profile.json"&&h.props.strings[{3,Prop_InputProfilePath_String}]=="{pico}/input/pico_4s_controller_profile.json","left and physical profiles preserved");
    check(h.props.strings[{2,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller","known working static ray model retained");
    auto rewritten=rayString(Prop_RenderModelName_String,"{pico}/rendermodels/pico_4s_rightcontroller"); h.proxy.WritePropertyBatch(2,&rewritten,1);
    check(h.props.strings[{2,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller","later PICO model writes retain static ray");
    check(matrixNear(h.input.poses.at(100),handray::staticTip()),"pose channel initialized with restored original tip matrix");
    h.arm(); h.pose.vecPosition[0]=.02; auto original=h.pose; h.frame(h.pinch,10);
    check(h.input.scalars[20]==1,"pinch activates Trigger without delay");
    check(std::memcmp(&original,&h.pose,sizeof(original))==0&&h.input.lastSkeleton==h.pinch.data(),"raw hand pose and skeleton unchanged");
    check(h.lastOutput.vecPosition[0]>0,"pinch does not hold the ray: device pose follows the live hand");
    check(matrixNear(h.input.poses.at(100),handray::staticTip()),"Dashboard tip remains the original static tip");
    auto before=h.lastOutput.vecPosition[0]; h.pose.vecPosition[0]=.05;
    for(int i=0;i<3;++i) h.frame(h.pinch,100);
    check(h.lastOutput.vecPosition[0]>before&&h.input.scalars[20]==1,"dragging moves the ray while Trigger stays held");
    Mat queried,published; worldPose(engine.pose(2,h.pose,true),queried); worldPose(h.host.last,published);
    check(matrixNear(queried,published),"GetPose and host output use the same published sample");
    h.pose.poseIsValid=false; h.frame(h.pinch,1);
    check(!h.lastOutput.poseIsValid&&h.input.scalars[20]==0,"tracking loss invalidates pose and releases Trigger");
    h.pose.poseIsValid=true; h.arm(); h.frame(h.pinch,10); gestureTestNow+=301; engine.tick();
    check(h.input.scalars[20]==0,"stale tracking releases Trigger");
    h.arm(); h.frame(h.pinch,10); engine.stop();
    check(!h.input.scalars[20],"cleanup releases gesture input");
    RayHarness sides; sides.arm();
    auto leftRaw=validRayPose(.6,.4); auto left=engine.pose(1,leftRaw); Mat leftWorld,leftExpected;
    worldPose(left,leftWorld); worldPose(handray::rotateWholeHand(leftRaw),leftExpected);
    check(matrixNear(leftWorld,leftExpected),"left hand receives only the whole-hand tilt");
    auto physical=engine.pose(3,leftRaw);
    check(std::memcmp(&physical,&leftRaw,sizeof(physical))==0,"physical controller pose unchanged");
    RayHarness unsupported(false,false);
    check(unsupported.input.poseContainers.empty()&&unsupported.props.strings[{2,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller","missing new API keeps existing ray and gesture inputs");
    unsupported.arm(); unsupported.frame(unsupported.pinch,10);
    check(unsupported.input.scalars[20]==1,"gestures work without IVRDriverInput_004");
    RayHarness createFailure(true);
    check(createFailure.props.strings[{2,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller","pose creation failure keeps static model");
    RayHarness updateFailure;
    updateFailure.arm(); updateFailure.input.failPoseUpdate=true; updateFailure.frame(updateFailure.pinch,10);
    check(updateFailure.props.strings[{2,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller"&&updateFailure.input.scalars[20]==1,"pose update failure falls back without losing clicks");
    updateFailure.input.failPoseUpdate=false; updateFailure.frame(updateFailure.pinch,10);
    check(matrixNear(updateFailure.input.poses.at(100),handray::staticTip()),"static tip restored as soon as pose update succeeds");
    engine.stop(); testLiveControls=LiveControls{};
}
