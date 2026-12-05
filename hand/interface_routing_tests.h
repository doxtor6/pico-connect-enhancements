#pragma once
// End-to-end interface routing: a fake PICO driver initialized through the real
// ProviderProxy/ContextProxy. PICO 20.6.7 asks only for IVRDriverInput_004; 20.6.5 asked
// for _003. In both cases its native button emulation must be blocked and the gesture
// engine must receive the skeleton. (1.4.0-1.4.2 missed _004: gestures never ran.)
class RoutingContext final : public IVRDriverContext {
public:
    FakeInput* input=nullptr; IVRServerDriverHost* host=nullptr; IVRProperties* props=nullptr; IVRDriverLog* log=nullptr;
    void* GetGenericInterface(const char* v,EVRInitError* e) override {
        if(e) *e=VRInitError_None;
        std::string s(v?v:"");
        if(s=="IVRDriverInput_003"||s=="IVRDriverInput_004") return static_cast<DriverInput004*>(input);
        if(s==IVRServerDriverHost_Version) return host;
        if(s==IVRProperties_Version) return props;
        if(s==IVRDriverLog_Version) return log;
        if(e) *e=VRInitError_Init_InterfaceNotFound;
        return nullptr;
    }
    DriverHandle_t GetDriverHandle() override { return 1; }
};
class FakePicoProvider final : public IServerTrackedDeviceProvider {
public:
    const char* inputVersion; DriverInput004* in=nullptr;
    explicit FakePicoProvider(const char* v):inputVersion(v) {}
    EVRInitError Init(IVRDriverContext* c) override { in=static_cast<DriverInput004*>(c->GetGenericInterface(inputVersion,nullptr)); return in?VRInitError_None:VRInitError_Init_InterfaceNotFound; }
    void Cleanup() override {}
    const char* const* GetInterfaceVersions() override { return k_InterfaceVersions; }
    void RunFrame() override {}
    bool ShouldBlockStandbyMode() override { return false; }
    void EnterStandby() override {}
    void LeaveStandby() override {}
};
static void interfaceRoutingTests() {
    testLiveControls=LiveControls{}; testFilterConfig=handfilter::Config{};
    for(const char* version:{"IVRDriverInput_004","IVRDriverInput_003"}) {
        std::string tag=std::string(" (")+version+")";
        FakeInput input; RayTestProperties props; PoseCaptureHost host; FakeLog log;
        props.strings[{1,Prop_SerialNumber_String}]="PICO_HAND_LEFT"; props.strings[{2,Prop_SerialNumber_String}]="PICO_HAND_RIGHT";
        props.strings[{3,Prop_SerialNumber_String}]="PICO_CONTROLLER_RIGHT";
        RoutingContext context; context.input=&input; context.host=&host; context.props=&props; context.log=&log;
        FakePicoProvider pico(version); providerProxy.real=&pico; gestureTestNow=50000;
        check(providerProxy.Init(&context)==VRInitError_None&&pico.in,"provider initializes"+tag);
        check(pico.in!=static_cast<DriverInput004*>(&input),"PICO receives the gesture proxy, not the raw runtime input"+tag);
        check(log.contains("routed through gesture engine"),"input routing logged"+tag);
        Handle trigger=0,click=0,a=0,joyX=0,skeleton=0,physical=0;
        pico.in->CreateScalarComponent(2,"/input/trigger/value",&trigger,VRScalarType_Absolute,VRScalarUnits_NormalizedOneSided);
        pico.in->CreateBooleanComponent(2,"/input/trigger/click",&click);
        pico.in->CreateBooleanComponent(2,"/input/a/click",&a);
        pico.in->CreateScalarComponent(2,"/input/joystick/x",&joyX,VRScalarType_Absolute,VRScalarUnits_NormalizedTwoSided);
        auto open=hand({0,0,0,0}),pinch=fingerContact(0);
        pico.in->CreateSkeletonComponent(2,"/input/skeleton/right","/skeleton/hand/right","/pose/raw",VRSkeletalTracking_Full,open.data(),31,&skeleton);
        pico.in->CreateScalarComponent(3,"/input/trigger/value",&physical,VRScalarType_Absolute,VRScalarUnits_NormalizedOneSided);
        // PICO's own emulation: trigger from its pinch, A button, joystick.
        pico.in->UpdateScalarComponent(trigger,1,0); pico.in->UpdateBooleanComponent(click,true,0);
        pico.in->UpdateBooleanComponent(a,true,0); pico.in->UpdateScalarComponent(joyX,.8f,0);
        check(input.scalars[trigger]==0&&!input.booleans[click],"PICO native emulated trigger blocked"+tag);
        check(!input.booleans[a]&&input.scalars[joyX]==0,"PICO native A button and joystick emulation blocked"+tag);
        pico.in->UpdateScalarComponent(physical,.6f,0);
        check(input.scalars[physical]==.6f,"physical controller input untouched"+tag);
        // Our gesture: pose + skeleton through the same proxies.
        auto pose=validRayPose();
        auto frame=[&](const Bones& b,uint64_t dt){ gestureTestNow+=dt; hostProxy.TrackedDevicePoseUpdated(2,pose,sizeof(pose)); pico.in->UpdateSkeletonComponent(skeleton,VRSkeletalMotionRange_WithoutController,b.data(),31); providerProxy.RunFrame(); };
        frame(open,10); frame(open,70); frame(pinch,10);
        check(input.scalars[trigger]==1&&input.booleans[click],"gesture engine receives PICO skeleton and presses Trigger"+tag);
        check(input.lastSkeleton==pinch.data(),"skeleton still forwarded unchanged"+tag);
        pico.in->UpdateScalarComponent(trigger,0,0);
        check(input.scalars[trigger]==1,"native zero cannot cancel our Trigger"+tag);
        frame(open,10); frame(open,80);
        check(input.scalars[trigger]==0,"Trigger releases on opening"+tag);
        if(std::string(version)=="IVRDriverInput_004") {
            Handle tip=0; check(pico.in->CreatePoseComponent(2,"/pose/test",&tip)==VRInputError_None&&tip,"_004 pose methods pass through"+tag);
            auto m=handray::identity(); check(pico.in->UpdatePoseComponent(tip,&m,0)==VRInputError_None&&input.poses.count(tip),"_004 pose updates reach the runtime"+tag);
        }
        providerProxy.Cleanup();
    }
    testLiveControls=LiveControls{}; testFilterConfig=handfilter::Config{};
}
