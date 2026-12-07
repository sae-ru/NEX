#include "nex_sdk_icu.h"
#include "nex_host.h"

extern "C" {
static nexrt::Handle *callSdkIcu(int64_t opcode,nexrt::Handle *a,nexrt::Handle *b,nexrt::Handle *c,int64_t number,nexrt::SourceLocation location){
  return nexrt::hostValue(location,[&]{
    auto text=[](nexrt::Handle *value)->std::string{return value?nexrt::readHandle(value).object->text:std::string{};};
    return nexrt::sdk_icu::call(static_cast<nexrt::sdk_icu::Operation>(opcode),text(a),text(b),text(c),number);
  });
}
nexrt::Handle *nex_sdk_icu(int64_t opcode,nexrt::Handle *a,nexrt::Handle *b,nexrt::Handle *c,int64_t number,int64_t line){
  return callSdkIcu(opcode,a,b,c,number,line);
}
nexrt::Handle *nex_sdk_icu_at(int64_t opcode,nexrt::Handle *a,nexrt::Handle *b,nexrt::Handle *c,int64_t number,int64_t line,const nexrt::NativeSite *site){
  return callSdkIcu(opcode,a,b,c,number,{line,site});
}
}
