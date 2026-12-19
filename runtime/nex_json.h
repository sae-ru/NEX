#pragma once
#include "nex_value.h"
namespace nexrt {
Value externalJSON(int64_t op,const Value &input,const std::string &pointer,const Value &arg,const std::string &schema);
void validateJSONText(const std::string &text);
std::string encodeJSON(const Value &value);
Value decodeJSON(const std::string &text,const std::string &schema);
}
