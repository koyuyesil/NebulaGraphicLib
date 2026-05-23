#include "AppConfig.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>

namespace Nebula::Core {
namespace {
std::string ReadTextFile(const std::filesystem::path& file){ std::ifstream s(file); if(!s){ return {}; } std::ostringstream b; b<<s.rdbuf(); return b.str(); }
std::string ExtractJsonValue(const std::string& json,const std::string& key){ const std::string t="\""+key+"\""; size_t kp=json.find(t); if(kp==std::string::npos)return{}; size_t cp=json.find(':',kp+t.size()); if(cp==std::string::npos)return{}; size_t st=cp+1; while(st<json.size()&&std::isspace((unsigned char)json[st]))++st; if(st>=json.size())return{}; if(json[st]=='\"'){ size_t e=json.find('\"',st+1); if(e==std::string::npos)return{}; return json.substr(st+1,e-st-1);} size_t e=st; while(e<json.size()&&json[e]!=','&&json[e]!='}'&&!std::isspace((unsigned char)json[e]))++e; return json.substr(st,e-st);} 
bool TryParseUInt(const std::string& value,uint32_t minValue,uint32_t& outValue){ try{ int p=std::stoi(value); outValue=static_cast<uint32_t>(std::max<int>((int)minValue,p)); return true;}catch(...){return false;}}
}

std::string ToLower(std::string text){ std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));}); return text; }
#if defined(_WIN32)
const char* GetOsDefaultBackend(){ return "d3d11"; }
#else
const char* GetOsDefaultBackend(){ return "opengl"; }
#endif

bool IsBackendSupportedOnPlatform(const std::string& backend){
#if defined(_WIN32)
return backend=="d3d11"||backend=="opengl";
#else
return backend=="opengl";
#endif
}
std::string GetBackendDisplayName(const std::string& backend){ if(backend=="d3d11")return"Direct3D 11"; if(backend=="opengl")return"OpenGL"; return"Unknown"; }
std::string GetBackendRuntimeInfo(const std::string& backend){
    if(backend=="d3d11"){
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        return "D3D 11.0";
#else
        return "D3D11 unavailable in this build";
#endif
    }
    if(backend=="opengl"){
#if defined(NEBULA_ENABLE_OPENGL)
        return "OpenGL 3.3 Core";
#else
        return "OpenGL unavailable in this build (NEBULA_ENABLE_OPENGL missing)";
#endif
    }
    return "Unknown backend";
}

void SaveSettings(const std::filesystem::path& file,const AppSettings& s){ std::ofstream stream(file); stream<<"{\n  \"resolution\": {\n    \"width\": "<<s.width<<",\n    \"height\": "<<s.height<<"\n  },\n  \"antialiasing\": "<<(s.antialiasing?"true":"false")<<",\n  \"backend\": \""<<s.backend<<"\",\n  \"title\": \""<<s.title<<"\"\n}\n"; }
AppSettings LoadSettings(const std::filesystem::path& file){ AppSettings settings; bool rewrite=false; const std::string json=ReadTextFile(file); if(json.empty()){ settings.backend=GetOsDefaultBackend(); SaveSettings(file,settings); return settings;} auto width=ExtractJsonValue(json,"width"),height=ExtractJsonValue(json,"height"),aa=ToLower(ExtractJsonValue(json,"antialiasing")),backend=ToLower(ExtractJsonValue(json,"backend")),title=ExtractJsonValue(json,"title"); uint32_t pw=settings.width,ph=settings.height; if(!width.empty()&&TryParseUInt(width,320,pw))settings.width=pw; else if(!width.empty())rewrite=true; if(!height.empty()&&TryParseUInt(height,240,ph))settings.height=ph; else if(!height.empty())rewrite=true; if(aa=="true"||aa=="false")settings.antialiasing=aa=="true"; else if(!aa.empty())rewrite=true; if(!backend.empty())settings.backend=backend; if(!title.empty())settings.title=title; if(!IsBackendSupportedOnPlatform(settings.backend)){ settings.backend=GetOsDefaultBackend(); rewrite=true; } if(rewrite)SaveSettings(file,settings); return settings; }

} // namespace
