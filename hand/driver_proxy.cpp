#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "gesture_math.h"
#include <cstring>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <memory>
#include <atomic>
#include <cwchar>

using namespace vr;
using Handle=VRInputComponentHandle_t;
using Container=PropertyContainerHandle_t;
#include "hand_ray_properties.h"
#include "hand_ray_pose.h"
#include "click_stabilizer.h"
#include "palm_gesture.h"
#include "hand_pose_filter.h"
#ifdef GESTURE_TESTING
static uint64_t gestureTestNow=1000;
static uint64_t gestureNow() { return gestureTestNow; }
#else
static uint64_t gestureNow() { return GetTickCount64(); }
#endif
#ifdef GESTURE_TESTING
static handfilter::Config testFilterConfig;
#endif
static handfilter::Config readFilterConfig() {
    handfilter::Config c;
#ifdef GESTURE_TESTING
    return handfilter::sanitize(testFilterConfig);
#else
    static std::wstring path=[] {
        HMODULE self=nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&readFilterConfig),&self);
        wchar_t name[32768]{}; GetModuleFileNameW(self,name,32768);
        std::wstring p(name); auto slash=p.find_last_of(L"\\/");
        return p.substr(0,slash+1)+L"codex-hand-filter.ini";
    }();
    auto number=[&](const wchar_t* key,double fallback) {
        wchar_t value[80]{}; GetPrivateProfileStringW(L"HandFilter",key,L"",value,80,path.c_str());
        if(!value[0]) return fallback;
        wchar_t* end=nullptr; double result=std::wcstod(value,&end);
        while(end&&(*end==L' '||*end==L'\t')) ++end;
        return end!=value&&end&&!*end&&std::isfinite(result)?result:fallback;
    };
    c.enabled=GetPrivateProfileIntW(L"HandFilter",L"Enabled",1,path.c_str())!=0;
    c.positionMinCutoff=number(L"PositionMinCutoff",c.positionMinCutoff);
    c.positionBeta=number(L"PositionBeta",c.positionBeta);
    c.rotationMinCutoff=number(L"RotationMinCutoff",c.rotationMinCutoff);
    c.rotationBeta=number(L"RotationBeta",c.rotationBeta);
    c.derivativeCutoff=number(L"DerivativeCutoff",c.derivativeCutoff);
    c.velocityCutoff=number(L"VelocityCutoff",c.velocityCutoff);
    c.maxCutoff=number(L"MaxCutoff",c.maxCutoff);
    return handfilter::sanitize(c);
#endif
}

#include "live_controls.h"
enum class Side { Unknown, Other, Left, Right };
enum class Kind { Boolean, Scalar, Skeleton };
struct Component { Container container; std::string path; Kind kind; };
struct Hand {
    Container container=0;
    Handle rayPose=0;
    bool rayAttempted=false,rayFault=false;
    DriverPose_t latestPose{},rawPose{}; // Published output and latest raw source.
    uint32_t deviceIndex=k_unTrackedDeviceIndexInvalid;
    bool havePose=false,poseDirty=false; // poseDirty: last output differed from the live pose
    clickstab::Stabilizer stab;
    handfilter::PoseFilter filter;
    bool filterAnnounced=false;
    Side side=Side::Unknown;
    bool poseValid=false, systemOut=false, gripOut=false, triggerOut=false;
    bool nativeSystem=false,nativeSystemTouch=false;
    uint64_t poseTime=0, skeletonTime=0, withoutTime=0, lastStatus=0;
    Handle system=0, systemTouch=0, grip=0, gripClick=0, gripTouch=0;
    Handle trigger=0, triggerClick=0, triggerTouch=0;
    gestures::FourFingerGrip fist;
    gestures::IndexPinch pinch;
    gestures::PalmUpGate palmGate;
    uint64_t lastPalmLog=0;
    std::array<float,4> curls{};
};

