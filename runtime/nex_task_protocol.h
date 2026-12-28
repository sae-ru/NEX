#pragma once
#include <cstddef>
#include <cstdint>
namespace nexrt {
// Compiler-private request numbers, shared with verified MLIR generation.
enum class TaskRequestKind:int64_t {
  Yield,WithTasks,Spawn,Wait,ChannelNew,Send,Receive,Close,Cancel,CurrentScope,
  FileReadText,FileReadBytes,Foreign,FileWriteText,FileWriteBytes,
  FileOpenRead,FileOpenWrite,FileOpenAppend,FileRead,FileWrite,FileSeek,FileSize,FileFlush,FileClose,FileIsOpen,SqliteQuery,PostgresQuery,SqliteExecute,PostgresExecute,SqliteMigrate,PostgresMigrate,
  SqlBegin,SqlTxQuery,SqlTxExecute,SqlCommit,SqlRollback,SqlOpenCursor,SqlReadCursor,SqlCloseCursor,
  SqlListen,SqlNextNotification,SqlCloseListener,SqlNotify,
  FileScan,FileMkdir,FileRename,FileRemove,FileRmdir,FileTemp,FilePublish
};
inline bool sqlTaskRequest(TaskRequestKind request) {
  return request>=TaskRequestKind::SqliteQuery&&request<=TaskRequestKind::SqlNotify;
}
inline std::size_t sqlTaskOperandCount(TaskRequestKind request) {
  constexpr std::size_t counts[]={3,3,3,3,3,3,2,4,4,2,2,4,3,2,2,2,2,4};
  static_assert(sizeof(counts)/sizeof(counts[0])==int64_t(TaskRequestKind::SqlNotify)-int64_t(TaskRequestKind::SqliteQuery)+1);
  return sqlTaskRequest(request)?counts[int64_t(request)-int64_t(TaskRequestKind::SqliteQuery)]:0;
}
inline bool sqlSessionRequest(TaskRequestKind request) {return request>=TaskRequestKind::SqlBegin&&sqlTaskRequest(request);}
inline constexpr int64_t taskCodeABI=INT64_C(0x4e45585400000003);
inline constexpr int64_t taskCodeWriteABI=INT64_C(0x4e45585400000004);
inline constexpr int64_t taskCodeStreamABI=INT64_C(0x4e45585400000005);
// Public025 source errors retain the descriptor layout with an explicit ABI.
inline constexpr int64_t taskCodeSourceExceptionABI=INT64_C(0x4e45585400000006);
// Public027 retains owned typed packets under a distinct task cohort.
inline constexpr int64_t taskCodeTypedSourceExceptionABI=INT64_C(0x4e45585400000007);
// Public030 owner-thread references have a new cohort; ABI7 stays immutable.
inline constexpr int64_t taskCodeManagedReferencesABI=INT64_C(0x4e45585400000008);
inline bool publicSourceExceptionTaskABI(int64_t abi)noexcept{return abi==taskCodeSourceExceptionABI||abi==taskCodeTypedSourceExceptionABI||abi==taskCodeManagedReferencesABI;}
// Nonpublic025 experiment, deliberately distinct from published ABI3/4/5.
inline constexpr int64_t taskCodeExceptionPrototypeABI=INT64_C(0x4e45585400002501);
inline constexpr int64_t taskCodeExceptionHostPrototypeABI=INT64_C(0x4e45585400002502);
// Unpublished027 owned-payload continuation cohort; never aliases public ABI6.
inline constexpr int64_t taskCodeTypedErrorDevelopmentABI=INT64_C(0x4e45585400002701);
// Transfer-capable027 code has its own cohort;2701 and public ABI6 keep their identity.
inline constexpr int64_t taskCodeTypedAuthorityDevelopmentABI=INT64_C(0x4e45585400002702);
// Unpublished030 owner-thread reference cohort; published ABI7 stays immutable.
inline constexpr int64_t taskCodeManagedReferencesDevelopmentABI=INT64_C(0x4e45585400003001);
inline bool managedReferenceTaskABI(int64_t abi)noexcept{return abi==taskCodeManagedReferencesABI||abi==taskCodeManagedReferencesDevelopmentABI;}
inline bool typedSourceTaskABI(int64_t abi)noexcept{return abi==taskCodeTypedSourceExceptionABI||abi==taskCodeTypedErrorDevelopmentABI||abi==taskCodeTypedAuthorityDevelopmentABI||managedReferenceTaskABI(abi);}
inline bool sourceExceptionTaskABI(int64_t abi)noexcept{return typedSourceTaskABI(abi)||abi==taskCodeSourceExceptionABI||abi==taskCodeExceptionPrototypeABI||abi==taskCodeExceptionHostPrototypeABI;}
inline constexpr int64_t taskCodeDeclaredThrow=4096;
inline constexpr int64_t taskCodeDeclaredState=8192;
inline constexpr int64_t taskCodeFileStream=1024,taskCodeImageFileStream=2048,taskCodeStreamRequirementsMask=4095;
// Actual checked declaration/image requirements, never filesystem authority.
inline constexpr int64_t taskCodeDeclaredTask=1,taskCodeServer=2,taskCodeDeclaredFs=4,
  taskCodeFileRead=8,taskCodeImageFileRead=16,taskCodeDeclaredFfi=32,
  taskCodeForeign=64,taskCodeImageForeign=128,taskCodeRequirementsMask=255;
inline constexpr int64_t taskCodeFileWrite=256,taskCodeImageFileWrite=512,
  taskCodeWriteRequirementsMask=1023;
inline bool fileStreamTaskABI(int64_t abi)noexcept{return typedSourceTaskABI(abi)||abi==taskCodeStreamABI||abi==taskCodeSourceExceptionABI||abi==taskCodeExceptionHostPrototypeABI;}
inline bool validTaskCodeRequirements(int64_t abi,int64_t requirements)noexcept{
  return managedReferenceTaskABI(abi)?(requirements&~(taskCodeStreamRequirementsMask|taskCodeDeclaredThrow|taskCodeDeclaredState))==0:
    (typedSourceTaskABI(abi)||abi==taskCodeSourceExceptionABI||abi==taskCodeExceptionHostPrototypeABI)?(requirements&~(taskCodeStreamRequirementsMask|taskCodeDeclaredThrow))==0:
    abi==taskCodeExceptionPrototypeABI?(requirements&~(taskCodeDeclaredTask|taskCodeServer|taskCodeDeclaredThrow))==0:
    abi==taskCodeABI?(requirements&~taskCodeRequirementsMask)==0:
    abi==taskCodeWriteABI?(requirements&~taskCodeWriteRequirementsMask)==0:
    abi==taskCodeStreamABI&&(requirements&~taskCodeStreamRequirementsMask)==0;
}
// Published ABI3 provider/capture records retain their task/fs-only prefix.
// Private standalone source FFI requirements do not widen that image contract.
inline constexpr int64_t taskProviderRequirementsMask=31;
// Explicit023 provider records exclude standalone source FFI requirements.
inline constexpr int64_t taskWriteProviderRequirementsMask=taskProviderRequirementsMask|taskCodeFileWrite|taskCodeImageFileWrite;
// ABI5 source-provider files remain distinct from C FFI/external authority.
inline constexpr int64_t taskStreamProviderRequirementsMask=taskWriteProviderRequirementsMask|taskCodeFileStream|taskCodeImageFileStream;
// Public025 source providers add only the declared source-error requirement.
// Foreign adapter authority remains outside the source-provider contract.
inline constexpr int64_t taskSourceExceptionProviderRequirementsMask=taskStreamProviderRequirementsMask|taskCodeDeclaredThrow;
inline constexpr int64_t taskManagedReferenceProviderRequirementsMask=taskSourceExceptionProviderRequirementsMask|taskCodeDeclaredState;
}
