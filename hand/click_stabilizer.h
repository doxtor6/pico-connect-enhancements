#pragma once
#include <deque>
// Right-hand pinch click stabilization.
//
// Closing the thumb and index finger moves PICO's whole hand pose a few degrees,
// so without help the ray drifts during the last ~100 ms before the click and the
// press lands beside the target. On press the device pose is anchored to the pose
// from the moment the fingers started closing ("onset"), held through a normal tap
// (including its release, whose opening motion also drifts), and then blended back.
// Intentional hand movement (a drag or re-aim) breaks out of the anchor at once, so
// it never behaves like a fixed-time lock.
namespace clickstab {
constexpr uint64_t HistoryMs=260;      // pose history kept for onset lookup
constexpr uint64_t MaxLookbackMs=200;  // never anchor older than this before the press
constexpr uint64_t TapWindowMs=260;    // a press shorter than this is treated as a tap
constexpr uint64_t ReleaseHoldMs=80;   // keep anchor briefly after a tap is released
constexpr uint64_t BlendMs=110;        // return from anchor to the live pose
constexpr uint64_t BreakoutBlendMs=60; // faster return when the user clearly moves
constexpr double BreakoutDegrees=7;    // live-vs-anchor rotation meaning "intentional"
constexpr double BreakoutMeters=.035;  // live-vs-anchor translation meaning "intentional"
constexpr float OnsetDistance=.55f;    // normalized thumb-index distance: "still open"

struct Sample { uint64_t time; double position[3]; vr::HmdQuaternion_t rotation; };
inline double quatDot(vr::HmdQuaternion_t a,vr::HmdQuaternion_t b) { return a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z; }
inline double angleDegrees(vr::HmdQuaternion_t a,vr::HmdQuaternion_t b) {
    double d=std::min(1.0,std::fabs(quatDot(a,b))/std::sqrt(quatDot(a,a)*quatDot(b,b)));
    return 2*std::acos(d)*180/3.14159265358979323846;
}
inline vr::HmdQuaternion_t slerp(vr::HmdQuaternion_t a,vr::HmdQuaternion_t b,double t) {
    double d=quatDot(a,b); if(d<0) { b={-b.w,-b.x,-b.y,-b.z}; d=-d; }
    double wa=1-t,wb=t;
    if(d<.9995) { double th=std::acos(std::min(1.0,d)),s=std::sin(th); wa=std::sin((1-t)*th)/s; wb=std::sin(t*th)/s; }
    vr::HmdQuaternion_t q{a.w*wa+b.w*wb,a.x*wa+b.x*wb,a.y*wa+b.y*wb,a.z*wa+b.z*wb};
    double n=std::sqrt(quatDot(q,q)); return {q.w/n,q.x/n,q.y/n,q.z/n};
}
inline bool usable(const vr::DriverPose_t& p) {
    if(!p.deviceIsConnected||!p.poseIsValid) return false;
    double n=quatDot(p.qRotation,p.qRotation);
    return std::isfinite(n)&&n>.25&&n<4&&std::isfinite(p.vecPosition[0])&&std::isfinite(p.vecPosition[1])&&std::isfinite(p.vecPosition[2]);
}

class Stabilizer {
    std::deque<Sample> history;
    enum class Phase { Idle, Hold, Blend } phase=Phase::Idle;
    Sample anchor{},blendFrom{};
    uint64_t pressTime=0,releaseTime=0,blendStart=0,blendMs=BlendMs;
    bool released=false;
    void startBlend(uint64_t now,uint64_t ms) { blendFrom=anchor; blendStart=now; blendMs=ms; phase=Phase::Blend; }
public:
    uint64_t onsetTime=0;           // last skeleton frame with the fingers still open
    uint64_t lastAnchorAgeMs=0;     // for logging
    double lastBreakoutDegrees=0;   // for logging
    bool active() const { return phase!=Phase::Idle; }
    void reset() { history.clear(); phase=Phase::Idle; onsetTime=0; }
    void cancel() { phase=Phase::Idle; }
    // Live (filtered, tilted) output of every new driver sample.
    void record(const vr::DriverPose_t& live,uint64_t now) {
        if(!usable(live)) { history.clear(); return; }
        history.push_back({now,{live.vecPosition[0],live.vecPosition[1],live.vecPosition[2]},live.qRotation});
        while(!history.empty()&&now-history.front().time>HistoryMs) history.pop_front();
    }
    // Pinch press: pick the pose at finger-closing onset (bounded lookback).
    bool press(uint64_t now) {
        if(history.empty()) return false;
        uint64_t target=onsetTime&&onsetTime<=now?onsetTime:now;
        if(now-target>MaxLookbackMs) target=now-MaxLookbackMs;
        const Sample* chosen=&history.front();
        for(const auto& s:history) if(s.time<=target) chosen=&s; else break;
        if(now-chosen->time>HistoryMs) return false;
        anchor=*chosen; lastAnchorAgeMs=now-chosen->time;
        pressTime=now; released=false; phase=Phase::Hold; return true;
    }
    void release(uint64_t now) { if(phase==Phase::Hold&&!released) { released=true; releaseTime=now; } }
    // Output for the current live pose. Velocities are zeroed while anchored so that
    // SteamVR's prediction cannot move the ray away from the anchor.
    vr::DriverPose_t apply(const vr::DriverPose_t& live,uint64_t now) {
        if(phase==Phase::Idle) return live;
        if(!usable(live)) { phase=Phase::Idle; return live; }
        if(phase==Phase::Hold) {
            double angle=angleDegrees(anchor.rotation,live.qRotation);
            double dx=live.vecPosition[0]-anchor.position[0],dy=live.vecPosition[1]-anchor.position[1],dz=live.vecPosition[2]-anchor.position[2];
            bool moved=angle>BreakoutDegrees||std::sqrt(dx*dx+dy*dy+dz*dz)>BreakoutMeters;
            // Blend starts at the expiry instant, not at the next sample, so a late
            // sample cannot stretch the hold.
            uint64_t expiry=released?std::min(releaseTime+ReleaseHoldMs,pressTime+TapWindowMs+ReleaseHoldMs):pressTime+TapWindowMs;
            if(moved) { lastBreakoutDegrees=angle; startBlend(now,BreakoutBlendMs); }
            else if(now>=expiry) startBlend(expiry,BlendMs);
        }
        auto out=live;
        if(phase==Phase::Hold) {
            for(int i=0;i<3;++i) out.vecPosition[i]=anchor.position[i];
            out.qRotation=anchor.rotation;
        } else {
            double t=double(now-blendStart)/double(blendMs);
            if(t>=1) { phase=Phase::Idle; return live; }
            t=t*t*(3-2*t);
            for(int i=0;i<3;++i) out.vecPosition[i]=blendFrom.position[i]+(live.vecPosition[i]-blendFrom.position[i])*t;
            out.qRotation=slerp(blendFrom.rotation,live.qRotation,t);
        }
        for(int i=0;i<3;++i) out.vecVelocity[i]=out.vecAngularVelocity[i]=out.vecAcceleration[i]=out.vecAngularAcceleration[i]=0;
        return out;
    }
};
} // namespace clickstab
