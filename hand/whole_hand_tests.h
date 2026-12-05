#pragma once
class PoseSourceDevice final : public ITrackedDeviceServerDriver {
public:
    DriverPose_t pose=validRayPose(); uint32_t index=0; bool deactivated=false,standby=false;
    EVRInitError Activate(uint32_t i) override { index=i; return VRInitError_None; }
    void Deactivate() override { deactivated=true; }
    void EnterStandby() override { standby=true; }
    void* GetComponent(const char*) override { return this; }
    void DebugRequest(const char*,char* out,uint32_t n) override { if(n) out[0]=0; }
    DriverPose_t GetPose() override { return pose; }
};
static void wholeHandTests() {
    using namespace handray;
    auto source=validRayPose(.7,.8);
    source.qWorldFromDriverRotation={std::cos(.2),0,0,std::sin(.2)};
    source.qDriverFromHeadRotation={std::cos(.1),0,std::sin(.1),0};
    source.vecWorldFromDriverTranslation[1]=1.4;
    source.vecDriverFromHeadTranslation[2]=.03;
    source.poseTimeOffset=-.013;
    for(int i=0;i<3;++i) {
        source.vecVelocity[i]=.1+i; source.vecAcceleration[i]=.5+i;
        source.vecAngularVelocity[i]=.3+i; source.vecAngularAcceleration[i]=.8+i;
    }
    auto out=rotateWholeHand(source); Mat before,after;
    worldPose(source,before); worldPose(out,after);
    Mat down={{{1,0,0,0},{0,.996194698092f,.087155742748f,0},{0,-.087155742748f,.996194698092f,0}}};
    check(matrixNear(after,multiply(before,down)),"whole device rotates local X down5 with world and driver offsets composed correctly");
    check(std::abs(after.m[0][3]-before.m[0][3])<1e-6&&std::abs(after.m[1][3]-before.m[1][3])<1e-6&&std::abs(after.m[2][3]-before.m[2][3])<1e-6,"controller origin stays fixed during pitch adjustment");
    auto restoreFields=out; restoreFields.qDriverFromHeadRotation=source.qDriverFromHeadRotation;
    check(std::memcmp(&restoreFields,&source,sizeof(source))==0,"IMU pose, prediction velocities, timing, tracking flags preserved");
    auto invalid=source; invalid.poseIsValid=false; auto invalidOut=rotateWholeHand(invalid);
    check(std::memcmp(&invalid,&invalidOut,sizeof(invalid))==0,"invalid tracking pose passes through unchanged");
    auto identityPose=validRayPose(); Mat pitched; worldPose(rotateWholeHand(identityPose),pitched);
    check(matrixNear(pitched,down),"neutral controller pitches exactly negative5 degrees");
    const auto tip=staticTip();
    check(std::abs(std::atan2(tip.m[1][2],tip.m[1][1])*180/3.141592653589793-29.282)<.0001,"local tip restored to original29.282 rather than59.282 degrees");
    // A grip/body point and the ray now share the same parent rotation.
    Mat grip=identity(); grip.m[1][3]=.1f; auto worldGrip=multiply(pitched,grip);
    check(std::abs(worldGrip.m[1][3]-.09961947f)<1e-6&&std::abs(worldGrip.m[2][3]+.00871557f)<1e-6,"whole model and grip offsets rotate with the device");
    auto liveTip=multiply(pitched,tip);
    check(std::abs(liveTip.m[1][3]-(.996194698092f*(-.025f)+.087155742748f*.02f))<1e-6,"tip origin rotates with whole device instead of ray direction alone");
    FakeInput input; FakeProperties props; FakeLog log;
    engine.init(&input,&props,&log); PoseCaptureHost capture; HostProxy host; host.real=&capture;
    for(uint32_t side:{1u,2u}) {
        host.TrackedDevicePoseUpdated(side,source,sizeof(source)); Mat sent; worldPose(capture.last,sent);
        check(matrixNear(sent,multiply(before,down)),"both hand device host callbacks receive whole-controller pitch");
        host.TrackedDevicePoseUpdated(side,source,sizeof(source)); worldPose(capture.last,sent);
        check(matrixNear(sent,multiply(before,down)),"repeated raw callbacks do not accumulate rotation");
    }
    for(uint32_t other:{0u,3u,4u}) {
        host.TrackedDevicePoseUpdated(other,source,sizeof(source));
        check(std::memcmp(&capture.last,&source,sizeof(source))==0,"HMD physical controller and unrelated hand poses unchanged");
    }
    host.TrackedDevicePoseUpdated(2,source,sizeof(source)-1);
    check(capture.size==sizeof(source)-1&&std::memcmp(&capture.last,&source,sizeof(source))==0,"unknown pose ABI size is forwarded without modification");
    PoseSourceDevice device; device.pose=source;
    for(auto serial:{"PICO_HAND_LEFT","PICO_HAND_RIGHT"}) {
        host.TrackedDeviceAdded(serial,TrackedDeviceClass_Controller,&device);
        check(capture.added!=&device,"hand device wraps on-demand pose query");
        Mat queried; worldPose(capture.added->GetPose(),queried);
        check(matrixNear(queried,multiply(before,down)),"on-demand GetPose matches rotated pushed pose");
        check(capture.added->Activate(17)==VRInitError_None&&device.index==17,"device activation forwarded");
        check(capture.added->GetComponent("test")==&device,"device extensions forwarded");
    }
    capture.added->EnterStandby(); capture.added->Deactivate();
    check(device.standby&&device.deactivated,"device lifecycle forwarded");
    host.TrackedDeviceAdded("PICO_CONTROLLER_RIGHT",TrackedDeviceClass_Controller,&device);
    check(capture.added==&device,"physical controller device interface is not wrapped");
    RayHarness h; h.arm(); h.pose.qRotation={std::cos(.15),0,std::sin(.15),0}; h.pose.vecPosition[0]=.04;
    h.frame(h.pinch,10);
    check(matrixNear(h.input.poses.at(100),staticTip())&&h.input.scalars[20]==1,"rotated right hand keeps the original local tip and clicks immediately");
}
