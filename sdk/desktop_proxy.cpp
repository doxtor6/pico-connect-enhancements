#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <cstring>
#include <cstdint>
#include <sstream>
#include <mutex>
#include <atomic>
#include <functional>
#include "desktop_bitrate.h"

// This boundary uses the verified Windows x64 ABI, not compiler-specific STL
// types. The original DLL constructs and owns both shared_ptr and Result objects.
using CreateFn=void* (*)(void* returnStorage,void* callback);
using SendFn=void* (*)(void* self,void* result,const char* type,size_t typeLen,const char* json,size_t jsonLen);
static HMODULE selfModule=nullptr,baseModule=nullptr;
static CreateFn createOriginal=nullptr;
static SendFn sendOriginal=nullptr;
static INIT_ONCE loadOnce=INIT_ONCE_STATIC_INIT,hookOnce=INIT_ONCE_STATIC_INIT;
static std::wstring configPath,statusPath;
static std::mutex statusMutex;
static std::atomic<const char*> hookState{"loading"};
static bool verifiedOriginal=false;
static const char* CreateExport="?Create@PICOConnectExternalInterface@ps_pico_connect@@SA?AV?$shared_ptr@VPICOConnectExternalInterface@ps_pico_connect@@@std@@PEAVPICOConnectExternalCallback@2@@Z";
// The verified build (20.6.7). Other builds are hooked when their layout checks pass; see isSendJsonEventTable.
static const char* ExpectedHash="3b3f0192dfed6cf7b9a585fb093e1dad399dbe732c74f684f1013fd550a7cb60";

