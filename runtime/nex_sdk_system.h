#pragma once
#include "nex_value.h"
namespace nexrt {
Value sdkRandom(int64_t length);
Value sdkProcess(const std::string &tool,const Value &arguments,int64_t timeout,int64_t outputLimit,bool allowed);
}
