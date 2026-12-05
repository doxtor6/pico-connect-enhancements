#pragma once
#include <cmath>
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

// Speed-adaptive first-order filtering (One Euro), in metres and radians.
// Keep state in driver world space, before the fixed hand-controller pitch.
namespace handfilter {
using Q=vr::HmdQuaternion_t;
using V=std::array<double,3>;
constexpr double Pi=3.14159265358979323846;
struct Config {
    bool enabled=true;
    double positionMinCutoff=2,positionBeta=15;
    double rotationMinCutoff=2,rotationBeta=3;
    double derivativeCutoff=1,velocityCutoff=6,maxCutoff=30;
    bool operator==(const Config& b) const {
        return enabled==b.enabled&&positionMinCutoff==b.positionMinCutoff&&positionBeta==b.positionBeta&&
            rotationMinCutoff==b.rotationMinCutoff&&rotationBeta==b.rotationBeta&&
            derivativeCutoff==b.derivativeCutoff&&velocityCutoff==b.velocityCutoff&&maxCutoff==b.maxCutoff;
    }
};
inline double bounded(double v,double fallback,double lo,double hi) {
    return std::isfinite(v)?std::clamp(v,lo,hi):fallback;
}
inline Config sanitize(Config c) {
    c.positionMinCutoff=bounded(c.positionMinCutoff,2,.5,15);
    c.positionBeta=bounded(c.positionBeta,15,0,100);
    c.rotationMinCutoff=bounded(c.rotationMinCutoff,2,.5,15);
    c.rotationBeta=bounded(c.rotationBeta,3,0,30);
    c.derivativeCutoff=bounded(c.derivativeCutoff,1,.1,10);
    c.velocityCutoff=bounded(c.velocityCutoff,6,1,30);
    c.maxCutoff=bounded(c.maxCutoff,30,15,60);
    return c;
}
inline double alpha(double hz,double dt) { return (2*Pi*hz*dt)/(1+2*Pi*hz*dt); }
inline double length(V v) { return std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]); }
inline V mix(V a,V b,double t) { for(int i=0;i<3;++i) a[i]+=(b[i]-a[i])*t; return a; }
inline V read(const double* p) { return {p[0],p[1],p[2]}; }
inline V difference(V a,V b,double dt=1) { for(int i=0;i<3;++i) a[i]=(a[i]-b[i])/dt; return a; }
inline Q conjugate(Q q) { return {q.w,-q.x,-q.y,-q.z}; }
inline double dot(Q a,Q b) { return a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z; }
inline Q unit(Q q) { double n=std::sqrt(dot(q,q)); return {q.w/n,q.x/n,q.y/n,q.z/n}; }
inline Q blend(Q a,Q b,double t) {
    double d=dot(a,b);
    if(d<0) { b={-b.w,-b.x,-b.y,-b.z}; d=-d; }
    d=std::clamp(d,0.0,1.0);
    double wa=1-t,wb=t;
    if(d<.9995) { double theta=std::acos(d),s=std::sin(theta); wa=std::sin((1-t)*theta)/s; wb=std::sin(t*theta)/s; }
    return unit({wa*a.w+wb*b.w,wa*a.x+wb*b.x,wa*a.y+wb*b.y,wa*a.z+wb*b.z});
}
inline V angularDelta(Q next,Q previous,double dt) {
    // Left-multiplied delta expresses angular velocity in driver world space,
    // as required by DriverPose_t, not in the rotating local hand frame.
    auto q=unit(handray::product(next,conjugate(previous)));
    if(q.w<0) q={-q.w,-q.x,-q.y,-q.z};
    double s=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z);
    double scale=s<1e-10?2/dt:2*std::atan2(s,std::clamp(q.w,0.0,1.0))/(s*dt);
    return {q.x*scale,q.y*scale,q.z*scale};
}
inline bool sameFrame(const vr::DriverPose_t& a,const vr::DriverPose_t& b) {
    // Compare normalized rotations so q and -q do not look like a recenter.
    for(auto pair:{std::pair<Q,Q>{a.qWorldFromDriverRotation,b.qWorldFromDriverRotation},
                   std::pair<Q,Q>{a.qDriverFromHeadRotation,b.qDriverFromHeadRotation}}) {
        if(std::abs(dot(unit(pair.first),unit(pair.second)))<1-1e-10) return false;
    }
    for(int i=0;i<3;++i) if(std::abs(a.vecWorldFromDriverTranslation[i]-b.vecWorldFromDriverTranslation[i])>1e-6||
                              std::abs(a.vecDriverFromHeadTranslation[i]-b.vecDriverFromHeadTranslation[i])>1e-6) return false;
    return true;
}
class PoseFilter {
    bool ready=false;
    uint64_t time=0;
    vr::DriverPose_t cached{};
    V previousRaw{},position{},derivative{},angularDerivative{},velocity{},angularVelocity{};
    Q previousRawQ{1,0,0,0},orientation{1,0,0,0};
    Config config;
    static void zeroPrediction(vr::DriverPose_t& p) {
        for(int i=0;i<3;++i) p.vecVelocity[i]=p.vecAngularVelocity[i]=p.vecAcceleration[i]=p.vecAngularAcceleration[i]=0;
    }
    vr::DriverPose_t seed(const vr::DriverPose_t& p,uint64_t now) {
        ready=true; time=now; cached=p; cached.qRotation=unit(p.qRotation); zeroPrediction(cached);
        previousRaw=position=read(p.vecPosition); previousRawQ=orientation=cached.qRotation;
        derivative=angularDerivative=velocity=angularVelocity={};
        return cached;
    }
public:
    static constexpr uint64_t MaxGapMs=150;
    void reset() { ready=false; }
    void configure(Config c) { c=sanitize(c); if(!(config==c)) { config=c; reset(); } }
    static bool usable(const vr::DriverPose_t& p) {
        handray::Mat unused;
        return std::isfinite(p.poseTimeOffset)&&handray::worldPose(p,unused);
    }
    bool hasFresh(const vr::DriverPose_t& raw,uint64_t now) const {
        return ready&&config.enabled&&usable(raw)&&now>=time&&now-time<MaxGapMs&&
            raw.result==cached.result&&sameFrame(raw,cached);
    }
    vr::DriverPose_t snapshot(uint64_t now) const {
        auto out=cached;
        // A query must keep the cached sample's original timestamp, not claim
        // that the cached pose was measured at the time of this later query.
        out.poseTimeOffset-=double(now-time)/1000;
        return out;
    }
    vr::DriverPose_t update(const vr::DriverPose_t& raw,uint64_t now) {
        if(!config.enabled) { reset(); return raw; }
        if(!usable(raw)) {
            reset(); auto out=raw;
            if(out.poseIsValid) { out.poseIsValid=false; zeroPrediction(out); }
            return out;
        }
        if(!ready||now<time||now-time>=MaxGapMs||raw.result!=cached.result||!sameFrame(raw,cached)) return seed(raw,now);
        if(now==time) return snapshot(now); // No repeated filtering within one tick.
        double dt=double(now-time)/1000;
        auto rawPosition=read(raw.vecPosition); auto rawQ=unit(raw.qRotation);
        double da=alpha(config.derivativeCutoff,dt);
        derivative=mix(derivative,difference(rawPosition,previousRaw,dt),da);
        angularDerivative=mix(angularDerivative,angularDelta(rawQ,previousRawQ,dt),da);
        double pc=std::min(config.maxCutoff,config.positionMinCutoff+config.positionBeta*length(derivative));
        double rc=std::min(config.maxCutoff,config.rotationMinCutoff+config.rotationBeta*length(angularDerivative));
        auto nextPosition=mix(position,rawPosition,alpha(pc,dt));
        auto nextQ=blend(orientation,rawQ,alpha(rc,dt));
        // Reconstruct prediction from the filtered motion. Do not reintroduce
        // the original noisy velocity/acceleration after smoothing the pose.
        double va=alpha(config.velocityCutoff,dt);
        velocity=mix(velocity,difference(nextPosition,position,dt),va);
        angularVelocity=mix(angularVelocity,angularDelta(nextQ,orientation,dt),va);
        cached=raw; cached.qRotation=nextQ;
        for(int i=0;i<3;++i) {
            cached.vecPosition[i]=nextPosition[i]; cached.vecVelocity[i]=velocity[i];
            cached.vecAngularVelocity[i]=angularVelocity[i];
            cached.vecAcceleration[i]=cached.vecAngularAcceleration[i]=0;
        }
        previousRaw=rawPosition; previousRawQ=rawQ; position=nextPosition; orientation=nextQ; time=now;
        return cached;
    }
};
}
