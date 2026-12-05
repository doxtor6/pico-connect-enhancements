#pragma once
class PoseCaptureHost final : public IVRServerDriverHost {
public:
    DriverPose_t last{}; uint32_t size=0,index=0,updates=0;
    ITrackedDeviceServerDriver* added=nullptr;
    std::vector<std::string>* events=nullptr;
    bool TrackedDeviceAdded(const char*,ETrackedDeviceClass,ITrackedDeviceServerDriver* d) override { added=d; return true; }
    void TrackedDevicePoseUpdated(uint32_t i,const DriverPose_t& p,uint32_t n) override {
        index=i; last=p; size=n; ++updates; if(events) events->push_back("device_pose");
    }
    void VsyncEvent(double) override {}
    void VendorSpecificEvent(uint32_t,EVREventType,const VREvent_Data_t&,double) override {}
    bool IsExiting() override { return false; }
    bool PollNextEvent(VREvent_t*,uint32_t) override { return false; }
    void GetRawTrackedDevicePoses(float,TrackedDevicePose_t*,uint32_t) override {}
    void RequestRestart(const char*,const char*,const char*,const char*) override {}
    uint32_t GetFrameTimings(Compositor_FrameTiming*,uint32_t) override { return 0; }
    void SetDisplayEyeToHead(uint32_t,const HmdMatrix34_t&,const HmdMatrix34_t&) override {}
    void SetDisplayProjectionRaw(uint32_t,const HmdRect2_t&,const HmdRect2_t&) override {}
    void SetRecommendedRenderTargetSize(uint32_t,uint32_t,uint32_t) override {}
};
