#include "desktop_bitrate.h"
#include <iostream>
#include <random>
#include <functional>
int checks=0;
void check(bool ok,const char* what){++checks;if(!ok)throw std::runtime_error(what);}
const std::string sample=R"({"request_id":"test","result":{"result_code":0,"description":"Success"},"streaming_params":[{"display_id":"monitor","resolution":{"width":3440,"height":1440,"scale":1},"frame_rate":90,"bitrate_kbps":36693,"reason":{"result_code":0,"description":"Success"},"capture_resolution":{"width":3440,"height":1440},"future":{"bitrate_kbps":123}}]})";
std::string replace(std::string s,const std::string& a,const std::string& b){auto p=s.find(a);if(p==std::string::npos)throw std::runtime_error("bad fixture");s.replace(p,a.size(),b);return s;}
int main(){try{
    using namespace desktop;Settings enabled{true,60000,true};
    auto r=rewrite(Event,sample,enabled);
    check(r.changed&&r.displays==1&&r.before==std::vector<long long>{36693},"successful monitor");
    check(r.json==replace(sample,":36693",":60000"),"byte-for-byte preservation outside target");
    check(!rewrite("StartVRStreamingResponse",sample,enabled).changed,"VR untouched");
    check(!rewrite("SetStreamingSessionParamRequest",sample,enabled).changed,"other messages untouched");
    check(!rewrite(Event,sample,Settings{}).changed,"default pass-through");
    check(!rewrite(Event,sample,Settings{true,60000,false}).changed,"invalid config pass-through");
    check(!rewrite(Event,sample,Settings{true,300001,true}).changed,"defensive target bounds");
    check(!rewrite(Event,replace(sample,"\"result_code\":0","\"result_code\":1"),enabled).changed,"error replies untouched");
    check(!rewrite(Event,replace(sample,"\"description\":\"Success\"","\"description\":\"Failure\""),enabled).changed,"unexpected failure description");
    check(!rewrite(Event,replace(sample,"\"result_code\":0","\"error_code\":1"),enabled).changed,"unknown result shape");
    check(rewrite(Event,replace(sample,"\"result_code\":0,",""),enabled).changed,"protobuf omitted zero");
    check(rewrite(Event,replace(sample,"\"result\":{\"result_code\":0,\"description\":\"Success\"}","\"result\":{}"),enabled).changed,"empty success result");
    check(rewrite(Event,replace(sample,"bitrate_kbps","bitrate_\\u006bbps"),enabled).changed,"escaped key handled");
    const std::string multi=R"({"result":{},"streaming_params":[{"display_id":"a","bitrate_kbps":20000},{"display_id":"b","bitrate_kbps":30000},{"display_id":"bad","bitrate_kbps":40000,"reason":{"result_code":1}}]})";
    r=rewrite(Event,multi,enabled);
    check(r.changed&&r.displays==2&&r.before==std::vector<long long>({20000,30000}),"multiple displays");
    check(r.json==replace(replace(multi,":20000",":60000"),":30000",":60000"),"failed display unmodified");
    for(const auto& value:{"0","-1","1.2","1e4","\"36693\"","null","true","9999999999999999999999"})
        check(!rewrite(Event,replace(sample,"36693",value),enabled).changed,"invalid original bitrate");
    for(const auto& broken:{"", "null", "[]", "{}", "{]", "{\"x\":01}", "{\"x\":1,}", "{\"x\":NaN}", "{\"x\":\"\\ud800\"}", "{\"x\":\"\\udc00\"}", "{\"x\":\"\\q\"}"})
        check(!rewrite(Event,broken,enabled).changed,"malformed json pass-through");
    check(!rewrite(Event,sample+"x",enabled).changed,"trailing data rejected");
    check(!rewrite(Event,replace(sample,"\"result_code\":0","\"result_code\":0,\"result_code\":1"),enabled).changed,"duplicate key rejected");
    check(!rewrite(Event,replace(sample,"\"result_code\":0","\"result_code\":0,\"result_c\\u006fde\":1"),enabled).changed,"escaped duplicate rejected");
    check(!rewrite(Event,std::string(MaxJson+1,' '),enabled).changed,"size limit");
    check(!rewrite(Event,std::string(66,'[')+"0"+std::string(66,']'),enabled).changed,"depth limit");
    for(size_t i=0;i<sample.size();++i)check(!rewrite(Event,sample.substr(0,i),enabled).changed,"every truncation fails open");
    auto cfg=settings("");check(cfg.valid&&!cfg.enabled,"missing config");
    cfg=settings("[Controls]\nEnabled=1\n[DesktopStream]\nEnabled=1\nTargetMbps=60.5\n");check(cfg.valid&&cfg.enabled&&cfg.kbps==60500,"separate config section and decimal");
    cfg=settings("\xEF\xBB\xBF[DesktopStream]\r\nEnabled=0\r\nTargetMbps=60\r\n");check(cfg.valid&&!cfg.enabled,"BOM and disabled");
    cfg=settings("[DesktopStream]\nEnabled=1\nTargetMbps=300\n");check(cfg.valid&&cfg.enabled&&cfg.kbps==300000,"300 Mbps upper bound accepted");
    check(rewrite(Event,sample,cfg).json==replace(sample,":36693",":300000"),"300 Mbps converted to protocol kbps");
    for(const auto& bad:{"0","4.9","300.1","nan","inf","NaN","60xxx","1e99999",""}){
        cfg=settings(std::string("[DesktopStream]\nEnabled=1\nTargetMbps=")+bad);
        check(!cfg.valid&&!cfg.enabled,"bad target pass-through");
    }
    check(!settings("[DesktopStream]\nEnabled=1").enabled,"no target pass-through");
    check(!settings("[DesktopStream]\nEnabled=1\nEnabled=0\nTargetMbps=60").valid,"ambiguous settings");
    // Randomized target lengths and unrelated payload bytes expose replacement-offset errors.
    std::mt19937 rng(12345);
    for(int i=0;i<1000;++i){
        int kbps=5000+static_cast<int>(rng()%295001);auto input=replace(sample,"test","r\\\"\\\\\\u4e2d-"+std::to_string(rng()));
        auto test=rewrite(Event,input,Settings{true,kbps,true});
        check(test.changed&&test.json==replace(input,":36693",":"+std::to_string(kbps)),"random lossless replacement");
        check(rewrite(Event,test.json,Settings{true,kbps,true}).json==test.json,"idempotent rewrite");
    }
    std::cout<<"PASS: "<<checks<<" protocol/config checks\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<" after "<<checks<<" checks\n";return 1;}}
