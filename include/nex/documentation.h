#pragma once
#include "nex/language.h"

namespace nex {
llvm::json::Value documentSdkApi(const std::string &symbol);
llvm::json::Value documentApi(const Program &program,bool sdk,const std::string &symbol,bool includePackages=false);
std::string documentationMarkdown(const llvm::json::Value &document);
}
