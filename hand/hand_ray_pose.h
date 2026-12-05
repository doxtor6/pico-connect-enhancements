#pragma once

// IVRDriverInput_004 appends these methods to _003 (OpenVR SDK 2.12.14).
// Keep PICO's existing _003 interface and add only the independent pose channel.
namespace vr { struct VREyeTrackingData_t; }
class DriverInput004 : public vr::IVRDriverInput {
public:
    virtual vr::EVRInputError CreatePoseComponent(vr::PropertyContainerHandle_t,const char*,vr::VRInputComponentHandle_t*)=0;
    virtual vr::EVRInputError UpdatePoseComponent(vr::VRInputComponentHandle_t,const vr::HmdMatrix34_t*,double)=0;
    virtual vr::EVRInputError CreateEyeTrackingComponent(vr::PropertyContainerHandle_t,const char*,vr::VRInputComponentHandle_t*)=0;
    virtual vr::EVRInputError UpdateEyeTrackingComponent(vr::VRInputComponentHandle_t,const vr::VREyeTrackingData_t*,double)=0;
};
// Hand ray pose helpers: original PICO tip, whole-hand tilt and pose matrices.
// (The 1.3.x pinch ray hold was removed in 1.4.0.)
namespace handray {
using Mat=vr::HmdMatrix34_t;
inline Mat identity() { Mat m{}; for(int i=0;i<3;++i) m.m[i][i]=1; return m; }
// Original PICO4S right tip: rotate_xyz [-29.282,-4,0], origin [0,-.025,.02].
// SteamVR's model convention is Ry * Rx here, verified against the v9 matrix.
// Whole-device rotation is applied to DriverPose_t separately, exactly once.
inline Mat staticTip() {
    constexpr double radians=3.14159265358979323846/180;
    double x=-29.282*radians,y=-4*radians,cx=std::cos(x),sx=std::sin(x),cy=std::cos(y),sy=std::sin(y);
    return {{{float(cy),float(sy*sx),float(sy*cx),0},
             {0,float(cx),float(-sx),-.025f},
             {float(-sy),float(cy*sx),float(cy*cx),.02f}}};
}
inline vr::HmdQuaternion_t product(vr::HmdQuaternion_t a,vr::HmdQuaternion_t b) {
    return {a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z,
            a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
            a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w};
}
inline vr::DriverPose_t rotateWholeHand(const vr::DriverPose_t& input,double downDegrees=5) {
    auto out=input;
    if(downDegrees==0) return out;
    if(!input.deviceIsConnected||!input.poseIsValid) return out;
    auto q=input.qDriverFromHeadRotation;
    double n=q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z;
    if(!std::isfinite(n)||n<.25||n>4) return out;
    double inv=1/std::sqrt(n); q={q.w*inv,q.x*inv,q.y*inv,q.z*inv};
    // Constant local -5 degree X rotation, after the driver's device offset.
    // Keep the IMU state, origin, velocities, prediction time and local bones.
    const double half=-downDegrees*3.14159265358979323846/360;
    out.qDriverFromHeadRotation=product(q,{std::cos(half),std::sin(half),0,0});
    return out;
}
inline Mat multiply(const Mat& a,const Mat& b) {
    Mat out{};
    for(int i=0;i<3;++i) {
        for(int j=0;j<3;++j) for(int k=0;k<3;++k) out.m[i][j]+=a.m[i][k]*b.m[k][j];
        out.m[i][3]=a.m[i][3]; for(int k=0;k<3;++k) out.m[i][3]+=a.m[i][k]*b.m[k][3];
    }
    return out;
}
inline Mat inverse(const Mat& a) {
    Mat out{};
    for(int i=0;i<3;++i) {
        for(int j=0;j<3;++j) out.m[i][j]=a.m[j][i];
        for(int j=0;j<3;++j) out.m[i][3]-=a.m[j][i]*a.m[j][3];
    }
    return out;
}
inline bool transform(vr::HmdQuaternion_t q,const double* p,Mat& m) {
    double n=q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z;
    if(!std::isfinite(n)||n<0.25||n>4) return false;
    for(int i=0;i<3;++i) if(!std::isfinite(p[i])) return false;
    double s=1/std::sqrt(n); q={q.w*s,q.x*s,q.y*s,q.z*s};
    m={{{float(1-2*(q.y*q.y+q.z*q.z)),float(2*(q.x*q.y-q.w*q.z)),float(2*(q.x*q.z+q.w*q.y)),float(p[0])},
         {float(2*(q.x*q.y+q.w*q.z)),float(1-2*(q.x*q.x+q.z*q.z)),float(2*(q.y*q.z-q.w*q.x)),float(p[1])},
         {float(2*(q.x*q.z-q.w*q.y)),float(2*(q.y*q.z+q.w*q.x)),float(1-2*(q.x*q.x+q.y*q.y)),float(p[2])}}};
    return true;
}
inline bool worldPose(const vr::DriverPose_t& p,Mat& out) {
    Mat world,body,head;
    if(!p.deviceIsConnected||!p.poseIsValid||
       !transform(p.qWorldFromDriverRotation,p.vecWorldFromDriverTranslation,world)||
       !transform(p.qRotation,p.vecPosition,body)||
       !transform(p.qDriverFromHeadRotation,p.vecDriverFromHeadTranslation,head)) return false;
    out=multiply(multiply(world,body),head); return true;
}
inline vr::HmdQuaternion_t quaternion(const Mat& m) {
    vr::HmdQuaternion_t q{};
    double trace=m.m[0][0]+m.m[1][1]+m.m[2][2];
    if(trace>0) { double s=2*std::sqrt(trace+1); q={s/4,(m.m[2][1]-m.m[1][2])/s,(m.m[0][2]-m.m[2][0])/s,(m.m[1][0]-m.m[0][1])/s}; }
    else {
        int i=0; if(m.m[1][1]>m.m[0][0]) i=1; if(m.m[2][2]>m.m[i][i]) i=2;
        int j=(i+1)%3,k=(i+2)%3; double s=2*std::sqrt(std::max(0.0,1.0+m.m[i][i]-m.m[j][j]-m.m[k][k]));
        double v[3]{}; v[i]=s/4; v[j]=(m.m[j][i]+m.m[i][j])/s; v[k]=(m.m[k][i]+m.m[i][k])/s;
        q={(m.m[k][j]-m.m[j][k])/s,v[0],v[1],v[2]};
    }
    if(q.w<0) q={-q.w,-q.x,-q.y,-q.z};
    return q;
}
}