class GestureEngine {
    std::recursive_mutex mutex;
    std::unordered_map<Container,Hand> hands;
    std::unordered_map<Handle,Component> components;
    IVRProperties* properties=nullptr;
    IVRDriverLog* logger=nullptr;
    IVRDriverInput* input=nullptr;
    IVRServerDriverHost* poseHost=nullptr;
    DriverInput004* poseInput=nullptr;
    HandRayProperties* rayProperties=nullptr;
    bool stopping=false;
    LiveControls controls;
    handfilter::Config filterConfig;
    uint64_t lastConfigRead=0,lastStatusWrite=0;
    double pitch() const { return controls.enabled&&controls.tiltEnabled?controls.tiltDegrees:0; }
    static bool isHand(const Hand& h) { return h.side==Side::Left||h.side==Side::Right; }
    bool stabilizing() const { return controls.enabled&&controls.rightTrigger&&controls.clickStabilize; }
    bool fresh(const Hand& h,uint64_t now) const { return h.poseValid && now-h.poseTime<=300; }
    void log(const char* text) { if (logger) logger->Log(text); }
    void logFilterConfig() {
        char line[300];
        std::snprintf(line,sizeof(line),"[codex-hand-filter] %s; position cutoff=%.2fHz beta=%.2f; rotation cutoff=%.2fHz beta=%.2f; derivative=%.2fHz velocity=%.2fHz; hand devices only",
            filterConfig.enabled?"enabled":"disabled",filterConfig.positionMinCutoff,filterConfig.positionBeta,
            filterConfig.rotationMinCutoff,filterConfig.rotationBeta,filterConfig.derivativeCutoff,filterConfig.velocityCutoff);
        log(line);
    }
    void identify(Container c,Hand& h) {
        h.container=c;
        if (h.side!=Side::Unknown || !properties) return;
        char serial[256]{};
        PropertyRead_t r{}; r.prop=Prop_SerialNumber_String; r.pvBuffer=serial; r.unBufferSize=sizeof(serial);
        auto error=properties->ReadPropertyBatch(c,&r,1);
        if (error!=TrackedProp_Success||r.eError!=TrackedProp_Success||!serial[0]) return;
        serial[255]=0;
        if (std::strcmp(serial,"PICO_HAND_LEFT")==0) h.side=Side::Left;
        else if (std::strcmp(serial,"PICO_HAND_RIGHT")==0) h.side=Side::Right;
        else h.side=Side::Other;
        if (isHand(h)) {
            char line[320]; std::snprintf(line,sizeof(line),"[codex-gestures] registered %s container=%llu",serial,(unsigned long long)c); log(line);
        }
    }
    void ensureRay(Hand& h) {
        if(h.side!=Side::Right||h.rayAttempted||!poseInput||!rayProperties||!rayProperties->canLock(h.container)) return;
        h.rayAttempted=true;
        auto e=poseInput->CreatePoseComponent(h.container,"/pose/tip",&h.rayPose);
        auto tip=handray::staticTip();
        if(e==VRInputError_None&&h.rayPose) e=poseInput->UpdatePoseComponent(h.rayPose,&tip,0);
        if(e!=VRInputError_None||!h.rayPose) {
            h.rayPose=0;
            char line[200]; std::snprintf(line,sizeof(line),"[codex-hand-ray] /pose/tip unavailable (input error=%d); existing hand ray retained",int(e)); log(line);
        } else log("[codex-hand-ray] standard /pose/tip registered with the original static tip");
    }
    void publishRay(Hand& h) {
        if(!h.rayPose) return;
        auto tip=handray::staticTip();
        auto error=poseInput->UpdatePoseComponent(h.rayPose,&tip,0);
        if(error!=VRInputError_None) {
            if(!h.rayFault) log("[codex-hand-ray] static tip update rejected; device pose ray remains available");
            h.rayFault=true;
        }
    }
    void publishHandPose(Hand& h,uint64_t now) {
        if(!poseHost||!h.havePose||h.deviceIndex==k_unTrackedDeviceIndexInvalid||!isHand(h)) return;
        auto out=h.latestPose;
        if(!fresh(h,now)) { out.poseIsValid=false; h.stab.reset(); }
        if(h.side==Side::Right) out=h.stab.apply(out,now);
        h.poseDirty=h.stab.active();
        out.poseTimeOffset-=double(now-h.poseTime)/1000;
        poseHost->TrackedDevicePoseUpdated(h.deviceIndex,out,sizeof(out));
    }
    void system(Hand& h,bool down) {
        if (!h.system||h.systemOut==down) return;
        bool nativeAllowed=!controls.enabled||!controls.blockOtherDashboard;
        auto e=input->UpdateBooleanComponent(h.system,down||(nativeAllowed&&h.nativeSystem),0);
        if (h.systemTouch) input->UpdateBooleanComponent(h.systemTouch,down||(nativeAllowed&&h.nativeSystemTouch),0);
        if (e==VRInputError_None) {
            h.systemOut=down;
            log(down?"[codex-gestures] left palm-up index pinch: Dashboard press":"[codex-gestures] left palm-up index pinch: Dashboard release");
        }
    }
    void grip(Hand& h,bool down) {
        if (!h.grip||h.gripOut==down) return;
        auto e=input->UpdateScalarComponent(h.grip,down?1.0f:0.0f,0);
        if (h.gripClick) input->UpdateBooleanComponent(h.gripClick,down,0);
        if (h.gripTouch) input->UpdateBooleanComponent(h.gripTouch,down,0);
        if (e==VRInputError_None) {
            h.gripOut=down;
            char line[256]; std::snprintf(line,sizeof(line),"[codex-gestures] right index/middle/ring/little curl: Grip=%d curls=%.3f,%.3f,%.3f,%.3f",down,h.curls[0],h.curls[1],h.curls[2],h.curls[3]); log(line);
        }
    }
    void trigger(Hand& h,bool down) {
        if ((!h.trigger&&!h.triggerClick)||h.triggerOut==down) return;
        auto error=VRInputError_None;
        if (h.trigger) error=input->UpdateScalarComponent(h.trigger,down?1.0f:0.0f,0);
        if (h.triggerClick) {
            auto clickError=input->UpdateBooleanComponent(h.triggerClick,down,0);
            if (error==VRInputError_None) error=clickError;
        }
        if (h.triggerTouch) input->UpdateBooleanComponent(h.triggerTouch,down,0);
        if (error==VRInputError_None) {
            h.triggerOut=down;
            log(down?"[codex-gestures] right skeleton index pinch: Trigger press":"[codex-gestures] right skeleton index pinch: Trigger release");
        }
    }
    void release(Hand& h) {
        system(h,false); grip(h,false); h.fist.reset(); h.pinch.reset(); h.palmGate.reset();
        trigger(h,false);
        if(h.stab.active()) { h.stab.cancel(); h.poseDirty=true; } // next publish returns the live pose
        if (h.trigger) input->UpdateScalarComponent(h.trigger,0,0);
        if (h.triggerClick) input->UpdateBooleanComponent(h.triggerClick,false,0);
        if (h.triggerTouch) input->UpdateBooleanComponent(h.triggerTouch,false,0);
    }
public:
    void init(IVRDriverInput* i,IVRProperties* p,IVRDriverLog* l,DriverInput004* pi=nullptr,HandRayProperties* rp=nullptr,IVRServerDriverHost* ph=nullptr) {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        input=i; properties=p; logger=l; stopping=false; hands.clear(); components.clear();
        poseInput=pi; rayProperties=rp; poseHost=ph;
        filterConfig=readFilterConfig();
        controls=readLiveControls(filterConfig); lastConfigRead=lastStatusWrite=gestureNow();
        log("[codex-gestures] v25 loaded: live control panel settings enabled; codex-controls.ini refreshes every second");
        logFilterConfig();
        publishControlsStatus(controls);
        if(!poseInput) log("[codex-hand-ray] IVRDriverInput_004 unavailable; hand ray uses the original model tip");
    }
    void record(Container c,const char* path,Handle handle,Kind kind) {
        if (!handle||!path) return;
        std::lock_guard<std::recursive_mutex> guard(mutex);
        components[handle]={c,path,kind}; auto& h=hands[c]; identify(c,h);
        if(kind==Kind::Skeleton) ensureRay(h);
        // Record for all containers; identity may not yet be populated during Activate.
        std::string p(path);
        if (p=="/input/system/click") h.system=handle;
        else if (p=="/input/system/touch") h.systemTouch=handle;
        else if (p=="/input/grip/value") h.grip=handle;
        else if (p=="/input/grip/click") h.gripClick=handle;
        else if (p=="/input/grip/touch") h.gripTouch=handle;
        else if (p=="/input/trigger/value") h.trigger=handle;
        else if (p=="/input/trigger/click") h.triggerClick=handle;
        else if (p=="/input/trigger/touch") h.triggerTouch=handle;
        if (isHand(h)) { char line[320]; std::snprintf(line,sizeof(line),"[codex-gestures] %s component %s handle=%llu",h.side==Side::Left?"left":"right",path,(unsigned long long)handle); log(line); }
    }
    EVRInputError boolean(Handle handle,bool value,double offset) {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        auto it=components.find(handle);
        if (it==components.end()) return input->UpdateBooleanComponent(handle,value,offset);
        const auto& c=it->second; auto& h=hands[c.container]; identify(c.container,h);
        if (!isHand(h)) return input->UpdateBooleanComponent(handle,value,offset);
        if(handle==h.system) h.nativeSystem=value;
        if(handle==h.systemTouch) h.nativeSystemTouch=value;
        if(!controls.enabled) return input->UpdateBooleanComponent(handle,value,offset);
        // Original hand trigger/system gestures cannot summon Dashboard.
        // Only a left index pinch while its palm faces upward creates a system pulse.
        if (handle==h.system||handle==h.systemTouch) value=(h.side==Side::Left&&h.systemOut)||(!controls.blockOtherDashboard&&value);
        else if (handle==h.gripClick||handle==h.gripTouch) value=h.side==Side::Right&&h.gripOut;
        else if (h.side==Side::Right&&(handle==h.triggerClick||handle==h.triggerTouch)) value=h.triggerOut&&!stopping;
        else value=false;
        return input->UpdateBooleanComponent(handle,value,offset);
    }
    EVRInputError scalar(Handle handle,float value,double offset) {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        auto it=components.find(handle);
        if (it==components.end()) return input->UpdateScalarComponent(handle,value,offset);
        const auto& c=it->second; auto& h=hands[c.container]; identify(c.container,h);
        if (!isHand(h)) return input->UpdateScalarComponent(handle,value,offset);
        if(!controls.enabled) return input->UpdateScalarComponent(handle,value,offset);
        if (handle==h.grip) value=h.side==Side::Right&&h.gripOut?1.0f:0.0f;
        else if (h.side==Side::Right&&handle==h.trigger) {
            value=h.triggerOut&&!stopping?1.0f:0.0f;
        } else value=0;
        return input->UpdateScalarComponent(handle,value,offset);
    }
    EVRInputError skeleton(Handle handle,EVRSkeletalMotionRange range,const VRBoneTransform_t* bones,uint32_t count) {
        // The complete original skeleton still reaches the application unchanged.
        auto result=input->UpdateSkeletonComponent(handle,range,bones,count);
        std::lock_guard<std::recursive_mutex> guard(mutex);
        auto it=components.find(handle); if (it==components.end()||stopping) return result;
        auto& h=hands[it->second.container]; identify(it->second.container,h);
        if (!isHand(h)||!controls.enabled) return result;
        ensureRay(h);
        // Both streams are normally identical for PICO hands. Prefer WithoutController;
        // accept WithController only if the other stream is absent for >100 ms.
        uint64_t now=gestureNow();
        if (range==VRSkeletalMotionRange_WithController && h.withoutTime && now-h.withoutTime<100) return result;
        if (range==VRSkeletalMotionRange_WithoutController) h.withoutTime=now;
        if (h.skeletonTime&&now-h.skeletonTime>300) release(h);
        h.skeletonTime=now;
        if(h.side==Side::Left) {
            float dotUp=0;std::array<gestures::Vec,26> model{};
            gestures::IndexPinchGeometry geometry;
            bool valid=controls.leftDashboard&&result==VRInputError_None&&fresh(h,now)&&h.havePose&&
                gestures::indexPinchGeometry(bones,count,geometry,&model)&&gestures::leftPalmUpDot(model,h.rawPose,dotUp);
            bool wasUp=h.palmGate.up,wasPressing=h.pinch.pressing;
            bool palmUp=h.palmGate.update(dotUp,valid,controls.leftPalmUpAngle);
            // Observe opening even when the palm is down, but start the hold
            // only when BOTH the index pinch and upward palm are present.
            bool pulse=h.pinch.update(geometry,now,valid,palmUp?controls.leftHoldMs:UINT64_MAX,true);
            if(!palmUp) {h.pinch.pressing=false;h.pinch.pulseUntil=0;pulse=false;}
            system(h,pulse);
            bool changed=wasUp!=palmUp||wasPressing!=h.pinch.pressing;
            if(valid&&(now-h.lastStatus>5000||(changed&&now-h.lastPalmLog>=250))) {
                h.lastStatus=now;char line[240];
                h.lastPalmLog=now;
                std::snprintf(line,sizeof(line),"[codex-gestures] left palm-up index pinch distance=%.3f palm_up_dot=%.3f accepted=%d armed=%d holding=%d pulse=%d",geometry.indexDistance,dotUp,palmUp,h.pinch.armed,h.pinch.pressing,pulse);log(line);
            }
        } else {
            gestures::IndexPinchGeometry geometry;
            bool valid=controls.rightTrigger&&result==VRInputError_None&&fresh(h,now)&&gestures::indexPinchGeometry(bones,count,geometry);
            // Onset = last frame the thumb and index were still clearly apart.
            if(valid&&geometry.indexDistance>=clickstab::OnsetDistance) h.stab.onsetTime=now;
            bool wasHeld=h.pinch.held;
            h.pinch.update(geometry,now,valid,0,false,gestures::RelaxedIndex);
            bool down=valid&&h.pinch.held;
            if(down&&!wasHeld&&stabilizing()&&h.stab.press(now)) {
                // Publish the anchored pose before the button so the press lands on it.
                publishHandPose(h,now);
                char line[160]; std::snprintf(line,sizeof(line),"[codex-click] right pinch anchored to pose %llums before press",(unsigned long long)h.stab.lastAnchorAgeMs); log(line);
            }
            if(!down&&wasHeld) h.stab.release(now);
            trigger(h,down);
        }
        if (h.side==Side::Right) {
            if (controls.rightGrip&&result==VRInputError_None&&fresh(h,now)&&gestures::fingerCurls(bones,count,h.curls)) {
                grip(h,h.fist.update(h.curls,now,controls.gripIncludeIndex));
                if (now-h.lastStatus>5000) {
                    h.lastStatus=now; char line[240];
                    std::snprintf(line,sizeof(line),"[codex-gestures] right skeleton curls=%.3f,%.3f,%.3f,%.3f Grip=%d",h.curls[0],h.curls[1],h.curls[2],h.curls[3],h.gripOut); log(line);
                }
            } else { h.fist.reset(); grip(h,false); }
        }
        return result;
    }
    DriverPose_t pose(uint32_t index,const DriverPose_t& pose,bool query=false) {
        if(!properties) return pose;
        Container c=properties->TrackedDeviceToPropertyContainer(index);
        std::lock_guard<std::recursive_mutex> guard(mutex);
        auto& h=hands[c]; identify(c,h); if (!isHand(h)) return pose;
        uint64_t now=gestureNow(); h.filter.configure(filterConfig);
        bool filterFresh=h.filter.hasFresh(pose,now);
        // Queries use the same published sample and never advance the filter
        // a second time for one driver sample.
        if(query&&filterFresh) {
            auto snapshot=handray::rotateWholeHand(h.filter.snapshot(now),pitch());
            return h.side==Side::Right?h.stab.apply(snapshot,now):snapshot;
        }
        auto filtered=h.filter.update(pose,now);
        auto adjusted=handray::rotateWholeHand(filtered,pitch());
        bool valid=filtered.deviceIsConnected&&filtered.poseIsValid;
        bool wasValid=h.poseValid;
        h.latestPose=adjusted; h.rawPose=pose; h.deviceIndex=index; h.havePose=true;
        h.poseValid=valid; h.poseTime=now;
        if (!valid && wasValid) release(h);
        if(valid&&filterConfig.enabled&&!h.filterAnnounced) {
            log(h.side==Side::Left?"[codex-hand-filter] processing left hand poses":"[codex-hand-filter] processing right hand poses");
            h.filterAnnounced=true;
        }
        if(h.side!=Side::Right) return adjusted;
        if(!stopping) { ensureRay(h); publishRay(h); }
        if(!valid||!stabilizing()) h.stab.reset();
        else if(!query) h.stab.record(adjusted,now);
        auto out=h.stab.apply(adjusted,now);
        h.poseDirty=h.stab.active();
        return out;
    }
    void submitPose(uint32_t index,const DriverPose_t& raw,IVRServerDriverHost* destination) {
        // Serialize host submissions with gesture callbacks and live reconfiguration.
        std::lock_guard<std::recursive_mutex> guard(mutex);
        auto out=pose(index,raw);
        destination->TrackedDevicePoseUpdated(index,out,sizeof(out));
    }
    DriverPose_t adjustUnactivated(const DriverPose_t& raw) {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        return handray::rotateWholeHand(raw,pitch());
    }
    void resetPose(uint32_t index) {
        if(!properties||index==k_unTrackedDeviceIndexInvalid) return;
        auto c=properties->TrackedDeviceToPropertyContainer(index);
        std::lock_guard<std::recursive_mutex> guard(mutex);
        auto it=hands.find(c); if(it==hands.end()) return;
        auto& h=it->second; h.filter.reset(); h.stab.reset(); h.poseValid=false;
        if(isHand(h)) release(h);
    }
    void tick() {
        std::lock_guard<std::recursive_mutex> guard(mutex);
        uint64_t now=gestureNow();
        if(now-lastConfigRead>=1000) {
            lastConfigRead=now;
            auto nextFilter=readFilterConfig();
            auto nextControls=readLiveControls(nextFilter);
            bool controlsChanged=!(nextControls==controls),filterChanged=!(nextFilter==filterConfig);
            bool revisionChanged=nextControls.revision!=controls.revision;
            if(controlsChanged||filterChanged) {
                if(controlsChanged) for(auto& item:hands) if(isHand(item.second)) release(item.second);
                controls=nextControls; filterConfig=nextFilter;
                if(filterChanged) logFilterConfig();
                for(auto& item:hands) {
                    auto& h=item.second; if(!isHand(h)) continue;
                    h.filter.configure(filterConfig); h.filterAnnounced=false; h.stab.reset();
                    bool nativeAllowed=!controls.enabled||!controls.blockOtherDashboard;
                    if(controlsChanged) {
                        // Native values may have been forwarded with the master
                        // switch off, even when the custom output cache is false.
                        if(h.trigger) input->UpdateScalarComponent(h.trigger,0,0);
                        if(h.grip) input->UpdateScalarComponent(h.grip,0,0);
                        for(auto handle:{h.triggerClick,h.triggerTouch,h.gripClick,h.gripTouch})
                            if(handle) input->UpdateBooleanComponent(handle,false,0);
                        if(h.system) input->UpdateBooleanComponent(h.system,nativeAllowed&&h.nativeSystem,0);
                        if(h.systemTouch) input->UpdateBooleanComponent(h.systemTouch,nativeAllowed&&h.nativeSystemTouch,0);
                    }
                    if(h.havePose&&fresh(h,now)) {
                        h.latestPose=handray::rotateWholeHand(h.filter.update(h.rawPose,h.poseTime),pitch());
                        publishHandPose(h,now);
                    }
                    publishRay(h);
                }
                log("[codex-controls] live settings applied; held custom buttons released before remapping");
            }
            controls.revision=nextControls.revision;
            if(controlsChanged||filterChanged||revisionChanged||now-lastStatusWrite>=3000) {
                publishControlsStatus(controls); lastStatusWrite=now;
            }
        }
        for (auto& item:hands) {
            auto& h=item.second; identify(item.first,h); if (!isHand(h)) continue;
            if(!controls.enabled) continue;
            if (!fresh(h,now)) { if (h.poseValid) release(h); h.poseValid=false; h.filter.reset(); }
            if (h.side==Side::Left) {
                if (now-h.skeletonTime>300) {h.pinch.reset();h.palmGate.reset();}
                system(h,!stopping&&fresh(h,now)&&h.palmGate.up&&h.pinch.pulseUntil>now);
            }
            if (h.side==Side::Right && now-h.skeletonTime>300) {
                h.fist.reset(); h.pinch.reset(); grip(h,false); trigger(h,false);
            }
            if(h.side==Side::Right) { publishRay(h); if(h.poseDirty) publishHandPose(h,now); }
        }
    }
    void stop() {
        std::lock_guard<std::recursive_mutex> guard(mutex); stopping=true;
        for (auto& item:hands) if (isHand(item.second)) release(item.second);
    }
};
static GestureEngine engine;