static std::string readFile(const std::wstring& path,size_t max=65536){
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return {};
    LARGE_INTEGER size{};if(!GetFileSizeEx(f,&size)||size.QuadPart<0||size.QuadPart>static_cast<LONGLONG>(max)){CloseHandle(f);return {};}
    std::string data(static_cast<size_t>(size.QuadPart),'\0');DWORD read=0;
    bool ok=ReadFile(f,data.data(),static_cast<DWORD>(data.size()),&read,nullptr)!=0;CloseHandle(f);
    return ok&&read==data.size()?data:std::string();
}
static bool matchesHash(const std::wstring& path){
    std::string data=readFile(path,16*1024*1024);if(data.empty())return false;
    BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;unsigned char digest[32]{};
    bool ok=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
    if(ok)ok=BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0)>=0;
    if(ok)ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(data.data()),static_cast<ULONG>(data.size()),0)>=0;
    if(ok)ok=BCryptFinishHash(hash,digest,sizeof(digest),0)>=0;
    if(hash)BCryptDestroyHash(hash);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
    const char* chars="0123456789abcdef";std::string hex;
    for(auto v:digest){hex+=chars[v>>4];hex+=chars[v&15];}
    return ok&&hex==ExpectedHash;
}
static std::string now(){
    SYSTEMTIME t{};GetLocalTime(&t);char b[64];
    std::snprintf(b,sizeof(b),"%04u-%02u-%02u %02u:%02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);return b;
}
static void writeStatus(const desktop::Settings* cfg=nullptr,const desktop::Rewrite* result=nullptr,int sdkCode=0,const std::string& schema="") noexcept {
    try{
        std::lock_guard<std::mutex> lock(statusMutex);
        if(statusPath.empty())return;
        std::ostringstream out;out<<"[Desktop]\r\nVersion=3\r\nMaxTargetKbps=300000\r\nProcessId="<<GetCurrentProcessId()<<"\r\nHook="<<hookState.load()<<"\r\nVerifiedBuild="<<verifiedOriginal<<"\r\n";
        if(cfg&&result){
            out<<"LastStart="<<now()<<"\r\nEnabled="<<cfg->enabled<<"\r\nTargetKbps="<<cfg->kbps
               <<"\r\nReason="<<result->reason<<"\r\nChanged="<<result->changed<<"\r\nDisplayCount="<<result->displays<<"\r\nSdkCode="<<sdkCode<<"\r\nOriginalKbps=";
            for(size_t i=0;i<result->before.size();++i){if(i)out<<',';out<<result->before[i];}out<<"\r\nSchema="<<schema<<"\r\n";
        }
        auto content=out.str();auto temp=statusPath+L".tmp";
        HANDLE f=CreateFileW(temp.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE)return;DWORD written=0;bool ok=WriteFile(f,content.data(),static_cast<DWORD>(content.size()),&written,nullptr)!=0;CloseHandle(f);
        if(ok&&written==content.size())MoveFileExW(temp.c_str(),statusPath.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        else DeleteFileW(temp.c_str());
    }catch(...){}
}
static void* sendHook(void* self,void* result,const char* type,size_t typeLen,const char* json,size_t jsonLen){
    desktop::Settings cfg;desktop::Rewrite rewrite;bool desktopEvent=false;std::string schema;
    try{
        const size_t expected=std::strlen(desktop::Event);
        desktopEvent=type&&typeLen>=expected&&std::memcmp(type,desktop::Event,expected)==0&&type[expected]=='\0';
        if(desktopEvent){
            cfg=desktop::settings(readFile(configPath));
            if(json&&jsonLen<=desktop::MaxJson){
                std::string input(json,strnlen(json,jsonLen));
                try {
                    desktop::Json parsed(input);
                    std::function<void(const desktop::Node&,const std::string&,int)> shape;
                    shape=[&](const desktop::Node& n,const std::string& path,int depth){
                        if(depth>3||schema.size()>3000)return;
                        for(const auto& item:n.members){
                            const auto& child=parsed.nodes[item.second];std::string key=path+item.first;
                            schema+=key+":"+child.kind+";";
                            if(item.first=="result_code"||item.first=="description")schema+=child.text.substr(0,50)+";";
                            if(child.kind=='{')shape(child,key+".",depth+1);
                            else if(child.kind=='['&&!child.children.empty())shape(parsed.nodes[child.children[0]],key+"[].",depth+1);
                        }
                    };shape(parsed.nodes[0],"",0);
                    for(char& c:schema)if(c<' ')c=' ';
                }catch(...){schema="parse-failed";}
                rewrite=desktop::rewrite(desktop::Event,input,cfg);
                if(!cfg.enabled&&cfg.valid){
                    auto inspect=desktop::rewrite(desktop::Event,input,desktop::Settings{true,60000,true});
                    rewrite.before=inspect.before;rewrite.displays=inspect.displays;schema="inspect="+inspect.reason+";"+schema;
                }
            }else rewrite.reason="invalid-json";
        }
    }catch(...){rewrite.changed=false;rewrite.reason="override-error";}
    // Exactly one send. Original result storage and return value stay untouched.
    // Only StartDisplayStreamingResponse is ever rewritten; every other event passes through.
    const std::string* replacement=rewrite.changed?&rewrite.json:nullptr;
    void* ret=sendOriginal(self,result,type,typeLen,replacement?replacement->c_str():json,replacement?replacement->size():jsonLen);
    if(desktopEvent){int code=0;if(result)std::memcpy(&code,result,sizeof(code));writeStatus(&cfg,&rewrite,code,schema);}
    return ret;
}
// True when [address, address+size) lies inside the loaded original SDK image and is committed.
static bool inImage(const void* address,size_t size) noexcept {
    auto base=reinterpret_cast<const unsigned char*>(baseModule);auto p=static_cast<const unsigned char*>(address);
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    const size_t imageSize=nt->OptionalHeader.SizeOfImage;
    if(p<base||size>imageSize||static_cast<size_t>(p-base)>imageSize-size)return false;
    for(const unsigned char* at=p;at<p+size;){
        MEMORY_BASIC_INFORMATION info{};
        if(!VirtualQuery(at,&info,sizeof(info))||info.State!=MEM_COMMIT||(info.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return false;
        at=static_cast<const unsigned char*>(info.BaseAddress)+info.RegionSize;
    }
    return true;
}
// Incremental-link thunks are a single `jmp rel32`.
static const unsigned char* followThunk(const unsigned char* code) noexcept {
    if(!inImage(code,5)||code[0]!=0xE9)return code;
    std::int32_t offset=0;std::memcpy(&offset,code+1,sizeof(offset));return code+5+offset;
}
// The hook target is found by what it is, not by a per-version address:
// the object's vtable must belong to the original SDK and carry the RTTI name of
// PICOConnectExternal, and slot 2 must be SendJsonEvent, recognised by the
// function-name string its logging references. tools/locate_offsets.py prints the
// same facts for a given build (20.6.7: vtable 0x325150, slot 2 thunk 0x2E41 -> 0x34540).
static bool isSendJsonEventTable(void** table) noexcept {
    if(!inImage(table-1,4*sizeof(void*)))return false;
    auto base=reinterpret_cast<const unsigned char*>(baseModule);
    // MSVC x64 RTTI: vtable[-1] -> complete object locator; +12 is the type descriptor RVA; its name starts at +16.
    auto locator=static_cast<const unsigned char*>(table[-1]);
    if(!inImage(locator,24))return false;
    std::uint32_t descriptor=0;std::memcpy(&descriptor,locator+12,sizeof(descriptor));
    const unsigned char* name=base+descriptor+16;const char expectedName[]="PICOConnectExternal";
    bool named=false;
    for(size_t i=0;i<96&&!named&&inImage(name+i,sizeof(expectedName)-1);++i){if(!name[i])break;named=std::memcmp(name+i,expectedName,sizeof(expectedName)-1)==0;}
    if(!named)return false;
    auto method=static_cast<const unsigned char*>(table[2]);
    if(!inImage(method,16))return false;
    const unsigned char* body=followThunk(method);const char text[]="SendJsonEvent";
    for(size_t i=0;i+4<=0x200;++i){
        if(!inImage(body+i,4))return false;
        // An operand ending at i+4 addresses [rip+disp32] relative to the next instruction.
        std::int32_t displacement=0;std::memcpy(&displacement,body+i,sizeof(displacement));
        const unsigned char* target=body+i+4+displacement;
        if(!inImage(target,48))continue;
        for(size_t k=0;k+sizeof(text)-1<=48;++k)if(std::memcmp(target+k,text,sizeof(text)-1)==0)return true;
    }
    return false;
}
static BOOL CALLBACK attachHook(PINIT_ONCE,void* object,void**){
    try{
        auto table=*reinterpret_cast<void***>(object);
        if(!isSendJsonEventTable(table)){hookState="layout-mismatch";writeStatus();return TRUE;}
        void* method=table[2];
        DWORD old=0;if(!VirtualProtect(table+2,sizeof(void*),PAGE_READWRITE,&old)){hookState="protect-failed";writeStatus();return TRUE;}
        sendOriginal=reinterpret_cast<SendFn>(method);
        InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(table+2),reinterpret_cast<void*>(&sendHook));
        DWORD ignored=0;VirtualProtect(table+2,sizeof(void*),old,&ignored);
        // Hook code must outlive every SDK interface in the host process.
        HMODULE pinned=nullptr;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&sendHook),&pinned);
        hookState="ready";writeStatus();
    }catch(...){hookState="hook-error";writeStatus();}
    return TRUE;
}
static BOOL CALLBACK loadOriginal(PINIT_ONCE,void*,void**){
    try{
        wchar_t path[32768]{};DWORD len=GetModuleFileNameW(selfModule,path,32768);if(!len||len>=32768)return TRUE;
        std::wstring directory(path,len);directory.resize(directory.find_last_of(L"\\/")+1);
        configPath=directory+L"openvr_driver\\bin\\win64\\codex-controls.ini";
        wchar_t local[MAX_PATH]{};
        if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,local))){
            std::wstring folder=std::wstring(local)+L"\\PicoHandControl";CreateDirectoryW(folder.c_str(),nullptr);
            statusPath=folder+L"\\desktop-status-"+std::to_wstring(GetCurrentProcessId())+L".ini";
        }
        auto base=directory+L"ps_pico_connect_external_sdk.codex-base.dll";
        verifiedOriginal=matchesHash(base);
        baseModule=LoadLibraryExW(base.c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
        if(baseModule){FARPROC address=GetProcAddress(baseModule,CreateExport);static_assert(sizeof(address)==sizeof(createOriginal));std::memcpy(&createOriginal,&address,sizeof(address));}
        hookState=!createOriginal?"load-failed":verifiedOriginal?"verified":"unverified-version";writeStatus();
    }catch(...){hookState="load-error";writeStatus();}
    return TRUE;
}
extern "C" void* ProxyCreate(void* storage,void* callback){
    InitOnceExecuteOnce(&loadOnce,loadOriginal,nullptr,nullptr);
    if(!createOriginal){if(storage)std::memset(storage,0,2*sizeof(void*));return storage;}
    void* result=createOriginal(storage,callback);
    void* object=storage?*reinterpret_cast<void**>(storage):nullptr;
    if(object)InitOnceExecuteOnce(&hookOnce,attachHook,object,nullptr);
    return result;
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH){selfModule=module;DisableThreadLibraryCalls(module);}return TRUE;
}
