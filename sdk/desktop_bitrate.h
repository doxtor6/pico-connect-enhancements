#pragma once
#include <string>
#include <vector>
#include <set>
#include <map>
#include <stdexcept>
#include <cstdlib>
#include <cerrno>
#include <cmath>
#include <limits>

namespace desktop {
constexpr const char* Event = "StartDisplayStreamingResponse";
constexpr size_t MaxJson = 1024 * 1024;
struct Settings { bool enabled=false; int kbps=60000; bool valid=true; };
inline std::string trim(const std::string& s) {
    auto a=s.find_first_not_of(" \t\r\n"),b=s.find_last_not_of(" \t\r\n");
    return a==std::string::npos?"":s.substr(a,b-a+1);
}
// Missing configuration is deliberately pass-through. Invalid settings also fail open.
inline Settings settings(const std::string& ini) {
    Settings out; std::map<std::string,std::string> values; std::string section;
    for(size_t a=0;a<ini.size();) {
        size_t b=ini.find('\n',a); if(b==std::string::npos)b=ini.size();
        auto line=trim(ini.substr(a,b-a)); a=b+1;
        if(line.compare(0,3,"\xEF\xBB\xBF")==0)line=line.substr(3);
        if(line.empty()||line[0]==';'||line[0]=='#')continue;
        if(line.front()=='['&&line.back()==']'){section=line.substr(1,line.size()-2);continue;}
        auto eq=line.find('=');
        if(section=="DesktopStream"&&eq!=std::string::npos) {
            auto key=trim(line.substr(0,eq));
            if(!values.emplace(key,trim(line.substr(eq+1))).second)out.valid=false;
        }
    }
    if(values.count("Enabled")) {
        auto v=values["Enabled"]; if(v!="0"&&v!="1")out.valid=false;
        out.enabled=v=="1";
    }
    if(values.count("TargetMbps")) {
        auto v=values["TargetMbps"]; char* end=nullptr; errno=0;
        double n=std::strtod(v.c_str(),&end);
        if(v.empty()||errno||end!=v.c_str()+v.size()||!std::isfinite(n)||n<5||n>300)out.valid=false;
        else out.kbps=static_cast<int>(std::round(n*1000));
    }
    if(out.enabled&&!values.count("TargetMbps"))out.valid=false;
    if(!out.valid)out.enabled=false;
    return out;
}

struct Node {
    char kind=0; size_t begin=0,end=0; std::string text;
    std::vector<size_t> children;
    std::map<std::string,size_t> members;
};
// Bounded, lossless JSON parser. Only selected numeric token ranges are replaced;
// identifiers, whitespace, unknown fields and all other payload bytes are preserved.
class Json {
    const std::string& s; size_t pos=0;
    void fail(){throw std::runtime_error("invalid-json");}
    void ws(){while(pos<s.size()&&(s[pos]==' '||s[pos]=='\r'||s[pos]=='\n'||s[pos]=='\t'))++pos;}
    bool take(char c){if(pos<s.size()&&s[pos]==c){++pos;return true;}return false;}
    unsigned hex4(){unsigned n=0;for(int i=0;i<4;++i){if(pos==s.size())fail();char c=s[pos++];n<<=4;if(c>='0'&&c<='9')n+=c-'0';else if(c>='a'&&c<='f')n+=c-'a'+10;else if(c>='A'&&c<='F')n+=c-'A'+10;else fail();}return n;}
    void utf8(std::string& out,unsigned n){
        if(n<0x80)out+=char(n);
        else if(n<0x800){out+=char(0xc0|(n>>6));out+=char(0x80|(n&63));}
        else if(n<0x10000){out+=char(0xe0|(n>>12));out+=char(0x80|((n>>6)&63));out+=char(0x80|(n&63));}
        else{out+=char(0xf0|(n>>18));out+=char(0x80|((n>>12)&63));out+=char(0x80|((n>>6)&63));out+=char(0x80|(n&63));}
    }
    std::string string(){
        if(!take('"'))fail(); std::string out;
        while(pos<s.size()) {
            unsigned char c=s[pos++]; if(c=='"')return out; if(c<32)fail();
            if(c!='\\'){out+=char(c);continue;}
            if(pos==s.size())fail();c=s[pos++];
            switch(c){
                case '"':case '\\':case '/':out+=char(c);break;
                case 'b':out+='\b';break;case 'f':out+='\f';break;case 'n':out+='\n';break;case 'r':out+='\r';break;case 't':out+='\t';break;
                case 'u':{unsigned n=hex4();if(n>=0xd800&&n<=0xdbff){if(!take('\\')||!take('u'))fail();unsigned low=hex4();if(low<0xdc00||low>0xdfff)fail();n=0x10000+((n-0xd800)<<10)+low-0xdc00;}else if(n>=0xdc00&&n<=0xdfff)fail();utf8(out,n);break;}
                default:fail();
            }
        }fail();return {};
    }
    void digits(){size_t a=pos;while(pos<s.size()&&s[pos]>='0'&&s[pos]<='9')++pos;if(pos==a)fail();}
    size_t value(int depth){
        if(depth>64||nodes.size()>=16384)fail();ws();if(pos==s.size())fail();
        size_t id=nodes.size();nodes.emplace_back();Node n;n.begin=pos;char c=s[pos];n.kind=c;
        if(c=='{'||c=='['){
            ++pos;ws();char close=c=='{'?'}':']';
            if(!take(close)){do{ws();std::string key;if(c=='{'){key=string();ws();if(!take(':'))fail();}
                size_t child=value(depth+1);n.children.push_back(child);
                if(c=='{'&&!n.members.emplace(key,child).second)fail();ws();if(take(close))break;if(!take(','))fail();
            }while(true);}
        }else if(c=='"'){n.text=string();}
        else if(c=='t'||c=='f'||c=='n'){
            std::string lit=c=='t'?"true":c=='f'?"false":"null";
            if(s.compare(pos,lit.size(),lit)!=0)fail();pos+=lit.size();
        }else{
            n.kind='0';take('-');if(!take('0'))digits();if(take('.'))digits();
            if(take('e')||take('E')){if(!take('+'))take('-');digits();}
            n.text=s.substr(n.begin,pos-n.begin);
        }
        n.end=pos;nodes[id]=std::move(n);return id;
    }
public:
    std::vector<Node> nodes;
    explicit Json(const std::string& in):s(in){if(s.size()>MaxJson)fail();value(0);ws();if(pos!=s.size())fail();}
    const Node* member(const Node& n,const std::string& key)const{auto it=n.members.find(key);return it==n.members.end()?nullptr:&nodes[it->second];}
};
inline bool integer(const Node& n,long long& v){
    if(n.kind!='0'||n.text.find_first_of(".eE")!=std::string::npos)return false;
    char* end=nullptr;errno=0;v=std::strtoll(n.text.c_str(),&end,10);
    return !errno&&end==n.text.c_str()+n.text.size();
}
inline bool success(const Json& j,const Node* n){
    if(!n||n->kind!='{')return false;
    // Protobuf JSON omits numeric zero by default. Only the known result shape
    // is accepted so future protocol additions cannot turn a failure into success.
    for(const auto& kv:n->members)if(kv.first!="result_code"&&kv.first!="description")return false;
    const Node* code=j.member(*n,"result_code");long long v=0;
    if(code&&(!integer(*code,v)||v!=0))return false;
    const Node* desc=j.member(*n,"description");
    if(desc&&(desc->kind!='"'||(!desc->text.empty()&&desc->text!="Success"&&desc->text!="success")))return false;
    return true;
}
struct Rewrite {
    bool changed=false;std::string json,reason;int displays=0;std::vector<long long> before;
};
inline Rewrite rewrite(const std::string& type,const std::string& input,const Settings& cfg){
    Rewrite r;
    if(type!=Event){r.reason="other-event";return r;}
    if(!cfg.valid){r.reason="invalid-settings";return r;}
    if(!cfg.enabled){r.reason="system-default";return r;}
    if(cfg.kbps<5000||cfg.kbps>300000){r.reason="invalid-settings";return r;}
    try{
        Json j(input);const auto& root=j.nodes[0];
        if(root.kind!='{'||!success(j,j.member(root,"result"))){r.reason="unsuccessful-response";return r;}
        const Node* streams=j.member(root,"streaming_params");
        if(!streams||streams->kind!='['||streams->children.empty()){r.reason="no-desktop-streams";return r;}
        std::vector<std::pair<size_t,size_t>> ranges;
        for(size_t id:streams->children){
            const auto& stream=j.nodes[id];if(stream.kind!='{'){r.reason="unexpected-stream";return r;}
            const Node* result=j.member(stream,"reason");if(result&&!success(j,result))continue;
            const Node* display=j.member(stream,"display_id"),*bitrate=j.member(stream,"bitrate_kbps");long long value=0;
            if(!display||display->kind!='"'||display->text.empty()||!bitrate||!integer(*bitrate,value)||value<=0||value>std::numeric_limits<int>::max()){
                r.reason="unexpected-stream";return r;
            }
            ranges.emplace_back(bitrate->begin,bitrate->end);r.before.push_back(value);
        }
        if(ranges.empty()){r.reason="no-successful-streams";return r;}
        r.json=input;for(auto it=ranges.rbegin();it!=ranges.rend();++it)r.json.replace(it->first,it->second-it->first,std::to_string(cfg.kbps));
        r.changed=true;r.displays=static_cast<int>(ranges.size());r.reason="custom-submitted";
    }catch(const std::exception&){r.changed=false;r.json.clear();r.reason="invalid-json";}
    return r;
}
}