// PICO 20.6.5 asked for IVRDriverInput_003; PICO 20.6.7 asks for IVRDriverInput_004.
// _004 keeps the _003 methods first, so one proxy serves both: buttons and skeletons
// go through the gesture engine (native emulation blocked), pose/eye methods pass through.
class InputProxy final : public DriverInput004 {
public:
    IVRDriverInput* real=nullptr;
    DriverInput004* real4=nullptr;
    EVRInputError CreateBooleanComponent(Container c,const char* p,Handle* h) override { auto e=real->CreateBooleanComponent(c,p,h); if(e==VRInputError_None&&h) engine.record(c,p,*h,Kind::Boolean); return e; }
    EVRInputError UpdateBooleanComponent(Handle h,bool b,double t) override { return engine.boolean(h,b,t); }
    EVRInputError CreateScalarComponent(Container c,const char* p,Handle* h,EVRScalarType t,EVRScalarUnits u) override { auto e=real->CreateScalarComponent(c,p,h,t,u); if(e==VRInputError_None&&h) engine.record(c,p,*h,Kind::Scalar); return e; }
    EVRInputError UpdateScalarComponent(Handle h,float v,double t) override { return engine.scalar(h,v,t); }
    EVRInputError CreateHapticComponent(Container c,const char* p,Handle* h) override { return real->CreateHapticComponent(c,p,h); }
    EVRInputError CreateSkeletonComponent(Container c,const char* p,const char* sk,const char* base,EVRSkeletalTrackingLevel l,const VRBoneTransform_t* bones,uint32_t count,Handle* h) override { auto e=real->CreateSkeletonComponent(c,p,sk,base,l,bones,count,h); if(e==VRInputError_None&&h) engine.record(c,p,*h,Kind::Skeleton); return e; }
    EVRInputError UpdateSkeletonComponent(Handle h,EVRSkeletalMotionRange r,const VRBoneTransform_t* b,uint32_t n) override { return engine.skeleton(h,r,b,n); }
    EVRInputError CreatePoseComponent(Container c,const char* p,Handle* h) override { return real4?real4->CreatePoseComponent(c,p,h):VRInputError_InvalidParam; }
    EVRInputError UpdatePoseComponent(Handle h,const HmdMatrix34_t* m,double t) override { return real4?real4->UpdatePoseComponent(h,m,t):VRInputError_InvalidHandle; }
    EVRInputError CreateEyeTrackingComponent(Container c,const char* p,Handle* h) override { return real4?real4->CreateEyeTrackingComponent(c,p,h):VRInputError_InvalidParam; }
    EVRInputError UpdateEyeTrackingComponent(Handle h,const VREyeTrackingData_t* d,double t) override { return real4?real4->UpdateEyeTrackingComponent(h,d,t):VRInputError_InvalidHandle; }
};
static InputProxy inputProxy;

