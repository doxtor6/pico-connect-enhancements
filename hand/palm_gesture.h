#pragma once
namespace gestures {
// PICO left-hand calibration: v21 used index x little and the user confirmed
// that it accepted palm-DOWN. Reverse the normal for this PICO raw-pose path;
// a generic Valve reference skeleton alone cannot validate PICO's convention.
inline bool leftPalmUpDot(const std::array<Vec,26>& model,const vr::DriverPose_t& rawPose,float& dotUp) {
    Vec n=cross(model[22]-model[1],model[7]-model[1]);
    float norm=length(n);
    if(!std::isfinite(norm)||norm<.00001f) return false;
    n=n*(1/norm);
    handray::Mat world;
    if(!handray::worldPose(rawPose,world)) return false;
    // Skeleton uses /pose/raw. Do not use the pitched, filtered or locked pose.
    dotUp=world.m[1][0]*n.x+world.m[1][1]*n.y+world.m[1][2]*n.z;
    if(!std::isfinite(dotUp)) return false;
    dotUp=std::clamp(dotUp,-1.0f,1.0f);return true;
}
struct PalmUpGate {
    bool up=false;
    void reset() {up=false;}
    bool update(float dotUp,bool valid,double maxAngle=55) {
        if(!valid||!std::isfinite(dotUp)) {reset();return false;}
        maxAngle=std::clamp(maxAngle,15.0,75.0);
        // Once admitted, a 10-degree buffer prevents boundary noise from
        // repeatedly interrupting the gesture. Sideways/down never qualify.
        double limit=std::cos((maxAngle+(up?10:0))*3.14159265358979323846/180);
        up=dotUp>=limit;return up;
    }
};
}
