#pragma once
#include <vector>

// Restore original model tips; the whole hand-device pose supplies the pitch.
class HandRayProperties final : public IVRProperties {
    static std::string stringValue(const PropertyWrite_t& p) {
        if(p.writeType!=PropertyWrite_Set||p.unTag!=k_unStringPropertyTag||!p.pvBuffer||!p.unBufferSize) return {};
        const auto text=static_cast<const char*>(p.pvBuffer);
        const auto end=static_cast<const char*>(std::memchr(text,0,p.unBufferSize));
        return end?std::string(text,end):std::string();
    }
    std::string readString(Container c,ETrackedDeviceProperty prop) {
        char text[1024]{}; PropertyRead_t r{};
        r.prop=prop; r.pvBuffer=text; r.unBufferSize=sizeof(text);
        if(real->ReadPropertyBatch(c,&r,1)!=TrackedProp_Success||r.eError!=TrackedProp_Success||r.unTag!=k_unStringPropertyTag) return {};
        text[sizeof(text)-1]=0; return text;
    }
    static bool hand(const std::string& serial) { return serial=="PICO_HAND_LEFT"||serial=="PICO_HAND_RIGHT"; }
    static const char* redirected(const std::string& name) {
        if(name=="{pico}/rendermodels/codex_hand_4s_left_down20") return "{pico}/rendermodels/pico_4s_leftcontroller";
        if(name=="{pico}/rendermodels/codex_hand_4s_right_down20") return "{pico}/rendermodels/pico_4s_rightcontroller";
        return nullptr;
    }
    void report(Container c,const char* model) {
        if(logger) { char text[400]; std::snprintf(text,sizeof(text),"[codex-hand-ray] hand container=%llu model=%s; original local tip restored",(unsigned long long)c,model); logger->Log(text); }
    }
public:
    IVRProperties* real=nullptr;
    IVRDriverLog* logger=nullptr;
    bool canLock(Container c) {
        return readString(c,Prop_SerialNumber_String)=="PICO_HAND_RIGHT"&&
            readString(c,Prop_RenderModelName_String)=="{pico}/rendermodels/pico_4s_rightcontroller";
    }
    ETrackedPropertyError ReadPropertyBatch(Container c,PropertyRead_t* p,uint32_t n) override { return real->ReadPropertyBatch(c,p,n); }
    ETrackedPropertyError WritePropertyBatch(Container c,PropertyWrite_t* p,uint32_t n) override {
        if(!p||!n) return real->WritePropertyBatch(c,p,n);
        bool modelWrite=false,serialWrite=false;
        std::string serial;
        for(uint32_t i=0;i<n;++i) {
            modelWrite|=p[i].prop==Prop_RenderModelName_String;
            if(p[i].prop==Prop_SerialNumber_String) { serialWrite=true; serial=stringValue(p[i]); }
        }
        if(!modelWrite&&!serialWrite) return real->WritePropertyBatch(c,p,n);
        if(!serialWrite) serial=readString(c,Prop_SerialNumber_String);
        if(!hand(serial)) return real->WritePropertyBatch(c,p,n);
        std::vector<PropertyWrite_t> batch(p,p+n);
        for(auto& entry:batch) {
            if(entry.prop!=Prop_RenderModelName_String) continue;
            if(const char* replacement=redirected(stringValue(entry))) {
                entry.pvBuffer=const_cast<char*>(replacement); entry.unBufferSize=uint32_t(std::strlen(replacement)+1);
            }
        }
        auto result=real->WritePropertyBatch(c,batch.data(),n);
        for(uint32_t i=0;i<n;++i) {
            p[i].eError=batch[i].eError;
            if(result==TrackedProp_Success&&batch[i].eError==TrackedProp_Success&&batch[i].pvBuffer!=p[i].pvBuffer)
                report(c,static_cast<const char*>(batch[i].pvBuffer));
        }
        // Also handle drivers that write their model before their hand serial.
        if(serialWrite&&!modelWrite&&result==TrackedProp_Success&&hand(readString(c,Prop_SerialNumber_String))) {
            if(const char* replacement=redirected(readString(c,Prop_RenderModelName_String))) {
                PropertyWrite_t entry{}; entry.prop=Prop_RenderModelName_String; entry.writeType=PropertyWrite_Set;
                entry.pvBuffer=const_cast<char*>(replacement); entry.unBufferSize=uint32_t(std::strlen(replacement)+1); entry.unTag=k_unStringPropertyTag;
                if(real->WritePropertyBatch(c,&entry,1)==TrackedProp_Success&&entry.eError==TrackedProp_Success) report(c,replacement);
            }
        }
        return result;
    }
    const char* GetPropErrorNameFromEnum(ETrackedPropertyError e) override { return real->GetPropErrorNameFromEnum(e); }
    Container TrackedDeviceToPropertyContainer(TrackedDeviceIndex_t i) override { return real->TrackedDeviceToPropertyContainer(i); }
};
static HandRayProperties handRayProperties;