class HandDeviceProxy final : public ITrackedDeviceServerDriver {
    std::atomic<uint32_t> index{k_unTrackedDeviceIndexInvalid};
public:
    ITrackedDeviceServerDriver* real;
    explicit HandDeviceProxy(ITrackedDeviceServerDriver* d):real(d) {}
    EVRInitError Activate(uint32_t i) override {
        index=i; engine.resetPose(i); auto error=real->Activate(i);
        if(error!=VRInitError_None) { engine.resetPose(i); index=k_unTrackedDeviceIndexInvalid; }
        return error;
    }
    void Deactivate() override { real->Deactivate(); engine.resetPose(index.exchange(k_unTrackedDeviceIndexInvalid)); }
    void EnterStandby() override { real->EnterStandby(); }
    void* GetComponent(const char* v) override { return real->GetComponent(v); }
    void DebugRequest(const char* r,char* out,uint32_t n) override { real->DebugRequest(r,out,n); }
    DriverPose_t GetPose() override {
        auto raw=real->GetPose(); auto i=index.load();
        return i==k_unTrackedDeviceIndexInvalid?engine.adjustUnactivated(raw):engine.pose(i,raw,true);
    }
};
class HostProxy final : public IVRServerDriverHost {
    std::mutex deviceMutex;
    std::vector<std::unique_ptr<HandDeviceProxy>> handDevices;
public:
    IVRServerDriverHost* real=nullptr;
    bool TrackedDeviceAdded(const char* s,ETrackedDeviceClass c,ITrackedDeviceServerDriver* d) override {
        ITrackedDeviceServerDriver* forwarded=d;
        if(s&&d&&(std::strcmp(s,"PICO_HAND_LEFT")==0||std::strcmp(s,"PICO_HAND_RIGHT")==0)) {
            auto wrapped=std::make_unique<HandDeviceProxy>(d); forwarded=wrapped.get();
            std::lock_guard<std::mutex> guard(deviceMutex); handDevices.push_back(std::move(wrapped));
        }
        return real->TrackedDeviceAdded(s,c,forwarded);
    }
    void TrackedDevicePoseUpdated(uint32_t i,const DriverPose_t& p,uint32_t n) override {
        if(n==sizeof(DriverPose_t)) engine.submitPose(i,p,real);
        else real->TrackedDevicePoseUpdated(i,p,n);
    }
    void VsyncEvent(double t) override { real->VsyncEvent(t); }
    void VendorSpecificEvent(uint32_t i,EVREventType t,const VREvent_Data_t& d,double o) override { real->VendorSpecificEvent(i,t,d,o); }
    bool IsExiting() override { return real->IsExiting(); }
    bool PollNextEvent(VREvent_t* e,uint32_t n) override { return real->PollNextEvent(e,n); }
    void GetRawTrackedDevicePoses(float t,TrackedDevicePose_t* p,uint32_t n) override { real->GetRawTrackedDevicePoses(t,p,n); }
    void RequestRestart(const char* r,const char* e,const char* a,const char* w) override { real->RequestRestart(r,e,a,w); }
    uint32_t GetFrameTimings(Compositor_FrameTiming* t,uint32_t n) override { return real->GetFrameTimings(t,n); }
    void SetDisplayEyeToHead(uint32_t i,const HmdMatrix34_t& l,const HmdMatrix34_t& r) override { real->SetDisplayEyeToHead(i,l,r); }
    void SetDisplayProjectionRaw(uint32_t i,const HmdRect2_t& l,const HmdRect2_t& r) override { real->SetDisplayProjectionRaw(i,l,r); }
    void SetRecommendedRenderTargetSize(uint32_t i,uint32_t w,uint32_t h) override { real->SetRecommendedRenderTargetSize(i,w,h); }
};
static HostProxy hostProxy;

