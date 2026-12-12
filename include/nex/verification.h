#pragma once
#include "nex/language.h"
namespace nex {
// Bounds for generated test data only, independent of runtime value limits.
inline constexpr int boundaryMaxString = 4096, boundaryMaxList = 256;
inline constexpr unsigned boundaryMaxDepth = 12, boundaryMaxNodes = 16384;
inline constexpr unsigned boundaryMaxCases = 160, boundaryMaxCaseBytes = 524288;
struct VerificationOptions {
  std::string symbol,directory;
  unsigned solverTimeoutMs=2000,resourceLimit=1000000,totalTimeoutSeconds=30;
};
// Returns a fully rechecked source projection and retained origin evidence.
// This is an ordinary, distinct source revision, never a hidden execution flag.
llvm::json::Value runtimeContractCandidate(const Program &,const llvm::json::Value &contract,
                                         const std::string &root);
// Build a checked source projection. Generation never executes the target.
llvm::json::Value boundaryTests(const Program &,const std::string &symbol,const std::string &root);
std::string verifierVersion();
std::string verificationIntentHash(const llvm::json::Value &contract);
llvm::json::Value contractTemplate(const Program &program,const std::string &symbol);
llvm::json::Value verifyContracts(const Program &program,const llvm::json::Value &contract,const llvm::json::Value &graph,const VerificationOptions &options);
}
