class RayTestProperties final : public IVRProperties {
public:
    std::map<std::pair<Container,int>,std::string> strings;
    bool reject=false;
    ETrackedPropertyError ReadPropertyBatch(Container c,PropertyRead_t* p,uint32_t n) override {
        for(uint32_t i=0;i<n;++i) {
            auto it=strings.find({c,p[i].prop});
            p[i].eError=TrackedProp_UnknownProperty;
            if(it==strings.end()) continue;
            p[i].unTag=k_unStringPropertyTag; p[i].unRequiredBufferSize=uint32_t(it->second.size()+1);
            if(p[i].unBufferSize<p[i].unRequiredBufferSize) { p[i].eError=TrackedProp_BufferTooSmall; continue; }
            std::memcpy(p[i].pvBuffer,it->second.c_str(),p[i].unRequiredBufferSize); p[i].eError=TrackedProp_Success;
        }
        return TrackedProp_Success;
    }
    ETrackedPropertyError WritePropertyBatch(Container c,PropertyWrite_t* p,uint32_t n) override {
        for(uint32_t i=0;i<n;++i) {
            p[i].eError=reject?TrackedProp_InvalidOperation:TrackedProp_Success;
            if(reject) continue;
            if(p[i].writeType==PropertyWrite_Erase) strings.erase({c,p[i].prop});
            else if(p[i].writeType==PropertyWrite_Set&&p[i].unTag==k_unStringPropertyTag)
                strings[{c,p[i].prop}]=static_cast<const char*>(p[i].pvBuffer);
        }
        return TrackedProp_Success;
    }
    const char* GetPropErrorNameFromEnum(ETrackedPropertyError) override { return "test"; }
    Container TrackedDeviceToPropertyContainer(TrackedDeviceIndex_t i) override { return i; }
};
static PropertyWrite_t rayString(ETrackedDeviceProperty property,const char* value) {
    PropertyWrite_t p{}; p.prop=property; p.writeType=PropertyWrite_Set; p.unTag=k_unStringPropertyTag;
    p.pvBuffer=const_cast<char*>(value); p.unBufferSize=uint32_t(std::strlen(value)+1); return p;
}
static void handRayTests() {
    RayTestProperties props; HandRayProperties proxy; FakeLog logger;
    proxy.real=&props; proxy.logger=&logger;
    const char* left="{pico}/rendermodels/pico_4s_leftcontroller";
    const char* right="{pico}/rendermodels/pico_4s_rightcontroller";
    props.strings[{1,Prop_SerialNumber_String}]="PICO_HAND_LEFT";
    props.strings[{2,Prop_SerialNumber_String}]="PICO_HAND_RIGHT";
    props.strings[{3,Prop_SerialNumber_String}]="PICO_CONTROLLER_RIGHT";
    auto p=rayString(Prop_RenderModelName_String,left);
    const auto originalBuffer=p.pvBuffer; const auto originalSize=p.unBufferSize;
    proxy.WritePropertyBatch(1,&p,1);
    check(props.strings[{1,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_leftcontroller","left hand uses original model tip");
    check(p.pvBuffer==originalBuffer&&p.unBufferSize==originalSize,"caller property storage preserved");
    p=rayString(Prop_RenderModelName_String,right); proxy.WritePropertyBatch(2,&p,1);
    check(props.strings[{2,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller","right hand uses original model tip");
    proxy.WritePropertyBatch(3,&p,1);
    check(props.strings[{3,Prop_RenderModelName_String}]==right,"physical controller retains exact original model");
    proxy.WritePropertyBatch(4,&p,1);
    check(props.strings[{4,Prop_RenderModelName_String}]==right,"unknown device retains original model");
    p=rayString(Prop_SerialNumber_String,"PICO_HAND_RIGHT"); proxy.WritePropertyBatch(4,&p,1);
    check(props.strings[{4,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_rightcontroller","late hand serial preserves original model");
    PropertyWrite_t batch[]={rayString(Prop_RenderModelName_String,left),rayString(Prop_SerialNumber_String,"PICO_HAND_LEFT"),rayString(Prop_ManufacturerName_String,"Pico")};
    proxy.WritePropertyBatch(5,batch,3);
    check(props.strings[{5,Prop_RenderModelName_String}]=="{pico}/rendermodels/pico_4s_leftcontroller","same-batch original model preserved regardless of order");
    check(props.strings[{5,Prop_ManufacturerName_String}]=="Pico","unrelated property preserved");
    p=rayString(Prop_RenderModelName_String,"{pico}/rendermodels/future_model"); proxy.WritePropertyBatch(1,&p,1);
    check(props.strings[{1,Prop_RenderModelName_String}]=="{pico}/rendermodels/future_model","unsupported model passes through safely");
    props.reject=true; p=rayString(Prop_RenderModelName_String,left); auto logCount=logger.lines.size(); proxy.WritePropertyBatch(1,&p,1);
    check(p.eError==TrackedProp_InvalidOperation&&logger.lines.size()==logCount,"write failure propagated without success log");
    props.reject=false; p={}; p.prop=Prop_RenderModelName_String; p.writeType=PropertyWrite_Erase; proxy.WritePropertyBatch(1,&p,1);
    check(props.strings.count({1,Prop_RenderModelName_String})==0,"property erase retained");
    check(proxy.TrackedDeviceToPropertyContainer(8)==8,"container interface forwarded");
    p=rayString(Prop_RenderModelName_String,"{pico}/rendermodels/codex_hand_4s_right_down20"); proxy.WritePropertyBatch(2,&p,1);
    check(props.strings[{2,Prop_RenderModelName_String}]==right,"previous ray-only hand model redirects to original tip");
    check(proxy.canLock(2)&&!proxy.canLock(3),"standard ray locking is scoped to right hand serial");
}