class ContextProxy final : public IVRDriverContext {
public:
    IVRDriverContext* real=nullptr;
    IVRDriverLog* logger=nullptr;
    bool logged003=false,logged004=false;
    void* GetGenericInterface(const char* version,EVRInitError* error) override {
        if (version&&std::strcmp(version,IVRDriverInput_Version)==0) {
            if(!logged003&&logger) { logger->Log("[codex-gestures] PICO input interface IVRDriverInput_003 routed through gesture engine"); logged003=true; }
            if(error) *error=VRInitError_None;
            return &inputProxy;
        }
        if (version&&std::strcmp(version,"IVRDriverInput_004")==0&&inputProxy.real4) {
            if(!logged004&&logger) { logger->Log("[codex-gestures] PICO input interface IVRDriverInput_004 routed through gesture engine"); logged004=true; }
            if(error) *error=VRInitError_None;
            return static_cast<DriverInput004*>(&inputProxy);
        }
        if (version&&std::strcmp(version,IVRServerDriverHost_Version)==0) { if(error)*error=VRInitError_None; return &hostProxy; }
        if (version&&std::strcmp(version,IVRProperties_Version)==0) { if(error)*error=VRInitError_None; return &handRayProperties; }
        return real->GetGenericInterface(version,error);
    }
    DriverHandle_t GetDriverHandle() override { return real->GetDriverHandle(); }
};
static ContextProxy contextProxy;

