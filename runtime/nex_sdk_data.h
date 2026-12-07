#pragma once
#include "nex_value.h"
namespace nexrt {
enum class SdkDataOperation : int64_t { Pack, Unpack, Gzip, Gunzip, Xml, Toml };
Value sdkData(SdkDataOperation operation,const Value &data,const std::string &selector,int64_t limit);
}