class ProviderProxy final : public IServerTrackedDeviceProvider {
public:
    IServerTrackedDeviceProvider* real=nullptr;
    EVRInitError Init(IVRDriverContext* c) override {
        if(!c) return VRInitError_Init_InvalidInterface;
        contextProxy.real=c;
        inputProxy.real=static_cast<IVRDriverInput*>(c->GetGenericInterface(IVRDriverInput_Version,nullptr));
        hostProxy.real=static_cast<IVRServerDriverHost*>(c->GetGenericInterface(IVRServerDriverHost_Version,nullptr));
        auto p=static_cast<IVRProperties*>(c->GetGenericInterface(IVRProperties_Version,nullptr));
        auto l=static_cast<IVRDriverLog*>(c->GetGenericInterface(IVRDriverLog_Version,nullptr));
        auto pi=static_cast<DriverInput004*>(c->GetGenericInterface("IVRDriverInput_004",nullptr));
        if(!inputProxy.real||!hostProxy.real||!p) return VRInitError_Init_InterfaceNotFound;
        handRayProperties.real=p; handRayProperties.logger=l; inputProxy.real4=pi; contextProxy.logger=l;
        engine.init(inputProxy.real,p,l,pi,&handRayProperties,hostProxy.real);
        return real->Init(&contextProxy);
    }
    void Cleanup() override { engine.stop(); real->Cleanup(); }
    const char* const* GetInterfaceVersions() override { return real->GetInterfaceVersions(); }
    void RunFrame() override { real->RunFrame(); engine.tick(); }
    bool ShouldBlockStandbyMode() override { return real->ShouldBlockStandbyMode(); }
    void EnterStandby() override { real->EnterStandby(); }
    void LeaveStandby() override { real->LeaveStandby(); }
};
static ProviderProxy providerProxy;

using Factory=void* (__cdecl*)(const char*,int*);
static Factory originalFactory=nullptr;
static std::once_flag loadFlag;
extern "C" __declspec(dllexport) void* HmdDriverFactory(const char* version,int* error) {
    std::call_once(loadFlag,[] {
        HMODULE self=nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&HmdDriverFactory),&self);
        wchar_t path[32768]{};
        DWORD size=GetModuleFileNameW(self,path,32768);
        if(!size||size>=32768) return;
        std::wstring full(path); auto sep=full.find_last_of(L"\\/");
        if(sep==std::wstring::npos) return;
        full.resize(sep+1); full+=L"driver_pico.codex-base.dll";
        // Dependencies are resolved alongside the existing PICO DLL.
        HMODULE base=LoadLibraryExW(full.c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
        if(base) originalFactory=reinterpret_cast<Factory>(GetProcAddress(base,"HmdDriverFactory"));
    });
    if(!originalFactory) { if(error)*error=VRInitError_Driver_Failed; return nullptr; }
    void* result=originalFactory(version,error);
    if(result&&version&&std::strcmp(version,IServerTrackedDeviceProvider_Version)==0) {
        providerProxy.real=static_cast<IServerTrackedDeviceProvider*>(result); return &providerProxy;
    }
    return result;
}
