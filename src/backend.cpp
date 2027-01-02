#include "nex/sdk_intrinsics.h"
#include "native_collections.h"
#include "native_ranges.h"
#include "nex/private_task_modules.h"
#include "nex/task_frontend.h"
#include "nex/task_native.h"
#include "nex/task_lifetime.h"
#include "nex_task_protocol.h"
#include "nex_task_profile_site.h"
#include "nex_task_debug_site.h"
#include "nex/backend.h"
#include "nex/managed_references.h"
#include "nex_source_error.h"
#include "nex/task_provider_debug.h"
#include "nex/native_images.h"
#include "nex/native_file.h"
#include "nex/native_toolchain.h"
#include "standalone.h"
#include "nex/incremental.h"
#include "nex/operations.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/Linker/Linker.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/Config/llvm-config.h"
#include "llvm/Support/Program.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Support/SHA256.h"
#include "llvm/ADT/StringExtras.h"
#include "mlir/Conversion/Passes.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/LLVMIR/Transforms/Passes.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/IR/AsmState.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Target/LLVMIR/Dialect/Builtin/BuiltinToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Dialect/LLVMIR/LLVMToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Export.h"
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <array>
#include <filesystem>
#include <sstream>
#include <functional>
#include <random>
#include <tuple>
#include <limits>
#include <regex>
#include <variant>

#ifdef _WIN32
#include "nex_host_windows.h"
#endif

namespace nex {
namespace {
std::set<std::string> reachable(const Program &p,const std::string &entry){
  std::set<std::string> names;std::function<void(const Function&)> visit=[&](const Function &f){if(names.insert(f.name).second)for(const auto &name:f.dependencies)visit(p.function(name));};
  visit(p.function(entry));return names;
}
const Function &nativeEntry(const Program &p,const std::string &entry,bool testEntry,bool libraryEntry,bool wasm=false,bool exceptionPrototype=false){
  if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype&&!exceptionPrototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require the dedicated experimental emitter");

    const auto &main=p.function(entry);
  if(!main.typeParameters.empty()||std::any_of(main.typeArguments.begin(),main.typeArguments.end(),containsParameter))throw Error("E_GENERIC_ENTRY","entry must be a concrete generic specialization or a non-generic function",main.span);
  if(!libraryEntry&&(!main.params.empty()||(main.result!=Type::I64&&main.result!=Type::Unit)))throw Error("E_ENTRY","entry must take no arguments and return i64 or unit",main.span);
  if(!wasm&&main.realm=="client")throw Error("E_REALM","client entry cannot be built for a native server target",main.span);
  if(main.test!=testEntry)throw Error("E_ENTRY",testEntry?"entry is not a test":"test cannot be the application entry",main.span);
  return main;
}
bool usesNativeTasks(const Program &p,const std::string &entry){
  return isPublicTaskLanguage(p)&&usesTaskEffects(p,entry);
}
bool taskFileReadOperation(const std::string &name){return name=="file_read_text"||name=="file_read_bytes";}
bool fileHttpHandler(const Function &handler){
  return handler.params.size()==1&&handler.params[0].type==Type::record("std::http_files::Request");
}
bool apiHttpHandler(const Function &handler){
  return handler.params.size()==1&&handler.params[0].type==Type::record("std::http::ApiRequest");
}
void validateNativeHttpHandler(const Program &p,const std::string &entry,bool taskRequired=false){
  const auto &handler=p.function(entry);
  const bool api=apiHttpHandler(handler);
  const bool fileHttp=!taskRequired&&fileHttpHandler(handler);
  const std::string module=fileHttp?"std::http_files::":"std::http::";
  if(handler.realm!="server"||handler.test||handler.params.size()!=1||
     handler.params[0].type!=Type::record(module+(api?"ApiRequest":"Request"))||handler.result!=Type::record(module+(api?"ApiResponse":"Response")))
    throw Error("E_HTTP_SIGNATURE","server entry needs matching Request and Response from std/http.nex or std/http_files.nex",handler.span);
  auto layout=[&](const std::string &name,const std::vector<std::pair<std::string,Type>> &fields){
    const auto &record=p.structure(name);bool valid=record.fields.size()==fields.size();if(valid)for(size_t i=0;i<fields.size();++i)if(record.fields[i].name!=fields[i].first||record.fields[i].type!=fields[i].second)valid=false;
    if(!valid)throw Error("E_HTTP_SIGNATURE","incompatible HTTP library type "+name,record.span);
  };
  if(fileHttp){
    const auto fields=Type::list(Type::record(module+"Field"));
    layout(module+"Field",{{"name",Type::Str},{"value",Type::Str}});
    layout(module+"Object",{{"id",Type::Str},{"name",Type::Str},{"content_type",Type::Str},
                            {"sha256",Type::Str},{"size",Type::I64}});
    const auto publicObject=module+"PublicObject";
    if(std::ranges::any_of(p.structures,[&](const auto &record){return record.name==publicObject;}))
      layout(publicObject,{{"id",Type::Str},{"name",Type::Str},{"content_type",Type::Str},{"size",Type::I64}});
    layout(module+"Job",{{"id",Type::Str},{"state",Type::Str},{"output",Type::Str},{"error",Type::Str}});
    layout(module+"Event",{{"kind",Type::Str},{"peer",Type::Str},{"topic",Type::Str},
                           {"text",Type::Str},{"data",Type::Bytes},{"binary",Type::Bool},
                           {"job_id",Type::Str},{"attempt",Type::I64}});
    layout(module+"Part",{{"field",Type::Str},{"filename",Type::Str},{"content_type",Type::Str},
                          {"staged_path",Type::Str},{"id",Type::Str},{"size",Type::I64}});
    layout(module+"Request",{{"method",Type::Str},{"path",Type::Str},{"query",Type::Str},
                             {"user",Type::Str},{"request_id",Type::Str},{"content_type",Type::Str},
                             {"parts",Type::list(Type::record(module+"Part"))},{"headers",fields},
                             {"cookies",fields},{"fields",fields},{"csrf",Type::Str},
                             {"objects",Type::list(Type::record(module+"Object"))},
                             {"jobs",Type::list(Type::record(module+"Job"))},
                             {"event",Type::record(module+"Event")}});
    layout(module+"Response",{{"status",Type::I64},{"body",Type::Str},{"content_type",Type::Str},
                              {"action",Type::I64},{"object",Type::Str},{"location",Type::Str},{"cookies",fields},
                              {"data",Type::Bytes},{"job_key",Type::Str}});
    return;
  }
  if(api){
    const auto headers=Type::list(Type::record(module+"Header"));
    layout(module+"Header",{{"name",Type::Str},{"value",Type::Str}});
    layout(module+"ApiRequest",{{"method",Type::Str},{"path",Type::Str},{"query",Type::Str},{"body",Type::Bytes},
                                {"user",Type::Str},{"request_id",Type::Str},{"headers",headers}});
    layout(module+"ApiResponse",{{"status",Type::I64},{"body",Type::Bytes},{"content_type",Type::Str},{"headers",headers}});
  }else{
    layout("std::http::Request",{{"method",Type::Str},{"path",Type::Str},{"query",Type::Str},{"body",Type::Str},{"user",Type::Str},{"request_id",Type::Str}});
    layout("std::http::Response",{{"status",Type::I64},{"body",Type::Str},{"content_type",Type::Str}});
  }
  if(taskRequired&&!handler.effects.contains("task"))throw Error("E_HTTP_SIGNATURE","private task HTTP entry must declare task",handler.span);
}
struct TaskFileRequirements {
  bool reads=false,writes=false,streams=false;
  void include(const Program &p,const TaskFunctionIR &ir){
    if(supportsTaskFileStreams(p))for(const auto &slot:ir.slots)streams|=containsFile(p,slot.type);
    for(const auto &op:ir.code){
      if(op.kind!=TaskInstruction::Pause)continue;
      reads|=supportsTaskFileReads(p)&&taskFileReadOperation(op.operation);
      writes|=supportsTaskFileWrites(p)&&taskFileWriteOperation(op.operation);
      if(!supportsTaskFileStreams(p)||!taskFileStreamOperation(op.operation))continue;
      streams=true;
      reads|=op.operation=="$scan_files"||op.operation=="file_open_read"||op.operation=="file_read";
      writes|=fileUtility(utilityIntrinsicIndex(op.operation))||op.operation=="file_open_write"||op.operation=="file_open_append"||
        op.operation=="file_write"||op.operation=="file_flush";
      // Seek, size, close and is_open use the original opened owner's grant.
      // They neither request a fresh root read grant nor upgrade a write grant.
    }
  }
};
TaskFileRequirements nativeTaskFiles(const Program &p,const std::set<std::string> &selected){
  TaskFileRequirements result;
  for(const auto &name:selected){
    const auto &f=p.function(name);if(f.foreign||(!f.effects.contains("task")&&!supportsTaskFileStreams(p)))continue;
    result.include(p,lowerTaskFunction(p,f,true));
  }
  return result;
}
int64_t privateExceptionTaskABI(const Program &p,const std::vector<TaskFunctionIR> &functions){
  if(isTypedSourceErrorLanguage(p.sourceLanguage))return nexrt::taskCodeTypedAuthorityDevelopmentABI;
  if(isPublicSourceExceptionLanguage(p.sourceLanguage))return nexrt::taskCodeSourceExceptionABI;
  TaskFileRequirements files;for(const auto &ir:functions){files.include(p,ir);const auto &f=p.function(ir.name);if(f.effects.contains("fs")||f.effects.contains("ffi"))return nexrt::taskCodeExceptionHostPrototypeABI;}
  return files.reads||files.writes||files.streams?nexrt::taskCodeExceptionHostPrototypeABI:nexrt::taskCodeExceptionPrototypeABI;
}
int64_t sourceErrorHeapKind(const Program &p,const Type &t,Span span){
  switch(t.kind){
    case Type::Str:return nexrt::Data::String;case Type::Bytes:return nexrt::Data::Bytes;
    case Type::List:return nexrt::Data::List;case Type::Result:return -1;
    case Type::Function:return nexrt::Data::Closure;case Type::File:return nexrt::Data::File;
    case Type::TaskScope:return nexrt::Data::TaskScope;case Type::Task:return nexrt::Data::Task;case Type::Channel:return nexrt::Data::Channel;
    case Type::Cell:return nexrt::Data::Cell;
    case Type::Record:{const auto &record=p.structure(t.name);return record.opaqueResource?nexrt::Data::External:record.enumeration?nexrt::Data::Enum:nexrt::Data::Record;}
    default:throw Error("E_INTERNAL","typed handler has no native heap kind",span);
  }
}
void validateNativeTaskFunction(const Program &p,const Function &function,bool managedTasks=false){
  const bool reads=supportsTaskFileReads(p)&&function.realm=="server"&&(function.effects.contains("task")||taskFsHelper(p,function))&&function.effects.contains("fs");
  const bool foreign=supportsTaskForeignCalls(p)&&function.realm=="server"&&function.effects.contains("ffi")&&(function.effects.contains("task")||function.foreign);
  const bool storage=managedTasks&&supportsTaskStorage(p)&&function.realm=="server";
  for(const auto &effect:function.effects)if(effect!="task"&&effect!="io"&&!(effect=="state"&&managedTasks)&&!(effect=="throw"&&supportsSourceExceptionTasks(p))&&!(effect=="fs"&&reads)&&!(effect=="ffi"&&foreign)&&!(effect=="db"&&storage)){
    if(effect=="fs"&&supportsTaskFileReads(p)&&!function.effects.contains("task"))throw Error("E_EFFECT","filesystem helpers in a task execution graph must explicitly declare task and fs",function.span);
    throw Error("E_TASK_UNIMPLEMENTED","compiled task application has no asynchronous host bridge for effect "+effect,function.span);
  }
  std::set<std::string> seen;
  std::function<void(const Type&)> checkType=[&](const Type &type){
    if(type.kind==Type::Function&&type.effects.contains("fs")&&!type.effects.contains("task"))throw Error("E_EFFECT","filesystem callables in a task execution graph must explicitly declare task and fs",function.span);
    if(type.element)checkType(*type.element);for(const auto &argument:type.arguments)checkType(argument);
    if(type.kind==Type::Record&&p.hasStructure(type.name)&&seen.insert(type.name).second)for(auto field:p.structure(type.name).members())checkType(field->type);
  };
  if(supportsTaskFileReads(p)){checkType(function.result);for(const auto &parameter:function.params)checkType(parameter.type);for(const auto &capture:function.captures)checkType(capture.type);}
  std::function<void(E)> expression=[&](E value){if(!value)return;
    const bool fileOperation=value->text=="$map_readonly"||taskFileReadOperation(value->text)||value->text=="file_write_text"||value->text=="file_write_bytes"||streamFileBuiltins().contains(value->text);
    if(value->kind==Expr::Call&&fileOperation&&!(reads&&(taskFileReadOperation(value->text)||(supportsTaskFileWrites(p)&&taskFileWriteOperation(value->text))||(supportsTaskFileStreams(p)&&streamFileBuiltins().contains(value->text)))))throw Error("E_TASK_UNIMPLEMENTED",supportsTaskFileWrites(p)?"task filesystem support is limited to checked server task/fs whole-file operations for the selected language":"task filesystem support is limited to server task/fs file_read_text and file_read_bytes",value->span);
    for(auto argument:value->args)expression(argument);
  };
  std::function<void(const std::vector<S>&)> block=[&](const auto &body){for(auto statement:body){expression(statement->expr);childBlocks(statement,block);}};
  block(function.body);
}
llvm::json::Value taskLimitsJSON(const nexrt::TaskExecutionLimits &limits,bool tasks){
  if(!tasks)return nullptr;
  return llvm::json::Object{{"steps",int64_t(limits.steps)},{"timeout_ms",int64_t(limits.timeoutMs)},{"workers",int64_t(limits.workers)}};
}
// A native provider boundary needs both authority lifetime and callable
// suspension ABIs. Task effects alone do not grant authority, so this predicate
// stays local to native image validation rather than changing owner analysis.
bool unsupportedTaskBoundaryType(const Program &p,const Type &type){
  std::set<std::string> seen;
  std::function<bool(const Type&)> visit=[&](const Type &value){
    if(value.kind==Type::Task||value.kind==Type::Channel||value.kind==Type::TaskScope)return true;
    if(value.kind==Type::Function&&value.effects.contains("task"))return true;
    if(value.element&&visit(*value.element))return true;
    for(const auto &argument:value.arguments)if(visit(argument))return true;
    if(value.kind==Type::Record&&p.hasStructure(value.name)&&seen.insert(value.name).second){
      const auto &record=p.structure(value.name);
      for(const auto &argument:record.typeArguments)if(visit(argument))return true;
      for(auto field:record.members())if(visit(field->type))return true;
    }
    return false;
  };
  return visit(type);
}
bool unsupportedStaticTaskValue(const Program &p,const Type &type){
  std::set<std::string> seen;
  std::function<bool(const Type&)> visit=[&](const Type &value){
    if(isExternalResource(p,value)||(value.kind==Type::File&&!supportsTaskFileStreams(p))||value.kind==Type::Task||value.kind==Type::Channel||value.kind==Type::TaskScope||value.kind==Type::Function)return true;
    if(value.element&&visit(*value.element))return true;
    for(const auto &argument:value.arguments)if(visit(argument))return true;
    if(value.kind==Type::Record&&p.hasStructure(value.name)&&seen.insert(value.name).second){
      const auto &record=p.structure(value.name);
      for(const auto &argument:record.typeArguments)if(visit(argument))return true;
      for(auto field:record.members())if(visit(field->type))return true;
    }
    return false;
  };return visit(type);
}
bool digestText(llvm::StringRef value){return value.size()==64&&std::all_of(value.begin(),value.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
using OperationIndex=std::map<const void*,std::string>;
std::string ty(Type t){return t.heap()?"!llvm.ptr":t==Type::I64?"i64":t==Type::F64?"f64":t==Type::Bool?"i1":"()";}
int64_t scalarTag(Type t){return t==Type::F64?2:t==Type::Bool?1:0;}
std::string callableType(const Type &type){std::string result="(!llvm.ptr";for(const auto &argument:type.arguments)result+=", "+ty(argument);if(type.effects.contains("throw"))result+=", !llvm.ptr";return result+") -> "+ty(*type.element);}
std::string closureSymbol(const Function &function){return nativeSymbol(function.name)+(function.closure?"":"__closure_bridge");}
struct Value {std::string name;Type type;bool address=false;};
// Emit standard MLIR debug attributes alongside the checked source projection.
// Heap values keep their real handle representation; no fabricated record layout
// is presented as inline storage to the debugger.
class DebugInfo {
  const Program &p; bool optimized; unsigned serial=0;
  std::ostringstream attributes;
  std::map<std::string,std::string> files,types;
  std::string attribute(const std::string &value){auto name="#nex_di_"+std::to_string(serial++);attributes<<name<<" = "<<value<<"\n";return name;}
public:
  std::string scope,unit;
  DebugInfo(const Program &p,bool optimized):p(p),optimized(optimized){
    auto entry=file(p.path);
    unit=attribute("#llvm.di_compile_unit<id = distinct[0]<>, sourceLanguage = DW_LANG_C, file = "+entry+", producer = \"NEX " NEX_VERSION "\", isOptimized = "+(optimized?"true":"false")+", emissionKind = Full>");
  }
  std::string file(const std::string &path){
    if(files.contains(path))return files.at(path);
    auto location=std::filesystem::path(path);
    return files[path]=attribute("#llvm.di_file<"+json(location.filename().string(),false)+" in "+json(location.parent_path().string(),false)+">");
  }
  std::string type(Type t){
    auto name=typeName(t);if(types.contains(name))return types.at(name);
    std::string value;
    if(t==Type::Unit)value="#llvm.di_null_type";
    else if(t==Type::I64||t==Type::Bool||t==Type::F64){
      auto base=attribute("#llvm.di_basic_type<tag = DW_TAG_base_type, name = "+json(t==Type::Bool?"bool":t==Type::F64?"double":"long long",false)+", sizeInBits = "+(t==Type::Bool?"8":"64")+", encoding = "+(t==Type::Bool?"DW_ATE_boolean":t==Type::F64?"DW_ATE_float":"DW_ATE_signed")+">");
      value="#llvm.di_derived_type<tag = DW_TAG_typedef, name = "+json(name,false)+", baseType = "+base+">";
    }
    else {
      if(!types.contains("$handle")){
        auto opaque=attribute("#llvm.di_composite_type<tag = DW_TAG_structure_type, name = \"nex.heap\", flags = FwdDecl>");
        types["$handle"]=attribute("#llvm.di_derived_type<tag = DW_TAG_pointer_type, baseType = "+opaque+", sizeInBits = 64, alignInBits = 64>");
      }
      value="#llvm.di_derived_type<tag = DW_TAG_typedef, name = "+json(name,false)+", baseType = "+types.at("$handle")+">";
    }
    return types[name]=attribute(value);
  }
  std::string function(const Function &f){
    auto source=file(p.location(f.span));std::string signature=type(f.result);
    if(f.closure){type(Type::Str);signature+=", "+types.at("$handle");}
    for(const auto &param:f.params)signature+=", "+type(param.type);
    auto subroutine=attribute("#llvm.di_subroutine_type<callingConvention = DW_CC_normal, types = "+signature+">");
    // Each subprogram must be distinct, including functions sharing source lines.
    return attribute("#llvm.di_subprogram<id = distinct["+std::to_string(serial+1)+"]<>, compileUnit = "+unit+", scope = "+source+", name = "+json(f.name,false)+", linkageName = "+json(nativeSymbol(f.name),false)+", file = "+source+", line = "+std::to_string(f.span.line)+", scopeLine = "+std::to_string(f.span.line)+", subprogramFlags = "+json(optimized?"Definition|Optimized":"Definition",false)+", type = "+subroutine+">");
  }
  std::string block(Span span){return attribute("#llvm.di_lexical_block<scope = "+scope+", file = "+file(p.location(span))+", line = "+std::to_string(span.line)+", column = "+std::to_string(span.column)+">");}
  std::string variable(const std::string &name,Type t,Span span,unsigned argument=0,bool packed=false){
    std::string storage;
    if(packed){
      const auto key="$slot_"+t.name;
      if(!types.contains(key)){
        const std::string encoding=t.name=="u8"?"DW_ATE_unsigned":t.name=="i32"?"DW_ATE_signed":"DW_ATE_float";
        types[key]=attribute("#llvm.di_basic_type<tag = DW_TAG_base_type, name = "+json(t.name,false)+
          ", sizeInBits = "+(t.name=="u8"?"8":"32")+", encoding = "+encoding+">");
      }
      storage=types.at(key);
    }else storage=type(t);
    return attribute("#llvm.di_local_variable<scope = "+scope+", name = "+json(name,false)+", file = "+file(p.location(span))+", line = "+std::to_string(span.line)+", arg = "+std::to_string(argument)+", type = "+storage+">");
  }
  std::string location(Span span,const std::string &site="")const {
    auto point=json(p.location(span),false)+":"+std::to_string(span.line)+":"+std::to_string(span.column);
    if(!site.empty())point=json("nex.site."+site,false)+"("+point+")";
    return scope.empty()?" loc("+point+")":" loc(fused<"+scope+">["+point+"])";
  }
  std::string str()const{return attributes.str();}
};
// The checked closure is identical for every function object in one build.
// Keep its callable/worker analysis outside per-object IR generation. In
// particular, repeatedly resolving every function through Program::function
// made the old bridge discovery cubic on large source graphs.
// A selector has no side effects, new values, ownership or error sites. Inline
// by shape, not by the function's spelling. Its body participates in the
// caller's unit key, including when a previously eligible selector changes.
struct FloatSelector {
  std::string predicate;
  unsigned left, right, yes, no;
};
std::optional<FloatSelector> floatSelector(const Function &f){
  if(f.closure || f.foreign || !f.effects.empty() || f.result!=Type::F64 ||
     f.sourceRequires || f.sourceEnsures || f.params.size()!=2 ||
     f.params[0].type!=Type::F64 || f.params[1].type!=Type::F64 ||
     f.body.size()!=2 || f.body[0]->kind!=Stmt::If)return {};
  const auto &branch=f.body[0];
  if(!branch->alternative.empty() || branch->body.size()!=1 ||
     branch->body[0]->kind!=Stmt::Return || f.body[1]->kind!=Stmt::Return)return {};
  auto condition=branch->expr;
  if(!condition || condition->kind!=Expr::Binary || condition->args.size()!=2 ||
     condition->args[0]->type!=Type::F64 || condition->type!=Type::Bool)return {};
  auto index=[&](const E &e)->unsigned{
    if(!e || e->kind!=Expr::Name)return 2;
    return e->text==f.params[0].name?0:e->text==f.params[1].name?1:2;
  };
  FloatSelector result{condition->text,index(condition->args[0]),index(condition->args[1]),
                       index(branch->body[0]->expr),index(f.body[1]->expr)};
  if(std::max({result.left,result.right,result.yes,result.no})>=2)return {};
  return result;
}
// Private, non-escaping numeric records have a second representation in a
// closed executable. One word per scalar in declaration order, no heap fields.
// Bound recursion as well as the number of words for recursive source types.
static unsigned numericWords(const Program &p,const Type &type,unsigned depth=0){
  if(type==Type::F64 || type==Type::I64 || type==Type::Bool)return 1;
  if(depth>=4 || type.kind!=Type::Record || !p.hasStructure(type.name))return 0;
  const auto &record=p.structure(type.name);
  if(record.enumeration || record.fields.empty() || record.fields.size()>16)return 0;
  unsigned count=0;
  for(const auto &field:record.fields){
    auto n=numericWords(p,field.type,depth+1);
    if(!n || count+n>16)return 0;
    count+=n;
  }
  return count;
}

// The return buffer is an internal calling convention. Only flat scalar
// records are returned this way. Other uses still receive normal owned values.
struct RecordPlan {
  std::map<std::string,unsigned> outputs;
  std::set<std::string> probes,views;
};
static bool flatConstructor(const Program &p,const E &e){
  return e && e->kind==Expr::Call && e->type.kind==Type::Record &&
    e->text==e->type.name && numericWords(p,e->type) &&
    std::all_of(e->args.begin(),e->args.end(),[](const E &a){return !a->type.heap();});
}
static bool scalarFactory(const Program &p,const Function &f,
                          const std::map<std::string,FloatSelector> &selectors,bool standardRound){
  if(f.result.kind!=Type::Record || f.body.empty() || f.body.size()>20 ||
     f.body.back()->kind!=Stmt::Return || !flatConstructor(p,f.body.back()->expr))return false;
  // No control flow that can return a different representation. The only
  // out-of-unit dependencies allowed in a cloned body are known selectors
  // and the pinned rounding helper (including its exceptional path).
  for(const auto &dep:f.dependencies)
    if(!selectors.contains(dep) && !(standardRound && dep=="std::float_math::round_f32"))return false;
  unsigned budget=160;
  auto valid=[&](auto &&self,const E &e)->bool{
    if(!e || !budget || !e->arms.empty())return false;
    --budget;
    switch(e->kind){
      case Expr::Floating:case Expr::Integer:case Expr::Boolean:case Expr::Name:return true;
      case Expr::Field:case Expr::Index:case Expr::Unary:case Expr::Binary:break;
      case Expr::Call:
        if(!selectors.contains(e->text) && !flatConstructor(p,e) &&
           !(standardRound && (e->text=="std::float_math::round_f32" ||
              (e->text=="unwrap" && e->args.front()->kind==Expr::Call &&
               e->args.front()->text=="std::float_math::round_f32"))))return false;
        break;
      default:return false;
    }
    for(const auto &a:e->args)if(!self(self,a))return false;
    return true;
  };
  for(const auto &s:f.body){
    if(s!=f.body.back() && (s->kind!=Stmt::Let || s->type.heap()))return false;
    if(!valid(valid,s->expr))return false;
  }
  return true;
}

// An immutable record can stay owned by its source list while a local
// reads scalar fields or forwards it to a private, read-only factory.
// No handle, closure, mutable alias or returned reference may observe it.
static bool onlyRecordReads(const Program &p,const Function &f,const std::string &name,
                            const Stmt *binding,const std::set<std::string> &views){
  auto same=[&](const E &e){return e->kind==Expr::Name && e->text==name;};
  auto expr=[&](auto &&self,const E &e)->bool{
    if(!e)return true;
    if(same(e) || e->kind==Expr::Match || !e->arms.empty())return false;
    if(e->kind==Expr::Lambda && (e->text.empty() || !p.function(e->text).captures.empty()))return false;
    if(e->kind==Expr::Field && !e->type.heap() && same(e->args[0]))return true;
    if(e->kind==Expr::Index && !e->type.heap()){
      const auto &base=e->args[0],&i=e->args[1];
      if(base->kind==Expr::Field && base->type.kind==Type::List && same(base->args[0]) &&
         (i->kind==Expr::Integer || i->kind==Expr::Name))return !same(i);
    }
    if(e->kind==Expr::Call && views.contains(e->text) && e->args.size()==1 && same(e->args[0]))return true;
    for(const auto &arg:e->args)if(!self(self,arg))return false;
    return true;
  };
  // A for loop snapshots its input in an immutable let. A mutable source
  // (including a shadowing declaration) could otherwise die before last use.
  const auto source=binding?binding->expr->args[0]->text:std::string{};
  bool stable=!binding;
  for(const auto &arg:f.params){
    if(binding && arg.name==name)return false;
    if(binding && arg.name==source)stable=true;
  }
  auto block=[&](auto &&self,const std::vector<S> &body)->bool{
    for(const auto &s:body){
      switch(s->kind){
        case Stmt::Let:case Stmt::Var:case Stmt::Assign:case Stmt::Expression:
        case Stmt::Return:case Stmt::If:case Stmt::While:break;
        default:return false;
      }
      if(binding && s->name==source){
        if(s->kind!=Stmt::Let || stable)return false;
        stable=true;
      }
      if((s->name==name && s.get()!=binding) || !s->arms.empty() || !expr(expr,s->expr) ||
         !self(self,s->body) || !self(self,s->alternative))return false;
    }
    return true;
  };
  return block(block,f.body) && stable;
}

// A packed binding can be read through scalar projections or forwarded to a
// known packed callee. Decline the entire binding for unanalysed control flow,
// capture, pattern matching, escaping reads or shadowing.
static bool projectedOnly(const std::vector<S> &body,const std::string &name,
                          const std::set<std::string> &packed,const Stmt *binding=nullptr,
                          const Program *program=nullptr,const RecordPlan *records=nullptr,
                          const std::set<std::string> *arrays=nullptr){
  auto check=[&](auto &&self,const E &e,bool consumed)->bool{
    if(!e)return true;
    if(e->kind==Expr::Name)return e->text!=name || consumed;
    if(e->kind==Expr::Lambda && (!program || e->text.empty() ||
       !program->function(e->text).captures.empty()))return false;
    if(e->kind==Expr::Match || !e->arms.empty())return false;
    bool next=(e->kind==Expr::Field && (!e->type.heap() || consumed)) ||
              (e->kind==Expr::Call && packed.contains(e->text));
    const bool probe=records && e->kind==Expr::Call && records->probes.contains(e->text);
    const bool append=arrays && e->kind==Expr::Call && e->text=="push" &&
        e->args[0]->kind==Expr::Name && arrays->contains(e->args[0]->text);
    for(size_t i=0;i<e->args.size();++i)
      if(!self(self,e->args[i],next || (i==1 && (probe || append))))return false;
    return true;
  };
  for(const auto &s:body){
    switch(s->kind){
      case Stmt::Let:case Stmt::Var:case Stmt::Assign:case Stmt::Expression:
      case Stmt::Return:case Stmt::If:case Stmt::While:break;
      default:return false;
    }
    if((s->name==name && s.get()!=binding) || !s->arms.empty() || !check(check,s->expr,false) ||
       !projectedOnly(s->body,name,packed,binding,program,records,arrays) ||
       !projectedOnly(s->alternative,name,packed,binding,program,records,arrays))return false;
  }
  return true;
}

static bool numericCallee(const Program &p,const Function &f){
  if(f.closure || f.foreign || f.exported || f.test || !f.effects.empty() || f.result.heap() ||
     f.sourceRequires || f.sourceEnsures || f.params.size()>8)return false;
  bool hasRecord=false;
  for(const auto &param:f.params)if(param.type.heap()){
    if(!numericWords(p,param.type) || !projectedOnly(f.body,param.name,{}))return false;
    hasRecord=true;
  }
  return hasRecord;
}
// Prove the depth bound on paths reaching this leaf. Unrelated calls to
// callbacks (for example a sort comparator) cannot affect this frame.
using NumericParents=std::map<std::string,std::vector<std::string>>;
static bool boundedNumericGraph(const Program &p,const NumericParents &parents,
                                const std::set<std::string> &bridges,const std::string &leaf){
  std::set<std::string> visiting,done;
  auto visit=[&](auto &&self,const std::string &name)->bool{
    if(done.contains(name))return true;
    const auto &f=p.function(name);
    if(f.closure || bridges.contains(name) || !visiting.insert(name).second)return false;
    if(auto it=parents.find(name);it!=parents.end())
      for(const auto &caller:it->second)if(!self(self,caller))return false;
    visiting.erase(name);done.insert(name);return true;
  };
  return visit(visit,leaf);
}

// The record parameters are borrowed word arrays. Restrict the body to
// scalar temporaries, direct projections and pure selectors, with no handles,
// exceptions, indirect calls, loops or hidden ownership operations.
static bool numericLeaf(const Function &f,const std::map<std::string,FloatSelector> &selectors){
  unsigned budget=160;
  auto expr=[&](auto &&self,const E &e)->bool{
    if(!e || budget==0 || e->type.heap())return false;
    --budget;
    switch(e->kind){
      case Expr::Name:case Expr::Integer:case Expr::Boolean:case Expr::Floating:return true;
      case Expr::Field:{
        auto base=e->args[0];
        while(base->kind==Expr::Field)base=base->args[0];
        return base->kind==Expr::Name;
      }
      case Expr::Unary:case Expr::Binary:break;
      case Expr::Call:if(!selectors.contains(e->text))return false;break;
      default:return false;
    }
    for(const auto &a:e->args)if(!self(self,a))return false;
    return true;
  };
  auto block=[&](auto &&self,const std::vector<S> &body)->bool{
    for(const auto &s:body){
      if(s->kind!=Stmt::Let && s->kind!=Stmt::Return && s->kind!=Stmt::If)return false;
      if(!expr(expr,s->expr) || !self(self,s->body) || !self(self,s->alternative))return false;
    }
    return true;
  };
  return block(block,f.body);
}

// Exact standard-library revisions are part of the optimisation proof.
// Edited and archived implementations execute their own code.
struct NumericSort {
  int64_t field;
  bool floating,descending;
};
static std::optional<NumericSort> numericSort(const Function &f){
  if(f.foreign || !f.captures.empty() || !f.effects.empty() || f.result!=Type::Bool ||
     f.params.size()!=2 || f.params[0].type!=f.params[1].type || f.sourceRequires ||
     f.sourceEnsures || f.body.size()!=1 || f.body[0]->kind!=Stmt::Return)return {};
  const auto &binary=f.body[0]->expr;
  if(!binary || binary->kind!=Expr::Binary || binary->args.size()!=2 ||
     (binary->text!="<" && binary->text!=">"))return {};
  auto a=binary->args[0],b=binary->args[1];
  if(a->type!=b->type || (a->type!=Type::F64 && a->type!=Type::I64))return {};
  NumericSort key{-1,a->type==Type::F64,binary->text==">"};
  if(a->kind==Expr::Field && b->kind==Expr::Field && a->number==b->number &&
     a->args[0]->type.kind==Type::Record){
    key.field=a->number;
    a=a->args[0];b=b->args[0];
  }
  if(a->kind!=Expr::Name || b->kind!=Expr::Name || a->text!=f.params[0].name ||
     b->text!=f.params[1].name)return {};
  return key;
}

// A local list can shed all its element handles when the only consumers
// are known read-only traversals. Every other use, including an alias,
// capture, return or unknown callback, keeps the ordinary list ABI.
static bool simpleBorrowedCall(const E &e){
  return std::all_of(e->args.begin(),e->args.end(),[](const E &a){
    return a->kind==Expr::Name || a->kind==Expr::Integer ||
           a->kind==Expr::Floating || a->kind==Expr::Boolean ||
           (a->kind==Expr::Field && !a->type.heap() && a->args[0]->kind==Expr::Name);
  });
}
using ArrayReaders=std::map<std::string,std::string>;
static std::string arrayReader(const Program &p,const Function &f,const std::set<std::string> &packed){
  if(f.foreign || f.closure || !f.effects.empty() || f.sourceRequires || f.sourceEnsures ||
     f.params.empty() || f.params.front().type.kind!=Type::List)return {};
  const auto &param=f.params.front();
  const auto &elem=*param.type.element;
  if(elem.kind!=Type::Record || !numericWords(p,elem))return {};
  const Stmt *binding=nullptr;
  auto find=[&](auto &&self,const std::vector<S> &body)->void{
    for(const auto &s:body){
      if(s->kind==Stmt::Let && s->expr->kind==Expr::Name && s->expr->text==param.name)
        binding=s.get();
      self(self,s->body);self(self,s->alternative);
    }
  };
  find(find,f.body);
  if(!binding || param.name==binding->name)return {};
  const auto &alias=binding->name;
  for(const auto &arg:f.params)if(arg.name==alias)return {};
  auto expression=[&](auto &&self,const E &e)->bool{
    if(!e)return true;
    if(e->kind==Expr::Name)return e->text!=param.name && e->text!=alias;
    if(e->kind==Expr::Lambda || e->kind==Expr::Match || !e->arms.empty())return false;
    if(e->kind==Expr::Call && e->text=="len" && e->args[0]->kind==Expr::Name &&
       e->args[0]->text==alias)return true;
    for(const auto &a:e->args)if(!self(self,a))return false;
    return true;
  };
  unsigned reads=0;
  auto valid=[&](auto &&self,const std::vector<S> &body)->bool{
    for(const auto &s:body){
      if(s.get()==binding)continue;
      if(s->name==alias || s->name==param.name || !s->arms.empty())return false;
      const auto &e=s->expr;
      if(s->kind==Stmt::Let && e->kind==Expr::Index &&
         e->args[0]->kind==Expr::Name && e->args[0]->text==alias){
        if(++reads>16 || e->args[1]->kind!=Expr::Name ||
           !projectedOnly(f.body,s->name,packed,s.get()))return false;
      }else if(!expression(expression,e))return false;
      if(!self(self,s->body) || !self(self,s->alternative))return false;
    }
    return true;
  };
  return valid(valid,f.body) && reads?alias:std::string{};
}

static bool privateArray(const Program &p,const Function &f,const Stmt &binding,
                         const ArrayReaders &readers){
  if(f.closure || f.sourceRequires || f.sourceEnsures || readers.empty())return false;
  const auto &name=binding.name;
  for(const auto &param:f.params)if(param.name==name)return false;
  bool appended=false,read=false;
  auto valid=[&](auto &&self,const E &e)->bool{
    if(!e)return true;
    if(e->kind==Expr::Name)return e->text!=name;
    if(e->kind==Expr::Match || !e->arms.empty())return false;
    if(e->kind==Expr::Lambda && (e->text.empty() || !p.function(e->text).captures.empty()))return false;
    for(size_t i=0;i<e->args.size();++i){
      const auto &a=e->args[i];
      if(i==0 && a->kind==Expr::Name && a->text==name && e->kind==Expr::Call &&
         readers.contains(e->text) && f.dependencies.contains(e->text) && simpleBorrowedCall(e)){
        read=true;
      }else if(!self(self,a))return false;
    }
    return true;
  };
  auto block=[&](auto &&self,const std::vector<S> &body)->bool{
    for(const auto &s:body){
      if(s.get()==&binding)continue;
      if(s->kind!=Stmt::Let && s->kind!=Stmt::Var && s->kind!=Stmt::Assign &&
         s->kind!=Stmt::Return && s->kind!=Stmt::If && s->kind!=Stmt::While &&
         s->kind!=Stmt::Expression)return false;
      if(s->name==name){
        const auto &e=s->expr;
        if(s->kind!=Stmt::Assign || e->kind!=Expr::Call || e->text!="push" ||
           e->args.size()!=2 || e->args[0]->kind!=Expr::Name || e->args[0]->text!=name ||
           e->args[1]->kind!=Expr::Name || e->args[1]->text==name)return false;
        appended=true;
      }else if(!valid(valid,s->expr))return false;
      if(!self(self,s->body) || !self(self,s->alternative))return false;
    }
    return true;
  };
  return block(block,f.body) && read && appended;
}

// Mixed binaries keep the public ABI, host polling and normal ownership.
// A numeric frame lasts for one synchronous call or one task resume only.
struct ScopedKernels {
  std::set<std::string> arithmetic;
  bool nms=false;
  bool localValues=false;
  local_collections::HelperPlans helperPlans;
  bool privateCollections=false;
  bool directStorage=false;
  bool directAffine=false,directClock=false,directMapping=false,localWindows=false;
  bool select(const Function &fn) const {
    return nms && fn.name=="std::nms::select" && fn.unit=="@std/nms.nex";
  }
};

static bool scopedArithmetic(const Function &fn){
  if(fn.foreign || !fn.effects.empty() || fn.sourceRequires || fn.sourceEnsures)return false;
  bool found=false;
  std::function<void(const E&)> visit=[&](const E &e){
    if(!e || found)return;
    if(e->kind==Expr::Binary && e->args.at(0)->type==Type::F64){found=true;return;}
    for(const auto &a:e->args)visit(a);
  };
  std::function<void(const std::vector<S>&)> block=[&](const std::vector<S> &statements){
    for(const auto &s:statements){
      visit(s->expr);
      if(!found)childBlocks(s,block);
    }
  };
  block(fn.body);
  return found;
}

struct NativeEmissionContext {
  const RecordPlan &records;
  const ArrayReaders &readers;
  const std::set<std::string> &bridges;
  bool parallel;
  bool numericApplication;
  const std::map<std::string,FloatSelector> &selectors;
  const std::set<std::string> &packed;
  bool standardSort,standardRound,standardNms;
  const std::set<std::string> &leaves;
};
class Emitter {
  const Program &p; DebugInfo debug; std::ostringstream out,globals; unsigned serial=0;bool prologue=false,profiling=false,wasm=false,taskDebug=false;
  std::vector<std::map<std::string,Value>> scopes;
  std::map<const Stmt*,std::string> slots;std::map<const Pattern*,std::string> patternSlots;std::map<const Expr*,std::string> shortSlots,matchSlots,matchResults;
  OperationIndex ownedSites;const OperationIndex &sites;std::string activeSite;
  const NativeEmissionContext *context;
  std::map<const Expr*,std::string> numericSlots,outputSlots;
  std::set<std::string> privateArrays,recordViews;
  std::set<const Stmt*> borrowedItems;
  std::string returnBuffer;
  std::set<std::string> numericBindings,rowCandidates;
  struct RowView { Value base,count; };
  std::map<std::string,RowView> rowViews;
  std::map<std::string,Value> rowLengths;
  std::map<std::string,Value> fixedViews;
  struct ByteView {Value data,length;};
  std::map<std::string,ByteView> byteViews;
  std::set<std::string> indexedBytes,localWindows;
  bool indexOnlyWindow(const S &definition)const{
    const auto &name=definition->name;
    if(!numericFunction || !kernels || !kernels->localWindows || !indexedBytes.contains(name) ||
       definition->kind!=Stmt::Let || definition->type!=Type::Bytes || numericFunction->sourceEnsures ||
       numericFunction->closure || definition->expr->kind!=Expr::Call || definition->expr->text!="unwrap")
      return false;
    const auto &e=definition->expr->args[0];
    if(e->kind!=Expr::Call || e->text!="std::mapped::region" ||
       p.function(e->text).unit!="@std/mapped.nex" || e->args[0]->kind!=Expr::String)return false;
    for(auto &param:numericFunction->params)if(param.name==name)return false;
    auto uses=[&](auto &&self,const E &item)->bool{
      if(!item)return true;
      if(item->kind==Expr::Name && item->text==name)return false;
      if(item->kind==Expr::Match || !item->arms.empty() || item->kind==Expr::Lambda)return false;
      if(item->kind==Expr::Index && item->args[0]->kind==Expr::Name && item->args[0]->text==name)
        return self(self,item->args[1]);
      for(auto &arg:item->args)if(!self(self,arg))return false;
      return true;
    };
    auto visit=[&](auto &&self,const std::vector<S> &body)->bool{
      for(const auto &s:body){
        if(s->kind!=Stmt::Let && s->kind!=Stmt::Var && s->kind!=Stmt::Assign &&
           s->kind!=Stmt::If && s->kind!=Stmt::While && s->kind!=Stmt::Expression &&
           s->kind!=Stmt::Return)return false;
        if((s!=definition && s->name==name) || !uses(uses,s->expr) ||
           !self(self,s->body) || !self(self,s->alternative))return false;
      }
      return true;
    };
    return visit(visit,numericFunction->body);
  }
  // Locals in numerical functions keep the declared width across loop backedges.
  // Arguments and returns still use the normal externally visible ABI.
  std::map<std::string,Type> narrowSlots;
  static std::string slotWidth(const Type &t){return t.name=="u8"?"i8":t.name;}
  std::string readerAlias;
  const Function *numericFunction=nullptr;
  const ScopedKernels *kernels=nullptr;
  bool scopedArithmeticActive=false;
  // Independent of the application FP guard and of private call conventions.
  // Only set while emitting a synchronous checked function.
  const Function *localValues=nullptr;
  native_ranges::Facts ranges;
  local_collections::Plan collectionPlan;
  std::map<std::string,Value> localViews,storageViews;
  std::map<const Expr*,std::string> localScratch;
  Value ownedToken;
  bool exceptionPrototype=false;
  nexrt::CellHeapLimits cellLimits;
  bool managedRequestEntry=false;
  Value exceptionOutput;
  std::string exceptionScratch;
  std::vector<Value> exceptionOwners,caughtErrors;
  std::map<std::string,Value> slotOwners;
  std::map<const Stmt*,std::vector<std::string>> catchSlots;
  struct Handler {std::string label;size_t scopes,owners;bool used=false;};
  std::vector<Handler> handlers;
  struct Finalizer {S statement;size_t scopes,handlers,owners,caught;std::string debugScope;};
  std::vector<Finalizer> finalizers;
  unsigned finalizerCopies=0;
  void setSlotOwner(const std::string &slot){
    if(exceptionPrototype && !exceptionOwners.empty())slotOwners[slot]=exceptionOwners.back();
  }
  void leaveExceptionOwners(size_t baseline,Value kept,Span span){
    for(size_t i=exceptionOwners.size();i>baseline;--i)
      call("nex_owned_leave",{exceptionOwners[i-1],kept.type.heap()?kept:null(Type::Str,span)},Type::Unit,span);
  }
  void raiseSourceError(Value error,Span span){
    size_t baseline=handlers.empty()?0:handlers.back().scopes;
    for(size_t i=scopes.size();i>baseline;--i)cleanup(scopes[i-1],span);
    if(!handlers.empty()){
      handlers.back().used=true;const auto &handler=handlers.back();leaveExceptionOwners(handler.owners,error,span);
      line("cf.br ^"+handler.label+"("+error.name+" : !llvm.ptr)",span);
    }else{
      if(exceptionOutput.name.empty())throw Error("E_INTERNAL","unhandled source throw without effect",span);
      leaveExceptionOwners(0,error,span);writeSlot(error,exceptionOutput.name,span);
      if(profiling)call("nex_profile_leave",{},Type::Unit,span);
      if(parallelEnabled)call("nex_parallel_leave",{},Type::Unit,span);
      auto type=selectedFunction->result;Value dummy;
      if(type.heap())dummy=null(type,span);else if(type!=Type::Unit)dummy=type==Type::F64?fromScalar(constant(0,Type::I64,span),type,span):constant(0,type,span);
      line(type==Type::Unit?"func.return":"func.return "+dummy.name+" : "+ty(type),span);
    }
  }
  Value exceptionSlot(Span span){auto slot=exceptionScratch.empty()?allocateSlot(Type::Str,span):exceptionScratch;writeSlot(null(Type::Str,span),slot,span);return {slot,Type::Str};}
  void checkSourceError(Value slot,Span span){
    auto error=load({slot.name,Type::Str,true},span,false);auto empty=null(Type::Str,span);auto test=fresh();
    line(test+" = llvm.icmp \"ne\" "+error.name+", "+empty.name+" : !llvm.ptr",span);
    auto failed=label(),success=label();line("cf.cond_br "+test+", ^"+failed+", ^"+success,span);
    blockLabel(failed);raiseSourceError(error,span);blockLabel(success);
  }
  bool parallelEnabled=false;
  std::map<std::string,std::string> taskCodes;
  const std::map<std::string,NativeTaskExport> *importedTaskCodes=nullptr;
  const Function *selectedFunction=nullptr;
  struct ParallelThunk {const Function *owner;E expression;};
  std::map<std::string,ParallelThunk> parallelThunks;
  bool runtimeDeclarations=false,internalTaskSteps=false,privateTaskModule=false;std::set<std::string> runtimeCalls;
  struct SiteDescription {std::string function,site,kind;int64_t begin,end;};
  std::map<std::string,SiteDescription> siteDescriptions;
  std::map<std::string,std::string> pathSites,byteGlobals,functionGlobals,siteGlobals;
  struct GlobalElement {std::string global,type;size_t index;};
  std::map<std::string,GlobalElement> globalElements;
  std::map<std::string,std::string> taskProfileSites;
  std::string taskProfileTable;
  std::string taskDebugTable;
  Value taskDescriptor(const std::string &name,const Span &span){
    if(auto found=taskCodes.find(name);found!=taskCodes.end()){auto pointer=fresh();line(pointer+" = llvm.mlir.addressof @"+found->second+" : !llvm.ptr",span);return {pointer,Type::Str};}
    if(importedTaskCodes)if(auto found=importedTaskCodes->find(name);found!=importedTaskCodes->end())return call(found->second.accessor,{},Type::Str,span);
    throw Error("E_TASK_PROVIDER","missing concrete static task descriptor export for "+name,span);
  }
  std::string rawGlobal(const std::string &text){
    auto [found,inserted]=byteGlobals.emplace(text,"nex_bytes_"+std::to_string(serial++));
    if(inserted){
      static const char *hex="0123456789ABCDEF";std::string escaped;
      for(unsigned char c:text){escaped+='\\';escaped+=hex[c>>4];escaped+=hex[c&15];}escaped+="\\00";
      globals<<"  llvm.mlir.global private constant @"<<found->second<<"(\""<<escaped<<"\")\n";
    }
    return found->second;
  }
  std::string structureGlobal(const std::string &prefix,const std::vector<std::string> &pointers,const std::vector<int64_t> &integers={}){
    std::string symbol=prefix+std::to_string(serial++),type="!llvm.struct<(";
    for(size_t i=0;i<pointers.size();++i){if(i)type+=", ";type+="!llvm.ptr";}
    for(size_t i=0;i<integers.size();++i){if(!pointers.empty()||i)type+=", ";type+="i64";}type+=")>";
    globals<<"  llvm.mlir.global private constant @"<<symbol<<"() : "<<type<<" {\n    %s0 = llvm.mlir.undef : "<<type<<"\n";
    unsigned n=1,position=0;std::string aggregate="%s0";
    for(const auto &pointer:pointers){auto value="%s"+std::to_string(n++),next="%s"+std::to_string(n++);
      if(pointer.empty())globals<<"    "<<value<<" = llvm.mlir.zero : !llvm.ptr\n";
      else if(auto element=globalElements.find(pointer);element!=globalElements.end()){
        auto base="%s"+std::to_string(n++);
        globals<<"    "<<base<<" = llvm.mlir.addressof @"<<element->second.global<<" : !llvm.ptr\n"
          <<"    "<<value<<" = llvm.getelementptr "<<base<<"[0, "<<element->second.index<<"] : (!llvm.ptr) -> !llvm.ptr, "<<element->second.type<<"\n";
      }else globals<<"    "<<value<<" = llvm.mlir.addressof @"<<pointer<<" : !llvm.ptr\n";
      globals<<"    "<<next<<" = llvm.insertvalue "<<value<<", "<<aggregate<<"["<<position++<<"] : "<<type<<"\n";aggregate=next;
    }
    for(auto integer:integers){auto value="%s"+std::to_string(n++),next="%s"+std::to_string(n++);
      globals<<"    "<<value<<" = llvm.mlir.constant("<<integer<<" : i64) : i64\n    "<<next<<" = llvm.insertvalue "<<value<<", "<<aggregate<<"["<<position++<<"] : "<<type<<"\n";aggregate=next;
    }
    globals<<"    llvm.return "<<aggregate<<" : "<<type<<"\n  }\n";return symbol;
  }
  void taskProfileMetadata(const std::vector<TaskFunctionIR> &functions){
    if(functions.empty()||functions.size()>nexrt::maximumTaskProfileCodeSites)
      throw Error("E_PROFILE_INIT","task profile reachable site count exceeds the bounded registry");
    struct Site {std::array<std::string,3> strings;int64_t line;};std::vector<Site> metadata;
    size_t textBytes=0;
    for(const auto &ir:functions){
      const auto &f=p.function(ir.name);auto file=p.location(f.span),content=hash(json(canonical(f),false));
      for(const auto &text:{f.name,file,content}){
        if(text.size()+1>nexrt::maximumTaskProfileCodeTextBytes-textBytes)
          throw Error("E_PROFILE_INIT","task profile immutable site text exceeds the bounded registry",f.span);
        textBytes+=text.size()+1;
      }
      metadata.push_back({{rawGlobal(f.name),rawGlobal(file),rawGlobal(content)},int64_t(f.span.line)});
    }
    auto siteType=std::string("!llvm.struct<(!llvm.ptr, !llvm.ptr, !llvm.ptr, i64)>");
    auto arrayType="!llvm.array<"+std::to_string(metadata.size())+" x "+siteType+">";
    taskProfileTable="nex_task_profile_sites_"+std::to_string(serial++);
    globals<<"  llvm.mlir.global private constant @"<<taskProfileTable<<"() : "<<arrayType<<" {\n"
      <<"    %p0 = llvm.mlir.undef : "<<arrayType<<"\n";
    unsigned n=1;std::string array="%p0";
    for(size_t i=0;i<metadata.size();++i){
      auto site="%p"+std::to_string(n++);globals<<"    "<<site<<" = llvm.mlir.undef : "<<siteType<<"\n";
      for(size_t field=0;field<3;++field){auto pointer="%p"+std::to_string(n++),next="%p"+std::to_string(n++);
        globals<<"    "<<pointer<<" = llvm.mlir.addressof @"<<metadata[i].strings[field]<<" : !llvm.ptr\n"
          <<"    "<<next<<" = llvm.insertvalue "<<pointer<<", "<<site<<"["<<field<<"] : "<<siteType<<"\n";site=next;
      }
      auto line="%p"+std::to_string(n++),complete="%p"+std::to_string(n++),next="%p"+std::to_string(n++);
      globals<<"    "<<line<<" = llvm.mlir.constant("<<metadata[i].line<<" : i64) : i64\n"
        <<"    "<<complete<<" = llvm.insertvalue "<<line<<", "<<site<<"[3] : "<<siteType<<"\n"
        <<"    "<<next<<" = llvm.insertvalue "<<complete<<", "<<array<<"["<<i<<"] : "<<arrayType<<"\n";array=next;
      auto reference="nex_task_profile_element_"+std::to_string(serial++);
      globalElements.emplace(reference,GlobalElement{taskProfileTable,arrayType,i});taskProfileSites.emplace(functions[i].name,reference);
    }
    globals<<"    llvm.return "<<array<<" : "<<arrayType<<"\n  }\n";
  }
  using MetadataField=std::variant<std::string,int64_t>;
  std::string metadataArray(const std::string &prefix,const std::string &recordType,const std::vector<std::vector<MetadataField>> &rows){
    if(rows.empty())return {};
    auto name=prefix+std::to_string(serial++),type="!llvm.array<"+std::to_string(rows.size())+" x "+recordType+">";
    globals<<"  llvm.mlir.global private constant @"<<name<<"() : "<<type<<" {\n    %d0 = llvm.mlir.undef : "<<type<<"\n";
    unsigned n=1;std::string array="%d0";
    for(size_t row=0;row<rows.size();++row){
      auto record="%d"+std::to_string(n++);globals<<"    "<<record<<" = llvm.mlir.undef : "<<recordType<<"\n";
      for(size_t column=0;column<rows[row].size();++column){
        auto value="%d"+std::to_string(n++),next="%d"+std::to_string(n++);
        if(auto pointer=std::get_if<std::string>(&rows[row][column])){
          if(pointer->empty())globals<<"    "<<value<<" = llvm.mlir.zero : !llvm.ptr\n";
          else globals<<"    "<<value<<" = llvm.mlir.addressof @"<<*pointer<<" : !llvm.ptr\n";
        }else globals<<"    "<<value<<" = llvm.mlir.constant("<<std::get<int64_t>(rows[row][column])<<" : i64) : i64\n";
        globals<<"    "<<next<<" = llvm.insertvalue "<<value<<", "<<record<<"["<<column<<"] : "<<recordType<<"\n";record=next;
      }
      auto next="%d"+std::to_string(n++);globals<<"    "<<next<<" = llvm.insertvalue "<<record<<", "<<array<<"["<<row<<"] : "<<type<<"\n";array=next;
    }
    globals<<"    llvm.return "<<array<<" : "<<type<<"\n  }\n";return name;
  }
  void taskDebugMetadata(const std::vector<TaskFunctionIR> &functions){
    std::vector<std::vector<MetadataField>> codes;
    for(const auto &ir:functions){
      const auto &function=p.function(ir.name);
      auto description=taskDebugFunctionMetadata(p,function,ir,p.location(function.span));
      std::vector<std::vector<MetadataField>> bindings,points;std::vector<int64_t> visible;
      for(const auto &value:*description.getArray("bindings")){const auto &binding=*value.getAsObject();
        bindings.push_back({*binding.getInteger("id"),rawGlobal(binding.getString("name")->str()),rawGlobal(binding.getString("type")->str()),*binding.getInteger("slot"),*binding.getInteger("scope")});
      }
      for(const auto &value:*description.getArray("points")){const auto &point=*value.getAsObject();auto begin=visible.size();
        for(const auto &id:*point.getArray("visible"))visible.push_back(*id.getAsInteger()-1);
        points.push_back({rawGlobal(point.getString("site")->str()),*point.getInteger("pc"),*point.getInteger("line"),*point.getInteger("column"),
          *point.getInteger("begin"),*point.getInteger("end"),*point.getInteger("kind"),int64_t(begin),int64_t(visible.size()-begin)});
      }
      auto pointArray=metadataArray("nex_task_debug_points_","!llvm.struct<(!llvm.ptr, i64, i64, i64, i64, i64, i64, i64, i64)>",points);
      auto bindingArray=metadataArray("nex_task_debug_bindings_","!llvm.struct<(i64, !llvm.ptr, !llvm.ptr, i64, i64)>",bindings);
      auto visibility=visible.empty()?std::string{}:taskArray(visible);
      codes.push_back({taskCodes.at(ir.name),rawGlobal(ir.name),rawGlobal(p.location(function.span)),rawGlobal(hash(p.definition(function))),rawGlobal(hash(json(canonical(function),false))),
        pointArray,bindingArray,visibility,int64_t(points.size()),int64_t(bindings.size()),int64_t(visible.size()),int64_t(ir.slots.size())});
    }
    taskDebugTable=metadataArray("nex_task_debug_codes_","!llvm.struct<(!llvm.ptr, !llvm.ptr, !llvm.ptr, !llvm.ptr, !llvm.ptr, !llvm.ptr, !llvm.ptr, !llvm.ptr, i64, i64, i64, i64)>",codes);
  }
  void selectFunction(const Function &function){
    selectedFunction=&function;
    siteDescriptions.clear();pathSites.clear();
    auto content=hash(json(canonical(function),false)),source=hash(p.definition(function)),key=content+source;
    auto entry=functionGlobals.find(key);
    if(entry==functionGlobals.end())entry=functionGlobals.emplace(key,structureGlobal("nex_site_function_",{rawGlobal(content),rawGlobal(source),rawGlobal(NEX_BUILD_ID)})).first;
    for(const auto &op:operationTree(p,function)){
      pathSites[op.path]=op.site;
      siteDescriptions.emplace(op.site,SiteDescription{entry->second,op.site,op.kind,int64_t(op.span.begin)-int64_t(function.span.begin),int64_t(op.span.end)-int64_t(function.span.begin)});
    }
    activeSite=pathSites.at("body");
  }
  Value siteAddress(const SiteDescription &site,Span span){
    auto key=site.function+site.site;auto entry=siteGlobals.find(key);
    if(entry==siteGlobals.end())entry=siteGlobals.emplace(key,structureGlobal("nex_site_",{site.function,rawGlobal(site.site),rawGlobal(site.kind)},{site.begin,site.end})).first;
    auto n=fresh();line(n+" = llvm.mlir.addressof @"+entry->second+" : !llvm.ptr",span);return {n,Type::Str};
  }
  struct SiteScope {std::string &value,old;SiteScope(std::string &value,std::string next):value(value),old(value){value=std::move(next);}~SiteScope(){value=std::move(old);}};
  std::string fresh(){return "%v"+std::to_string(serial++);}
  std::string label(){return "b"+std::to_string(serial++);}
  std::string loc(Span s)const{if(prologue){s.line=0;s.column=0;}return debug.location(s,prologue?"":activeSite);}
  void line(const std::string &s,Span span){out<<"    "<<s<<loc(span)<<"\n";}
  void blockLabel(const std::string &s){out<<"  ^"<<s<<":\n";}
  Value constant(int64_t value,Type type,Span span){
    auto n=fresh();line(n+" = arith.constant "+std::to_string(value)+" : "+ty(type),span);return {n,type};
  }
  Value null(Type type,Span span){auto n=fresh();line(n+" = llvm.mlir.zero : !llvm.ptr",span);return {n,type};}
  Value call(const std::string &name,const std::vector<Value> &args,Type result,Span span){
    auto operandsWithSite=args;auto target=name;
    if(runtimeCalls.contains(name)){
      auto site=siteDescriptions.find(activeSite);if(site==siteDescriptions.end())throw Error("E_INTERNAL","native runtime call has no checked operation site",span);
      operandsWithSite.push_back(siteAddress(site->second,span));target+="_at";
    }
    std::string operands,types;
    for(const auto &a:operandsWithSite){if(!operands.empty()){operands+=", ";types+=", ";}operands+=a.name;types+=ty(a.type);}
    auto n=result==Type::Unit?"":fresh();
    line((n.empty()?"":n+" = ")+"func.call @"+target+"("+operands+") : ("+types+") -> "+ty(result),span);return {n,result};
  }
  Value checkedInteger(const std::string &operation,Value a,Value b,Span span){
    // Successful integer arithmetic stays in SSA. Only the failure edge passes
    // diagnostic metadata to the unchanged checked runtime helper.
    auto bad=label(),good=label();Value result,invalid;
    bool negate=operation=="neg";
    if(operation=="add"||operation=="sub"||operation=="mul"||negate){
      auto intrinsic=negate?"sub":operation;auto pair=fresh(),value=fresh(),overflow=fresh();
      std::string structure="!llvm.struct<(i64, i1)>";
      line(pair+" = \"llvm.intr.s"+intrinsic+".with.overflow\"("+a.name+", "+b.name+") : (i64, i64) -> "+structure,span);
      line(value+" = llvm.extractvalue "+pair+"[0] : "+structure,span);
      line(overflow+" = llvm.extractvalue "+pair+"[1] : "+structure,span);
      result={value,Type::I64};invalid={overflow,Type::Bool};
    }else{
      auto zero=equalScalar(b,constant(0,Type::I64,span),span);
      auto minimum=equalScalar(a,constant(std::numeric_limits<int64_t>::min(),Type::I64,span),span);
      auto minusOne=equalScalar(b,constant(-1,Type::I64,span),span);auto corner=fresh();
      line(corner+" = arith.andi "+minimum.name+", "+minusOne.name+" : i1",span);
      if(operation=="div"){
        auto error=fresh();line(error+" = arith.ori "+zero.name+", "+corner+" : i1",span);invalid={error,Type::Bool};
      }else{
        // LLVM srem is undefined for MIN/-1. Language remainder is exactly zero;
        // selecting divisor one makes that case defined before optimization.
        auto one=constant(1,Type::I64,span);auto divisor=fresh();line(divisor+" = arith.select "+corner+", "+one.name+", "+b.name+" : i64",span);
        b={divisor,Type::I64};invalid=zero;
      }
    }
    line("cf.cond_br "+invalid.name+", ^"+bad+", ^"+good,span);
    blockLabel(bad);
    if(negate)call("nex_neg",{b,constant(span.line,Type::I64,span)},Type::I64,span);
    else call("nex_"+operation,{a,b,constant(span.line,Type::I64,span)},Type::I64,span);
    line("llvm.unreachable",span);blockLabel(good);
    if(operation=="div"||operation=="mod"){
      auto value=fresh();line(value+(operation=="div"?" = arith.divsi ":" = arith.remsi ")+a.name+", "+b.name+" : i64",span);result={value,Type::I64};
    }
    return result;
  }
  Value asI64(Value v,Span span){if(v.type==Type::I64)return v;auto n=fresh();line(n+(v.type==Type::F64?" = arith.bitcast ":" = arith.extui ")+v.name+" : "+ty(v.type)+" to i64",span);return {n,Type::I64};}
  Value asBool(Value v,Span span){auto n=fresh();line(n+" = arith.trunci "+v.name+" : i64 to i1",span);return {n,Type::Bool};}
  Value fromScalar(Value v,Type type,Span span){if(type==Type::Bool)return asBool(v,span);if(type!=Type::F64)return v;auto n=fresh();line(n+" = arith.bitcast "+v.name+" : i64 to f64",span);return {n,type};}
  void release(Value v,Span span){if(v.type.heap())call("nex_release",{v},Type::Unit,span);}
  Value lookup(const std::string &name){
    for(auto i=scopes.rbegin();i!=scopes.rend();++i)if(i->contains(name))return i->at(name);
    throw Error("E_INTERNAL","missing checked local");
  }
  Value load(Value v,Span span,bool retain=true){
    if(v.address){
      auto n=fresh();
      if(auto it=narrowSlots.find(v.name);it!=narrowSlots.end()){
        const auto &t=it->second;
        auto raw=fresh(),width=slotWidth(t);
        const std::string extend=t.name=="u8"?"extui":t.name=="i32"?"extsi":"extf";
        line(raw+" = llvm.load "+v.name+" : !llvm.ptr -> "+width,span);
        line(n+" = arith."+extend+" "+raw+" : "+width+" to "+ty(t),span);
      }else line(n+" = llvm.load "+v.name+" : !llvm.ptr -> "+ty(v.type),span);
      v={n,v.type};
    }
    if(retain&&v.type.heap())return call("nex_retain",{v},v.type,span);return v;
  }
  void writeSlot(Value value,const std::string &slot,Span span){
    if(auto it=narrowSlots.find(slot);it!=narrowSlots.end()){
      const auto &t=it->second;
      auto raw=fresh(),width=slotWidth(t);
      line(raw+(t.kind==Type::F64?" = arith.truncf ":" = arith.trunci ")+value.name+" : "+ty(t)+" to "+width,span);
      line("llvm.store "+raw+", "+slot+" : "+width+", !llvm.ptr",span);
    }else line("llvm.store "+value.name+", "+slot+" : "+ty(value.type)+", !llvm.ptr",span);
  }
  void store(Value value,const std::string &slot,Span span){
    if(value.type.heap()){
      if(exceptionPrototype)call("nex_owned_promote",{value,slotOwners.at(slot)},Type::Unit,span);
      release(load({slot,value.type,true},span,false),span);
    }writeSlot(value,slot,span);
  }
  void describeStorage(const std::string &name,Type type,Span span,const std::string &slot,unsigned argument=0){
    line("llvm.intr.dbg.declare "+debug.variable(name,type,span,argument,narrowSlots.contains(slot))+" = "+slot+" : !llvm.ptr",span);
  }
  std::string allocateSlot(Type type,Span span,bool local=false){
    auto count=constant(1,Type::I64,span);auto slot=fresh();
    const bool compact=local&&localValues&&type.narrow();
    if(compact)narrowSlots.emplace(slot,type);
    line(slot+" = llvm.alloca "+count.name+" x "+(compact?slotWidth(type):ty(type))+" : (i64) -> !llvm.ptr",span);return slot;
  }
  void cleanup(const std::map<std::string,Value> &scope,Span span){
    for(const auto &[name,value]:scope)if(value.address&&value.type.heap()){
      if(localWindows.contains(value.name)){
        call("nex_drop_window",{byteViews.at(value.name).data},Type::Unit,span);
        continue;
      }
      release(load(value,span,false),span);writeSlot(null(value.type,span),value.name,span);
    }
  }
  void cleanupAll(Span span){for(auto i=scopes.rbegin();i!=scopes.rend();++i)cleanup(*i,span);}
  void leaveOwned(Value kept,Span span){
    if(!ownedToken.name.empty())call("nex_owned_leave",{ownedToken,kept.type.heap()?kept:null(Type::Str,span)},Type::Unit,span);
  }
  void returnValue(Value value,Span span){
    if(!finalizers.empty()){
      auto frame=finalizers.back();
      auto savedScopes=scopes;auto savedOwners=exceptionOwners;auto savedCaught=caughtErrors;
      auto savedHandlers=handlers;auto savedFinalizers=finalizers;auto savedSlots=slotOwners;
      auto savedDebugScope=debug.scope;
      finalizers.pop_back();
      for(size_t i=scopes.size();i>frame.scopes;--i)cleanup(scopes[i-1],span);
      // Retain the pending return in the finalization owner, after dropping
      // all protected-expression temporaries and lexical locals.
      leaveExceptionOwners(frame.owners,value,span);
      scopes.resize(frame.scopes);exceptionOwners.resize(frame.owners);
      handlers.resize(frame.handlers);caughtErrors.resize(frame.caught);
      debug.scope=frame.debugScope;
      if(!emitFinalizer(frame.statement))returnValue(value,span);
      // A finalizer may have emitted an exceptional edge to an outer handler.
      // Preserve that liveness while restoring the other branch's lexical view.
      for(auto &saved:savedHandlers)for(const auto &current:handlers)
        if(saved.label==current.label)saved.used|=current.used;
      scopes=std::move(savedScopes);exceptionOwners=std::move(savedOwners);caughtErrors=std::move(savedCaught);
      handlers=std::move(savedHandlers);finalizers=std::move(savedFinalizers);slotOwners=std::move(savedSlots);
      debug.scope=std::move(savedDebugScope);
      return;
    }
    cleanupAll(span);if(exceptionPrototype)leaveExceptionOwners(0,value,span);else leaveOwned(value,span);
    if(profiling)call("nex_profile_leave",{},Type::Unit,span);
    if(wasm)call("nex_wasm_leave",{},Type::Unit,span);
    if(parallelEnabled)call("nex_parallel_leave",{},Type::Unit,span);
    line(value.type==Type::Unit?"func.return":"func.return "+value.name+" : "+ty(value.type),span);
  }
  bool emitFinalizer(const S &statement){
    if(++finalizerCopies>4096)throw Error("E_FINALLY_LIMIT","native finalization expansion exceeds4096 copies in one function",statement->span);
    return statements(statement->alternative);
  }
  Value rawBytes(const std::string &text,Span span){
    auto symbol=rawGlobal(text),n=fresh();
    line(n+" = llvm.mlir.addressof @"+symbol+" : !llvm.ptr",span);return {n,Type::Str};
  }
  Value text(const std::string &text,Span span){
    auto bytes=rawBytes(text,span);return call("nex_string_new",{bytes,constant(text.size(),Type::I64,span),constant(span.line,Type::I64,span)},Type::Str,span);
  }
  bool numericTarget(const std::string &name) const {
    return directFloats() && context->packed.contains(name);
  }
  bool returnsWords(const std::string &name) const {
    return directFloats() && context->records.outputs.contains(name);
  }
  bool borrowsProbe(const std::string &name) const {
    return directFloats() && context->records.probes.contains(name);
  }
  std::string allocateWords(const E &e){
    auto size=constant(numericWords(p,e->type),Type::I64,e->span);
    auto slot=fresh();
    line(slot+" = llvm.alloca "+size.name+" x i64 : (i64) -> !llvm.ptr",e->span);
    return slot;
  }
  void allocateNumeric(const E &e){numericSlots[e.get()]=allocateWords(e);}
  void allocateExpr(E e){
    if(!e)return;
    if(auto item=collectionPlan.operations.find(e.get());item!=collectionPlan.operations.end()){
      const auto &use=item->second;
      const auto width=std::max<int64_t>(1,use.layout.width);
      auto size=constant(width,Type::I64,e->span);
      auto slot=fresh();
      line(slot+" = llvm.alloca "+size.name+" x i64 : (i64) -> !llvm.ptr",e->span);
      localScratch.emplace(e.get(),slot);
      for(const auto &arg:{use.key,use.input})if(arg&&arg->type.heap())allocateNumeric(arg);
    }
    if(e->kind==Expr::Call){
      if(numericTarget(e->text)){
        for(const auto &arg:e->args)if(arg->type.heap())allocateNumeric(arg);
      }else if(borrowsProbe(e->text))allocateNumeric(e->args[1]);
      else if(returnsWords(e->text) && !numericSlots.contains(e.get()))
        outputSlots[e.get()]=allocateWords(e);
    }
    if(e->kind==Expr::Binary&&(e->text=="&&"||e->text=="||")){
      shortSlots[e.get()]=allocateSlot(Type::Bool,e->span);
    }
    if(e->kind==Expr::Match){
      auto subject=e->args[0]->type;auto slot=allocateSlot(subject,e->span);matchSlots[e.get()]=slot;if(subject.heap())writeSlot(null(subject,e->span),slot,e->span);
      if(e->type!=Type::Unit){auto result=allocateSlot(e->type,e->span);matchResults[e.get()]=result;if(e->type.heap())writeSlot(null(e->type,e->span),result,e->span);}
      for(auto arm:e->arms)visitPattern(arm->pattern,[&](P pattern){if(pattern->kind!=Pattern::Wildcard){auto slot=allocateSlot(pattern->type,pattern->span);patternSlots[pattern.get()]=slot;if(pattern->type.heap())writeSlot(null(pattern->type,pattern->span),slot,pattern->span);}});
    }
    for(auto a:e->args)allocateExpr(a);
  }
  void allocate(const std::vector<S> &body,bool inLoop=false){
    for(auto s:body){
      if(s->kind==Stmt::Let||s->kind==Stmt::Var){
        if(collectionPlan.unboxed.contains(s.get()) && !collectionPlan.operations.contains(s->expr.get()))
          allocateNumeric(s->expr);
        if(numericFunction && s->kind==Stmt::Var && s->type.kind==Type::List &&
           s->type.element->kind==Type::Record && s->expr->kind==Expr::List && s->expr->args.empty() &&
           numericWords(p,*s->type.element) && privateArray(p,*numericFunction,*s,context->readers))
          privateArrays.insert(s->name);
        if(numericFunction && numericSlots.size()<64 && s->kind==Stmt::Let &&
           s->type.kind==Type::Record && s->expr->kind==Expr::Call &&
           (returnsWords(s->expr->text) || flatConstructor(p,s->expr)) &&
           projectedOnly(numericFunction->body,s->name,context->packed,s.get(),
                         &p,&context->records,&privateArrays))allocateNumeric(s->expr);
        const bool readerItem=!readerAlias.empty() && s->expr->kind==Expr::Index &&
            s->expr->args[0]->kind==Expr::Name && s->expr->args[0]->text==readerAlias;
        if(numericFunction && (readerItem || numericSlots.size()<64) && s->kind==Stmt::Let && s->type.kind==Type::Record &&
           s->expr->kind==Expr::Index && s->expr->args[0]->kind==Expr::Name &&
           numericWords(p,s->type) &&
           projectedOnly(numericFunction->body,s->name,context->packed,s.get(),
                         &p,&context->records,&privateArrays)){
          allocateNumeric(s->expr);
          if(inLoop)rowCandidates.insert(s->expr->args[0]->text);
        }else if(numericFunction && !numericFunction->closure && inLoop && !readerItem &&
                 borrowedItems.size()<64 &&
                 s->kind==Stmt::Let && s->type.kind==Type::Record &&
                 s->expr->kind==Expr::Index && s->expr->args[0]->kind==Expr::Name &&
                 s->expr->args[0]->type.kind==Type::List &&
                 !privateArrays.contains(s->expr->args[0]->text) &&
                 (s->expr->args[1]->kind==Expr::Name || s->expr->args[1]->kind==Expr::Integer) &&
                 onlyRecordReads(p,*numericFunction,s->name,s.get(),context->records.views)){
          borrowedItems.insert(s.get());
        }
        auto n=allocateSlot(s->type,s->span,true);slots[s.get()]=n;
        if(s->type.heap())writeSlot(null(s->type,s->span),n,s->span);
      }

      if(s->kind==Stmt::Try){auto &entries=catchSlots[s.get()];for(int i=0;i<3;++i){auto slot=allocateSlot(Type::Str,s->span);writeSlot(null(Type::Str,s->span),slot,s->span);entries.push_back(slot);}}
      if(s->kind==Stmt::TypedTry){auto slot=allocateSlot(Type::Str,s->span);writeSlot(null(Type::Str,s->span),slot,s->span);catchSlots[s.get()]={slot};}
      if(s->kind==Stmt::CatchClause){auto &entries=catchSlots[s.get()];auto t=s->type==Type::Unknown?Type(Type::Str):s->type;auto slot=allocateSlot(t,s->span);if(t.heap())writeSlot(null(t,s->span),slot,s->span);entries.push_back(slot);if(s->type==Type::Unknown){auto message=allocateSlot(Type::Str,s->span);writeSlot(null(Type::Str,s->span),message,s->span);entries.push_back(message);}}

      if(s->kind==Stmt::Finally){auto slot=allocateSlot(Type::Str,s->span);writeSlot(null(Type::Str,s->span),slot,s->span);catchSlots[s.get()]={slot};}
      allocateExpr(s->expr);childBlocks(s,[&](const auto &body){allocate(body,inLoop || s->kind==Stmt::While);});
    }
  }
  Value get(Value base,Value index,Type result,Span span,bool owned=true){
    auto value=call(result.heap()?"nex_collection_get_heap":"nex_collection_get_i64",{base,index,constant(span.line,Type::I64,span)},result.heap()?result:Type(Type::I64),span);
    if(owned)release(base,span);return fromScalar(value,result,span);
  }
  void patternBranch(Value condition,const std::string &failure,Span span){auto yes=label();line("cf.cond_br "+condition.name+", ^"+yes+", ^"+failure,span);blockLabel(yes);}
  Value equalScalar(Value a,Value b,Span span){auto value=fresh();line(value+" = arith.cmpi eq, "+a.name+", "+b.name+" : "+ty(a.type),span);return {value,Type::Bool};}
  void pattern(P p,Value input,const std::string &failure){
    auto span=p->span;if(p->kind==Pattern::Wildcard){release(input,span);return;}
    auto slot=Value{patternSlots.at(p.get()),p->type,true};setSlotOwner(slot.name);store(input,slot.name,span);if(p->kind==Pattern::Binding)return;
    auto value=load(slot,span,false);
    if(p->kind==Pattern::Integer||p->kind==Pattern::Boolean){patternBranch(equalScalar(value,constant(p->number,p->type,span),span),failure,span);return;}
    if(p->kind==Pattern::String){auto literal=text(p->text,span);auto same=asBool(call("nex_heap_equal",{value,literal},Type::I64,span),span);release(literal,span);patternBranch(same,failure,span);return;}
    if(p->kind==Pattern::List)patternBranch(equalScalar(call("nex_length",{value},Type::I64,span),constant(p->args.size(),Type::I64,span),span),failure,span);
    else if(p->type.kind==Type::Result)patternBranch(equalScalar(call("nex_is_ok",{value},Type::I64,span),constant(p->ordinal,Type::I64,span),span),failure,span);
    else if(this->p.structure(p->type.name).enumeration){auto tag=call("nex_enum_tag",{value,constant(this->p.structure(p->type.name).variants.size(),Type::I64,span),constant(span.line,Type::I64,span)},Type::I64,span);patternBranch(equalScalar(tag,constant(p->ordinal,Type::I64,span),span),failure,span);}
    for(size_t i=0;i<p->args.size();++i){auto child=p->args[i];if(child->kind==Pattern::Wildcard)continue;Value field;
      if(p->type.kind==Type::Result){if(p->ordinal){field=call(child->type.heap()?"nex_unwrap_heap":"nex_unwrap_i64",{value,constant(span.line,Type::I64,span)},child->type.heap()?child->type:Type(Type::I64),span);field=fromScalar(field,child->type,span);}else field=call("nex_error_text",{value,constant(i==1,Type::I64,span)},Type::Str,span);}
      else field=get(load(slot,span),constant(i,Type::I64,span),child->type,span);
      pattern(child,field,failure);
    }
  }
  std::pair<Value,bool> matching(E e){
    auto subject=Value{matchSlots.at(e.get()),e->args[0]->type,true};setSlotOwner(subject.name);store(expression(e->args[0]),subject.name,e->span);
    scopes.emplace_back();scopes.back()["$match"]=subject;
    Value output;if(e->type!=Type::Unit){output={matchResults.at(e.get()),e->type,true};setSlotOwner(output.name);scopes.back()["$result"]=output;}
    auto end=label();bool all=true;auto parentScope=debug.scope;
    for(size_t i=0;i<e->arms.size();++i){auto arm=e->arms[i];auto failure=label(),next=label();scopes.emplace_back();debug.scope=debug.block(arm->span);SiteScope site(activeSite,sites.at(arm.get()));
      visitPattern(arm->pattern,[&](P p){if(p->kind!=Pattern::Wildcard){auto slot=patternSlots.at(p.get());scopes.back()[p->kind==Pattern::Binding?p->text:"$pattern"+slot]={slot,p->type,true};}});
      pattern(arm->pattern,load(subject,arm->span),failure);
      visitPattern(arm->pattern,[&](P p){if(p->kind==Pattern::Binding)describeStorage(p->text,p->type,p->span,patternSlots.at(p.get()));});
      if(arm->guard)patternBranch(expression(e->args[arm->guard]),failure,arm->span);
      bool returns=false;if(e->statementMatch)returns=statements(arm->body,false);else {auto value=expression(e->args[arm->value]);if(e->type!=Type::Unit)store(value,output.name,arm->span);cleanup(scopes.back(),arm->span);}
      all=all&&returns;if(!returns)line("cf.br ^"+end,arm->span);
      bool canFail=bool(arm->guard);visitPattern(arm->pattern,[&](P p){if(p->kind==Pattern::Integer||p->kind==Pattern::Boolean||p->kind==Pattern::String||p->kind==Pattern::List||(p->kind==Pattern::Constructor&&(p->type.kind==Type::Result||this->p.structure(p->type.name).enumeration)))canFail=true;});
      if(canFail){blockLabel(failure);cleanup(scopes.back(),arm->span);if(i+1<e->arms.size()){line("cf.br ^"+next,arm->span);blockLabel(next);}else{call("nex_match_fail",{constant(arm->span.line,Type::I64,arm->span)},Type::Unit,arm->span);line("llvm.unreachable",arm->span);}}
      scopes.pop_back();debug.scope=parentScope;
    }
    Value result{"",Type::Unit};if(!all){blockLabel(end);if(e->type!=Type::Unit)result=load(output,e->span);cleanup(scopes.back(),e->span);}scopes.pop_back();return {result,all};
  }
  bool directFloats() const {return context && context->numericApplication;}

  // Binary64 values enter arithmetic finite and with a canonical +0.
  // Adding less than half an ulp at DBL_MAX cannot round to infinity.
  // Sums/differences are integral multiples of the least subnormal, so a
  // zero result is exact and positive in round-to-nearest. Positive factors
  // in (1/2,1] also cannot round a negative subnormal to negative zero.
  static bool finiteByConstruction(const std::string &op,const E &e){
    constexpr uint64_t halfUlpAtMax=uint64_t(970+1023)<<52;
    constexpr uint64_t half=UINT64_C(0x3fe0000000000000);
    constexpr uint64_t one=UINT64_C(0x3ff0000000000000);
    constexpr uint64_t two=UINT64_C(0x4000000000000000);
    for(size_t i=0;i<2;++i){
      const auto &operand=e->args[i];
      if(operand->kind!=Expr::Floating)continue;
      auto bits=uint64_t(operand->number);
      if((op=="add"||op=="sub") && (bits&INT64_MAX)<halfUlpAtMax)return true;
      if(op=="mul" && bits>half && bits<=one)return true;
      if(op=="div" && i==1 && bits>=one && bits<two)return true;
    }
    return false;
  }

  // Ordered |x| < infinity rejects both NaNs and infinities. Keep the
  // check in FP registers on targets that can compare directly.
  std::string finiteFloats(const std::string &value,bool pair,Span span){
    std::string type=pair?"vector<2xf64>":"f64";
    std::string limit=pair?"dense<0x7FF0000000000000>":"0x7FF0000000000000";
    auto magnitude=fresh(),infinity=fresh(),finite=fresh();
    line(magnitude+" = llvm.intr.fabs("+value+") : ("+type+") -> "+type,span);
    line(infinity+" = arith.constant "+limit+" : "+type,span);
    line(finite+" = arith.cmpf olt, "+magnitude+", "+infinity+" : "+type,span);
    if(!pair)return finite;
    auto flags=fresh(),both=fresh(),ok=fresh();
    line(flags+" = llvm.bitcast "+finite+" : vector<2xi1> to i2",span);
    line(both+" = arith.constant -1 : i2",span);
    line(ok+" = arith.cmpi eq, "+flags+", "+both+" : i2",span);
    return ok;
  }
  // Only multiplication and division can produce -0 from canonical
  // operands. Adding +0 under round-to-nearest preserves all other finite
  // bit patterns, including subnormals. No fast-math flags or contraction.
  std::string canonicalFloat(const std::string &value,const std::string &op,bool pair,Span span){
    if(op!="mul" && op!="div")return value;
    std::string type=pair?"vector<2xf64>":"f64";
    std::string literal=pair?"dense<0.0>":"0.0";
    auto zero=fresh(),canonical=fresh();
    line(zero+" = arith.constant "+literal+" : "+type,span);
    line(canonical+" = arith.addf "+value+", "+zero+" : "+type,span);
    return canonical;
  }
  // Only used inside the standalone application's default floating environment.
  // Replay non-finite operations in the runtime for the original diagnostic.
  Value checkedFloat(const std::string &op,Value a,Value b,const E &e){
    auto span=e->span;
    auto answer=fresh();
    line(answer+" = arith."+op+"f "+a.name+", "+b.name+" : f64",span);
    if(finiteByConstruction(op,e))return {answer,Type::F64};
    auto ok=finiteFloats(answer,false,span);
    auto slow=label(),done=label();
    line("cf.cond_br "+ok+", ^"+done+", ^"+slow,span);
    blockLabel(slow);
    call("nex_f64_"+op,{a,b,constant(span.line,Type::I64,span)},Type::F64,span);
    line("llvm.unreachable",span);
    blockLabel(done);
    return {canonicalFloat(answer,op,false,span),Type::F64};
  }
  // A true min/max over canonical finite operands can use the LLVM
  // intrinsic. Equal operands have the same bits, including zero.
  std::string extreme(const std::string &name)const{
    auto found=context->selectors.find(name);
    if(found==context->selectors.end())return {};
    const auto &s=found->second;
    if(s.left==s.right || s.yes==s.no ||
       (s.predicate!=">" && s.predicate!=">=" && s.predicate!="<" && s.predicate!="<="))return {};
    return (s.yes==s.left)==(s.predicate.front()=='>')?"maxnumf":"minnumf";
  }
  // Only adjacent, independent bindings in a private scalar leaf. Inputs
  // are registers or fields in already checked word arrays. There is one
  // potentially trapping operation per lane, with no intervening effects.
  bool pairShape(const E &a,const E &b,const std::string &first,unsigned &ops)const{
    if(a->type!=Type::F64 || b->type!=Type::F64)return false;
    auto input=[&](E e){
      if(e->kind==Expr::Floating)return true;
      while(e->kind==Expr::Field)e=e->args[0];
      return e->kind==Expr::Name && e->text!=first;
    };
    if(input(a) && input(b))return true;
    if(a->kind!=b->kind || a->text!=b->text || a->args.size()!=2 || b->args.size()!=2)return false;
    if(a->kind==Expr::Binary){
      if(++ops>1 || (a->text!="+" && a->text!="-" && a->text!="*" && a->text!="/"))return false;
    }else if(a->kind!=Expr::Call || extreme(a->text).empty())return false;
    return pairShape(a->args[0],b->args[0],first,ops) && pairShape(a->args[1],b->args[1],first,ops);
  }
  std::string joinPair(Value left,Value right,Span span){
    auto undef=fresh(),first=fresh(),both=fresh();
    auto put=[&](const std::string &dest,const std::string &src,Value scalar,int lane){
      auto index=constant(lane,Type::I64,span);
      line(dest+" = llvm.insertelement "+scalar.name+", "+src+"["+index.name+" : i64] : vector<2xf64>",span);
    };
    line(undef+" = llvm.mlir.undef : vector<2xf64>",span);
    put(first,undef,left,0);put(both,first,right,1);
    return both;
  }
  Value pairLane(const std::string &pair,int lane,Span span){
    auto index=constant(lane,Type::I64,span);
    auto value=fresh();
    line(value+" = llvm.extractelement "+pair+"["+index.name+" : i64] : vector<2xf64>",span);
    return {value,Type::F64};
  }
  std::string emitPair(const E &a,const E &b){
    if(a->kind!=Expr::Call && a->kind!=Expr::Binary){
      auto x=expression(a);
      auto y=expression(b);
      return joinPair(x,y,a->span);
    }
    auto left=emitPair(a->args[0],b->args[0]);
    auto right=emitPair(a->args[1],b->args[1]);
    SiteScope site(activeSite,sites.at(a.get()));
    auto result=fresh();
    auto span=a->span;
    if(a->kind==Expr::Call){
      line(result+" = arith."+extreme(a->text)+" "+left+", "+right+" : vector<2xf64>",span);
      return result;
    }
    static const std::map<std::string,std::string> arithmetic={{"+","add"},{"-","sub"},{"*","mul"},{"/","div"}};
    const auto &op=arithmetic.at(a->text);
    line(result+" = arith."+op+"f "+left+", "+right+" : vector<2xf64>",span);
    auto ok=finiteFloats(result,true,span);
    auto slow=label(),done=label();
    line("cf.cond_br "+ok+", ^"+done+", ^"+slow,span);
    blockLabel(slow);
    // At least one lane is non-finite. Replay just the arithmetic in
    // source order at the original sites. No input expression runs twice.
    for(int i=0;i<2;++i){
      const auto &expr=i?b:a;
      SiteScope lane(activeSite,sites.at(expr.get()));
      auto at=expr->span;
      call("nex_f64_"+op,{pairLane(left,i,at),pairLane(right,i,at),
           constant(at.line,Type::I64,at)},Type::F64,at);
    }
    line("llvm.unreachable",span);
    blockLabel(done);
    return canonicalFloat(result,op,true,span);
  }
  bool emitPairedBindings(const S &a,const S &b){
    if(a->type.narrow()||b->type.narrow())return false;
    if(a->kind!=Stmt::Let || b->kind!=Stmt::Let || !numericFunction ||
       !context->leaves.contains(numericFunction->name))return false;
    unsigned operations=0;
    if(!pairShape(a->expr,b->expr,a->name,operations) || !operations)return false;
    auto pair=emitPair(a->expr,b->expr);
    for(int i=0;i<2;++i){
      const auto &s=i?b:a;
      SiteScope site(activeSite,sites.at(s.get()));
      auto slot=slots.at(s.get());
      setSlotOwner(slot);
      store(pairLane(pair,i,s->span),slot,s->span);
      debug.scope=debug.block(s->span);
      describeStorage(s->name,s->type,s->span,slot);
      scopes.back()[s->name]={slot,s->type,true};
    }
    return true;
  }
  Value compareFloat(const std::string &op,Value a,Value b,Span span){
    static const std::map<std::string,std::string> predicates{
      {"==","oeq"},{"!=","one"},{"<","olt"},{"<=","ole"},{">","ogt"},{">=","oge"}};
    auto value=fresh();
    line(value+" = arith.cmpf "+predicates.at(op)+", "+a.name+", "+b.name+" : f64",span);
    return {value,Type::Bool};
  }
  // Lower a complete for-in count to a straight reduction. The generated
  // iteration binding guarantees one bounded index per snapshot element.
  // Count starts at zero and grows by at most one on each iteration, so
  // neither the count nor the index can overflow i64. No arithmetic inside
  // the predicate is speculated. LLVM chooses vector width and the tail.
  void tryCountLoop(const Function &f){
    if(f.foreign || f.closure || f.sourceRequires || f.sourceEnsures || !f.effects.empty() ||
       f.body.size()!=3 || f.result!=Type(Type::I64) || f.params.size()!=2 ||
       f.params[0].type.kind!=Type::List ||
       (f.params[1].type!=Type::F64 && f.params[1].type!=Type::I64))return;
    const auto &counter=f.body[0],&scope=f.body[1],&ret=f.body[2];
    auto name=[](const E &e,const std::string &n){return e && e->kind==Expr::Name && e->text==n;};
    auto literal=[](const E &e,int n){return e && e->kind==Expr::Integer && e->number==n;};
    if(counter->kind!=Stmt::Var || counter->type!=Type(Type::I64) || !literal(counter->expr,0) ||
       ret->kind!=Stmt::Return || !name(ret->expr,counter->name) ||
       scope->kind!=Stmt::If || scope->expr->kind!=Expr::Boolean || !scope->expr->number ||
       !scope->alternative.empty() || scope->body.size()!=3)return;
    const auto &snapshot=scope->body[0],&loop=scope->body[2];
    if(snapshot->kind!=Stmt::Let || !name(snapshot->expr,f.params[0].name) ||
       loop->kind!=Stmt::While || loop->body.size()!=3)return;
    const auto &item=loop->body[0],&branch=loop->body[2];
    if(!item->iterationBinding || branch->kind!=Stmt::If ||
       branch->body.size()!=1 || !branch->alternative.empty())return;
    const auto &increment=branch->body[0];
    if(increment->kind!=Stmt::Assign || increment->name!=counter->name ||
       increment->expr->kind!=Expr::Binary || increment->expr->text!="+" ||
       !name(increment->expr->args[0],counter->name) || !literal(increment->expr->args[1],1))return;
    const auto &cmp=branch->expr;
    if(cmp->kind!=Expr::Binary || cmp->type!=Type::Bool ||
       cmp->args[0]->type!=f.params[1].type || !name(cmp->args[1],f.params[1].name) ||
       std::set<std::string>{f.params[0].name,f.params[1].name,counter->name,item->name}.size()!=4)return;
    auto source=cmp->args[0];
    unsigned offset=0;
    if(source->kind==Expr::Field && item->type.kind==Type::Record){
      const auto &fields=p.structure(item->type.name).fields;
      for(int64_t i=0;i<source->number;++i)offset+=numericWords(p,fields.at(i).type);
      source=source->args[0];
    }
    const unsigned width=numericWords(p,item->type);
    if(!width || offset>=width || !name(source,item->name))return;
    static const std::map<std::string,std::string> predicates={
      {"==","eq"},{"!=","ne"},{"<","slt"},{"<=","sle"},{">","sgt"},{">=","sge"}};
    if(!predicates.contains(cmp->text))return;

    auto span=scope->span;
    SiteScope site(activeSite,sites.at(scope.get()));
    auto number=[&](int64_t n){return constant(n,Type::I64,span);};
    auto zero=number(0),one=number(1),stride=number(width),field=number(1+offset);
    auto rows=call("nex_numeric_rows",{lookup(f.params[0].name),stride},Type::Str,span);
    auto count=load({rows.name,Type::I64,true},span,false);
    auto valid=fresh(),start=label(),body=label(),fallback=label(),done=label();
    line(valid+" = arith.cmpi ugt, "+count.name+", "+zero.name+" : i64",span);
    line("cf.cond_br "+valid+", ^"+start+", ^"+fallback,span);
    blockLabel(start);
    line("cf.br ^"+body+"("+zero.name+", "+zero.name+" : i64, i64)",span);
    auto index=fresh(),hits=fresh(),base=fresh(),pos=fresh(),ptr=fresh();
    blockLabel(body+"("+index+" : i64, "+hits+" : i64)");
    line(base+" = arith.muli "+index+", "+stride.name+" : i64",span);
    line(pos+" = arith.addi "+base+", "+field.name+" : i64",span);
    line(ptr+" = llvm.getelementptr "+rows.name+"["+pos+"] : (!llvm.ptr, i64) -> !llvm.ptr, i64",span);
    auto word=load({ptr,Type::I64,true},span,false);
    auto limit=lookup(f.params[1].name);
    Value match;
    if(limit.type==Type::F64)match=compareFloat(cmp->text,fromScalar(word,Type::F64,span),limit,cmp->span);
    else{
      match={fresh(),Type::Bool};
      line(match.name+" = arith.cmpi "+predicates.at(cmp->text)+", "+word.name+", "+limit.name+" : i64",cmp->span);
    }
    auto total=fresh(),next=fresh(),again=fresh();
    line(total+" = arith.addi "+hits+", "+asI64(match,span).name+" : i64",span);
    line(next+" = arith.addi "+index+", "+one.name+" : i64",span);
    line(again+" = arith.cmpi ult, "+next+", "+count.name+" : i64",span);
    line("cf.cond_br "+again+", ^"+body+"("+next+", "+total+" : i64, i64), ^"+done,span);
    blockLabel(done);
    returnValue({total,Type::I64},ret->span);
    // Empty or unavailable view. The ordinary loop handles both cases.
    blockLabel(fallback);
  }
  // Resolve a chain of projections into its stack offset. No evaluation is
  // skipped here: the only possible base is an already initialized binding.
  std::optional<Value> numericAddress(const E &e){
    if(e->kind==Expr::Name){
      auto value=lookup(e->text);
      if(numericBindings.contains(value.name))return value;
      return {};
    }
    if(e->kind!=Expr::Field)return {};
    auto parent=numericAddress(e->args[0]);
    if(!parent)return {};
    const auto &record=p.structure(parent->type.name);
    unsigned offset=0;
    for(int64_t i=0;i<e->number;++i)offset+=numericWords(p,record.fields.at(i).type);
    auto address=fresh();
    line(address+" = llvm.getelementptr "+parent->name+"["+std::to_string(offset)+
         "] : (!llvm.ptr) -> !llvm.ptr, i64",e->span);
    return Value{address,e->type};
  }
  std::string wordAddress(const std::string &base,size_t index,Span span){
    if(!index)return base;
    auto field=fresh();
    line(field+" = llvm.getelementptr "+base+"["+std::to_string(index)+
         "] : (!llvm.ptr) -> !llvm.ptr, i64",span);
    return field;
  }
  // The destination is fresh storage, disjoint from all inputs. Evaluate
  // fields once, in checked source order, and expose them only after success.
  void constructWords(const E &ctor,const std::string &destination){
    SiteScope site(activeSite,sites.at(ctor.get()));
    for(size_t i=0;i<ctor->args.size();++i){
      const auto &arg=ctor->args[i];
      auto field=asI64(expression(arg),arg->span);
      writeSlot(field,wordAddress(destination,i,arg->span),arg->span);
    }
  }
  Value boxedRecord(const std::string &typeName,Type type,const std::vector<Value> &fields,Span span){
    const auto &record=p.structure(typeName);
    auto c=[&](int64_t n){return constant(n,Type::I64,span);};
    auto result=call("nex_record_new",{c(record.fields.size())},type,span);
    auto name=rawBytes(record.name,span);
    call("nex_record_name",{result,name,c(record.name.size())},Type::Unit,span);
    for(size_t i=0;i<fields.size();++i){
      const auto &label=record.fields[i].name;
      auto pointer=rawBytes(label,span);
      call("nex_record_field_name",{result,c(i),pointer,c(label.size())},Type::Unit,span);
      if(fields[i].type.heap())call("nex_record_init_heap",{result,c(i),fields[i]},Type::Unit,span);
      else call("nex_record_init_i64",{result,c(i),asI64(fields[i],span),c(scalarTag(fields[i].type))},Type::Unit,span);
    }
    return result;
  }
  // Private factories write into the first argument. A general expression
  // materialises an owned record at the escape point. A proven projection,
  // array append or private call reads the result words directly.
  Value factoryCall(const E &e,const std::string &destination,bool escaping){
    Value storage{destination,e->type};
    std::vector<Value> args{storage};
    const bool borrow=simpleBorrowedCall(e);
    for(const auto &a:e->args)
      args.push_back(borrow && a->type.heap()?load(lookup(a->text),a->span,false):expression(a));
    if(context->records.views.contains(e->text)){
      auto input=args[1];
      if(!recordViews.contains(input.name))
        args[1]=call("nex_numeric_view",{input},input.type,e->span);
      call(nativeSymbol(e->text),args,Type::Unit,e->span);
      if(!borrow)release(input,e->span);
    }else{
      call(nativeSymbol(e->text),args,Type::Unit,e->span);
      if(!borrow)for(size_t i=1;i<args.size();++i)release(args[i],e->span);
    }
    if(!escaping)return storage;
    const auto &record=p.structure(e->type.name);
    std::vector<Value> fields;
    for(size_t i=0;i<record.fields.size();++i){
      auto word=load({wordAddress(destination,i,e->span),Type::I64,true},e->span,false);
      fields.push_back(fromScalar(word,record.fields[i].type,e->span));
    }
    return boxedRecord(e->type.name,e->type,fields,e->span);
  }
  Value callWithProbe(const E &e){
    // The first argument is a borrowed list, the second a numeric record.
    // Preserve the list snapshot across any non-trivial later expressions.
    const auto &first=e->args[0];
    const bool borrow=simpleBorrowedCall(e);
    auto owner=borrow?load(lookup(first->text),first->span,false):expression(first);
    std::vector<Value> args{owner,packNumeric(e->args[1])};
    for(size_t i=2;i<e->args.size();++i)args.push_back(expression(e->args[i]));
    auto result=call(nativeSymbol(e->text),args,e->type,e->span);
    if(!borrow)release(owner,e->span);
    return result;
  }
  // The immutable traversal snapshot owns (or borrows) the same rows for
  // the entire loop. A failed view has count zero even for a nonempty list,
  // so keep the actual list length separate for the fallback path.
  void bindRows(const std::string &binding,Value owner,unsigned width,Span span){
    auto base=call("nex_numeric_rows",{owner,constant(width,Type::I64,span)},Type::Str,span);
    auto count=load({base.name,Type::I64,true},span,false);
    rowViews[binding]={base,count};
  }
  // Keep the public aggregate ABI and hoist packing out of scalar traversal.
  // A slice or mapped window retains its backing store. Select a view
  // only for immutable parameters and lets that are actually indexed.
  void selectByteViews(const std::vector<S> &body){
    auto visit=[&](auto &&self,const E &e)->void{
      if(!e)return;
      if(e->kind==Expr::Index && e->args[0]->kind==Expr::Name && e->args[0]->type==Type::Bytes)
        indexedBytes.insert(e->args[0]->text);
      for(const auto &arg:e->args)self(self,arg);
    };
    for(const auto &s:body){
      visit(visit,s->expr);
      childBlocks(s,[&](const auto &block){selectByteViews(block);});
    }
  }
  void bindBytes(const std::string &slot,Value owner,Span span){
    auto data=call("nex_bytes_view",{owner},Type::Bytes,span);
    auto length=call("nex_length",{owner},Type::I64,span);
    byteViews[slot]={data,length};
  }
  Value byteRead(const E &e,Value owner,ByteView view){
    auto span=e->span;
    auto index=expression(e->args[1]);
    auto valid=fresh(),fast=label(),bad=label();
    line(valid+" = arith.cmpi ult, "+index.name+", "+view.length.name+" : i64",span);
    line("cf.cond_br "+valid+", ^"+fast+", ^"+bad,span);
    blockLabel(bad);
    if(localWindows.contains(owner.name))
      call("nex_window_bounds",{constant(span.line,Type::I64,span)},Type::Unit,span);
    else call("nex_collection_get_i64",{load(owner,span,false),index,constant(span.line,Type::I64,span)},Type::I64,span);
    line("llvm.unreachable",span);
    blockLabel(fast);
    auto address=fresh(),octet=fresh(),result=fresh();
    line(address+" = llvm.getelementptr "+view.data.name+"["+index.name+"] : (!llvm.ptr, i64) -> !llvm.ptr, i8",span);
    line(octet+" = llvm.load "+address+" : !llvm.ptr -> i8",span);
    line(result+" = arith.extui "+octet+" : i8 to i64",span);
    return {result,Type::I64};
  }
  // The view follows an immutable binding, never a reassignable slot.
  void bindFixed(const std::string &binding,Value owner,Type array,Span span){
    if(!localValues||!array.fixed()||!array.extent())return;
    auto t=*array.element;
    if(t.kind!=Type::I64&&t.kind!=Type::F64)return;
    const int tag=t.name=="u8"?0:t.name=="i32"?1:t.name=="f32"?2:t.kind==Type::I64?3:4;
    fixedViews[binding]=call("nex_fixed_elements",
        {owner,constant(array.extent(),Type::I64,span),constant(tag,Type::I64,span)},Type::Str,span);
  }
  // A short scalar block can share a budget check. Any possible exit,
  // callback, mutation of either bound or nested loop retains normal polls.
  bool tryScalarBatch(const S &s){
    if(!localValues || !localValues->effects.empty() ||
       s->body.empty() || s->expr->kind!=Expr::Binary || s->expr->text!="<")return false;
    const auto &index=s->expr->args[0],&limit=s->expr->args[1];
    if(index->kind!=Expr::Name || index->type!=Type(Type::I64) ||
       (limit->kind!=Expr::Name && limit->kind!=Expr::Integer) ||
       (limit->kind==Expr::Name && index->text==limit->text))return false;
    const auto &step=s->body.back();
    if(step->kind!=Stmt::Assign || step->name!=index->text || step->expr->kind!=Expr::Binary ||
       step->expr->text!="+" || step->expr->args[0]->kind!=Expr::Name ||
       step->expr->args[0]->text!=index->text || step->expr->args[1]->kind!=Expr::Integer ||
       step->expr->args[1]->number!=1)return false;
    size_t cost=0;
    auto scalar=[&](auto &&self,const E &e)->bool{
      if(!e || ++cost>32 || e->type.heap() || (e->type==Type::F64 && !scopedArithmeticActive && !directFloats()))return false;
      if(e->kind==Expr::Integer || e->kind==Expr::Floating || e->kind==Expr::Name || e->kind==Expr::Boolean)
        return true;
      return e->kind==Expr::Binary && e->text!="/" && e->text!="%" &&
             self(self,e->args[0]) && self(self,e->args[1]);
    };
    auto simple=[&](auto &&self,const std::vector<S> &body)->bool{
      for(const auto &statement:body){
        if(!scalar(scalar,statement->expr))return false;
        if(statement->kind==Stmt::If){
          if(!self(self,statement->body) || !self(self,statement->alternative))return false;
        }else if(statement->kind!=Stmt::Assign ||
                 (statement!=step && statement->name==index->text) ||
                 (limit->kind==Expr::Name && statement->name==limit->text))return false;
      }
      return true;
    };
    if(!simple(simple,s->body))return false;
    // Summarize only pure, one-accumulator loops. Evaluate literals using
    // the ordinary lowering and leave unrelated statements in source order.
    const auto &update=s->body.front();
    const auto &value=update->expr;
    auto binary=[](const E &e,std::string_view op){
      return e && e->kind==Expr::Binary && e->text==op;
    };
    auto accumulator=[&](const E &e){
      return e->kind==Expr::Name && e->text==update->name;
    };
    const bool candidate=update->kind==Stmt::Assign && update!=step &&
      binary(value,"+") && value->type.narrow();
    const auto fp=candidate && s->body.size()==2 && value->type.name=="f32" &&
      (directFloats() || scopedArithmeticActive) && binary(value->args[0],"*") &&
      accumulator(value->args[0]->args[0]) &&
      value->args[0]->args[1]->kind==Expr::Floating && value->args[1]->kind==Expr::Floating &&
      finiteSingle(value->args[0],"mul") && finiteSingle(value,"add");
    int64_t modulus=0,stride=0;
    if(candidate && s->body.size()==3 && value->type.kind==Type::I64 &&
       accumulator(value->args[0]) && value->args[1]->kind==Expr::Integer){
      const auto &guard=s->body[1];
      if(guard->kind==Stmt::If && guard->alternative.empty() && guard->body.size()==1 &&
         binary(guard->expr,">=") && accumulator(guard->expr->args[0]) &&
         guard->expr->args[1]->kind==Expr::Integer){
        const auto &wrap=guard->body.front();
        const int64_t m=guard->expr->args[1]->number,inc=value->args[1]->number;
        if(wrap->kind==Stmt::Assign && wrap->name==update->name && binary(wrap->expr,"-") &&
           accumulator(wrap->expr->args[0]) && wrap->expr->args[1]->kind==Expr::Integer &&
           wrap->expr->args[1]->number==m && inc>0 && inc<m &&
           m<=native_ranges::limits(value->type).hi-inc+1 && m<=INT32_MAX){
          modulus=m;
          stride=inc;
        }
      }
    }
    if(directFloats() && !modulus && !fp)return false;
    auto span=s->span;
    auto condition=label(),body=label(),end=label();
    line("cf.br ^"+condition,span);
    blockLabel(condition);
    auto start=expression(index),bound=expression(limit);
    auto stop=directFloats()?bound:call("nex_loop_limit",{start,bound,constant(span.line,Type::I64,span)},Type::I64,span);
    auto enter=fresh();
    line(enter+" = arith.cmpi slt, "+start.name+", "+bound.name+" : i64",span);
    line("cf.cond_br "+enter+", ^"+body+", ^"+end,span);
    blockLabel(body);
    // A request grants bounded chunks. Neither transformation skips a
    // poll or charges fewer logical steps than the corresponding loop.
    if(fp || modulus){
      auto acc=lookup(update->name),seed=load(acc,span);
      auto resume=[&](Value result){
        store(result,acc.name,span);
        store(stop,lookup(index->text).name,span);
        line("cf.br ^"+(directFloats()?end:condition),span);
      };
      if(fp){
        auto scale=expression(value->args[0]->args[1]);
        auto bias=expression(value->args[1]);
        resume(call("nex_f32_recurrence",{seed,scale,bias,start,stop},value->type,span));
        blockLabel(end);
        return true;
      }
      // Check the seed at runtime. If it is outside [0,m) the first
      // increment might overflow or a single subtraction might not wrap.
      auto m=constant(modulus,Type::I64,span),inc=constant(stride,Type::I64,span);
      auto inside=fresh(),fast=label(),slow=label();
      line(inside+" = arith.cmpi ult, "+seed.name+", "+m.name+" : i64",span);
      line("cf.cond_br "+inside+", ^"+fast+", ^"+slow,span);
      blockLabel(fast);
      auto count=fresh(),reduced=fresh(),distance=fresh(),sum=fresh(),result=fresh();
      // Unsigned subtraction handles even an interval spanning INT64_MIN
      // through INT64_MAX. Reduce before multiplying to fit in 63 bits.
      line(count+" = arith.subi "+stop.name+", "+start.name+" : i64",span);
      line(reduced+" = arith.remui "+count+", "+m.name+" : i64",span);
      line(distance+" = arith.muli "+reduced+", "+inc.name+" : i64",span);
      line(sum+" = arith.addi "+seed.name+", "+distance+" : i64",span);
      line(result+" = arith.remui "+sum+", "+m.name+" : i64",span);
      resume({result,value->type});
      blockLabel(slow);
    }
    statements(s->body);
    auto next=expression(index);
    auto more=fresh();
    line(more+" = arith.cmpi slt, "+next.name+", "+stop.name+" : i64",span);
    line("cf.cond_br "+more+", ^"+body+", ^"+condition,span);
    blockLabel(end);
    return true;
  }
  // Recognize a plain forward reduction, including the equivalent for-in.
  // Only the accumulator and the induction variable can change. Keep the
  // complete checked loop for bad bounds or a possible prefix overflow.
  bool tryFixedSum(const S &s,const std::string &fallback,const std::string &end){
    if(!localValues||s->expr->kind!=Expr::Binary||s->expr->text!="<")return false;
    const auto &body=s->body;
    const bool iteration=body.size()==3&&body[0]->iterationBinding;
    if(!iteration&&body.size()!=2)return false;
    const auto &step=body[1],&add=body[iteration?2:0];
    auto named=[](const E &e,const std::string &n){return e->kind==Expr::Name&&e->text==n;};
    auto increment=[&](const S &statement){
      const auto &e=statement->expr;
      return statement->kind==Stmt::Assign&&e->kind==Expr::Binary&&e->text=="+"&&
             named(e->args[0],statement->name);
    };
    if(!increment(step)||!increment(add)||!named(s->expr->args[0],step->name)||
       step->expr->type!=Type(Type::I64)||step->expr->args[1]->kind!=Expr::Integer||
       step->expr->args[1]->number!=1||add->expr->type!=Type::scalar("i32"))return false;
    auto input=add->expr->args[1];
    if(iteration){
      if(!named(input,body[0]->name))return false;
      input=body[0]->expr;
    }
    if(input->kind!=Expr::Index||input->args[0]->kind!=Expr::Name||
       !named(input->args[1],step->name)||!input->args[0]->type.fixed())return false;
    const auto &source=input->args[0];
    const auto &bound=s->expr->args[1];
    int64_t count=source->type.extent();
    if(bound->kind==Expr::Integer){
      if(bound->number>count)return false;
      count=bound->number;
    }else if(bound->kind!=Expr::Call||bound->text!="len"||
             bound->args.size()!=1||!named(bound->args[0],source->text))return false;
    auto binding=lookup(source->text);
    if(count<=0||!fixedViews.contains(binding.name))return false;
    auto span=s->span;
    const auto &base=fixedViews.at(binding.name);
    auto acc=lookup(add->name),counter=lookup(step->name);
    auto initial=load(acc,span),start=load(counter,span),limit=constant(count,Type::I64,span);
    auto room=call("nex_fixed_sum_safe",{base,initial},Type::I64,span);
    auto inside=fresh(),allowed=fresh(),safe=fresh(),seed=fresh(),loop=label(),done=label();
    line(inside+" = arith.cmpi ult, "+start.name+", "+limit.name+" : i64",span);
    line(allowed+" = arith.trunci "+room.name+" : i64 to i1",span);
    line(safe+" = arith.andi "+inside+", "+allowed+" : i1",span);
    line(seed+" = arith.trunci "+initial.name+" : i64 to i32",span);
    // Full reductions can use the exact signed totals in the immutable
    // view. A suffix still uses the checked/vectorized loop below.
    if(count==source->type.extent()){
      auto zero=constant(0,Type::I64,span);
      auto first=fresh(),complete=fresh(),summary=label(),partial=label();
      line(first+" = arith.cmpi eq, "+start.name+", "+zero.name+" : i64",span);
      line(complete+" = arith.andi "+first+", "+safe+" : i1",span);
      line("cf.cond_br "+complete+", ^"+summary+", ^"+partial,span);
      blockLabel(summary);
      auto total=call("nex_fixed_sum_full",{base,initial,limit,constant(span.line,Type::I64,span)},Type::I64,span);
      store({total.name,acc.type},acc.name,span);
      store(limit,counter.name,span);
      line("cf.br ^"+end,span);
      blockLabel(partial);
    }
    const auto grant=directFloats()?loop:label();
    line("cf.cond_br "+safe+", ^"+grant+"("+start.name+", "+seed+" : i64, i32), ^"+fallback,span);
    auto stop=limit;
    if(!directFloats()){
      auto at=fresh(),carry=fresh();
      blockLabel(grant+"("+at+" : i64, "+carry+" : i32)");
      stop=call("nex_reduction_limit",{{at,Type::I64},limit,constant(span.line,Type::I64,span)},Type::I64,span);
      line("cf.br ^"+loop+"("+at+", "+carry+" : i64, i32)",span);
    }
    auto i=fresh(),sum=fresh(),address=fresh(),v=fresh(),total=fresh(),next=fresh(),again=fresh();
    blockLabel(loop+"("+i+" : i64, "+sum+" : i32)");
    auto one=constant(1,Type::I64,span);
    line(address+" = llvm.getelementptr "+base.name+"["+i+"] : (!llvm.ptr, i64) -> !llvm.ptr, i32",span);
    line(v+" = llvm.load "+address+" : !llvm.ptr -> i32",span);
    line(total+" = arith.addi "+sum+", "+v+" : i32",span);
    line(next+" = arith.addi "+i+", "+one.name+" : i64",span);
    line(again+" = arith.cmpi ult, "+next+", "+stop.name+" : i64",span);
    auto chunkEnd=directFloats()?done:label();
    line("cf.cond_br "+again+", ^"+loop+"("+next+", "+total+" : i64, i32), ^"+chunkEnd,span);
    if(!directFloats()){
      blockLabel(chunkEnd);
      auto more=fresh();
      line(more+" = arith.cmpi ult, "+next+", "+limit.name+" : i64",span);
      line("cf.cond_br "+more+", ^"+grant+"("+next+", "+total+" : i64, i32), ^"+done,span);
    }
    blockLabel(done);
    if(!directFloats())call("nex_poll",{constant(span.line,Type::I64,span)},Type::Unit,span);
    auto wide=fresh();
    line(wide+" = arith.extsi "+total+" : i32 to i64",span);
    store({wide,acc.type},acc.name,span);
    store(limit,counter.name,span);
    line("cf.br ^"+end,span);
    return true;
  }
  Value fixedRead(const E &e,Value source,Value base){
    auto span=e->span;
    auto index=expression(e->args[1]);
    // A request may decline a packed view. Read directly from the retained
    // original in that case, including the original bounds diagnostic.
    std::string merge,merged;
    if(!directFloats()){
      auto absent=fresh(),slow=label(),fast=label();
      merge=label();merged=fresh();
      line(absent+" = llvm.icmp \"eq\" "+base.name+", "+null(Type::Str,span).name+" : !llvm.ptr",span);
      line("cf.cond_br "+absent+", ^"+slow+", ^"+fast,span);
      blockLabel(slow);
      auto word=call("nex_collection_get_i64",{load(source,span,false),index,constant(span.line,Type::I64,span)},Type::I64,span);
      auto item=fromScalar(word,e->type,span);
      line("cf.br ^"+merge+"("+item.name+" : "+ty(e->type)+")",span);
      blockLabel(fast);
    }
    if(!ranges.indices.contains(e.get())){
      auto limit=constant(source.type.extent(),Type::I64,span);
      auto valid=fresh(),good=label(),bad=label();
      line(valid+" = arith.cmpi ult, "+index.name+", "+limit.name+" : i64",span);
      line("cf.cond_br "+valid+", ^"+good+", ^"+bad,span);
      blockLabel(bad);
      call("nex_collection_get_i64",{load(source,span,false),index,constant(span.line,Type::I64,span)},Type::I64,span);
      line("llvm.unreachable",span);
      blockLabel(good);
    }
    auto t=e->type;
    auto width=typeName(t);
    if(width=="u8")width="i8";
    auto address=fresh(),value=fresh();
    line(address+" = llvm.getelementptr "+base.name+"["+index.name+"] : (!llvm.ptr, i64) -> !llvm.ptr, "+width,span);
    line(value+" = llvm.load "+address+" : !llvm.ptr -> "+width,span);
    if(t.narrow()){
      auto wide=fresh();
      const std::string extend=width=="f32"?"extf":width=="i8"?"extui":"extsi";
      line(wide+" = arith."+extend+" "+value+" : "+width+" to "+ty(t),span);
      value=wide;
    }
    if(!merge.empty()){
      line("cf.br ^"+merge+"("+value+" : "+ty(t)+")",span);
      blockLabel(merge+"("+merged+" : "+ty(t)+")");value=merged;
    }
    return {value,t};
  }
  // Cursor pointers are compiler-private, bound once and borrowed from the
  // normal owned handles. No generated code depends on STL layouts.
  struct CursorIR {
    Emitter &emitter;
    Span span;
    Value c(int64_t v){return emitter.constant(v,Type::I64,span);}
    Value ptr(Value base,size_t offset){
      return {emitter.wordAddress(base.name,offset/sizeof(int64_t),span),Type::Str};
    }
    Value field(Value base,size_t offset,Type t=Type::I64){
      return emitter.load({ptr(base,offset).name,t,true},span,false);
    }
    void set(Value base,size_t offset,Value v){
      emitter.writeSlot(v,ptr(base,offset).name,span);
    }
    Value op(const std::string &name,Value a,Value b){
      auto result=emitter.fresh();
      emitter.line(result+" = arith."+name+" "+a.name+", "+b.name+" : "+ty(a.type),span);
      return {result,a.type};
    }
    Value cmp(const std::string &pred,Value a,Value b){
      auto result=emitter.fresh();
      emitter.line(result+" = arith.cmpi "+pred+", "+a.name+", "+b.name+" : i64",span);
      return {result,Type::Bool};
    }
    Value choose(Value condition,Value yes,Value no){
      auto result=emitter.fresh();
      emitter.line(result+" = arith.select "+condition.name+", "+yes.name+", "+no.name+" : i64",span);
      return {result,Type::I64};
    }
    Value element(Value base,Value index){
      auto address=emitter.fresh();
      emitter.line(address+" = llvm.getelementptr "+base.name+"["+index.name+
            "] : (!llvm.ptr, i64) -> !llvm.ptr, i64",span);
      return {address,Type::Str};
    }
    void copy(Value dst,Value src,size_t words){
      for(size_t i=0;i<words;++i)set(dst,i*8,field(src,i*8));
    }
    Value join(Value fast,const std::string &slow,const std::function<Value()> &fallback){
      auto end=emitter.label(),result=emitter.fresh();
      emitter.line("cf.br ^"+end+"("+fast.name+" : i64)",span);
      emitter.blockLabel(slow);
      auto cold=fallback();
      emitter.line("cf.br ^"+end+"("+cold.name+" : i64)",span);
      emitter.blockLabel(end+"("+result+" : i64)");
      return {result,Type::I64};
    }
    void guard(Value condition,const std::string &slow){
      auto ready=emitter.label();
      emitter.line("cf.cond_br "+condition.name+", ^"+ready+", ^"+slow,span);
      emitter.blockLabel(ready);
    }
  };

  // Private queues with a proven peak use a fixed ring. Monotone
  // counters and a power-of-two mask let LLVM keep the cursors in registers.
  struct StackCollection {Value words,read,write;int64_t mask,width;Value buckets;};
  local_collections::CapacityPlan boundedCollections;
  std::map<std::string,StackCollection> stackCollections;
  void initBoundedCollection(const S &s,const local_collections::CollectionBound &bound){
    CursorIR ir{*this,s->span};
    auto words=fresh();
    auto count=ir.c(bound.words());
    auto buckets=ir.c(bound.peak);
    if(bound.table && !bound.byArgument.empty()){
      auto argument=load(lookup(numericFunction->params[0].name),s->span,false);
      for(auto [n,capacity]:bound.byArgument)if(capacity<bound.peak)
        buckets=ir.choose(ir.cmp("eq",argument,ir.c(n)),ir.c(capacity),buckets);
      count=ir.op("addi",ir.c(1),ir.op("addi",ir.op("shrui",buckets,ir.c(3)),
                      ir.op("muli",buckets,ir.c(bound.width+1))));
    }
    if(bound.words()>8192)
      words=call("nex_table_workspace",{count,ir.c(s->span.line)},Type::Str,s->span).name;
    else line(words+" = llvm.alloca "+count.name+" x i64 : (i64) -> !llvm.ptr",s->span);
    if(bound.table){
      call("nex_small_table_init",{{words,Type::Str},buckets},Type::Unit,s->span);
      auto payload=allocateSlot(Type::I64,s->span);
      stackCollections.emplace(s->name,StackCollection{{words,Type::Str},{payload,Type::Str},{},0,bound.width,buckets});
      return;
    }
    auto counter=[&]{
      auto slot=allocateSlot(Type::I64,s->span);
      writeSlot(ir.c(0),slot,s->span);
      return Value{slot,Type::Str};
    };
    stackCollections.emplace(s->name,StackCollection{{words,Type::Str},counter(),counter(),bound.peak-1,bound.width,{}});
  }
  Value queueAccess(const StackCollection &q,nexrt::storage::LocalOp op,Value payload,bool packed,Span span){
    using Op=nexrt::storage::LocalOp;
    CursorIR ir{*this,span};
    if(op==Op::length)return ir.op("subi",ir.field(q.write,0),ir.field(q.read,0));
    bool push=op==Op::pushBack;
    auto slot=push?q.write:q.read;
    auto index=ir.field(slot,0);
    auto offset=ir.op("muli",ir.op("andi",index,ir.c(q.mask)),ir.c(q.width));
    auto address=ir.element(q.words,offset);
    auto value=ir.c(1);
    if(packed){
      if(push)ir.set(address,0,payload);
      else value=ir.field(address,0);
    }else if(push)ir.copy(address,payload,q.width);
    else ir.copy(payload,address,q.width);
    ir.set(slot,0,ir.op("addi",index,ir.c(1)));
    return value;
  }

  // Shared fast path for a private mutable ring (power-of-two capacity)
  // and std/storage's scalar deque (arbitrary initial capacity). Growth,
  // empty reads, failed quotas and index errors keep their original sites.
  Value inlineRing(Value view,nexrt::storage::LocalOp op,Value key,Value payload,
                   int64_t width,bool packed,Span span,const std::function<Value()> &fallback){
    using Op=nexrt::storage::LocalOp;
    using Cursor=nexrt::storage::Cursor;
    using Quota=nexrt::storage::RowQuota;
    CursorIR ir{*this,span};
    auto size=ir.field(view,offsetof(Cursor,size));
    if(op==Op::length)return size;
    if(op==Op::clear)return fallback();
    auto zero=ir.c(0),one=ir.c(1);
    const bool push=op==Op::pushBack || op==Op::pushFront;
    const bool pop=op==Op::popBack || op==Op::popFront;
    const bool indexed=op==Op::at || op==Op::put;
    const bool front=op==Op::pushFront || op==Op::popFront;
    const bool record=width>0;
    const auto stride=record?width:1;
    auto limit=ir.field(view,packed?offsetof(Cursor,capacity):offsetof(Cursor,slots));
    auto valid=push?ir.cmp("ult",size,limit):
               indexed?ir.cmp("ult",key,size):ir.cmp("ne",size,zero);
    Value quota,nodes,edges;
    if(record && (push||pop)){
      quota=ir.field(view,offsetof(Cursor,quota),Type::Str);
      nodes=ir.field(quota,offsetof(Quota,rowNodes));
      edges=ir.field(quota,offsetof(Quota,rowEdges));
      nodes=ir.op(push?"addi":"subi",nodes,one);
      edges=ir.op(push?"addi":"subi",edges,ir.c(width));
      if(push){
        auto nodeRoom=ir.cmp("ule",nodes,ir.field(quota,offsetof(Quota,nodeCapacity)));
        auto edgeRoom=ir.cmp("ule",edges,ir.field(quota,offsetof(Quota,edgeCapacity)));
        valid=ir.op("andi",valid,ir.op("andi",nodeRoom,edgeRoom));
      }
    }
    auto slow=label();
    ir.guard(valid,slow);
    auto head=ir.field(view,offsetof(Cursor,head));
    auto capacity=packed?limit:ir.field(view,offsetof(Cursor,capacity));
    auto last=ir.op("subi",capacity,one);
    auto wrap=[&](Value at){
      return packed?ir.choose(ir.cmp("ult",at,capacity),at,ir.op("subi",at,capacity))
                   :ir.op("andi",at,last);
    };
    auto next=push?ir.op("addi",size,one):ir.op("subi",size,one);
    auto position=head;
    if(front){
      auto nextHead=push?ir.choose(ir.cmp("eq",head,zero),last,ir.op("subi",head,one))
                        :wrap(ir.op("addi",head,one));
      if(push)position=nextHead;
      ir.set(view,offsetof(Cursor,head),nextHead);
    }else position=wrap(ir.op("addi",head,indexed?key:(push?size:next)));
    auto words=ir.field(view,offsetof(Cursor,words),Type::Str);
    auto address=ir.element(words,ir.op("muli",position,ir.c(stride)));
    auto result=one;
    if(packed){
      if(push)ir.set(address,0,payload);
      else result=ir.field(address,0);
    }else if(push || op==Op::put)ir.copy(address,payload,stride);
    else ir.copy(payload,address,stride);
    if(push||pop){
      ir.set(view,offsetof(Cursor,size),next);
      if(record){
        ir.set(quota,offsetof(Quota,rowNodes),nodes);
        ir.set(quota,offsetof(Quota,rowEdges),edges);
      }
    }
    return ir.join(result,slow,fallback);
  }

  // Probe one primary bucket inline. Only a live, exactly matching key may
  // hit. Collisions, tombstones and new insertions go to the runtime.
  Value inlineTable(Value view,const local_collections::Access &use,Value key,
                    Value payload,Span span,const std::function<Value()> &fallback){
    using Op=nexrt::storage::LocalOp;
    using Cursor=nexrt::storage::Cursor;
    CursorIR ir{*this,span};
    if(use.op==Op::length)return ir.field(view,offsetof(Cursor,size));
    if(use.op!=Op::get && use.op!=Op::insert && use.op!=Op::has && use.op!=Op::erase)return fallback();
    auto slow=label();
    ir.guard(ir.cmp("ne",ir.field(view,offsetof(Cursor,capacity)),ir.c(0)),slow);
    auto mixed=ir.op("muli",key,ir.c(std::bit_cast<int64_t>(nexrt::storage::hashMultiplier)));
    auto index=ir.op("shrui",mixed,ir.field(view,offsetof(Cursor,shift)));
    auto marks=ir.field(view,offsetof(Cursor,marks),Type::Str);
    auto addr=fresh(),flag=fresh(),wide=fresh();
    line(addr+" = llvm.getelementptr "+marks.name+"["+index.name+"] : (!llvm.ptr, i64) -> !llvm.ptr, i8",span);
    line(flag+" = llvm.load "+addr+" : !llvm.ptr -> i8",span);
    line(wide+" = arith.extui "+flag+" : i8 to i64",span);
    auto live=ir.cmp("eq",{wide,Type::I64},ir.c(1));
    auto width=std::max<int64_t>(1,use.layout.width);
    auto offset=ir.op("muli",index,ir.c(width+1));
    auto row=ir.element(ir.field(view,offsetof(Cursor,words),Type::Str),offset);
    ir.guard(ir.op("andi",live,ir.cmp("eq",ir.field(row,0),key)),slow);
    if(use.op==Op::insert)ir.copy(ir.ptr(row,8),payload,width);
    if(use.op==Op::get)ir.copy(payload,ir.ptr(row,8),width);
    if(use.op==Op::erase){
      // Leave a tombstone so a later probe still finds displaced keys.
      // Capacity and occupied buckets stay unchanged until the next rehash.
      using Quota=nexrt::storage::RowQuota;
      auto cost=nexrt::storage::rowCost(width,true,use.layout.width>0,use.layout.keyRecord);
      auto quota=ir.field(view,offsetof(Cursor,quota),Type::Str);
      auto subtract=[&](Value base,size_t offset,size_t n){
        ir.set(base,offset,ir.op("subi",ir.field(base,offset),ir.c(n)));
      };
      auto erased=fresh();
      line(erased+" = arith.constant 2 : i8",span);
      line("llvm.store "+erased+", "+addr+" : i8, !llvm.ptr",span);
      subtract(view,offsetof(Cursor,size),1);
      subtract(quota,offsetof(Quota,rowNodes),cost.nodes);
      subtract(quota,offsetof(Quota,rowEdges),cost.edges);
    }
    return ir.join(ir.c(1),slow,fallback);
  }
  // Match only an unmodified SDK wrapper forwarding its owner and
  // positional scalar parameters to a single storage intrinsic.
  std::optional<Value> directStorageRead(const E &e){
    const auto &invoke=e->args.front();
    if(invoke->kind!=Expr::Call || !invoke->text.starts_with("std::storage::") ||
       invoke->args.empty() || invoke->args.size()>5 || invoke->args[0]->kind!=Expr::Name ||
       e->type.heap() || p.hasStructure(invoke->text))return {};
    const auto &f=p.function(invoke->text);
    if(f.unit!="@std/storage.nex" || f.body.size()!=1 || f.body.front()->kind!=Stmt::Return)return {};
    const auto &op=f.body.front()->expr;
    if(!op || op->kind!=Expr::Call || !op->text.starts_with('$') ||
       op->args.size()!=invoke->args.size())return {};
    const auto index=storageIntrinsicIndex(op->text);
    if(index<0 || op->args[0]->kind!=Expr::Field || op->args[0]->number!=0 ||
       op->args[0]->args[0]->kind!=Expr::Name ||
       op->args[0]->args[0]->text!=f.params[0].name)return {};
    for(size_t i=1;i<op->args.size();++i)
      if(op->args[i]->kind!=Expr::Name || op->args[i]->text!=f.params[i].name ||
         invoke->args[i]->type.heap())return {};
    const auto span=e->span;
    auto c=[&](int64_t n){return constant(n,Type::I64,span);};
    auto source=lookup(invoke->args[0]->text);
    // Retain a mutable binding if further arguments may assign to it.
    const bool retain=source.address && invoke->args.size()>1 &&
      std::any_of(invoke->args.begin()+1,invoke->args.end(),[](const E &x){
        return x->kind!=Expr::Integer && x->kind!=Expr::Floating && x->kind!=Expr::Name;
      });
    if(auto q=stackCollections.find(invoke->args[0]->text);q!=stackCollections.end()){
      const auto op=collectionPlan.storageUses.at(invoke.get()).second;
      auto data=invoke->args.size()>1?asI64(expression(invoke->args[1]),span):c(0);
      const auto &local=q->second;
      if(!local.buckets.name.empty()){
        using Op=nexrt::storage::LocalOp;
        if(op==Op::insert)writeSlot(expression(invoke->args[2]),local.read.name,span);
        auto found=call("nex_small_table_op",{local.words,local.buckets,c(1),c(int64_t(op)),data,
                            local.read,c(op==Op::get?2:0),c(span.line)},Type::I64,span);
        if(op==Op::get)return load({local.read.name,Type::I64,true},span,false);
        return fromScalar(found,e->type,span);
      }
      return fromScalar(queueAccess(local,op,data,true,span),e->type,span);
    }
    auto borrowed=storageViews.find(source.name);
    bool fast=borrowed!=storageViews.end();
    auto root=fast?borrowed->second:load(source,span,retain);
    std::vector<Value> args{c(index),root};
    for(size_t i=1;i<=4;++i)
      args.push_back(i<invoke->args.size()?asI64(expression(invoke->args[i]),span):c(0));
    args.push_back(c(span.line));
    auto fallback=[&]{return call(fast?"nex_storage_fast":"nex_storage_scalar",args,Type::I64,span);};
    if(fast){
      using Op=nexrt::storage::Op;
      using Local=nexrt::storage::LocalOp;
      std::optional<Local> ring;
      switch(Op(index)){
        case Op::push_front:ring=Local::pushFront;break;
        case Op::push_back:ring=Local::pushBack;break;
        case Op::pop_front:ring=Local::popFront;break;
        case Op::pop_back:ring=Local::popBack;break;
        case Op::length:ring=Local::length;break;
        default:break;
      }
      if(ring)return fromScalar(inlineRing(root,*ring,c(0),args[2],-1,true,span,fallback),e->type,span);
    }
    auto value=fallback();
    if(!fast && retain)release(root,span);
    return fromScalar(value,e->type,span);
  }
  // The caller owns one normal cell-backed root. The compiler-private
  // pointer stays within the root's lexical lifetime. Writes copy words
  // synchronously and reads use a distinct scratch slot per expression.
  Value localOperation(const E &e,const local_collections::Access &use,bool raw=false){
    using Op=local_collections::Op;
    const auto span=e->span;
    SiteScope site(activeSite,sites.at(e.get()));
    auto c=[&](int64_t n){return constant(n,Type::I64,span);};
    auto local=stackCollections.find(use.name);
    auto owner=local==stackCollections.end()?localViews.at(lookup(use.name).name):Value{};
    auto key=c(0);
    if(use.key){
      if(use.layout.keyRecord){
        auto address=packNumeric(use.key);
        key=load({address.name,Type::I64,true},span,false);
      }else key=expression(use.key);
    }
    auto payload=Value{localScratch.at(e.get()),Type::Str};
    if(use.input){
      if(use.input->type.heap())payload.name=packNumeric(use.input).name;
      else writeSlot(asI64(expression(use.input),span),payload.name,span);
    }
    auto fallback=[&]{return call("nex_local_op",{owner,c(int64_t(use.op)),key,payload,
                     c(use.strict),c(span.line)},Type::I64,span);};
    Value status;
    if(local!=stackCollections.end()){
      const auto &q=local->second;
      if(use.layout.table)
        status=call("nex_small_table_op",{q.words,q.buckets,c(q.width),c(int64_t(use.op)),key,payload,
                    c(use.strict),c(span.line)},Type::I64,span);
      else status=queueAccess(q,use.op,payload,false,span);
    }else status=use.layout.table?inlineTable(owner,use,key,payload,span,fallback):
                     inlineRing(owner,use.op,key,payload,use.layout.width,false,span,fallback);
    if(use.read && use.strict){
      if(raw)return {payload.name,use.layout.item};
      if(e->type.kind!=Type::Record)
        return fromScalar(load({payload.name,Type::I64,true},span,false),e->type,span);
      std::vector<Value> fields;
      const auto &record=p.structure(e->type.name);
      for(const auto &field:record.fields){
        auto address=wordAddress(payload.name,fields.size(),span);
        fields.push_back(fromScalar(load({address,Type::I64,true},span,false),field.type,span));
      }
      return boxedRecord(e->type.name,e->type,fields,span);
    }
    if(e->type==Type::Unit)return {"",Type::Unit};
    if(use.op==Op::length)return status;
    return asBool(status,span);
  }
  Value packNumeric(const E &e){
    if(auto address=numericAddress(e))return *address;
    SiteScope site(activeSite,sites.at(e.get()));
    auto c=[&](int64_t n){return constant(n,Type::I64,e->span);};
    Value slot{numericSlots.at(e.get()),e->type};
    if(e->kind==Expr::Call && returnsWords(e->text))return factoryCall(e,slot.name,false);
    if(flatConstructor(p,e)){
      constructWords(e,slot.name);
      return slot;
    }
    // An arbitrary expression in the index may contain statement blocks.
    // Only borrow across scalar arithmetic, never across a possible reassignment.
    auto simple=[](auto &&self,const E &x)->bool{
      if(x->kind==Expr::Integer || x->kind==Expr::Name)return true;
      if(x->kind!=Expr::Unary && x->kind!=Expr::Binary)return false;
      for(const auto &arg:x->args)if(!self(self,arg))return false;
      return true;
    };
    bool indexed=e->kind==Expr::Index && e->args[0]->kind==Expr::Name &&
                 simple(simple,e->args[1]);
    const bool named=e->kind==Expr::Name;
    auto owner=indexed?load(lookup(e->args[0]->text),e->span,false):
               named?load(lookup(e->text),e->span,false):expression(e);
    auto index=indexed?expression(e->args[1]):c(0);
    auto width=c(numericWords(p,e->type));
    auto pack=[&]{call("nex_numeric_pack",{owner,c(indexed),index,slot,width,c(e->span.line)},
                       Type::Unit,e->span);};
    if(indexed && rowViews.contains(lookup(e->args[0]->text).name)){
      // The data pointer is owned by this immutable list binding. Keep the
      // ordinary bounds trap (and its site) on the slow edge. Unsigned compare
      // rejects negative indices before forming any address.
      auto [rows,length]=rowViews.at(lookup(e->args[0]->text).name);
      auto valid=fresh(),fast=label(),slow=label(),done=label(),result=fresh();
      line(valid+" = arith.cmpi ult, "+index.name+", "+length.name+" : i64",e->span);
      line("cf.cond_br "+valid+", ^"+fast+", ^"+slow,e->span);
      blockLabel(fast);
      auto offset=fresh(),start=fresh(),address=fresh();
      line(offset+" = arith.muli "+index.name+", "+width.name+" : i64",e->span);
      line(start+" = arith.addi "+offset+", "+c(1).name+" : i64",e->span);
      line(address+" = llvm.getelementptr "+rows.name+"["+start+
           "] : (!llvm.ptr, i64) -> !llvm.ptr, i64",e->span);
      line("cf.br ^"+done+"("+address+" : !llvm.ptr)",e->span);
      blockLabel(slow);
      pack();
      line("cf.br ^"+done+"("+slot.name+" : !llvm.ptr)",e->span);
      blockLabel(done+"("+result+" : !llvm.ptr)");
      return {result,e->type};
    }
    pack();
    if(!indexed && !named)release(owner,e->span);
    return slot;
  }
  // The destination must be the same mutable local read by push. A simple
  // item cannot reassign it between the read and the write. Other expressions
  // keep the ordinary evaluation order and ownership path.
  bool appendLocal(const S &s){
    const auto &e=s->expr;
    if(!numericFunction || e->kind!=Expr::Call || e->text!="push" ||
       e->type.kind!=Type::List || e->args.size()!=2 ||
       e->args[0]->kind!=Expr::Name || e->args[0]->text!=s->name)return false;
    const auto &item=e->args[1];
    const bool named=item->kind==Expr::Name;
    if(!named && item->kind!=Expr::Integer && item->kind!=Expr::Floating &&
       item->kind!=Expr::Boolean &&
       !(item->kind==Expr::Field && item->args[0]->kind==Expr::Name))return false;
    auto slot=lookup(s->name);
    if(!slot.address || rowViews.contains(slot.name))return false;
    SiteScope site(activeSite,sites.at(e.get()));
    auto list=load(slot,e->span,false);
    auto value=named?load(lookup(item->text),item->span,false):expression(item);
    auto c=[&](int64_t n){return constant(n,Type::I64,e->span);};
    if(named && numericBindings.contains(value.name)){
      if(!privateArrays.contains(s->name))throw Error("E_INTERNAL","packed record escapes array",e->span);
      call("nex_numeric_append_words",{list,value,c(numericWords(p,value.type)),c(e->span.line)},
           Type::Unit,e->span);
      return true;
    }
    auto object=value.type.heap()?value:null(Type::Str,e->span);
    auto word=value.type.heap()?c(0):asI64(value,e->span);
    call("nex_numeric_append",{list,object,word,c(scalarTag(value.type)),c(e->span.line)},
         Type::Unit,e->span);
    if(!named)release(value,e->span);
    return true;
  }
  // Fuse only an immediate unwrap. On overflow reconstruct the original
  // result and unwrap at their own sites, without evaluating the input twice.
  Value roundBinary32(const E &e){
    auto inner=e->args[0];
    auto x=expression(inner->args[0]);
    auto span=e->span;
    auto single=fresh(),wide=fresh(),valid=fresh(),canonical=fresh();
    line(single+" = arith.truncf "+x.name+" : f64 to f32",span);
    line(wide+" = arith.extf "+single+" : f32 to f64",span);
    auto bits=asI64({wide,Type::F64},span);
    auto magnitude=fresh(),mask=constant(INT64_MAX,Type::I64,span).name;
    line(magnitude+" = arith.andi "+bits.name+", "+mask+" : i64",span);
    auto inf=constant(INT64_C(0x7ff0000000000000),Type::I64,span);
    line(valid+" = arith.cmpi ult, "+magnitude+", "+inf.name+" : i64",span);
    auto zero=constant(0,Type::I64,span);
    auto isZero=equalScalar({magnitude,Type::I64},zero,span);
    line(canonical+" = arith.select "+isZero.name+", "+zero.name+", "+bits.name+" : i64",span);
    auto slow=label(),done=label(),result=fresh();
    line("cf.cond_br "+valid+", ^"+done+"("+canonical+" : i64), ^"+slow,span);
    blockLabel(slow);
    Value box;
    {
      SiteScope site(activeSite,sites.at(inner.get()));
      box=call(nativeSymbol(inner->text),{x},inner->type,inner->span);
    }
    auto word=call("nex_unwrap_i64",{box,constant(span.line,Type::I64,span)},Type::I64,span);
    release(box,span);
    line("cf.br ^"+done+"("+word.name+" : i64)",span);
    blockLabel(done+"("+result+" : i64)");
    return fromScalar({result,Type::I64},Type::F64,span);
  }
  // The fast path uses actual i8/i32 arithmetic with the appropriate
  // unsigned/signed overflow flag. Widen only when crossing the scalar ABI.
  Value smallInteger(const E &e,Value a,Value b,const std::string &op) {
    const auto span=e->span;
    const bool byte=e->type.name=="u8";
    const std::string narrow=byte?"i8":"i32",prefix=byte?"u":"s";
    auto truncate=[&](Value v){
      auto t=fresh();line(t+" = arith.trunci "+v.name+" : i64 to "+narrow,span);return t;
    };
    auto extend=[&](const std::string &v){
      auto t=fresh();line(t+" = arith.ext"+prefix+"i "+v+" : "+narrow+" to i64",span);return t;
    };
    if(!op.empty() && ranges.arithmetic.contains(e.get())){
      auto left=truncate(a),right=truncate(b),value=fresh();
      // Range analysis proved every operand pair fits the result type.
      // Preserve that fact through LLVM lowering. Signed comparisons can
      // then reuse flags from a prior operation. Unproven paths trap below.
      const char *flags=byte?" overflow<nuw>":" overflow<nsw>";
      line(value+" = arith."+op+"i "+left+", "+right+flags+" : "+narrow,span);
      return {extend(value),e->type};
    }
    std::string invalid=fresh(),wide;
    if(op.empty()){
      wide=extend(truncate(a));
      line(invalid+" = arith.cmpi ne, "+a.name+", "+wide+" : i64",span);
    }else{
      auto left=truncate(a),right=truncate(b),pair=fresh(),value=fresh();
      auto structure="!llvm.struct<("+narrow+", i1)>";
      line(pair+" = \"llvm.intr."+prefix+op+".with.overflow\"("+left+", "+right+") : ("+narrow+", "+narrow+") -> "+structure,span);
      line(value+" = llvm.extractvalue "+pair+"[0] : "+structure,span);
      line(invalid+" = llvm.extractvalue "+pair+"[1] : "+structure,span);
      wide=extend(value);
    }
    auto bad=label(),done=label();
    line("cf.cond_br "+invalid+", ^"+bad+", ^"+done,span);
    blockLabel(bad);call("nex_small_overflow",{constant(byte?8:32,Type::I64,span),constant(span.line,Type::I64,span)},Type::Unit,span);
    line("llvm.unreachable",span);blockLabel(done);
    return {wide,e->type};
  }
  // Both operands of a binary32 operation have already been checked
  // and rounded. A literal of magnitude <= 2^102 stays below half an
  // ulp at FLT_MAX (2^103), even after its conversion from binary64.
  // This only proves finiteness. Preserve the sign-of-zero fixup below.
  static bool finiteSingle(const E &e,const std::string &op){
    if(op.empty())return false; // A cast or literal still needs a range check.
    for(size_t i=0;i<2;++i){
      const auto &arg=e->args[i];
      if(arg->kind!=Expr::Floating)continue;
      const auto magnitude=std::abs(std::bit_cast<double>(arg->number));
      if((op=="add" || op=="sub") && magnitude<=0x1p102)return true;
      if(op=="mul" && magnitude<=1.0)return true;
      if(op=="div" && i==1 && magnitude>=1.0)return true;
    }
    return false;
  }
  Value singleResult(const E &e,Value a,Value b,const std::string &op,bool normalize=true) {
    const auto span=e->span;
    auto truncate=[&](Value v){
      auto t=fresh();line(t+" = arith.truncf "+v.name+" : f64 to f32",span);return t;
    };
    auto value=truncate(a);
    if(!op.empty()){
      auto right=truncate(b),result=fresh();
      line(result+" = arith."+op+"f "+value+", "+right+" : f32",span);
      value=result;
    }
    if(!finiteSingle(e,op)){
      auto mag=fresh(),inf=fresh(),good=fresh(),bad=label(),done=label();
      line(mag+" = llvm.intr.fabs("+value+") : (f32) -> f32",span);
      line(inf+" = arith.constant 0x7F800000 : f32",span);
      line(good+" = arith.cmpf olt, "+mag+", "+inf+" : f32",span);
      line("cf.cond_br "+good+", ^"+done+", ^"+bad,span);
      blockLabel(bad);
      // Replay the exceptional edge in the oracle so that division by zero
      // and finite f64 values rounding to infinity stay distinct diagnostics.
      auto original=a;
      if(!op.empty())original=call("nex_f64_"+op,{a,b,constant(span.line,Type::I64,span)},Type::F64,span);
      call("nex_single",{original,constant(span.line,Type::I64,span)},Type::F64,span);
      line("llvm.unreachable",span);
      blockLabel(done);
    }
    if(normalize&&op!="add"&&op!="sub"){
      auto zero=fresh(),normalized=fresh();
      line(zero+" = arith.constant 0.0 : f32",span);
      line(normalized+" = arith.addf "+value+", "+zero+" : f32",span);
      value=normalized;
    }
    auto wide=fresh();
    line(wide+" = arith.extf "+value+" : f32 to f64",span);
    return {wide,e->type};
  }
  // A Tick used only by elapsed() needs one signed word. Sample at the
  // original call site, including when elapsed is evaluated much later.
  std::set<const Stmt*> clockBindings;
  std::set<const Expr*> clockDeltas;
  std::map<std::string,Value> ticks;
  void selectClocks(const Function &f){
    clockBindings.clear();clockDeltas.clear();ticks.clear();
    if(!localValues || !kernels || !kernels->directClock || f.closure || f.sourceEnsures)return;
    std::set<std::string> names;
    auto collect=[&](auto &&self,const std::vector<S> &body)->void{
      for(const auto &s:body){
        if(s->kind==Stmt::Let && s->expr->kind==Expr::Call && s->expr->text=="std::time::monotonic" &&
           p.function(s->expr->text).unit=="@std/time.nex"){
          clockBindings.insert(s.get());
          names.insert(s->name);
        }
        self(self,s->body);
        self(self,s->alternative);
      }
    };
    collect(collect,f.body);
    if(names.empty())return;
    auto visit=[&](auto &&self,const E &expr)->bool{
      if(!expr)return true;
      if(expr->kind==Expr::Name)return !names.contains(expr->text);
      if(expr->kind==Expr::Match || !expr->arms.empty())return false;
      if(expr->kind==Expr::Lambda && (expr->text.empty() || !p.function(expr->text).captures.empty()))return false;
      if(expr->kind==Expr::Call && expr->text=="unwrap"){
        const auto &elapsed=expr->args.front();
        if(elapsed->kind==Expr::Call && elapsed->text=="std::time::elapsed" &&
           p.function(elapsed->text).unit=="@std/time.nex" && elapsed->args.size()==2 &&
           std::all_of(elapsed->args.begin(),elapsed->args.end(),[&](const E &arg){
             return arg->kind==Expr::Name && names.contains(arg->text);
           })){
          clockDeltas.insert(expr.get());
          return true;
        }
      }
      for(auto &arg:expr->args)if(!self(self,arg))return false;
      return true;
    };
    auto check=[&](auto &&self,const std::vector<S> &body)->bool{
      for(auto &s:body){
        if(!s->arms.empty() || (s->kind!=Stmt::Let && s->kind!=Stmt::Var &&
           s->kind!=Stmt::Assign && s->kind!=Stmt::Expression && s->kind!=Stmt::If &&
           s->kind!=Stmt::While && s->kind!=Stmt::Return))return false;
        if((names.contains(s->name) && !clockBindings.contains(s.get())) ||
           !visit(visit,s->expr) || !self(self,s->body) || !self(self,s->alternative))return false;
      }
      return true;
    };
    if(!check(check,f.body) || names.size()!=clockBindings.size() ||
       std::any_of(f.params.begin(),f.params.end(),[&](const auto &a){return names.contains(a.name);})){
      clockBindings.clear();clockDeltas.clear();
    }
  }
  Value expression(E e,bool normalizeSingle=true){
    if(!e->type.narrow() && !(e->kind==Expr::Call && e->text.starts_with("$cast_")))
      return wideExpression(e);
    SiteScope site(activeSite,sites.at(e.get()));
    if(e->kind==Expr::Binary){
      const std::map<std::string,std::string> ops={{"+","add"},{"-","sub"},{"*","mul"},{"/","div"}};
      if(ops.contains(e->text)){
        const auto &op=ops.at(e->text);
        if(e->type.kind==Type::I64 && op!="div"){
          auto a=expression(e->args[0]);auto b=expression(e->args[1]);
          return smallInteger(e,a,b,op);
        }
        if(e->type.kind==Type::F64 && (directFloats()||scopedArithmeticActive)){
          // A following addition or subtraction of a nonzero normal
          // constant makes the sign of a zero product unobservable.
          const auto &rhs=e->args[1];
          const bool masksZero=(op=="add"||op=="sub")&&rhs->kind==Expr::Floating&&
            std::abs(std::bit_cast<double>(rhs->number))>=0x1p-126;
          auto a=expression(e->args[0],!masksZero);auto b=expression(rhs);
          return singleResult(e,a,b,op,normalizeSingle);
        }
      }
    }
    const bool cast=e->kind==Expr::Call&&e->text.starts_with("$cast_");
    auto result=cast?expression(e->args[0]):wideExpression(e);
    result.type=e->type;
    if(!e->type.narrow() || (!cast&&e->kind!=Expr::Binary&&e->kind!=Expr::Unary&&e->kind!=Expr::Floating))
      return result;
    if(e->type.kind==Type::I64)return smallInteger(e,result,{}, {});
    if(directFloats()||scopedArithmeticActive)return singleResult(e,result,{},{});
    return call("nex_single",{result,constant(e->span.line,Type::I64,e->span)},e->type,e->span);
  }
  Value wideExpression(E e){
    SiteScope site(activeSite,sites.at(e.get()));
    if(e->kind==Expr::FunctionRef||e->kind==Expr::Lambda){
      const auto &target=p.function(e->text);auto function=fresh(),pointer=fresh();auto signature=callableType(e->type);
      bool taskClosure=e->type.effects.contains("task")||privateTaskModule;
      if(taskClosure){auto code=taskDescriptor(target.name,e->span);pointer=code.name;}
      else{line(function+" = func.constant @"+closureSymbol(target)+" : "+signature,e->span);line(pointer+" = builtin.unrealized_conversion_cast "+function+" : "+signature+" to !llvm.ptr",e->span);}
      auto count=[&](int64_t value){return constant(value,Type::I64,e->span);};auto closure=call(taskClosure?"nex_task_closure_new":"nex_closure_new",{{pointer,Type::Str},count(e->args.size())},e->type,e->span);
      if(!taskClosure&&taskCodes.contains(target.name)){auto descriptor=fresh();line(descriptor+" = llvm.mlir.addressof @"+taskCodes.at(target.name)+" : !llvm.ptr",e->span);call("nex_task_closure_bind",{closure,{descriptor,Type::Str}},Type::Unit,e->span);}
      auto name=rawBytes(e->text,e->span);call("nex_record_name",{closure,name,count(e->text.size())},Type::Unit,e->span);
      for(size_t i=0;i<e->args.size();++i){auto value=expression(e->args[i]);auto name=rawBytes(target.captures[i].name,e->span);call("nex_record_field_name",{closure,count(i),name,count(target.captures[i].name.size())},Type::Unit,e->span);
        if(value.type.heap())call("nex_record_init_heap",{closure,count(i),value},Type::Unit,e->span);else call("nex_record_init_i64",{closure,count(i),asI64(value,e->span),count(scalarTag(value.type))},Type::Unit,e->span);release(value,e->span);
      }return closure;
    }
    if(e->kind==Expr::Invoke){
      auto closure=expression(e->args[0]);std::vector<Value> args{closure};for(size_t i=1;i<e->args.size();++i)args.push_back(expression(e->args[i]));
      auto error=e->args[0]->type.effects.contains("throw")?exceptionSlot(e->span):Value{};
      if(!error.name.empty())args.push_back(error);
      auto pointer=call("nex_closure_code",{closure},Type::Str,e->span);std::string operands,types;for(const auto &argument:args){if(!operands.empty()){operands+=", ";types+=", ";}operands+=argument.name;types+=ty(argument.type);}
      auto name=e->type==Type::Unit?"":fresh();line((name.empty()?"":name+" = ")+"llvm.call "+pointer.name+"("+operands+") : !llvm.ptr, ("+types+") -> "+ty(e->type),e->span);if(!error.name.empty())args.pop_back();for(auto argument:args)release(argument,e->span);if(!error.name.empty())checkSourceError(error,e->span);return {name,e->type};
    }
    if(e->kind==Expr::Match)return matching(e).first;
    if(e->kind==Expr::Integer||e->kind==Expr::Boolean)return constant(e->number,e->type,e->span);
    if(e->kind==Expr::Floating)return fromScalar(constant(e->number,Type::I64,e->span),Type::F64,e->span);
    if(e->kind==Expr::String)return text(e->text,e->span);
    if(e->kind==Expr::Name)return load(lookup(e->text),e->span);
    if(e->kind==Expr::List){
      auto list=numericFunction && !e->args.empty()
          ?call("nex_list_reserved",{constant(e->args.size(),Type::I64,e->span)},e->type,e->span)
          :call("nex_list_new",{},e->type,e->span);
      for(auto item:e->args){
        auto value=expression(item);
        if(numericFunction && value.type.heap()){
          call("nex_list_take_heap",{list,value},Type::Unit,item->span);
          continue;
        }
        if(value.type.heap())call("nex_list_append_heap",{list,value},Type::Unit,item->span);
        else call("nex_list_append_i64",{list,asI64(value,item->span),constant(scalarTag(value.type),Type::I64,item->span)},Type::Unit,item->span);
        release(value,item->span);
      }
      return list;
    }
    if(e->kind==Expr::Field){
      if(auto item=collectionPlan.operations.find(e->args[0].get());item!=collectionPlan.operations.end()){
        auto record=localOperation(e->args[0],item->second,true);
        auto address=wordAddress(record.name,e->number,e->span);
        return fromScalar(load({address,Type::I64,true},e->span,false),e->type,e->span);
      }
      if(!numericBindings.empty() && !e->type.heap())if(auto ptr=numericAddress(e)){
        auto word=load({ptr->name,Type::I64,true},e->span,false);
        return fromScalar(word,e->type,e->span);
      }
      // The binding remains alive throughout this single scalar projection.
      // An index expression or a temporary parent would need different lifetime proofs.
      if(directFloats() && !e->type.heap() && e->args[0]->kind==Expr::Name){
        auto parent=load(lookup(e->args[0]->text),e->span,false);
        if(recordViews.contains(parent.name)){
          auto word=call("nex_numeric_view_field",{parent,constant(e->number,Type::I64,e->span)},Type::I64,e->span);
          return fromScalar(word,e->type,e->span);
        }
        auto word=call("nex_numeric_field",{parent,constant(e->number,Type::I64,e->span),
                       constant(e->span.line,Type::I64,e->span)},Type::I64,e->span);
        return fromScalar(word,e->type,e->span);
      }
      bool borrow=localValues && e->args[0]->kind==Expr::Name;
      auto base=borrow?load(lookup(e->args[0]->text),e->span,false):expression(e->args[0]);
      return get(base,constant(e->number,Type::I64,e->span),e->type,e->span,!borrow);
    }
    if(e->kind==Expr::Index){
      auto source=e->args[0],offset=e->args[1];
      if(localValues && source->kind==Expr::Name && source->type==Type::Bytes){
        auto binding=lookup(source->text);
        if(auto it=byteViews.find(binding.name);it!=byteViews.end())return byteRead(e,binding,it->second);
      }
      if(source->kind==Expr::Name&&source->type.fixed()){
        auto binding=lookup(source->text);
        if(auto it=fixedViews.find(binding.name);it!=fixedViews.end())return fixedRead(e,binding,it->second);
      }
      bool simple=localValues && (offset->kind==Expr::Integer || offset->kind==Expr::Name);
      if(directFloats() && simple && source->kind==Expr::Field && source->type.kind==Type::List &&
         source->args[0]->kind==Expr::Name && !e->type.heap()){
        auto record=load(lookup(source->args[0]->text),source->span,false);
        auto fn=recordViews.contains(record.name)?"nex_numeric_view_subscript":"nex_numeric_subscript";
        auto word=call(fn,{record,constant(source->number,Type::I64,source->span),
                       expression(offset),constant(e->span.line,Type::I64,e->span)},Type::I64,e->span);
        return fromScalar(word,e->type,e->span);
      }
      bool borrow=simple && source->kind==Expr::Name;
      auto base=borrow?load(lookup(source->text),source->span,false):expression(source);
      auto index=expression(offset);
      return get(base,index,e->type,e->span,!borrow);
    }
    if(e->kind==Expr::Call){
      if(auto item=collectionPlan.operations.find(e.get());item!=collectionPlan.operations.end())
        return localOperation(e,item->second);
      if(numericFunction && kernels && kernels->directMapping && e->text=="unwrap"){
        const auto &mapped=e->args.front();
        if(mapped->kind==Expr::Call && mapped->text=="std::mapped::region" &&
           p.function(mapped->text).unit=="@std/mapped.nex" && mapped->args[0]->kind==Expr::String){
          const auto &path=mapped->args[0]->text;
          return call("nex_map_literal",{rawBytes(path,e->span),constant(path.size(),Type::I64,e->span),
            expression(mapped->args[1]),expression(mapped->args[2]),constant(e->span.line,Type::I64,e->span)},
            e->type,e->span);
        }
      }
      if(clockDeltas.contains(e.get())){
        const auto &args=e->args.front()->args;
        return call("nex_elapsed_unwrap",{ticks.at(args[0]->text),ticks.at(args[1]->text),
                    constant(e->span.line,Type::I64,e->span)},Type::I64,e->span);
      }
      if(numericFunction && kernels && kernels->directAffine && e->text=="unwrap" &&
         e->args[0]->kind==Expr::Call && e->args[0]->text=="std::dense::affine_f32" &&
         p.function(e->args[0]->text).unit=="@std/dense.nex"){
        const auto &args=e->args[0]->args;
        auto input=expression(args[0]);
        auto scale=asI64(expression(args[1]),e->span);
        auto bias=asI64(expression(args[2]),e->span);
        auto result=call("nex_dense_affine_unwrap",
          {input,scale,bias,constant(e->span.line,Type::I64,e->span)},e->type,e->span);
        release(input,e->span);
        return result;
      }
      if(numericFunction && kernels && kernels->directStorage && e->text=="unwrap")
        if(auto result=directStorageRead(e))return *result;
      if(localValues && e->text=="unwrap" && e->args.size()==1 &&
         e->args[0]->kind==Expr::Call && e->args[0]->text=="ok")
        return expression(e->args[0]->args.at(0));
      if(localValues && e->text=="len" && e->args[0]->kind==Expr::Name){
        auto source=lookup(e->args[0]->text);
        if(source.type.fixed())return constant(source.type.extent(),Type::I64,e->span);
        if(auto it=byteViews.find(source.name);it!=byteViews.end())return it->second.length;
        if(rowLengths.contains(source.name))return rowLengths.at(source.name);
        return call("nex_length",{load(source,e->span,false)},Type::I64,e->span);
      }
      if(numericFunction && context->standardRound && e->text=="unwrap" &&
         e->args[0]->kind==Expr::Call && e->args[0]->text=="std::float_math::round_f32")
        return roundBinary32(e);
      if(numericFunction && context->standardSort && e->text.starts_with("std::lists::sort_by<") &&
         e->args.size()==2 && (e->args[1]->kind==Expr::Lambda || e->args[1]->kind==Expr::FunctionRef)){
        if(auto sort=numericSort(p.function(e->args[1]->text))){
          auto input=expression(e->args[0]);
          auto c=[&](int64_t n){return constant(n,Type::I64,e->span);};
          auto result=call("nex_numeric_sort",{input,c(sort->field),c(sort->floating),
                           c(sort->descending),c(e->span.line)},e->type,e->span);
          release(input,e->span);
          return result;
        }
      }
      if(returnsWords(e->text))return factoryCall(e,outputSlots.at(e.get()),true);
      if(borrowsProbe(e->text))return callWithProbe(e);
      if(numericTarget(e->text)){
        std::vector<Value> values;
        for(const auto &arg:e->args)
          values.push_back(arg->type.heap()?packNumeric(arg):expression(arg));
        return call(nativeSymbol(e->text),values,e->type,e->span);
      }
      // Direct synchronous calls take borrowed parameters. Keep a named input alive
      // in its caller instead of allocating a temporary handle. In particular
      // the list retains its dense view across repeated read-only traversals.
      if(localValues && localValues->dependencies.contains(e->text) &&
         (!context || !context->selectors.contains(e->text)) &&
         std::any_of(e->args.begin(),e->args.end(),[](const E &a){return a->type.heap();}) &&
         simpleBorrowedCall(e)){
        const auto &target=p.function(e->text);
        if(!target.foreign && !target.closure &&
           (target.effects.empty() || (numericFunction && target.effects==std::set<std::string>{"state"}))){
          std::vector<Value> values;
          for(const auto &arg:e->args)
            values.push_back(arg->type.heap()?load(lookup(arg->text),arg->span,false):expression(arg));
          return call(nativeSymbol(target.name),values,e->type,e->span);
        }
      }
      std::vector<Value> args;for(auto a:e->args)args.push_back(expression(a));Value result;
      auto c=[&](int64_t v){return constant(v,Type::I64,e->span);};
      if(auto variant=p.variant(e->text)){
        result=call("nex_enum_new",{c(variant->fields.size()),c(variant->ordinal)},e->type,e->span);
        auto name=rawBytes(e->text,e->span);call("nex_record_name",{result,name,c(e->text.size())},Type::Unit,e->span);
        for(size_t i=0;i<args.size();++i){const auto &field=variant->fields[i];auto name=rawBytes(field.name,e->span);call("nex_record_field_name",{result,c(i),name,c(field.name.size())},Type::Unit,e->span);
          if(args[i].type.heap())call("nex_record_init_heap",{result,c(i),args[i]},Type::Unit,e->span);else call("nex_record_init_i64",{result,c(i),asI64(args[i],e->span),c(scalarTag(args[i].type))},Type::Unit,e->span);}
      }else if(p.hasStructure(e->text)){
        result=boxedRecord(e->text,e->type,args,e->span);
      }else if(supportsManagedReferences(p)&&e->text=="cell_new"){
        if(args[0].type.heap())result=call("nex_cell_new_heap",{args[0],c(e->span.line)},e->type,e->span);
        else result=call("nex_cell_new_i64",{asI64(args[0],e->span),c(scalarTag(args[0].type)),c(e->span.line)},e->type,e->span);
      }else if(supportsManagedReferences(p)&&e->text=="cell_read"){
        if(e->type.heap())result=call("nex_cell_read_heap",{args[0],c(e->span.line)},e->type,e->span);
        else result=fromScalar(call("nex_cell_read_i64",{args[0],c(scalarTag(e->type)),c(e->span.line)},Type::I64,e->span),e->type,e->span);
      }else if(supportsManagedReferences(p)&&e->text=="cell_write"){
        if(args[1].type.heap())call("nex_cell_write_heap",{args[0],args[1],c(e->span.line)},Type::Unit,e->span);
        else call("nex_cell_write_i64",{args[0],asI64(args[1],e->span),c(scalarTag(args[1].type)),c(e->span.line)},Type::Unit,e->span);
        result={"",Type::Unit};
      }else if(supportsManagedReferences(p)&&e->text=="cell_collect")result=call("nex_cell_collect",{c(e->span.line)},Type::Unit,e->span);
      else if(e->text=="$list_start"){
        // The compiler's bulk constructor has already evaluated and checked
        // the count. A predicate can discard every item, so reserve only for
        // exact-length generators, transforms and scans.
        if(numericFunction && numericFunction->compilerListBuilder && numericFunction->params.size()!=3)
          result=call("nex_list_reserved",{load(lookup("nex_bulk_count"),e->span,false)},e->type,e->span);
        else result=call("nex_list_new",{},e->type,e->span);
      }
      else if(e->text=="$read_utc_millis"||e->text=="$read_monotonic_nanos")
        result=call("nex_"+e->text.substr(1),{},e->type,e->span);
      else if(e->text=="$list_append"){
        if(numericFunction && args[1].type.heap()){
          call("nex_list_take_heap",args,Type::Unit,e->span);
          args.pop_back();
        }else if(args[1].type.heap())call("nex_list_append_heap",args,Type::Unit,e->span);
        else call("nex_list_append_i64",{args[0],asI64(args[1],e->span),c(scalarTag(args[1].type))},Type::Unit,e->span);
        result={"",Type::Unit};
      }else if(e->text=="$list_finish"){
        result=args[0];args.clear();
      }else if(e->text=="$text_join"){
        result=call("nex_text_join",args,e->type,e->span);
        release(args[0],e->span);args.clear();
      }else if(e->text=="$bytes_finish"){
        result=call("nex_bytes_from_octets",args,e->type,e->span);
        release(args[0],e->span);args.clear();
      }else if(e->text=="parallel_map"){
        auto symbol="nex_parallel_bridge_"+hash(selectedFunction->name+":"+sites.at(e.get()));
        parallelThunks.emplace(symbol,ParallelThunk{selectedFunction,e});
        auto function=fresh(),pointer=fresh();const std::string signature="(!llvm.ptr, i64, !llvm.ptr, !llvm.ptr) -> ()";
        line(function+" = func.constant @"+symbol+" : "+signature,e->span);
        line(pointer+" = builtin.unrealized_conversion_cast "+function+" : "+signature+" to !llvm.ptr",e->span);
        auto kind=[](const Type&t){return t.heap()?3:t==Type::F64?2:t==Type::Bool?1:0;};
        result=call("nex_parallel_map",{args[0],args[1],args[2],{pointer,Type::Str},c(kind(*e->args[0]->type.element)),c(kind(*e->type.element)),c(e->span.line)},e->type,e->span);
      }else if(e->text=="print"){
        result=args[0].type.heap()?call("nex_print_heap",{args[0]},Type::Unit,e->span):args[0].type==Type::F64?call("nex_print_f64",{args[0]},Type::Unit,e->span):call(args[0].type==Type::Bool?"nex_print_bool":"nex_print_i64",{asI64(args[0],e->span)},Type::Unit,e->span);
      }else if(e->text=="assert"){
        auto failure=label(),success=label();line("cf.cond_br "+args[0].name+", ^"+success+", ^"+failure,e->span);
        blockLabel(failure);call("nex_assert",{c(0),c(e->span.line)},Type::Unit,e->span);line("llvm.unreachable",e->span);
        blockLabel(success);result={"",Type::Unit};
      }
      else if(e->text=="len")result=call("nex_length",args,Type::I64,e->span);
      else if(e->text=="str")result=args[0].type.heap()?call("nex_format_heap",args,Type::Str,e->span):call("nex_format_i64",{asI64(args[0],e->span),c(scalarTag(args[0].type))},Type::Str,e->span);
      else if(e->text=="ok")result=args[0].type.heap()?call("nex_ok_heap",args,e->type,e->span):call("nex_ok_i64",{asI64(args[0],e->span),c(scalarTag(args[0].type))},e->type,e->span);
      else if(e->text=="as_f64"||e->text=="as_i64")result=call("nex_"+e->text,{args[0],c(e->span.line)},e->type,e->span);
      else if(e->text=="bytes"||e->text=="utf8_bytes"||e->text=="decode_utf8"||e->text=="encode_base64"||e->text=="decode_base64")result=call(e->text=="bytes"?"nex_bytes_from_integers":"nex_"+e->text,{args[0],c(e->span.line)},e->type,e->span);
      else if(e->text=="err")result=call("nex_err",args,e->type,e->span);
      else if(e->text=="is_ok")result=asBool(call("nex_is_ok",args,Type::I64,e->span),e->span);
      else if(e->text=="unwrap"){
        result=call(e->type.heap()?"nex_unwrap_heap":"nex_unwrap_i64",{args[0],c(e->span.line)},e->type.heap()?e->type:Type(Type::I64),e->span);
        result=fromScalar(result,e->type,e->span);
      }
      else if(e->text=="error_code"||e->text=="error_message")result=call("nex_error_text",{args[0],c(e->text=="error_message")},Type::Str,e->span);
      else if(e->text=="$format_external_json"){
        auto missing=null(Type::Str,e->span);
        result=call("nex_external_json",{c(4),args[0],missing,args[1],c(0),c(0),rawBytes("{}",e->span),c(2),c(e->span.line)},e->type,e->span);
      }
      else if(e->text=="$read_external_json"||e->text=="$write_external_json"||e->text=="$select_external_json"){
        bool write=e->text=="$write_external_json",select=e->text=="$select_external_json";
        auto missing=null(Type::Str,e->span);
        auto value=write?args[0]:args.size()==3?args[2]:missing;
        auto schema=write||select?std::string("{}"):json(wireSchema(p,*e->type.element),false);
        auto bytes=rawBytes(schema,e->span);
        auto op=write?1:select?2:args.size()==3?3:0;
        result=call("nex_external_json",{c(op),write?missing:args[0],args.size()>=2?args[1]:missing,
          value.type.heap()?value:missing,value.type.heap()?c(0):asI64(value,e->span),
          value.type.heap()?c(0):c(scalarTag(value.type)),bytes,c(schema.size()),c(e->span.line)},e->type,e->span);
      }
      else if(e->text=="encode_json")result=args[0].type.heap()?call("nex_encode_json_heap",{args[0],c(e->span.line)},Type::Str,e->span):call("nex_encode_json_i64",{asI64(args[0],e->span),c(scalarTag(args[0].type)),c(e->span.line)},Type::Str,e->span);
      else if(e->text=="decode_json"){
        auto schema=json(wireSchema(p,e->annotation),false);auto bytes=rawBytes(schema,e->span);result=call("nex_decode_json",{args[0],bytes,c(schema.size()),c(e->span.line)},e->type,e->span);
      }
      else if(e->text=="read_env")result=call("nex_read_env",args,e->type,e->span);
      else if(supportsExternalResources(p)&&externalResourceBuiltins().contains(e->text))result=asBool(call("nex_"+e->text,{args[0],c(e->span.line)},Type::I64,e->span),e->span);
      else if(e->text=="$os_random_bytes")result=call("nex_sdk_random",{args[0],c(e->span.line)},e->type,e->span);
      else if(e->text=="$run_process")result=call("nex_sdk_process",{args[0],args[1],args[2],args[3],c(e->span.line)},e->type,e->span);
      else if(const auto op=collectionIntrinsicIndex(e->text);e->text.starts_with('$')&&op>=0){
        const bool key=op==5||op==6||(op>=9&&op<=11);
        const bool value=op==1||op==2||op==6||op==10;
        const bool heap=value&&args.back().type.heap();
        result=call("nex_collection_op",{c(op),args[0],key?args[1]:c(0),heap?args.back():null(Type::Str,e->span),
          value&&!heap?asI64(args.back(),e->span):c(0),c(value&&!heap?scalarTag(args.back().type):0),
          c(e->span.line)},e->type,e->span);
      }
      else if(const auto storage=storageIntrinsicIndex(e->text);e->text.starts_with('$')&&storage>=0){
        std::vector<Value> inputs{c(storage),args[0]};
        for(size_t i=1;i<=4;++i)inputs.push_back(i<args.size()?asI64(args[i],e->span):c(0));
        inputs.push_back(c(e->span.line));
        result=call("nex_storage",inputs,e->type,e->span);
      }
      else if(const auto buffer=bufferIntrinsicIndex(e->text);e->text.starts_with('$')&&buffer>=0)
        result=call("nex_buffer",{c(buffer),args[0],args.size()>1?args[1]:c(0),args.size()>2?args[2]:c(0),c(e->span.line)},e->type,e->span);
      else if(const auto sql=sqlIntrinsicIndex(e->text);e->text.starts_with('$')&&sql>=0){
        const bool migration=sql%3==2;
        result=call("nex_sdk_sql",{c(sql),migration?null(Type::Str,e->span):args[0],args[1],
          migration?args[0]:c(0),c(e->span.line)},e->type,e->span);
      }
      else if(const auto op=denseIntrinsicIndex(e->text);e->text.starts_with('$')&&op>=0){
        std::vector<Value> inputs{c(op),args[0],null(Type::Bytes,e->span),c(0),c(0),c(0),c(e->span.line)};
        size_t next=3;
        for(size_t i=1;i<args.size();++i){
          if(args[i].type.heap())inputs[2]=args[i];
          else inputs.at(next++)=asI64(args[i],e->span);
        }
        result=call("nex_dense",inputs,e->type,e->span);
      }
      else if(const auto utility=utilityIntrinsicIndex(e->text);e->text.starts_with('$')&&utility>=0){
        const auto line=c(e->span.line);
        if(utility==httpOperationUtility)
          result=call("nex_http_operation",{args[0],args[1],args[2],args[3],line},e->type,e->span);
        else if(utility>=firstFloatUtility)
          result=call("nex_sdk_float",{c(utility-firstFloatUtility),args[0],line},e->type,e->span);
        else if(fileUtility(utility))
          result=call("nex_fs_mutate",{c(utility-firstFileUtility),args[0],args.size()==2?args[1]:null(Type::Str,e->span),line},e->type,e->span);
        else {
          const auto number=utility==1?args[0]:c(0);
          const auto bytes=utility>=2?args[0]:null(Type::Bytes,e->span);
          result=call("nex_sdk_console",{c(utility),number,bytes,line},e->type,e->span);
        }
      }
      else if(const auto data=dataIntrinsicIndex(e->text);e->text.starts_with('$')&&data>=0){
        std::vector<Value> operands{c(data),args[0],null(Type::Str,e->span),c(0),c(e->span.line)};
        for(size_t i=1;i<args.size();++i)operands[dataIntrinsics[data].operands[i]=='s'?2:3]=args[i];
        result=call("nex_sdk_data",operands,e->type,e->span);
      }
      else if(const auto icu=icuIntrinsicIndex(e->text);e->text.starts_with('$')&&icu>=0){
        const auto absent=null(Type::Str,e->span);
        std::vector<Value> operands{c(icu),absent,absent,absent,c(0),c(e->span.line)};
        for(size_t i=0;i<args.size();++i)operands[icuIntrinsics[icu].operands[i]=='s'?i+1:4]=args[i];
        result=call("nex_sdk_icu",operands,e->type,e->span);
      }
      else if(e->text=="$http_public_query")result=call("nex_http_public_query",{args[0],args[1],c(e->span.line)},e->type,e->span);
      else if(e->text=="$map_readonly")result=call("nex_map_readonly",{args[0],args[1],args[2],c(e->span.line)},e->type,e->span);
      else if(e->text=="$scan_files")result=call("nex_scan_files",{args[0],args[1],args[2],c(e->span.line)},e->type,e->span);
      else if(e->text=="file_read_text"||e->text=="file_write_text"||e->text=="file_read_bytes"||e->text=="file_write_bytes"||streamFileBuiltins().contains(e->text)){
        auto operands=args;operands.push_back(c(e->span.line));bool scalar=e->type==Type::Bool;
        result=call("nex_"+e->text,operands,scalar?Type(Type::I64):e->type,e->span);if(scalar)result=asBool(result,e->span);
      }
      else if(e->text=="store_get"||e->text=="store_put"||e->text=="store_remove"||e->text=="store_keys"){
        auto operands=args;operands.push_back(c(e->span.line));result=call("nex_"+e->text,operands,e->type,e->span);
      }
      else if(e->text=="slice")result=call("nex_string_slice",{args[0],args[1],args[2],c(e->span.line)},e->type,e->span);
      else if(e->text=="contains")result=asBool(call("nex_string_contains",args,Type::I64,e->span),e->span);
      else if(e->text=="push"||e->text=="set"){
        bool set=e->text=="set";auto value=args.back(),index=set?args[1]:c(0);
        if(value.type.heap())result=call("nex_list_update_heap",{args[0],index,value,c(set),c(e->span.line)},e->type,e->span);
        else result=call("nex_list_update_i64",{args[0],index,asI64(value,e->span),c(scalarTag(value.type)),c(set),c(e->span.line)},e->type,e->span);
      }else {
        if(directFloats() && args.size()==2){
          auto found=context->selectors.find(e->text);
          if(found!=context->selectors.end()){
            const auto &sel=found->second;
            if(auto op=extreme(e->text);!op.empty()){
              auto name=fresh();
              line(name+" = arith."+op+" "+args[0].name+", "+args[1].name+" : f64",e->span);
              return {name,Type::F64};
            }
            auto choose=compareFloat(sel.predicate,args[sel.left],args[sel.right],e->span);
            auto name=fresh();
            line(name+" = arith.select "+choose.name+", "+args[sel.yes].name+", "+
                 args[sel.no].name+" : f64",e->span);
            return {name,Type::F64};
          }
        }
        auto error=p.function(e->text).effects.contains("throw")?exceptionSlot(e->span):Value{};
        if(!error.name.empty())args.push_back(error);
        result=call(nativeSymbol(e->text),args,e->type,e->span);
        if(!error.name.empty()){args.pop_back();for(auto a:args)release(a,e->span);checkSourceError(error,e->span);return result;}
      }
      for(auto a:args)release(a,e->span);return result;
    }
    if(e->kind==Expr::Propagate){
      auto result=expression(e->args[0]);auto valid=asBool(call("nex_is_ok",{result},Type::I64,e->span),e->span);
      auto success=label(),failure=label();line("cf.cond_br "+valid.name+", ^"+success+", ^"+failure,e->span);
      blockLabel(failure);returnValue(result,e->span);
      blockLabel(success);auto value=call(e->type.heap()?"nex_unwrap_heap":"nex_unwrap_i64",{result,constant(e->span.line,Type::I64,e->span)},e->type.heap()?e->type:Type(Type::I64),e->span);
      value=fromScalar(value,e->type,e->span);release(result,e->span);return value;
    }
    Value a=expression(e->args[0]);
    if(e->kind==Expr::Unary){
      if(e->text=="-")return a.type==Type::F64?call("nex_f64_neg",{a,constant(e->span.line,Type::I64,e->span)},a.type,e->span):checkedInteger("neg",constant(0,Type::I64,e->span),a,e->span);
      auto one=constant(1,Type::Bool,e->span);auto n=fresh();line(n+" = arith.xori "+a.name+", "+one.name+" : i1",e->span);return {n,Type::Bool};
    }
    const auto &op=e->text;
    if(op=="&&"||op=="||"){
      auto rhs=label(),shortcut=label(),end=label();auto slot=shortSlots.at(e.get());
      line("cf.cond_br "+a.name+", ^"+(op=="&&"?rhs:shortcut)+", ^"+(op=="&&"?shortcut:rhs),e->span);
      blockLabel(shortcut);store(constant(op=="||",Type::Bool,e->span),slot,e->span);line("cf.br ^"+end,e->span);
      blockLabel(rhs);store(expression(e->args[1]),slot,e->span);line("cf.br ^"+end,e->span);
      blockLabel(end);return load({slot,Type::Bool,true},e->span);
    }
    auto b=expression(e->args[1]);
    if(a.type.heap()){
      Value result;
      if(op=="+")result=call("nex_heap_concat",{a,b,constant(e->span.line,Type::I64,e->span)},e->type,e->span);
      else{
        result=asBool(call("nex_heap_equal",{a,b},Type::I64,e->span),e->span);
        if(op=="!="){auto one=constant(1,Type::Bool,e->span);auto n=fresh();line(n+" = arith.xori "+result.name+", "+one.name+" : i1",e->span);result={n,Type::Bool};}
      }
      release(a,e->span);release(b,e->span);return result;
    }
    static const std::map<std::string,std::string> arithmetic={{"+","add"},{"-","sub"},{"*","mul"},{"/","div"},{"%","mod"}};
    if(a.type==Type::F64){
      if((directFloats() || scopedArithmeticActive) && op!="%"){
        if(arithmetic.contains(op))return checkedFloat(arithmetic.at(op),a,b,e);
        return compareFloat(op,a,b,e->span);
      }
      if(arithmetic.contains(op))return call("nex_f64_"+arithmetic.at(op),{a,b,constant(e->span.line,Type::I64,e->span)},Type::F64,e->span);
      const std::map<std::string,int64_t> comparisons={{"==",0},{"!=",1},{"<",2},{"<=",3},{">",4},{">=",5}};
      return asBool(call("nex_f64_compare",{a,b,constant(comparisons.at(op),Type::I64,e->span),constant(e->span.line,Type::I64,e->span)},Type::I64,e->span),e->span);
    }
    if(arithmetic.contains(op)){
      if(!ranges.arithmetic.contains(e.get()))return checkedInteger(arithmetic.at(op),a,b,e->span);
      auto value=fresh();
      line(value+" = arith."+arithmetic.at(op)+"i "+a.name+", "+b.name+" : i64",e->span);
      return {value,e->type};
    }
    static const std::map<std::string,std::string> predicates={{"==","eq"},{"!=","ne"},{"<","slt"},{"<=","sle"},{">","sgt"},{">=","sge"}};
    auto n=fresh();line(n+" = arith.cmpi "+predicates.at(op)+", "+a.name+", "+b.name+" : "+ty(a.type),e->span);return {n,Type::Bool};
  }
  bool statements(const std::vector<S> &body,bool scoped=true){
    auto previousDebugScope=debug.scope;
    if(scoped){scopes.emplace_back();if(!body.empty())debug.scope=debug.block(body.front()->span);}bool returned=false;
    for(size_t index=0;index<body.size();++index){
      auto s=body[index];
      SiteScope site(activeSite,sites.at(s.get()));
      if(index+1<body.size() && emitPairedBindings(s,body[index+1])){++index;continue;}
      switch(s->kind){
      case Stmt::TypedThrow:{
        auto key=text(s->errorTypeKey,s->span),name=text(typeName(s->type),s->span);auto value=expression(s->expr);Value error;
        if(value.type.heap())error=call("nex_source_error_typed_heap",{key,name,value,constant(s->span.line,Type::I64,s->span)},Type::Str,s->span);
        else error=call("nex_source_error_typed_scalar",{key,name,asI64(value,s->span),constant(scalarTag(value.type),Type::I64,s->span),constant(s->span.line,Type::I64,s->span)},Type::Str,s->span);
        release(value,s->span);release(key,s->span);release(name,s->span);raiseSourceError(error,s->span);returned=true;break;
      }
      case Stmt::TypedTry:{
        auto handler=label(),end=label();handlers.push_back({handler,scopes.size(),exceptionOwners.size()});
        auto protectedOwner=call("nex_owned_enter",{},Type::I64,s->span);exceptionOwners.push_back(protectedOwner);
        bool a=statements(s->body);if(!a){call("nex_owned_leave",{protectedOwner,null(Type::Str,s->span)},Type::Unit,s->span);line("cf.br ^"+end,s->span);}
        exceptionOwners.pop_back();bool used=handlers.back().used;handlers.pop_back();
        if(!used){if(!a)blockLabel(end);returned=a;break;}
        auto incoming=fresh();out<<"  ^"<<handler<<"("<<incoming<<": !llvm.ptr):\n";
        auto owner=call("nex_owned_enter",{},Type::I64,s->span);exceptionOwners.push_back(owner);scopes.emplace_back();
        const auto &packetSlot=catchSlots.at(s.get()).front();auto packet=call("nex_retain",{{incoming,Type::Str}},Type::Str,s->span);release({incoming,Type::Str},s->span);
        setSlotOwner(packetSlot);store(packet,packetSlot,s->span);Value caught{packetSlot,Type::Str,true};scopes.back()["$caught"]=caught;caughtErrors.push_back(caught);
        bool normal=!a,closed=false;
        for(auto clause:s->alternative){
          bool typed=clause->type!=Type::Unknown;auto selected=label(),next=label();
          if(typed){auto key=text(clause->errorTypeKey,clause->span);auto matches=asBool(call("nex_source_error_matches",{packet,key,constant(clause->span.line,Type::I64,clause->span)},Type::I64,clause->span),clause->span);release(key,clause->span);line("cf.cond_br "+matches.name+", ^"+selected+", ^"+next,clause->span);}
          else line("cf.br ^"+selected,clause->span);
          blockLabel(selected);auto previousDebug=debug.scope;debug.scope=debug.block(clause->span);
          auto clauseOwner=call("nex_owned_enter",{},Type::I64,clause->span);exceptionOwners.push_back(clauseOwner);scopes.emplace_back();
          const auto &entries=catchSlots.at(clause.get());auto t=typed?clause->type:Type(Type::Str);Value value;
          if(typed){
            auto key=text(clause->errorTypeKey,clause->span);int64_t kind=0;
            if(t.heap()){
              kind=sourceErrorHeapKind(p,t,clause->span);
              value=call("nex_source_error_heap",{packet,key,constant(kind,Type::I64,clause->span),constant(clause->span.line,Type::I64,clause->span)},t,clause->span);
            }else value=fromScalar(call("nex_source_error_scalar",{packet,key,constant(scalarTag(t),Type::I64,clause->span),constant(clause->span.line,Type::I64,clause->span)},Type::I64,clause->span),t,clause->span);
            release(key,clause->span);
          }else value=call("nex_source_error_code",{packet},Type::Str,clause->span);
          setSlotOwner(entries[0]);store(value,entries[0],clause->span);scopes.back()[clause->name]={entries[0],t,true};describeStorage(clause->name,t,clause->span,entries[0]);
          if(!typed){auto message=call("nex_source_error_message",{packet},Type::Str,clause->span);setSlotOwner(entries[1]);store(message,entries[1],clause->span);scopes.back()[clause->catchMessage]={entries[1],Type::Str,true};describeStorage(clause->catchMessage,Type::Str,clause->span,entries[1]);}
          if(clause->expr){auto condition=expression(clause->expr);if(!totalSourceHandler(clause)){auto accepted=label(),rejected=label();line("cf.cond_br "+condition.name+", ^"+accepted+", ^"+rejected,clause->expr->span);blockLabel(rejected);cleanup(scopes.back(),clause->span);call("nex_owned_leave",{clauseOwner,null(Type::Str,clause->span)},Type::Unit,clause->span);line("cf.br ^"+next,clause->span);blockLabel(accepted);}}
          bool ends=statements(clause->body,false);
          if(!ends){normal=true;cleanup(scopes.at(scopes.size()-2),clause->span);call("nex_owned_leave",{clauseOwner,null(Type::Str,clause->span)},Type::Unit,clause->span);call("nex_owned_leave",{owner,null(Type::Str,clause->span)},Type::Unit,clause->span);line("cf.br ^"+end,clause->span);}
          scopes.pop_back();exceptionOwners.pop_back();debug.scope=previousDebug;
          if(!typed&&totalSourceHandler(clause)){closed=true;break;}
          blockLabel(next);
        }
        if(!closed){if(handlers.empty()&&exceptionOutput.name.empty()){call("nex_source_error_unmatched",{constant(s->span.line,Type::I64,s->span)},Type::Unit,s->span);line("llvm.unreachable",s->span);}else raiseSourceError(load(caught,s->span),s->span);}
        caughtErrors.pop_back();scopes.pop_back();exceptionOwners.pop_back();if(normal)blockLabel(end);returned=!normal;break;
      }
      case Stmt::CatchClause:throw Error("E_INTERNAL","native handler clause outside its protected statement",s->span);
      case Stmt::Finally:{
        auto handler=label(),end=label();
        auto owner=call("nex_owned_enter",{},Type::I64,s->span);exceptionOwners.push_back(owner);
        finalizers.push_back({s,scopes.size(),handlers.size(),exceptionOwners.size(),caughtErrors.size(),debug.scope});
        handlers.push_back({handler,scopes.size(),exceptionOwners.size()});
        auto protectedOwner=call("nex_owned_enter",{},Type::I64,s->span);exceptionOwners.push_back(protectedOwner);
        bool protectedReturns=statements(s->body);
        if(!protectedReturns)call("nex_owned_leave",{protectedOwner,null(Type::Str,s->span)},Type::Unit,s->span);
        exceptionOwners.pop_back();bool used=handlers.back().used;handlers.pop_back();finalizers.pop_back();
        bool normalReturns=protectedReturns;
        if(!protectedReturns){
          normalReturns=emitFinalizer(s);
          if(!normalReturns){call("nex_owned_leave",{owner,null(Type::Str,s->span)},Type::Unit,s->span);line("cf.br ^"+end,s->span);}
        }
        if(used){
          auto error=fresh();out<<"  ^"<<handler<<"("<<error<<": !llvm.ptr):\n";
          const auto &slot=catchSlots.at(s.get()).front();setSlotOwner(slot);store({error,Type::Str},slot,s->span);
          // A pending source error is owned, but is not a lexical catch. Bare
          // throw in the finalizer still selects an enclosing source catch.
          scopes.emplace_back();scopes.back()["$finally_error"]={slot,Type::Str,true};
          if(!emitFinalizer(s)){
            // Typed dispatch still has a nonmatching CFG edge after a statically
            // total typed catch. A surrounding finally must lower that edge in a
            // pure function too; an actual packet there violates the checked
            // effect contract. Keep the existing fatal type guard, rather than
            // inventing an outward error ABI or rejecting this valid function.
            if(handlers.empty()&&exceptionOutput.name.empty()){
              call("nex_source_error_unmatched",{constant(s->span.line,Type::I64,s->span)},Type::Unit,s->span);
              line("llvm.unreachable",s->span);
            }else raiseSourceError(load({slot,Type::Str,true},s->span),s->span);
          }
          scopes.pop_back();
        }
        exceptionOwners.pop_back();
        if(!normalReturns)blockLabel(end);returned=normalReturns;break;
      }
      case Stmt::Throw:{
        if(!exceptionPrototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require the experimental emitter",s->span);
        Value error;
        if(s->expr){auto code=expression(s->expr->args[0]);auto message=expression(s->expr->args[1]);error=call("nex_source_error_new",{code,message,constant(s->span.line,Type::I64,s->span)},Type::Str,s->span);release(code,s->span);release(message,s->span);}
        else error=load(caughtErrors.back(),s->span);
        raiseSourceError(error,s->span);returned=true;break;
      }
      case Stmt::Try:{
        if(!exceptionPrototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require the experimental emitter",s->span);
        auto handler=label(),end=label();handlers.push_back({handler,scopes.size(),exceptionOwners.size()});
        auto owner=call("nex_owned_enter",{},Type::I64,s->span);exceptionOwners.push_back(owner);
        bool a=statements(s->body);if(!a){call("nex_owned_leave",{owner,null(Type::Str,s->span)},Type::Unit,s->span);line("cf.br ^"+end,s->span);}
        exceptionOwners.pop_back();bool used=handlers.back().used;handlers.pop_back();
        // Only explicit source-error edges enter a catch. Do not emit an orphan
        // handler when the checked try body has no throwing operation.
        if(!used){if(!a)blockLabel(end);returned=a;break;}
        auto error=fresh();out<<"  ^"<<handler<<"("<<error<<": !llvm.ptr):\n";
        owner=call("nex_owned_enter",{},Type::I64,s->span);exceptionOwners.push_back(owner);scopes.emplace_back();
        const auto &entries=catchSlots.at(s.get());
        auto caught=call("nex_retain",{{error,Type::Str}},Type::Str,s->span);release({error,Type::Str},s->span);
        setSlotOwner(entries[0]);store(caught,entries[0],s->span);Value binding{entries[0],Type::Str,true};scopes.back()["$caught"]=binding;caughtErrors.push_back(binding);
        for(size_t i=1;i<3;++i){auto value=call(i==1?"nex_source_error_code":"nex_source_error_message",{caught},Type::Str,s->span);setSlotOwner(entries[i]);store(value,entries[i],s->span);auto name=i==1?s->name:s->catchMessage;scopes.back()[name]={entries[i],Type::Str,true};describeStorage(name,Type::Str,s->span,entries[i]);}
        if(s->expr){
          auto condition=expression(s->expr);
          if(!totalSourceHandler(s)){
            auto accepted=label(),rejected=label();line("cf.cond_br "+condition.name+", ^"+accepted+", ^"+rejected,s->expr->span);
            blockLabel(rejected);raiseSourceError(load(binding,s->expr->span),s->expr->span);blockLabel(accepted);
          }
        }
        bool b=statements(s->alternative,false);if(!b){call("nex_owned_leave",{owner,null(Type::Str,s->span)},Type::Unit,s->span);line("cf.br ^"+end,s->span);}
        caughtErrors.pop_back();scopes.pop_back();exceptionOwners.pop_back();
        if(!(a&&b))blockLabel(end);returned=a&&b;break;
      }
      case Stmt::Let:case Stmt::Var:{
        if(collectionPlan.unboxed.contains(s.get()) && collectionPlan.operations.contains(s->expr.get())){
          auto words=localOperation(s->expr,collectionPlan.operations.at(s->expr.get()),true);
          numericBindings.insert(words.name);
          scopes.back()[s->name]=words;
          break;
        }
        if(borrowedItems.contains(s.get())){
          const auto &e=s->expr;
          SiteScope read(activeSite,sites.at(e.get()));
          auto owner=load(lookup(e->args[0]->text),e->span,false);
          auto index=expression(e->args[1]);
          auto item=call("nex_numeric_item",{owner,index,constant(e->span.line,Type::I64,e->span)},s->type,e->span);
          recordViews.insert(item.name);
          scopes.back()[s->name]=item;
          break;
        }
        if(numericSlots.contains(s->expr.get())){
          auto slot=packNumeric(s->expr);
          numericBindings.insert(slot.name);
          scopes.back()[s->name]=slot;
          break;
        }
        if(!readerAlias.empty() && s->name==readerAlias){
          auto source=lookup(s->expr->text);
          const auto width=numericWords(p,*s->type.element);
          scopes.back()[readerAlias]=source;
          bindRows(source.name,source,width,s->span);
          rowLengths[source.name]=call("nex_length",{source},Type::I64,s->span);
          break;
        }
        const bool dense=s->kind==Stmt::Var && privateArrays.contains(s->name);
        if(indexOnlyWindow(s)){
          const auto &args=s->expr->args.front()->args;
          const auto &path=args.front()->text;
          auto span=s->expr->span;
          SiteScope at(activeSite,sites.at(s->expr.get()));
          auto offset=expression(args[1]);
          auto count=expression(args[2]);
          auto data=call("nex_map_window",{rawBytes(path,span),constant(path.size(),Type::I64,span),
                 offset,count,constant(span.line,Type::I64,span)},Type::Bytes,span);
          auto slot=slots.at(s.get());
          byteViews[slot]={data,count};
          localWindows.insert(slot);
          scopes.back()[s->name]={slot,Type::Bytes,true};
          break;
        }
        if(clockBindings.contains(s.get())){
          SiteScope at(activeSite,sites.at(s->expr.get()));
          ticks.emplace(s->name,call("nex_read_monotonic_nanos",{},Type::I64,s->expr->span));
          break;
        }
        if(auto q=boundedCollections.find(s->name);q!=boundedCollections.end()){
          initBoundedCollection(s,q->second);
          scopes.back()[s->name]={slots.at(s.get()),s->type,true};
          break;
        }
        auto root=collectionPlan.roots.find(s.get());
        auto storeInit=collectionPlan.privateStores.find(s.get());
        auto value=storeInit!=collectionPlan.privateStores.end()?call("nex_storage_init",
          {constant(int64_t(storeInit->second),Type::I64,s->span),expression(s->expr->args[0]->args[0]),
           constant(s->expr->span.line,Type::I64,s->expr->span)},s->type,s->expr->span):
          root!=collectionPlan.roots.end()?call("nex_local_init",
          {constant(root->second.table,Type::I64,s->span),constant(s->span.line,Type::I64,s->span)},s->type,s->span):
          dense?call("nex_numeric_array",
          {constant(numericWords(p,*s->type.element),Type::I64,s->span)},s->type,s->span):expression(s->expr);
        auto slot=slots.at(s.get());setSlotOwner(slot);store(value,slot,s->span);
        if(storeInit!=collectionPlan.privateStores.end())
          storageViews[slot]=call("nex_storage_view",{value,constant(s->span.line,Type::I64,s->span)},Type::Str,s->span);
        if(root!=collectionPlan.roots.end()){
          const auto &layout=root->second;
          auto c=[&](int64_t n){return constant(n,Type::I64,s->span);};
          localViews[slot]=call("nex_local_rows",{value,c(layout.width),
             c(layout.table?1+int(layout.keyRecord):0),c(s->span.line)},Type::Str,s->span);
        }
        if(localValues && s->kind==Stmt::Let && s->type==Type::Bytes && indexedBytes.contains(s->name))
          bindBytes(slot,value,s->span);
        if(s->kind==Stmt::Let && s->type.fixed() && localValues){
          const auto origin=s->expr->kind==Expr::Name?lookup(s->expr->text).name:std::string{};
          if(fixedViews.contains(origin))fixedViews[slot]=fixedViews.at(origin);
          else bindFixed(slot,value,s->type,s->span);
        }
        if(s->kind==Stmt::Let && rowCandidates.contains(s->name) && s->type.kind==Type::List &&
           s->type.element->kind==Type::Record){
          auto width=numericWords(p,*s->type.element);
          if(width){
            // An immutable parameter outlives all local traversal snapshots.
            // Mutable sources must use the snapshot's own retained handle.
            auto owner=value;
            if(s->expr->kind==Expr::Name){
              auto source=lookup(s->expr->text);
              if(!source.address)owner=source;
            }
            bindRows(slot,owner,width,s->span);
          }
        }
        // Initializers see the outer binding; the new scope begins afterwards.
        debug.scope=debug.block(s->span);describeStorage(s->name,s->type,s->span,slot);scopes.back()[s->name]={slot,s->type,true};break;}
      case Stmt::Assign:{
        if(appendLocal(s))break;
        auto value=expression(s->expr);store(value,lookup(s->name).name,s->span);break;
      }
      case Stmt::Expression:release(expression(s->expr),s->span);break;
      case Stmt::Return:{
        if(!returnBuffer.empty()){
          constructWords(s->expr,returnBuffer);
          returnValue({"",Type::Unit},s->span);
          returned=true;break;
        }
        // A returned local is at its last use if no finally block can see
        // it. Transfer the existing owned handle through the normal unwind.
        // Parameters, captures and non-owning projections stay borrowed.
        if(numericFunction && finalizers.empty() && s->expr &&
           s->expr->kind==Expr::Name && s->expr->type.heap()){
          const auto local=lookup(s->expr->text);
          if(local.address && std::any_of(slots.begin(),slots.end(),[&](const auto &entry){
              return entry.second==local.name;
          })){
            auto moved=load(local,s->span,false);
            writeSlot(null(local.type,s->span),local.name,s->span);
            returnValue(moved,s->span);returned=true;break;
          }
        }
        Value value{"",Type::Unit};if(s->expr)value=expression(s->expr);returnValue(value,s->span);returned=true;break;
      }
      case Stmt::If:{
        auto condition=expression(s->expr);auto yes=label(),no=label(),end=label();
        line("cf.cond_br "+condition.name+", ^"+yes+", ^"+no,s->span);
        blockLabel(yes);bool a=statements(s->body);if(!a)line("cf.br ^"+end,s->span);
        blockLabel(no);bool b=statements(s->alternative);if(!b)line("cf.br ^"+end,s->span);
        if(!(a&&b))blockLabel(end);returned=a&&b;break;
      }
      case Stmt::Match:returned=matching(s->expr).second;break;
      case Stmt::While:{
        if(tryScalarBatch(s))break;
        auto condition=label(),bodyLabel=label(),end=label();
        if(!tryFixedSum(s,condition,end))line("cf.br ^"+condition,s->span);
        blockLabel(condition);
        if(!directFloats()){
          auto poll=localValues && localValues->effects.empty()?"nex_pure_poll":"nex_poll";
          call(poll,{constant(s->span.line,Type::I64,s->span)},Type::Unit,s->span);
        }
        auto value=expression(s->expr);line("cf.cond_br "+value.name+", ^"+bodyLabel+", ^"+end,s->span);
        blockLabel(bodyLabel);if(!statements(s->body))line("cf.br ^"+condition,s->span);blockLabel(end);break;
      }
      }
      if(returned)break;
    }
    if(!returned)cleanup(scopes.back(),body.empty()?Span():body.back()->span);
    if(scoped)scopes.pop_back();debug.scope=previousDebugScope;return returned;
  }
  void declaration(const std::string &name,const std::string &arguments,const std::string &result=""){
    bool located=runtimeDeclarations&&name!="nex_profile_enter"&&name!="nex_profile_leave"&&name!="nex_task_profile_prepare"&&name!="nex_task_profile_prepare_application_v1"&&name!="nex_task_debug_prepare_application_v1"&&name!="nex_wasm_leave";
    if(located)runtimeCalls.insert(name);
    out<<"  func.func private @"<<name<<(located?"_at":"")<<"("<<arguments<<(located?(arguments.empty()?"!llvm.ptr":", !llvm.ptr"):"")<<")"<<(result.empty()?"":" -> "+result)<<"\n";
  }
  std::string taskArray(const std::vector<int64_t> &values){
    auto symbol="nex_task_array_"+std::to_string(serial++);auto count=std::max(size_t(1),values.size());auto type="!llvm.array<"+std::to_string(count)+" x i64>";
    globals<<"  llvm.mlir.global private constant @"<<symbol<<"() : "<<type<<" {\n    %a0 = llvm.mlir.undef : "<<type<<"\n";
    for(size_t i=0;i<count;++i)globals<<"    %v"<<i<<" = llvm.mlir.constant("<<(i<values.size()?values[i]:0)<<" : i64) : i64\n    %a"<<i+1<<" = llvm.insertvalue %v"<<i<<", %a"<<i<<"["<<i<<"] : "<<type<<"\n";
    globals<<"    llvm.return %a"<<count<<" : "<<type<<"\n  }\n";return symbol;
  }
  void taskDeclarations(){
    declaration("nex_task_frame_pc","!llvm.ptr","i64");
    declaration("nex_task_frame_set_pc","!llvm.ptr, i64");
    declaration("nex_task_frame_get_i64","!llvm.ptr, i64, i64","i64");
    declaration("nex_task_frame_get_heap","!llvm.ptr, i64","!llvm.ptr");
    declaration("nex_task_frame_put_i64","!llvm.ptr, i64, i64, i64");
    declaration("nex_task_frame_put_heap","!llvm.ptr, i64, !llvm.ptr");
    declaration("nex_task_frame_drop","!llvm.ptr, i64");
    declaration("nex_task_frame_return_i64","!llvm.ptr, i64, i64");
    declaration("nex_task_frame_return_heap","!llvm.ptr, !llvm.ptr");
    declaration("nex_task_frame_return_unit","!llvm.ptr");
    declaration("nex_task_frame_bad_pc","!llvm.ptr");
    runtimeDeclarations=true;
    declaration("nex_task_frame_call","!llvm.ptr, !llvm.ptr, !llvm.ptr, !llvm.ptr, i64, i64");
    declaration("nex_task_frame_pause","!llvm.ptr, i64, !llvm.ptr, i64, i64, i64");
    declaration("nex_task_closure_new","!llvm.ptr, i64","!llvm.ptr");
    declaration("nex_task_closure_bind","!llvm.ptr, !llvm.ptr");
    if(supportsSourceExceptionTasks(p)){
      declaration("nex_task_frame_handler_push","!llvm.ptr, i64, i64");declaration("nex_task_frame_handler_pop","!llvm.ptr");
      declaration("nex_task_frame_source_save","!llvm.ptr, i64");declaration("nex_task_frame_source_restore","!llvm.ptr, i64");
      declaration("nex_task_frame_source_enter","!llvm.ptr");
      declaration("nex_task_frame_source_packet","!llvm.ptr","!llvm.ptr");
      declaration("nex_task_frame_source_packet_raise","!llvm.ptr, !llvm.ptr");
      declaration("nex_task_frame_source_catch","!llvm.ptr, i64, i64");declaration("nex_task_frame_source_end","!llvm.ptr");
      declaration("nex_task_frame_source_raise","!llvm.ptr, !llvm.ptr, !llvm.ptr, i64");declaration("nex_task_frame_source_rethrow","!llvm.ptr");
    }
    runtimeDeclarations=false;
    if(taskDebug){declaration("nex_task_debug_prepare","!llvm.ptr, i64");declaration("nex_task_debug_checkpoint","!llvm.ptr, i64");}
  }
  void taskStep(const TaskFunctionIR &ir,bool hasSyncBody){
    const auto &function=p.function(ir.name);selectFunction(function);debug.scope.clear();
    out<<"  llvm.func "<<(internalTaskSteps?"internal ":"")<<"@"<<nativeSymbol(ir.name)<<"__task_step(%task_frame: !llvm.ptr) -> i64 {\n";
    scopes.clear();scopes.emplace_back();patternSlots.clear();ownedToken={};
    scopedArithmeticActive=kernels && kernels->arithmetic.contains(function.name);
    ownedToken=call(scopedArithmeticActive?"nex_owned_numeric":"nex_owned_enter",{},Type::I64,function.span);
    exceptionOwners={ownedToken};slotOwners.clear();
    call("nex_parallel_enter",{},Type::Unit,function.span);
    for(const auto &op:ir.code)if(op.kind==TaskInstruction::Pattern)visitPattern(op.pattern,[&](P pat){if(pat->kind!=Pattern::Wildcard){auto slot=allocateSlot(pat->type,pat->span);patternSlots[pat.get()]=slot;setSlotOwner(slot);if(pat->type.heap())writeSlot(null(pat->type,pat->span),slot,pat->span);}});
    Value frame{"%task_frame",Type::Str};
    auto c=[&](int64_t n,Span span){return constant(n,Type::I64,span);};
    auto read=[&](TaskSlotId id,Span span){auto type=ir.slots.at(id).type;return type.heap()?call("nex_task_frame_get_heap",{frame,c(id,span)},type,span):fromScalar(call("nex_task_frame_get_i64",{frame,c(id,span),c(scalarTag(type),span)},Type::I64,span),type,span);};
    auto put=[&](TaskSlotId id,Value value,Span span){if(id==noTaskSlot)return;if(value.type.heap())call("nex_task_frame_put_heap",{frame,c(id,span),value},Type::Unit,span);else call("nex_task_frame_put_i64",{frame,c(id,span),asI64(value,span),c(scalarTag(value.type),span)},Type::Unit,span);};
    auto finish=[&](int64_t transition,Span span){leaveOwned({},span);call("nex_parallel_leave",{},Type::Unit,span);line("llvm.return "+c(transition,span).name+" : i64",span);};
    auto pc=call("nex_task_frame_pc",{frame},Type::I64,function.span);
    // Source-exception tasks keep resumable descriptors even for pure
    // functions. Only a first entry into a non-suspending numeric leaf may
    // use its synchronous implementation. It has the same entry and loop
    // polls. A resumed frame always continues at its original program counter.
    auto numericInput=[](const auto &param){
      const auto &t=param.type;
      return local_collections::scalar(t) || (t.fixed() && local_collections::scalar(*t.element));
    };
    auto syncOp=[](const TaskInstruction &op){
      switch(op.kind){
        case TaskInstruction::Poll:case TaskInstruction::Eval:case TaskInstruction::Copy:
        case TaskInstruction::Drop:case TaskInstruction::Jump:case TaskInstruction::Branch:
        case TaskInstruction::Return:return true;
        default:return false;
      }
    };
    if(hasSyncBody && kernels && kernels->localValues && !taskDebug && !profiling &&
       !function.closure && function.effects.empty() && !function.sourceRequires && !function.sourceEnsures &&
       local_collections::scalar(function.result) &&
       std::all_of(function.params.begin(),function.params.end(),numericInput) &&
       std::all_of(ir.code.begin(),ir.code.end(),syncOp) &&
       std::count_if(ir.code.begin(),ir.code.end(),[](const auto &op){return op.kind==TaskInstruction::Poll;})>1){
      auto first=fresh(),start=label(),fallback=label();
      line(first+" = arith.cmpi eq, "+pc.name+", "+c(0,function.span).name+" : i64",function.span);
      line("cf.cond_br "+first+", ^"+start+", ^"+fallback,function.span);
      blockLabel(start);
      std::vector<Value> args;
      for(auto id:ir.parameters)args.push_back(read(id,function.span));
      auto value=call(nativeSymbol(function.name),args,function.result,function.span);
      for(auto &arg:args)release(arg,function.span);
      call("nex_task_frame_return_i64",{frame,asI64(value,function.span),
           c(scalarTag(value.type),function.span)},Type::Unit,function.span);
      finish(0,function.span);
      blockLabel(fallback);
    }
    if(kernels && kernels->select(function)){
      // Never restart an invocation after it has resumed in the source body.
      auto first=fresh(),start=label(),fallback=label(),ready=label();
      line(first+" = arith.cmpi eq, "+pc.name+", "+c(0,function.span).name+" : i64",function.span);
      line("cf.cond_br "+first+", ^"+start+", ^"+fallback,function.span);
      blockLabel(start);
      auto items=read(ir.parameters.at(0),function.span);
      auto limit=read(ir.parameters.at(1),function.span);
      auto ids=call("nex_numeric_nms",{items,limit},function.result,function.span);
      release(items,function.span);
      auto valid=fresh();
      line(valid+" = llvm.icmp \"ne\" "+ids.name+", "+null(function.result,function.span).name+" : !llvm.ptr",function.span);
      line("cf.cond_br "+valid+", ^"+ready+", ^"+fallback,function.span);
      blockLabel(ready);
      call("nex_task_frame_return_heap",{frame,ids},Type::Unit,function.span);
      release(ids,function.span);
      finish(0,function.span);
      blockLabel(fallback);
    }
    std::string dispatch="cf.switch "+pc.name+" : i64, [default: ^task_invalid";
    for(size_t i=0;i<ir.code.size();++i)dispatch+=", "+std::to_string(i)+": ^task_"+std::to_string(i);
    dispatch+="]";line(dispatch,function.span);
    blockLabel("task_invalid");call("nex_task_frame_bad_pc",{frame},Type::Unit,function.span);line("llvm.unreachable",function.span);
    std::map<size_t,std::vector<size_t>> sourcePoints;
    if(taskDebug){if(!ir.debug)throw Error("E_TASK_STATE","task debugger metadata missing",function.span);
      for(size_t point=0;point<ir.debug->points.size();++point)sourcePoints[ir.debug->points[point].pc].push_back(point);
    }
    for(size_t i=0;i<ir.code.size();++i){
      const auto &op=ir.code[i];blockLabel("task_"+std::to_string(i));
      if(auto found=sourcePoints.find(i);found!=sourcePoints.end())for(auto point:found->second)
        call("nex_task_debug_checkpoint",{frame,c(point,ir.debug->points[point].span)},Type::Unit,ir.debug->points[point].span);
      auto site=sites.find(op.source);SiteScope taskSite(activeSite,site==sites.end()?pathSites.at("body"):site->second);
      auto next=[&]{line("cf.br ^task_"+std::to_string(i+1),op.span);};
      switch(op.kind){
      case TaskInstruction::PushHandler:call("nex_task_frame_handler_push",{frame,c(op.yes,op.span),c(op.no,op.span)},Type::Unit,op.span);next();break;
      case TaskInstruction::PopHandler:call("nex_task_frame_handler_pop",{frame},Type::Unit,op.span);next();break;
      case TaskInstruction::Catch:
        if(op.bindings.empty())call("nex_task_frame_source_enter",{frame},Type::Unit,op.span);
        else call("nex_task_frame_source_catch",{frame,c(op.bindings[0],op.span),c(op.bindings[1],op.span)},Type::Unit,op.span);
        next();break;
      case TaskInstruction::SourceMatch:{
        auto packet=call("nex_task_frame_source_packet",{frame},Type::Str,op.span),key=text(op.operation,op.span);
        auto matched=call("nex_source_error_matches",{packet,key,c(op.span.line,op.span)},Type::I64,op.span);put(op.output,fromScalar(matched,Type::Bool,op.span),op.span);release(key,op.span);release(packet,op.span);next();break;
      }
      case TaskInstruction::SourceBind:{
        auto packet=call("nex_task_frame_source_packet",{frame},Type::Str,op.span);
        if(op.operation.empty()){
          auto code=call("nex_source_error_code",{packet},Type::Str,op.span),message=call("nex_source_error_message",{packet},Type::Str,op.span);put(op.bindings[0],code,op.span);put(op.bindings[1],message,op.span);release(code,op.span);release(message,op.span);
        }else{
          const auto &type=ir.slots.at(op.bindings[0]).type;auto key=text(op.operation,op.span);Value value;
          if(type.heap()){auto kind=sourceErrorHeapKind(p,type,op.span);value=call("nex_source_error_heap",{packet,key,c(kind,op.span),c(op.span.line,op.span)},type,op.span);}
          else value=fromScalar(call("nex_source_error_scalar",{packet,key,c(scalarTag(type),op.span),c(op.span.line,op.span)},Type::I64,op.span),type,op.span);
          put(op.bindings[0],value,op.span);release(value,op.span);release(key,op.span);
        }
        release(packet,op.span);next();break;
      }
      case TaskInstruction::RaiseTyped:{
        auto value=read(op.inputs[0],op.span),key=text(op.operation,op.span),name=text(typeName(value.type),op.span);Value packet;
        if(value.type.heap())packet=call("nex_source_error_typed_heap",{key,name,value,c(op.span.line,op.span)},Type::Str,op.span);
        else packet=call("nex_source_error_typed_scalar",{key,name,asI64(value,op.span),c(scalarTag(value.type),op.span),c(op.span.line,op.span)},Type::Str,op.span);
        call("nex_task_frame_source_packet_raise",{frame,packet},Type::Unit,op.span);release(packet,op.span);release(name,op.span);release(key,op.span);release(value,op.span);finish(4,op.span);break;
      }
      case TaskInstruction::EndCatch:call("nex_task_frame_source_end",{frame},Type::Unit,op.span);next();break;
      case TaskInstruction::SavePendingSource:call("nex_task_frame_source_save",{frame,c(op.output,op.span)},Type::Unit,op.span);next();break;
      case TaskInstruction::RethrowPendingSource:call("nex_task_frame_source_restore",{frame,c(op.inputs[0],op.span)},Type::Unit,op.span);finish(4,op.span);break;
      case TaskInstruction::Raise:{auto code=read(op.inputs[0],op.span),message=read(op.inputs[1],op.span);call("nex_task_frame_source_raise",{frame,code,message,c(op.span.line,op.span)},Type::Unit,op.span);release(code,op.span);release(message,op.span);finish(4,op.span);break;}
      case TaskInstruction::Rethrow:call("nex_task_frame_source_rethrow",{frame},Type::Unit,op.span);finish(4,op.span);break;
      case TaskInstruction::Eval:{
        std::vector<Value> leases;scopes.back().clear();
        for(auto id:op.inputs){auto value=read(id,op.span);leases.push_back(value);scopes.back()[taskSlotName(id)]=value;}
        std::function<void(E)> assign=[&](E e){ownedSites[e.get()]=activeSite;for(auto child:e->args)assign(child);};assign(op.atom);
        auto value=expression(op.atom);put(op.output,value,op.span);release(value,op.span);for(auto lease:leases)release(lease,op.span);next();break;
      }
      case TaskInstruction::Copy:{auto value=read(op.inputs[0],op.span);put(op.output,value,op.span);release(value,op.span);next();break;}
      case TaskInstruction::Drop:call("nex_task_frame_drop",{frame,c(op.inputs[0],op.span)},Type::Unit,op.span);next();break;
      case TaskInstruction::Jump:line("cf.br ^task_"+std::to_string(op.yes),op.span);break;
      case TaskInstruction::Branch:{auto value=read(op.inputs[0],op.span);line("cf.cond_br "+value.name+", ^task_"+std::to_string(op.yes)+", ^task_"+std::to_string(op.no),op.span);break;}
      case TaskInstruction::Poll:call("nex_poll",{c(op.span.line,op.span)},Type::Unit,op.span);next();break;
      case TaskInstruction::Pause:{
        static const std::map<std::string,nexrt::TaskRequestKind> requests={
          {"task_yield",nexrt::TaskRequestKind::Yield},{"with_tasks",nexrt::TaskRequestKind::WithTasks},{"task_spawn",nexrt::TaskRequestKind::Spawn},{"task_wait",nexrt::TaskRequestKind::Wait},
          {"channel_new",nexrt::TaskRequestKind::ChannelNew},{"task_send",nexrt::TaskRequestKind::Send},{"task_recv",nexrt::TaskRequestKind::Receive},{"task_close",nexrt::TaskRequestKind::Close},{"task_cancel",nexrt::TaskRequestKind::Cancel},{"current_task_scope",nexrt::TaskRequestKind::CurrentScope},
          {"$scan_files",nexrt::TaskRequestKind::FileScan},{"$fs_create_dir",nexrt::TaskRequestKind::FileMkdir},
          {"$fs_rename_entry",nexrt::TaskRequestKind::FileRename},{"$fs_remove_file",nexrt::TaskRequestKind::FileRemove},
          {"$fs_remove_dir",nexrt::TaskRequestKind::FileRmdir},{"$fs_temp_file",nexrt::TaskRequestKind::FileTemp},
          {"$fs_publish_bytes",nexrt::TaskRequestKind::FilePublish},
          {"file_read_text",nexrt::TaskRequestKind::FileReadText},{"file_read_bytes",nexrt::TaskRequestKind::FileReadBytes},
          {"file_write_text",nexrt::TaskRequestKind::FileWriteText},{"file_write_bytes",nexrt::TaskRequestKind::FileWriteBytes},{"file_open_read",nexrt::TaskRequestKind::FileOpenRead},{"file_open_write",nexrt::TaskRequestKind::FileOpenWrite},{"file_open_append",nexrt::TaskRequestKind::FileOpenAppend},{"file_read",nexrt::TaskRequestKind::FileRead},{"file_write",nexrt::TaskRequestKind::FileWrite},{"file_seek",nexrt::TaskRequestKind::FileSeek},{"file_size",nexrt::TaskRequestKind::FileSize},{"file_flush",nexrt::TaskRequestKind::FileFlush},{"file_close",nexrt::TaskRequestKind::FileClose},{"file_is_open",nexrt::TaskRequestKind::FileIsOpen}};
        auto arguments=call("nex_list_new",{},Type::list(Type::I64),op.span);
        if(op.foreign){
          const auto &target=p.function(op.operation);
          if(!supportsTaskForeignCalls(p)||!target.foreign)throw Error("E_TASK_STATE","invalid checked task foreign target",op.span);
          auto binding=text(json(foreignBinding(p,target),false),op.span);
          call("nex_list_append_heap",{arguments,binding},Type::Unit,op.span);release(binding,op.span);
        }
        for(auto id:op.inputs){auto value=read(id,op.span);if(value.type.heap())call("nex_list_append_heap",{arguments,value},Type::Unit,op.span);else call("nex_list_append_i64",{arguments,asI64(value,op.span),c(scalarTag(value.type),op.span)},Type::Unit,op.span);release(value,op.span);}
        auto type=op.operation=="channel_new"?*op.atom->type.element:op.atom->type;int64_t kind=type==Type::Unit?4:type.heap()?3:scalarTag(type);
        const auto request=op.foreign?nexrt::TaskRequestKind::Foreign:isAsyncSql(op.operation)?
          nexrt::TaskRequestKind(int64_t(nexrt::TaskRequestKind::SqliteQuery)+sqlAsyncIntrinsicIndex(op.operation)):requests.at(op.operation);
        call("nex_task_frame_pause",{frame,c(int64_t(request),op.span),arguments,c(op.output==noTaskSlot?-1:int64_t(op.output),op.span),c(kind,op.span),c(op.span.line,op.span)},Type::Unit,op.span);
        release(arguments,op.span);call("nex_task_frame_set_pc",{frame,c(i+1,op.span)},Type::Unit,op.span);finish(3,op.span);break;
      }
      case TaskInstruction::Return:{
        if(op.inputs.empty())call("nex_task_frame_return_unit",{frame},Type::Unit,op.span);
        else {auto value=read(op.inputs[0],op.span);if(value.type.heap())call("nex_task_frame_return_heap",{frame,value},Type::Unit,op.span);else call("nex_task_frame_return_i64",{frame,asI64(value,op.span),c(scalarTag(value.type),op.span)},Type::Unit,op.span);release(value,op.span);}
        finish(0,op.span);break;
      }
      case TaskInstruction::Pattern:{
        auto failed=label(),matched=label(),end=label();std::map<std::string,Value> local;
        bool canFail=false;visitPattern(op.pattern,[&](P pat){if(pat->kind==Pattern::Integer||pat->kind==Pattern::Boolean||pat->kind==Pattern::String||pat->kind==Pattern::List||(pat->kind==Pattern::Constructor&&(pat->type.kind==Type::Result||p.structure(pat->type.name).enumeration)))canFail=true;});
        visitPattern(op.pattern,[&](P pat){if(pat->kind!=Pattern::Wildcard){auto slot=patternSlots.at(pat.get());local[slot]={slot,pat->type,true};}});
        for(auto id:op.bindings)call("nex_task_frame_drop",{frame,c(id,op.span)},Type::Unit,op.span);
        pattern(op.pattern,read(op.inputs[0],op.span),failed);line("cf.br ^"+matched,op.span);
        blockLabel(matched);visitPattern(op.pattern,[&](P pat){if(pat->kind==Pattern::Binding){auto value=load({patternSlots.at(pat.get()),pat->type,true},op.span);put(TaskSlotId(pat->binding),value,op.span);release(value,op.span);}});
        put(op.output,constant(1,Type::Bool,op.span),op.span);cleanup(local,op.span);line("cf.br ^"+end,op.span);
        if(canFail){blockLabel(failed);put(op.output,constant(0,Type::Bool,op.span),op.span);cleanup(local,op.span);line("cf.br ^"+end,op.span);}blockLabel(end);next();break;
      }
      case TaskInstruction::Fail:call("nex_match_fail",{c(op.span.line,op.span)},Type::Unit,op.span);line("llvm.unreachable",op.span);break;
      case TaskInstruction::Call:{
        auto arguments=call("nex_list_new",{},Type::list(Type::I64),op.span);
        for(size_t j=op.indirect?1:0;j<op.inputs.size();++j){auto value=read(op.inputs[j],op.span);if(value.type.heap())call("nex_list_append_heap",{arguments,value},Type::Unit,op.span);else call("nex_list_append_i64",{arguments,asI64(value,op.span),c(scalarTag(value.type),op.span)},Type::Unit,op.span);release(value,op.span);}
        Value descriptor=null(Type::Str,op.span),environment=null(Type::Str,op.span);
        if(op.indirect)environment=read(op.inputs[0],op.span);
        else descriptor=taskDescriptor(op.operation,op.span);
        call("nex_task_frame_call",{frame,descriptor,environment,arguments,c(op.output==noTaskSlot?-1:int64_t(op.output),op.span),c(op.span.line,op.span)},Type::Unit,op.span);
        release(arguments,op.span);if(op.indirect)release(environment,op.span);
        call("nex_task_frame_set_pc",{frame,c(i+1,op.span)},Type::Unit,op.span);finish(2,op.span);break;
      }
      }
    }
    out<<"  }\n";ownedToken={};scopedArithmeticActive=false;
  }
public:
  Emitter &withKernels(const ScopedKernels *value){kernels=value;return *this;}
  std::string request(const std::string &entry){managedRequestEntry=true;return run(entry,false,true);}
  explicit Emitter(const Program &p,bool optimized=false,bool profiling=false,const OperationIndex *sharedSites=nullptr,bool wasm=false,const NativeEmissionContext *context=nullptr,bool taskDebug=false,bool exceptionPrototype=false,const nexrt::CellHeapLimits *limits=nullptr):p(p),debug(p,optimized),profiling(profiling),wasm(wasm),taskDebug(taskDebug),sites(sharedSites?*sharedSites:ownedSites),context(context),exceptionPrototype(exceptionPrototype||(isPublicSourceExceptionLanguage(p.sourceLanguage)&&!wasm)),cellLimits(limits?*limits:nexrt::CellHeapLimits{}){if(!sharedSites)for(const auto &f:p.functions)for(const auto &o:operationTree(p,f))if(o.ast)ownedSites[o.ast]=o.site;}
  std::string run(const std::string &entry,bool testEntry,bool libraryEntry,const std::set<std::string> *selected=nullptr,const std::set<std::string> *closure=nullptr,bool allCallableBridges=false,bool parallelScopes=false,const std::vector<TaskFunctionIR> *tasks=nullptr,const nexrt::TaskExecutionLimits &taskLimits={},const std::map<std::string,NativeTaskExport> *taskImports=nullptr,const std::set<std::string> *taskExports=nullptr,bool taskImageFileReads=false,bool taskInternalSteps=false,const std::string &profileRegistryAccessor={},const std::string &profileComponent={},const std::string &debugRegistryAccessor={},const std::string &debugComponent={},bool taskImageFileWrites=false,bool taskImageFileStreams=false,bool taskImageForeign=false,int64_t forcedExceptionABI=0){
    importedTaskCodes=taskImports;internalTaskSteps=taskInternalSteps;privateTaskModule=sourceExceptionTasksPrototype(p)&&forcedExceptionABI;
    const auto &main=nativeEntry(p,entry,testEntry,libraryEntry,wasm,exceptionPrototype);
    const auto computedNames=closure?std::set<std::string>{}:reachable(p,entry);
    const auto &completeNames=closure?*closure:computedNames;
    parallelEnabled=allCallableBridges||parallelScopes||(context&&context->parallel);
    if(!context)for(const auto &fn:p.functions)if(completeNames.contains(fn.name)&&usesParallelMap(fn))parallelEnabled=true;
    out<<"module {\n";runtimeDeclarations=true;
    for(auto name:{"add","sub","mul","div","mod"})declaration("nex_"+std::string(name),"i64, i64, i64","i64");
    for(auto name:{"add","sub","mul","div","mod"})declaration("nex_f64_"+std::string(name),"f64, f64, i64","f64");
    declaration("nex_single","f64, i64","f64");declaration("nex_small_overflow","i64, i64");
    declaration("nex_f64_neg","f64, i64","f64");declaration("nex_f64_validate","f64, i64","f64");declaration("nex_f64_compare","f64, f64, i64, i64","i64");
    declaration("nex_as_f64","i64, i64","f64");declaration("nex_as_i64","f64, i64","!llvm.ptr");declaration("nex_print_f64","f64");
    declaration("nex_neg","i64, i64","i64");declaration("nex_print_i64","i64");declaration("nex_print_bool","i64");declaration("nex_assert","i64, i64");declaration("nex_match_fail","i64");
    declaration("nex_retain","!llvm.ptr","!llvm.ptr");declaration("nex_release","!llvm.ptr");declaration("nex_runtime_finish","");
    declaration("nex_poll","i64");
    if(kernels && kernels->localValues)declaration("nex_pure_poll","i64");
    declaration("nex_read_utc_millis","","i64");
    declaration("nex_read_monotonic_nanos","","i64");
    if(kernels && kernels->directClock)declaration("nex_elapsed_unwrap","i64, i64, i64","i64");
    if(supportsManagedReferences(p)){
      declaration("nex_cell_request_enter","i64");
      declaration("nex_cell_context_limits","i64, i64, i64, i64");
      if(kernels && (kernels->privateCollections || kernels->directStorage)){
        declaration("nex_table_workspace","i64, i64","!llvm.ptr");
        declaration("nex_small_table_init","!llvm.ptr, i64");
        declaration("nex_small_table_op","!llvm.ptr, i64, i64, i64, i64, !llvm.ptr, i64, i64","i64");
        declaration("nex_local_init","i64, i64","!llvm.ptr");
        declaration("nex_local_rows","!llvm.ptr, i64, i64, i64","!llvm.ptr");
        declaration("nex_local_op","!llvm.ptr, i64, i64, !llvm.ptr, i64, i64","i64");
      }
      declaration("nex_collection_op","i64, !llvm.ptr, i64, !llvm.ptr, i64, i64, i64","!llvm.ptr");
      if(kernels && kernels->directStorage){
        declaration("nex_storage_scalar","i64, !llvm.ptr, i64, i64, i64, i64, i64","i64");
        declaration("nex_storage_init","i64, i64, i64","!llvm.ptr");
        declaration("nex_storage_view","!llvm.ptr, i64","!llvm.ptr");
        declaration("nex_storage_fast","i64, !llvm.ptr, i64, i64, i64, i64, i64","i64");
      }
      declaration("nex_storage","i64, !llvm.ptr, i64, i64, i64, i64, i64","!llvm.ptr");
      declaration("nex_buffer","i64, !llvm.ptr, i64, i64, i64","!llvm.ptr");
      declaration("nex_cell_new_i64","i64, i64, i64","!llvm.ptr");declaration("nex_cell_new_heap","!llvm.ptr, i64","!llvm.ptr");
      declaration("nex_cell_read_i64","!llvm.ptr, i64, i64","i64");declaration("nex_cell_read_heap","!llvm.ptr, i64","!llvm.ptr");
      declaration("nex_cell_write_i64","!llvm.ptr, i64, i64, i64");declaration("nex_cell_write_heap","!llvm.ptr, !llvm.ptr, i64");
      declaration("nex_cell_collect","i64");
    }
    if(parallelEnabled){
      declaration("nex_parallel_enter","");declaration("nex_parallel_leave","");
      declaration("nex_parallel_map","!llvm.ptr, !llvm.ptr, i64, !llvm.ptr, i64, i64, i64","!llvm.ptr");
      declaration("nex_parallel_return_i64","!llvm.ptr, i64, i64");declaration("nex_parallel_return_heap","!llvm.ptr, !llvm.ptr");
    }
    if(kernels && !kernels->arithmetic.empty())declaration("nex_owned_numeric","","i64");
    if(kernels && kernels->nms)declaration("nex_numeric_nms","!llvm.ptr, f64","!llvm.ptr");
    declaration("nex_owned_enter","","i64");declaration("nex_owned_leave","i64, !llvm.ptr");
    if(exceptionPrototype){
      declaration("nex_owned_promote","!llvm.ptr, i64");
      declaration("nex_source_error_new","!llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
      declaration("nex_source_error_code","!llvm.ptr","!llvm.ptr");declaration("nex_source_error_message","!llvm.ptr","!llvm.ptr");
      declaration("nex_source_error_unhandled","!llvm.ptr");
      declaration("nex_source_error_typed_scalar","!llvm.ptr, !llvm.ptr, i64, i64, i64","!llvm.ptr");
      declaration("nex_source_error_typed_heap","!llvm.ptr, !llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
      declaration("nex_source_error_matches","!llvm.ptr, !llvm.ptr, i64","i64");
      declaration("nex_source_error_scalar","!llvm.ptr, !llvm.ptr, i64, i64","i64");
      declaration("nex_source_error_heap","!llvm.ptr, !llvm.ptr, i64, i64","!llvm.ptr");
      declaration("nex_source_error_unmatched","i64");
    }
    declaration(directFloats()?"nex_numeric_application_run":"nex_application_run","!llvm.ptr, i64, !llvm.ptr","i64");
    if(tasks){
      declaration((sourceExceptionTasksPrototype(p)||(isTypedSourceErrorLanguage(p.sourceLanguage)&&!nexrt::publicSourceExceptionTaskABI(forcedExceptionABI)))?"nex_task_source_exception_application_execute_limits":"nex_task_application_execute_limits","!llvm.ptr, i64, !llvm.ptr, i64, i64, i64","i64");
      if(profiling){declaration("nex_task_profile_prepare","!llvm.ptr, i64");if(!profileRegistryAccessor.empty())declaration("nex_task_profile_prepare_application_v1","");}
    }
    if(wasm){declaration("nex_wasm_enter","i64");declaration("nex_wasm_leave","");}
    declaration("nex_foreign_unary_heap","!llvm.ptr, i64, !llvm.ptr, i64","!llvm.ptr");
    declaration("nex_foreign_invoke","!llvm.ptr, i64, !llvm.ptr, i64","!llvm.ptr");declaration("nex_foreign_configure","i64, !llvm.ptr");
    if(profiling){declaration("nex_profile_enter","!llvm.ptr, !llvm.ptr, i64, !llvm.ptr");declaration("nex_profile_leave","");}
    declaration("nex_string_new","!llvm.ptr, i64, i64","!llvm.ptr");declaration("nex_list_new","","!llvm.ptr");declaration("nex_record_new","i64","!llvm.ptr");declaration("nex_enum_new","i64, i64","!llvm.ptr");declaration("nex_enum_tag","!llvm.ptr, i64, i64","i64");
    declaration("nex_closure_new","!llvm.ptr, i64","!llvm.ptr");declaration("nex_closure_code","!llvm.ptr","!llvm.ptr");
    declaration("nex_record_name","!llvm.ptr, !llvm.ptr, i64");declaration("nex_record_field_name","!llvm.ptr, i64, !llvm.ptr, i64");
    declaration("nex_list_append_i64","!llvm.ptr, i64, i64");declaration("nex_list_append_heap","!llvm.ptr, !llvm.ptr");
    declaration("nex_record_init_i64","!llvm.ptr, i64, i64, i64");declaration("nex_record_init_heap","!llvm.ptr, i64, !llvm.ptr");
    if(directFloats() || (kernels && kernels->localValues)){
      declaration("nex_bytes_view","!llvm.ptr","!llvm.ptr");
      declaration("nex_fixed_elements","!llvm.ptr, i64, i64","!llvm.ptr");
      declaration("nex_f32_recurrence","f64, f64, f64, i64, i64","f64");
      declaration("nex_fixed_sum_safe","!llvm.ptr, i64","i64");
      declaration("nex_fixed_sum_full","!llvm.ptr, i64, i64, i64","i64");
      if(!directFloats()){
        declaration("nex_loop_limit","i64, i64, i64","i64");
        declaration("nex_reduction_limit","i64, i64, i64","i64");
      }
    }
    if(directFloats()){
      declaration("nex_list_reserved","i64","!llvm.ptr");
      declaration("nex_list_take_heap","!llvm.ptr, !llvm.ptr");
      declaration("nex_numeric_array","i64","!llvm.ptr");
      declaration("nex_numeric_rows","!llvm.ptr, i64","!llvm.ptr");
      declaration("nex_numeric_append","!llvm.ptr, !llvm.ptr, i64, i64, i64");
      declaration("nex_numeric_append_words","!llvm.ptr, !llvm.ptr, i64, i64");
      if(context->standardNms)declaration("nex_numeric_nms","!llvm.ptr, f64","!llvm.ptr");
      declaration("nex_numeric_sort","!llvm.ptr, i64, i64, i64, i64","!llvm.ptr");
      declaration("nex_numeric_item","!llvm.ptr, i64, i64","!llvm.ptr");
      declaration("nex_numeric_view","!llvm.ptr","!llvm.ptr");
      declaration("nex_numeric_view_field","!llvm.ptr, i64","i64");
      declaration("nex_numeric_view_subscript","!llvm.ptr, i64, i64, i64","i64");
      declaration("nex_numeric_subscript","!llvm.ptr, i64, i64, i64","i64");
    }
    if(directFloats())declaration("nex_numeric_pack","!llvm.ptr, i64, i64, !llvm.ptr, i64, i64");
    if(directFloats())declaration("nex_numeric_field","!llvm.ptr, i64, i64","i64");
    declaration("nex_collection_get_i64","!llvm.ptr, i64, i64","i64");declaration("nex_collection_get_heap","!llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_list_update_i64","!llvm.ptr, i64, i64, i64, i64, i64","!llvm.ptr");declaration("nex_list_update_heap","!llvm.ptr, i64, !llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_text_join","!llvm.ptr","!llvm.ptr");declaration("nex_bytes_from_octets","!llvm.ptr","!llvm.ptr");declaration("nex_length","!llvm.ptr","i64");declaration("nex_heap_equal","!llvm.ptr, !llvm.ptr","i64");declaration("nex_heap_concat","!llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
    declaration("nex_string_slice","!llvm.ptr, i64, i64, i64","!llvm.ptr");declaration("nex_string_contains","!llvm.ptr, !llvm.ptr","i64");
    declaration("nex_format_i64","i64, i64","!llvm.ptr");declaration("nex_format_heap","!llvm.ptr","!llvm.ptr");declaration("nex_print_heap","!llvm.ptr");
    declaration("nex_ok_i64","i64, i64","!llvm.ptr");declaration("nex_ok_heap","!llvm.ptr","!llvm.ptr");declaration("nex_err","!llvm.ptr, !llvm.ptr","!llvm.ptr");
    declaration("nex_is_ok","!llvm.ptr","i64");declaration("nex_unwrap_i64","!llvm.ptr, i64","i64");declaration("nex_unwrap_heap","!llvm.ptr, i64","!llvm.ptr");declaration("nex_error_text","!llvm.ptr, i64","!llvm.ptr");
    declaration("nex_external_json","i64, !llvm.ptr, !llvm.ptr, !llvm.ptr, i64, i64, !llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_encode_json_i64","i64, i64, i64","!llvm.ptr");declaration("nex_encode_json_heap","!llvm.ptr, i64","!llvm.ptr");declaration("nex_decode_json","!llvm.ptr, !llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_read_env","!llvm.ptr","!llvm.ptr");declaration("nex_store_get","!llvm.ptr, i64","!llvm.ptr");declaration("nex_store_put","!llvm.ptr, !llvm.ptr, i64","!llvm.ptr");declaration("nex_store_remove","!llvm.ptr, i64","!llvm.ptr");declaration("nex_store_keys","!llvm.ptr, i64","!llvm.ptr");
    declaration("nex_sdk_random","i64, i64","!llvm.ptr");
    declaration("nex_sdk_process","!llvm.ptr, !llvm.ptr, i64, i64, i64","!llvm.ptr");
    declaration("nex_sdk_data","i64, !llvm.ptr, !llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_sdk_icu","i64, !llvm.ptr, !llvm.ptr, !llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_http_operation","i64, !llvm.ptr, !llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
    declaration("nex_sdk_console","i64, i64, !llvm.ptr, i64","!llvm.ptr");
    declaration("nex_sdk_sql","i64, !llvm.ptr, !llvm.ptr, i64, i64","!llvm.ptr");
    if(kernels && kernels->directAffine)
      declaration("nex_dense_affine_unwrap","!llvm.ptr, i64, i64, i64","!llvm.ptr");
    declaration("nex_dense","i64, !llvm.ptr, !llvm.ptr, i64, i64, i64, i64","!llvm.ptr");
    declaration("nex_sdk_float","i64, f64, i64","!llvm.ptr");
    declaration("nex_fs_mutate","i64, !llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
    declaration("nex_http_public_query","i64, !llvm.ptr, i64","!llvm.ptr");
    if(kernels && kernels->localWindows){
      declaration("nex_map_window","!llvm.ptr, i64, i64, i64, i64","!llvm.ptr");
      declaration("nex_drop_window","!llvm.ptr");
      declaration("nex_window_bounds","i64");
    }
    if(kernels && kernels->directMapping)
      declaration("nex_map_literal","!llvm.ptr, i64, i64, i64, i64","!llvm.ptr");
    declaration("nex_map_readonly","!llvm.ptr, i64, i64, i64","!llvm.ptr");
    declaration("nex_scan_files","!llvm.ptr, i64, i64, i64","!llvm.ptr");
    declaration("nex_file_read_text","!llvm.ptr, i64","!llvm.ptr");declaration("nex_file_write_text","!llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
    declaration("nex_file_read_bytes","!llvm.ptr, i64","!llvm.ptr");declaration("nex_file_write_bytes","!llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
    for(auto name:{"file_open_read","file_open_write","file_open_append","file_size","file_flush"})declaration("nex_"+std::string(name),"!llvm.ptr, i64","!llvm.ptr");
    for(auto name:{"file_read","file_seek"})declaration("nex_"+std::string(name),"!llvm.ptr, i64, i64","!llvm.ptr");
    declaration("nex_file_write","!llvm.ptr, !llvm.ptr, i64","!llvm.ptr");
    for(auto name:{"file_close","file_is_open"})declaration("nex_"+std::string(name),"!llvm.ptr, i64","i64");
    if(supportsExternalResources(p))for(const auto &name:externalResourceBuiltins())declaration("nex_"+name,"!llvm.ptr, i64","i64");
    for(auto name:{"bytes_from_integers","utf8_bytes","decode_utf8","encode_base64","decode_base64"})declaration("nex_"+std::string(name),"!llvm.ptr, i64","!llvm.ptr");
    runtimeDeclarations=false;
    if(taskImports)for(const auto &[name,f]:*taskImports)declaration(f.accessor,"","!llvm.ptr");
    if(tasks){
      taskDeclarations();
      if(taskDebug&&!debugRegistryAccessor.empty())declaration("nex_task_debug_prepare_application_v1","");
      if(profiling){taskProfileMetadata(*tasks);if(!profileRegistryAccessor.empty()){
        auto registry=metadataArray("nex_task_profile_registry_data_","!llvm.struct<(i64, !llvm.ptr, i64, !llvm.ptr)>",{{int64_t(1),taskProfileTable,int64_t(tasks->size()),rawGlobal(profileComponent)}});
        out<<"  func.func @"<<profileRegistryAccessor<<"() -> !llvm.ptr {\n";auto value=fresh();line(value+" = llvm.mlir.addressof @"+registry+" : !llvm.ptr",main.span);line("func.return "+value+" : !llvm.ptr",main.span);out<<"  }\n";
      }else if(libraryEntry&&main.realm=="server"){
        out<<"  func.func @nex_server_task_profile_prepare() {\n";
        auto table=fresh();line(table+" = llvm.mlir.addressof @"+taskProfileTable+" : !llvm.ptr",main.span);
        call("nex_task_profile_prepare",{{table,Type::Str},constant(tasks->size(),Type::I64,main.span)},Type::Unit,main.span);
        line("func.return",main.span);out<<"  }\n";
      }}
      TaskFileRequirements fileRequirements;for(const auto &ir:*tasks)fileRequirements.include(p,ir);
      const bool imageFileReads=taskImageFileReads||fileRequirements.reads;
      const bool imageFileWrites=taskImageFileWrites||fileRequirements.writes;
      const bool imageStreams=taskImageFileStreams||fileRequirements.streams;
      const bool imageForeign=taskImageForeign||std::any_of(tasks->begin(),tasks->end(),[](const auto &ir){return std::any_of(ir.code.begin(),ir.code.end(),[](const auto &op){return op.kind==TaskInstruction::Pause&&op.foreign;});});
      const auto exceptionABI=supportsSourceExceptionTasks(p)?(forcedExceptionABI?forcedExceptionABI:privateExceptionTaskABI(p,*tasks)):0;
      for(const auto &ir:*tasks){
        std::vector<int64_t> kinds,parameters(ir.parameters.begin(),ir.parameters.end()),captures(ir.captures.begin(),ir.captures.end());
        for(const auto &slot:ir.slots)kinds.push_back(slot.type.heap()?3:scalarTag(slot.type));
        const auto &source=p.function(ir.name);int64_t requirements=0;
        if(source.effects.contains("task")||taskFsHelper(p,source))requirements|=nexrt::taskCodeDeclaredTask;
        if(nexrt::managedReferenceTaskABI(exceptionABI)&&source.effects.contains("state"))requirements|=nexrt::taskCodeDeclaredState;
        if(supportsSourceExceptionTasks(p)&&source.effects.contains("throw"))requirements|=nexrt::taskCodeDeclaredThrow;
        if(source.realm=="server")requirements|=nexrt::taskCodeServer;
        if(source.effects.contains("fs"))requirements|=nexrt::taskCodeDeclaredFs;
        if(supportsTaskFileReads(p)&&(requirements&7)==7)requirements|=nexrt::taskCodeFileRead;
        if(imageFileReads)requirements|=nexrt::taskCodeImageFileRead;
        if(supportsTaskFileWrites(p)&&(requirements&7)==7)requirements|=nexrt::taskCodeFileWrite;
        if(imageFileWrites)requirements|=nexrt::taskCodeImageFileWrite;
        if(source.effects.contains("ffi"))requirements|=nexrt::taskCodeDeclaredFfi;
        if(supportsTaskForeignCalls(p)&&source.realm=="server"&&source.effects.contains("task")&&source.effects.contains("ffi"))requirements|=nexrt::taskCodeForeign;
        if(imageForeign)requirements|=nexrt::taskCodeImageForeign;
        if(supportsTaskFileStreams(p)&&(requirements&7)==7)requirements|=nexrt::taskCodeFileStream;
        if(imageStreams)requirements|=nexrt::taskCodeImageFileStream;
        taskCodes[ir.name]=structureGlobal("nex_task_code_",{nativeSymbol(ir.name)+"__task_step",taskArray(kinds),taskArray(parameters),taskArray(captures),profiling?taskProfileSites.at(ir.name):""},
          {supportsSourceExceptionTasks(p)?exceptionABI:supportsTaskFileStreams(p)?nexrt::taskCodeStreamABI:supportsTaskFileWrites(p)?nexrt::taskCodeWriteABI:nexrt::taskCodeABI,int64_t(kinds.size()),int64_t(parameters.size()),int64_t(captures.size()),ir.result==Type::Unit?4:ir.result.heap()?3:scalarTag(ir.result),requirements});
      }
      if(taskDebug){taskDebugMetadata(*tasks);if(!debugRegistryAccessor.empty()){
        auto registry=metadataArray("nex_task_debug_registry_data_","!llvm.struct<(i64, !llvm.ptr, i64, !llvm.ptr)>",{{int64_t(1),taskDebugTable,int64_t(tasks->size()),rawGlobal(debugComponent)}});
        out<<"  func.func @"<<debugRegistryAccessor<<"() -> !llvm.ptr {\n";auto value=fresh();line(value+" = llvm.mlir.addressof @"+registry+" : !llvm.ptr",main.span);line("func.return "+value+" : !llvm.ptr",main.span);out<<"  }\n";
      }else if(libraryEntry&&main.realm=="server"){
        out<<"  func.func @nex_server_task_debug_prepare() {\n";
        auto table=fresh();line(table+" = llvm.mlir.addressof @"+taskDebugTable+" : !llvm.ptr",main.span);
        call("nex_task_debug_prepare",{{table,Type::Str},constant(tasks->size(),Type::I64,main.span)},Type::Unit,main.span);
        line("func.return",main.span);out<<"  }\n";
      }}
    }
    const auto &names=selected?*selected:completeNames;
    auto ownedBridges=context?std::set<std::string>{}:nativeFunctionBridges(p,completeNames);
    if(!context&&allCallableBridges)for(const auto &name:completeNames)if(!p.function(name).closure)ownedBridges.insert(name);
    const auto &bridges=context?context->bridges:ownedBridges;
    if(selected){
      std::set<std::string> external;
      for(const auto &name:names)for(const auto &callee:p.function(name).dependencies)if(!names.contains(callee))external.insert(callee);
      // Pure atoms inside retained steps use the ordinary source ABI too.
      // Their callees are absent from the synchronous selected-function set.
      if(tasks)for(const auto &ir:*tasks)for(const auto &callee:p.function(ir.name).dependencies)
        if(!names.contains(callee)&&!p.function(callee).effects.contains("task"))external.insert(callee);
      for(const auto &name:external){
        const auto &f=p.function(name);std::string args;
        if(returnsWords(f.name))args="!llvm.ptr";
        if(f.closure)args="!llvm.ptr";for(const auto &param:f.params){if(!args.empty())args+=", ";args+=ty(param.type);}
        if(f.effects.contains("throw")){if(!args.empty())args+=", ";args+="!llvm.ptr";}
        declaration(nativeSymbol(f.name),args,returnsWords(f.name) || f.result==Type::Unit?"":ty(f.result));
        if(!f.closure&&bridges.contains(f.name))declaration(closureSymbol(f),"!llvm.ptr"+(args.empty()?"":", "+args),f.result==Type::Unit?"":ty(f.result));
      }
    }
    for(const auto &f:p.functions)if(names.contains(f.name)){
      selectFunction(f);debug.scope=debug.function(f);
      narrowSlots.clear();fixedViews.clear();rowViews.clear();rowLengths.clear();rowCandidates.clear();numericSlots.clear();numericBindings.clear();
      outputSlots.clear();privateArrays.clear();returnBuffer.clear();
      recordViews.clear();borrowedItems.clear();
      numericFunction=directFloats() && !profiling?&f:nullptr;
      localViews.clear();
      storageViews.clear();
      localScratch.clear();
      collectionPlan=numericFunction && kernels && (kernels->privateCollections || kernels->directStorage)
         ?local_collections::analyze(p,f,kernels->privateCollections,kernels->directStorage)
         :local_collections::Plan{};
      boundedCollections.clear();stackCollections.clear();
      if(numericFunction && f.name==main.name && !f.test &&
         cellLimits.maximumCells>=500000 && cellLimits.maximumNodes>=2000000 &&
         cellLimits.maximumEdges>=10000000 &&
         (!collectionPlan.roots.empty() || !collectionPlan.privateStores.empty()))
        boundedCollections=local_collections::Bounds(p,collectionPlan).prove(f);
      else if(numericFunction && kernels && kernels->helperPlans.contains(f.name))
        boundedCollections=kernels->helperPlans.at(f.name);
      localValues=numericFunction || (kernels && kernels->localValues && !f.foreign &&
          !f.effects.contains("task") && !f.sourceRequires && !f.sourceEnsures)?&f:nullptr;
      selectClocks(f);
      byteViews.clear();indexedBytes.clear();localWindows.clear();
      if(localValues)selectByteViews(f.body);
      ranges=localValues?native_ranges::Analysis{}.analyze(f):native_ranges::Facts{};
      scopedArithmeticActive=kernels && kernels->arithmetic.contains(f.name);
      readerAlias=numericFunction && context->readers.contains(f.name)?context->readers.at(f.name):"";
      exceptionScratch.clear();scopes.clear();scopes.emplace_back();slots.clear();matchSlots.clear();patternSlots.clear();shortSlots.clear();exceptionOwners.clear();caughtErrors.clear();handlers.clear();finalizers.clear();finalizerCopies=0;slotOwners.clear();catchSlots.clear();exceptionOutput={};out<<"  func.func @"<<nativeSymbol(f.name)<<"(";
      std::string environment;if(f.closure){environment=fresh();out<<environment<<": !llvm.ptr";}
      if(returnsWords(f.name)){returnBuffer=fresh();out<<returnBuffer<<": !llvm.ptr";}
      for(size_t i=0;i<f.params.size();++i){if(i||f.closure||!returnBuffer.empty())out<<", ";auto n=fresh();out<<n<<": "<<ty(f.params[i].type);scopes.back()[f.params[i].name]={n,f.params[i].type};}
      if(f.effects.contains("throw")){exceptionOutput={fresh(),Type::Str};if(f.closure||!f.params.empty())out<<", ";out<<exceptionOutput.name<<": !llvm.ptr";}
      out<<")";if(f.result!=Type::Unit && returnBuffer.empty())out<<" -> "<<ty(f.result);out<<" {\n";
      ownedToken={};prologue=true;
      // Function breakpoints can stop at the first runtime call. Publish the
      // borrowed argument locations before that call can clobber registers;
      // these stack stores acquire no ownership and invoke no source effects.
      std::vector<std::string> parameterDebugSlots;
      for(size_t i=0;i<f.params.size();++i){
        const auto &param=f.params[i];SiteScope parameterSite(activeSite,pathSites.at("parameter/"+std::to_string(i)));auto slot=allocateSlot(param.type,param.span);
        if(numericFunction && context->records.views.contains(f.name)){
          recordViews.insert(scopes.back().at(param.name).name);
          parameterDebugSlots.emplace_back();
          continue;
        }
        if((numericTarget(f.name) && param.type.heap()) || (borrowsProbe(f.name) && i==1)){
          // A word array does not have the debugger's heap Handle layout.
          numericBindings.insert(scopes.back().at(param.name).name);
          parameterDebugSlots.emplace_back();
          continue;
        }
        // Debug storage borrows the parameter and never participates in cleanup.
        writeSlot(scopes.back().at(param.name),slot,param.span);describeStorage(param.name,param.type,param.span,slot,i+1+(f.closure?1:0));
        parameterDebugSlots.push_back(slot);
      }
      // View factories have a single borrowed input, scalar-only locals
      // and caller-owned output. Like scalar leaves, they cannot recurse,
      // keep a handle, or publish a reference to their temporary storage.
      const bool leaf=numericFunction && (context->leaves.contains(f.name) ||
                                         context->records.views.contains(f.name));
      if(!leaf && (propagatesResult(f)||exceptionPrototype||scopedArithmeticActive))
        ownedToken=call(scopedArithmeticActive?"nex_owned_numeric":"nex_owned_enter",{},Type::I64,f.span);
      if(!leaf && exceptionPrototype){
        exceptionOwners.push_back(ownedToken);
        exceptionScratch=allocateSlot(Type::Str,f.span);
      }
      if(localValues)for(size_t i=0;i<f.params.size();++i){
        const auto &param=f.params[i];
        bool bytes=param.type==Type::Bytes && indexedBytes.contains(param.name);
        if(!bytes && !param.type.fixed())continue;
        SiteScope parameterSite(activeSite,pathSites.at("parameter/"+std::to_string(i)));
        const auto &arg=scopes.back().at(param.name);
        if(bytes)bindBytes(arg.name,arg,param.span);
        else bindFixed(arg.name,arg,param.type,param.span);
      }
      // Every incoming scalar at this private leaf was checked at production.
      for(size_t i=0;i<f.params.size();++i)if(!leaf && f.params[i].type==Type::F64){
        const auto &param=f.params[i];SiteScope parameterSite(activeSite,pathSites.at("parameter/"+std::to_string(i)));
        scopes.back()[param.name]=call("nex_f64_validate",{scopes.back().at(param.name),constant(param.span.line,Type::I64,param.span)},Type::F64,param.span);
        writeSlot(scopes.back().at(param.name),parameterDebugSlots[i],param.span);
      }
      for(size_t i=0;i<f.captures.size();++i){const auto &capture=f.captures[i];SiteScope captureSite(activeSite,pathSites.at("capture/"+std::to_string(i)));auto slot=allocateSlot(capture.type,capture.span);auto value=call(capture.type.heap()?"nex_collection_get_heap":"nex_collection_get_i64",{{environment,Type::Str},constant(i,Type::I64,capture.span),constant(capture.span.line,Type::I64,capture.span)},capture.type.heap()?capture.type:Type(Type::I64),capture.span);value=fromScalar(value,capture.type,capture.span);setSlotOwner(slot);writeSlot(value,slot,capture.span);describeStorage(capture.name,capture.type,capture.span,slot);scopes.back()[capture.name]={slot,capture.type,true};}
      // A list-taking function keeps its handle ABI. Hoist invariant numeric
      // arguments forwarded to packed callees out of its traversal loop.
      if(numericFunction && !f.closure && !f.sourceRequires && !f.sourceEnsures &&
         !numericTarget(f.name) && !borrowsProbe(f.name) && f.params.size()<=8 &&
         std::any_of(f.dependencies.begin(),f.dependencies.end(),
                     [&](const auto &name){return numericTarget(name);})){
        for(size_t i=0;i<f.params.size();++i){
          const auto &param=f.params[i];
          if(param.type.kind!=Type::Record || !numericWords(p,param.type) ||
             !projectedOnly(f.body,param.name,context->packed))continue;
          SiteScope parameterSite(activeSite,pathSites.at("parameter/"+std::to_string(i)));
          auto c=[&](int64_t n){return constant(n,Type::I64,param.span);};
          auto size=c(numericWords(p,param.type));
          Value dest{fresh(),param.type};
          line(dest.name+" = llvm.alloca "+size.name+" x i64 : (i64) -> !llvm.ptr",param.span);
          auto &source=scopes.back().at(param.name);
          call("nex_numeric_pack",{source,c(0),c(0),dest,size,c(param.span.line)},Type::Unit,param.span);
          source=dest;
          numericBindings.insert(dest.name);
        }
      }
      allocate(f.body);prologue=false;
      if(parallelEnabled)call("nex_parallel_enter",{},Type::Unit,f.span);
      if(wasm)call("nex_wasm_enter",{constant(f.span.line,Type::I64,f.span)},Type::Unit,f.span);
      if(profiling){auto name=rawBytes(f.name,f.span),file=rawBytes(p.location(f.span),f.span),content=rawBytes(hash(json(canonical(f),false)),f.span);call("nex_profile_enter",{name,file,constant(f.span.line,Type::I64,f.span),content},Type::Unit,f.span);}
      if(!directFloats())call("nex_poll",{constant(f.span.line,Type::I64,f.span)},Type::Unit,f.span);
      if(numericFunction)tryCountLoop(f);
      if((numericFunction && context->standardNms && f.name=="std::nms::select" &&
          f.unit=="@std/nms.nex") || (kernels && kernels->select(f))){
        // Both branches see the same arguments. A null result requests the
        // source implementation, preserving diagnostics on unsupported inputs.
        auto ids=call("nex_numeric_nms",{lookup("items"),lookup("threshold")},f.result,f.span);
        auto empty=null(f.result,f.span);
        auto ready=fresh(),fast=label(),fallback=label();
        line(ready+" = llvm.icmp \"ne\" "+ids.name+", "+empty.name+" : !llvm.ptr",f.span);
        line("cf.cond_br "+ready+", ^"+fast+", ^"+fallback,f.span);
        blockLabel(fast);
        returnValue(ids,f.span);
        blockLabel(fallback);
      }
      if(f.foreign && f.params.size()==1 && f.result.heap() &&
         scopes.back().at(f.params.front().name).type.heap()){
        const auto description=json(foreignBinding(p,f),false);
        const auto arg=scopes.back().at(f.params.front().name);
        auto result=call("nex_foreign_unary_heap",{rawBytes(description,f.span),
          constant(description.size(),Type::I64,f.span),arg,constant(f.span.line,Type::I64,f.span)},f.result,f.span);
        returnValue(result,f.span);
      }else if(f.foreign){
        auto packed=call("nex_list_new",{},Type::list(Type::I64),f.span);
        for(const auto &parameter:f.params){auto value=scopes.back().at(parameter.name);if(value.type.heap())call("nex_list_append_heap",{packed,value},Type::Unit,parameter.span);else call("nex_list_append_i64",{packed,asI64(value,parameter.span),constant(scalarTag(value.type),Type::I64,parameter.span)},Type::Unit,parameter.span);}
        auto description=json(foreignBinding(p,f),false);auto resultBox=call("nex_foreign_invoke",{rawBytes(description,f.span),constant(description.size(),Type::I64,f.span),packed,constant(f.span.line,Type::I64,f.span)},Type::list(Type::I64),f.span);release(packed,f.span);Value value{"",f.result};
        if(f.result!=Type::Unit){value=call(f.result.heap()?"nex_collection_get_heap":"nex_collection_get_i64",{resultBox,constant(0,Type::I64,f.span),constant(f.span.line,Type::I64,f.span)},f.result.heap()?f.result:Type(Type::I64),f.span);value=fromScalar(value,f.result,f.span);}
        release(resultBox,f.span);returnValue(value,f.span);
      }else if(!statements(f.body,false)){if(exceptionPrototype)leaveExceptionOwners(0,{},f.span);else if(scopedArithmeticActive)leaveOwned({},f.span);if(profiling)call("nex_profile_leave",{},Type::Unit,f.span);if(wasm)call("nex_wasm_leave",{},Type::Unit,f.span);if(parallelEnabled)call("nex_parallel_leave",{},Type::Unit,f.span);line("func.return",f.span);}out<<"  }"<<loc(f.span)<<"\n";
      if(!f.closure&&bridges.contains(f.name)){debug.scope.clear();out<<"  func.func @"<<closureSymbol(f)<<"(%closure_environment: !llvm.ptr";std::vector<Value> args;for(const auto &param:f.params){auto name=fresh();out<<", "<<name<<": "<<ty(param.type);args.push_back({name,param.type});}if(f.effects.contains("throw")){auto name=fresh();out<<", "<<name<<": !llvm.ptr";args.push_back({name,Type::Str});}out<<")"<<(f.result==Type::Unit?"":" -> "+ty(f.result))<<" {\n";auto value=call(nativeSymbol(f.name),args,f.result,f.span);line(value.type==Type::Unit?"func.return":"func.return "+value.name+" : "+ty(value.type),f.span);out<<"  }\n";}
    }
    scopedArithmeticActive=false;
    localValues=nullptr;
    if(tasks){
      for(const auto &ir:*tasks)taskStep(ir,names.contains(ir.name));
      auto accessors=taskExports?*taskExports:std::set<std::string>{main.name};
      if(!libraryEntry)accessors.insert(main.name);
      for(const auto &name:accessors){const auto &f=p.function(name);selectFunction(f);debug.scope.clear();auto pointer=fresh();
        out<<"  func.func @"<<nativeSymbol(f.name)<<"__task_code_address() -> !llvm.ptr {\n";
        line(pointer+" = llvm.mlir.addressof @"+taskCodes.at(f.name)+" : !llvm.ptr",f.span);line("func.return "+pointer+" : !llvm.ptr",f.span);out<<"  }\n";
      }
    }
    for(const auto &[name,thunk]:parallelThunks){
      selectFunction(*thunk.owner);debug.scope.clear();auto e=thunk.expression;SiteScope site(activeSite,sites.at(e.get()));
      out<<"  func.func private @"<<name<<"(%parallel_environment: !llvm.ptr, %parallel_scalar: i64, %parallel_heap: !llvm.ptr, %parallel_result: !llvm.ptr) {\n";
      auto input=*e->args[0]->type.element,output=*e->type.element;
      Value argument=input.heap()?Value{"%parallel_heap",input}:fromScalar({"%parallel_scalar",Type::I64},input,e->span);
      auto pointer=call("nex_closure_code",{{"%parallel_environment",Type::Str}},Type::Str,e->span);auto result=fresh();
      line(result+" = llvm.call "+pointer.name+"(%parallel_environment, "+argument.name+") : !llvm.ptr, (!llvm.ptr, "+ty(input)+") -> "+ty(output),e->span);
      if(output.heap()){
        call("nex_parallel_return_heap",{{"%parallel_result",Type::Str},{result,output}},Type::Unit,e->span);release({result,output},e->span);
      }else call("nex_parallel_return_i64",{{"%parallel_result",Type::Str},asI64({result,output},e->span),constant(scalarTag(output),Type::I64,e->span)},Type::Unit,e->span);
      line("func.return",e->span);out<<"  }\n";
    }
    if(managedRequestEntry){
      selectFunction(main);debug.scope.clear();
      out<<"  func.func @nex_private_reference_request(%nex_request_error: !llvm.ptr) -> i64 {\n";
      writeSlot(null(Type::Str,main.span),"%nex_request_error",main.span);
      call("nex_cell_request_enter",{constant(main.span.line,Type::I64,main.span)},Type::Unit,main.span);
      std::vector<Value> arguments;if(main.effects.contains("throw"))arguments.push_back({"%nex_request_error",Type::Str});
      auto value=call(nativeSymbol(main.name),arguments,main.result,main.span);
      if(main.result==Type::Unit)value=constant(0,Type::I64,main.span);
      line("func.return "+value.name+" : i64",main.span);out<<"  }\n";
    }
    debug.scope.clear();if(libraryEntry||(!tasks&&!names.contains(main.name))){out<<globals.str()<<"}\n";return debug.str()+out.str();}
    selectFunction(main);
    auto all=reachable(p,entry);bool foreign=false;for(const auto &name:all)foreign|=p.function(name).foreign.has_value();
    // C++ owns the application boundary so a runtime failure can unwind host
    // temporaries and release every live managed handle, including caller scopes.
    out<<"  func.func private @nex_application_entry(%nex_argc64: i64, %nex_argv: !llvm.ptr) -> i64 {\n";
    if(p.sourceLanguage==SourceLanguage::ManagedReferencesPrototype||usesManagedReferences(p,{main.name}))call("nex_cell_context_limits",{constant(cellLimits.maximumCells,Type::I64,main.span),constant(cellLimits.maximumNodes,Type::I64,main.span),constant(cellLimits.maximumEdges,Type::I64,main.span),constant(main.span.line,Type::I64,main.span)},Type::Unit,main.span);
    if(tasks&&profiling){
      if(!profileRegistryAccessor.empty())call("nex_task_profile_prepare_application_v1",{},Type::Unit,main.span);else{auto registry=fresh();line(registry+" = llvm.mlir.addressof @"+taskProfileTable+" : !llvm.ptr",main.span);
      call("nex_task_profile_prepare",{{registry,Type::Str},constant(tasks->size(),Type::I64,main.span)},Type::Unit,main.span);}
    }
    if(tasks&&taskDebug){
      if(!debugRegistryAccessor.empty())call("nex_task_debug_prepare_application_v1",{},Type::Unit,main.span);else{
      auto registry=fresh();line(registry+" = llvm.mlir.addressof @"+taskDebugTable+" : !llvm.ptr",main.span);
      call("nex_task_debug_prepare",{{registry,Type::Str},constant(tasks->size(),Type::I64,main.span)},Type::Unit,main.span);}
    }
    if(foreign)call("nex_foreign_configure",{{"%nex_argc64",Type::I64},{"%nex_argv",Type::Str}},Type::Unit,main.span);
    Value value;exceptionScratch.clear();
    if(tasks){
      auto descriptor=fresh();line(descriptor+" = llvm.mlir.addressof @"+taskCodes.at(main.name)+" : !llvm.ptr",main.span);
      auto steps=constant(taskLimits.steps,Type::I64,main.span),timeout=constant(taskLimits.timeoutMs,Type::I64,main.span),workers=constant(taskLimits.workers,Type::I64,main.span);
      value=call((sourceExceptionTasksPrototype(p)||(isTypedSourceErrorLanguage(p.sourceLanguage)&&!nexrt::publicSourceExceptionTaskABI(forcedExceptionABI)))?"nex_task_source_exception_application_execute_limits":"nex_task_application_execute_limits",{{descriptor,Type::Str},{"%nex_argc64",Type::I64},{"%nex_argv",Type::Str},steps,timeout,workers},Type::I64,main.span);
    }else{
      std::vector<Value> args;Value error;
      if(main.effects.contains("throw")){error=exceptionSlot(main.span);args.push_back(error);}
      value=call(nativeSymbol(main.name),args,main.result,main.span);
      if(!error.name.empty()){
        auto failed=label(),success=label(),test=fresh();auto caught=load({error.name,Type::Str,true},main.span,false);auto empty=null(Type::Str,main.span);
        line(test+" = llvm.icmp \"ne\" "+caught.name+", "+empty.name+" : !llvm.ptr",main.span);
        line("cf.cond_br "+test+", ^"+failed+", ^"+success,main.span);blockLabel(failed);call("nex_source_error_unhandled",{caught},Type::Unit,main.span);line("llvm.unreachable",main.span);blockLabel(success);
      }
      if(main.result==Type::Unit)value=constant(0,Type::I64,main.span);
    }
    line("func.return "+value.name+" : i64",main.span);
    out<<"  }\n  func.func @main(%nex_argc: i32, %nex_argv: !llvm.ptr) -> i32 {\n";
    line("%nex_argc64 = arith.extsi %nex_argc : i32 to i64",main.span);
    auto function=fresh(),pointer=fresh();
    line(function+" = func.constant @nex_application_entry : (i64, !llvm.ptr) -> i64",main.span);
    line(pointer+" = builtin.unrealized_conversion_cast "+function+" : (i64, !llvm.ptr) -> i64 to !llvm.ptr",main.span);
    auto status=call(directFloats()?"nex_numeric_application_run":"nex_application_run",{{pointer,Type::Str},{"%nex_argc64",Type::I64},{"%nex_argv",Type::Str}},Type::I64,main.span);
    auto process=fresh();line(process+" = arith.trunci "+status.name+" : i64 to i32",main.span);line("func.return "+process+" : i32",main.span);
    out<<"  }"<<loc(main.span)<<"\n"<<globals.str()<<"}\n";return debug.str()+out.str();
  }
};
std::string nativeEntryABI(const Program &p,const BuildOptions &options,const BuildResult &result,
                           const std::string &ir,bool tasks) {
  llvm::LLVMContext context;llvm::SMDiagnostic diagnostic;
  auto buffer=llvm::MemoryBuffer::getMemBufferCopy(ir,"native library entry ABI");
  auto module=llvm::parseIR(buffer->getMemBufferRef(),diagnostic,context);
  if(!module||llvm::verifyModule(*module,&llvm::errs()))throw Error("E_NATIVE_ABI","cannot inspect verified native library LLVM");
  auto llvmType=[](llvm::Type *type){std::string text;llvm::raw_string_ostream out(text);type->print(out);return text;};
  std::set<std::string> roots{p.function(options.entry).name};
  for(const auto &name:options.libraryExports)roots.insert(p.function(name).name);
  llvm::json::Array entries;
  for(const auto &name:roots){
    const auto &f=p.function(name);
    const bool continuation=tasks&&(supportsSourceExceptionTasks(p)||f.effects.contains("task"));
    auto symbol=nativeSymbol(name)+(continuation?"__task_step":"");
    auto *function=module->getFunction(symbol);
    if(!function)throw Error("E_NATIVE_ABI","selected native entry has no LLVM declaration: "+name,f.span);
    if(!continuation&&function->arg_size()!=f.params.size()+unsigned(f.closure)+unsigned(f.effects.contains("throw")))
      throw Error("E_NATIVE_ABI","physical native entry arguments differ from checked source: "+name,f.span);
    llvm::json::Array parameters,effects;for(const auto &effect:f.effects)effects.push_back(effect);
    unsigned index=0;
    for(const auto &argument:function->args()){
      llvm::json::Object parameter{{"index",index},{"llvm_type",llvmType(argument.getType())},
        {"llvm_attributes",function->getAttributes().getParamAttrs(index).getAsString()}};
      if(continuation)parameter["role"]="task_executor_argument";
      else if(f.closure&&index==0)parameter["role"]="closure_environment";
      else if(index-unsigned(f.closure)<f.params.size()){
        const auto &source=f.params[index-unsigned(f.closure)];parameter["role"]="source_parameter";
        parameter["source_name"]=source.name;parameter["source_type"]=typeName(source.type);
        parameter["ownership"]=source.type.heap()?"same_runtime_handle_valid_for_call":"value";
      }else{
        if(!argument.getType()->isPointerTy())throw Error("E_NATIVE_ABI","source error output is not a pointer",f.span);
        parameter["role"]="source_error_out";parameter["initialize"]="null_handle";
        parameter["runtime_cpp_type"]="nexrt::Handle **";
        parameter["on_non_null"]="nex_source_error_unhandled";
      }
      parameters.push_back(std::move(parameter));++index;
    }
    bool direct=!continuation&&!f.closure&&!function->isDeclaration()&&
      function->getCallingConv()==llvm::CallingConv::C&&!function->isVarArg();
    entries.push_back(llvm::json::Object{{"source_function",name},{"native_symbol",symbol},
      {"source_result",typeName(f.result)},{"source_effects",std::move(effects)},
      {"source_function_hash",hash(json(canonical(f),false))},{"defined",!function->isDeclaration()},
      {"mode",continuation?"task_executor":f.closure?"closure":"synchronous"},
      {"direct_host_call",direct},{"calling_convention",int64_t(function->getCallingConv())},
      {"variadic",function->isVarArg()},{"llvm_function_type",llvmType(function->getFunctionType())},
      {"llvm_function_attributes",function->getAttributes().getFnAttrs().getAsString()},
      {"return",llvm::json::Object{{"llvm_type",llvmType(function->getReturnType())},
        {"llvm_attributes",function->getAttributes().getRetAttrs().getAsString()},
        {"ownership",continuation?"executor":f.result.heap()?"same_runtime_scope_managed_handle":f.result==Type::Unit?"none":"value"}}},
      {"parameters",std::move(parameters)}});
  }
  auto record=llvm::json::Object{{"schema","nex.native-entry-abi/1"},{"toolchain",NEX_VERSION},
    {"language",programLanguage(p)},{"compiler_build",NEX_BUILD_ID},{"build_key",result.key},
    {"library_abi",result.libraryABI},{"target",result.target},{"compiler_target",module->getTargetTriple().str()},
    {"data_layout",module->getDataLayoutStr()},
    {"llvm_sha256",llvm::toHex(llvm::SHA256::hash(llvm::arrayRefFromStringRef(ir)),true)},
    {"stable_public_abi",false},{"runtime_header","nex_host.h"},
    {"synchronous_call_scope","nexrt::RequestScope"},{"cleanup_after_scopes","nex_runtime_finish"},
    {"task_calls_require_executor",true},{"entries",std::move(entries)}};
  if(p.sourceLanguage==SourceLanguage::References030&&usesManagedReferences(p,roots))
    record["reference_context"]=llvm::json::Object{{"schema","nex.native-reference-context/1"},
      {"runtime_owner","one enclosing host or compiled application"},
      {"native_host_scope","one RequestScope spans related calls and their handles"},
      {"thread_affine",true},{"code_only",options.codeOnlyLibrary},
      {"source_errors","same-context owned packets; inspect before using the result"},
      {"fatal_traps","unwind and close the enclosing context before further calls"},
      {"context_end","handles retire; retained cell Values become inert"},
      {"code_images","keep all images loaded until returned callables and captures retire"},
      {"runtime_unload",false},{"guide","docs/reference-library-abi.md"}};
  return json(std::move(record),false);
}
std::string lower(const std::string &source,const std::string &sourcePath,const std::string &triple,
                  const std::string &layout,const std::set<std::string> &inlineBodies={},
                  const std::map<std::string,unsigned> &recordOutputs={}) {
  mlir::DialectRegistry registry;
  registry.insert<mlir::arith::ArithDialect,mlir::cf::ControlFlowDialect,mlir::func::FuncDialect,mlir::memref::MemRefDialect,mlir::LLVM::LLVMDialect>();
  mlir::registerBuiltinDialectTranslation(registry);mlir::registerLLVMDialectTranslation(registry);
  mlir::MLIRContext context(registry);
  auto module=mlir::parseSourceString<mlir::ModuleOp>(source,&context);
  if(!module)throw Error("E_MLIR","generated MLIR could not be parsed");
  module->getOperation()->setLoc(mlir::FileLineColLoc::get(&context,sourcePath,1,1));
  if(mlir::failed(mlir::verify(*module)))throw Error("E_MLIR","generated MLIR failed verification");
  mlir::registerArithToLLVMConversionPass();
  mlir::registerConvertFuncToLLVMPass();
  mlir::registerFinalizeMemRefToLLVMConversionPass();
  mlir::registerConvertControlFlowToLLVMPass();
  mlir::registerReconcileUnrealizedCastsPass();
  mlir::PassManager pm(&context);
  if(mlir::failed(mlir::parsePassPipeline("convert-arith-to-llvm,convert-func-to-llvm,finalize-memref-to-llvm,convert-cf-to-llvm,reconcile-unrealized-casts",pm)))throw Error("E_MLIR","cannot construct conversion pipeline");
  pm.addPass(mlir::LLVM::createDIScopeForLLVMFuncOpPass({mlir::LLVM::DIEmissionKind::Full}));
  if(mlir::failed(pm.run(*module)))throw Error("E_MLIR","MLIR to LLVM conversion failed");
  llvm::LLVMContext llvmContext;auto llvmModule=mlir::translateModuleToLLVMIR(*module,llvmContext,"NEX");
  if(!llvmModule)throw Error("E_LLVM","LLVM translation failed");
  // Match the caller-allocated aggregate return convention on both sides.
  // Every destination is a separate entry-block alloca, never an input.
  for(const auto &[name,words]:recordOutputs){
    auto *fn=llvmModule->getFunction(nativeSymbol(name));
    if(!fn)continue;
    if(!fn->getReturnType()->isVoidTy() || fn->arg_empty() || !fn->getArg(0)->getType()->isPointerTy())
      throw Error("E_LLVM","invalid numeric record return signature");
    auto *storage=llvm::ArrayType::get(llvm::Type::getInt64Ty(llvmContext),words);
    auto sret=llvm::Attribute::getWithStructRetType(llvmContext,storage);
    fn->addParamAttr(0,sret);
    fn->addParamAttr(0,llvm::Attribute::NoAlias);
    for(auto *user:fn->users()){
      auto *call=llvm::dyn_cast<llvm::CallBase>(user);
      if(!call || call->getCalledFunction()!=fn)
        throw Error("E_LLVM","indirect use of a private numeric record producer");
      call->addParamAttr(0,sret);
    }
  }
  // Retain the definitive function in its original object. The caller gets
  // an optimisation-only definition which emits no second linker symbol.
  for(const auto &name:inlineBodies){
    auto *fn=llvmModule->getFunction(nativeSymbol(name));
    if(!fn || fn->isDeclaration())throw Error("E_LLVM","missing numeric inline definition");
    fn->setLinkage(llvm::GlobalValue::AvailableExternallyLinkage);
    fn->addFnAttr(llvm::Attribute::AlwaysInline);
  }
  if(llvm::verifyModule(*llvmModule,&llvm::errs()))throw Error("E_LLVM","translated LLVM IR failed verification");
  llvmModule->setSourceFileName(sourcePath);
  llvmModule->setTargetTriple(llvm::Triple(triple));llvmModule->setDataLayout(layout);
  for(auto &function:*llvmModule)if(!function.isDeclaration())function.setUWTableKind(llvm::UWTableKind::Default);
  std::string text;llvm::raw_string_ostream stream(text);llvmModule->print(stream,nullptr);return text;
}
void atomicWrite(const std::filesystem::path &path,const std::string &text){
  std::filesystem::create_directories(path.parent_path());
  auto temporary=path;temporary+=".tmp-"+std::to_string(std::random_device{}())+"-"+std::to_string(std::random_device{}());int fd=-1;
  if(auto ec=llvm::sys::fs::openFileForWrite(temporary.string(),fd,llvm::sys::fs::CD_CreateNew))throw Error("E_FILE",ec.message());
  try{
    {llvm::raw_fd_ostream output(fd,true);output<<text;output.close();if(output.has_error())throw Error("E_FILE","cannot write "+path.string());}
    auto renamed=replaceNativeFile(temporary,path);
#ifdef _WIN32
    // A concurrent builder may have published the same immutable bytes while
    // Clang is reading them without FILE_SHARE_DELETE. Reuse only an exact
    // completed match; never truncate or replace an image being read.
    if(renamed&&std::filesystem::is_regular_file(path)&&readFile(path.string())==text){
      std::filesystem::remove(temporary);return;
    }
#endif
    if(renamed)throw Error("E_FILE","cannot publish captured file "+path.string()+": "+renamed.message());
  }catch(...){std::filesystem::remove(temporary);throw;}
}
void captureFile(const std::filesystem::path &path,const std::string &text){
  if(!std::filesystem::is_regular_file(path)||readFile(path.string())!=text)atomicWrite(path,text);
}
bool digest(const std::string &value){return value.size()==64&&value.find_first_not_of("0123456789abcdef")==std::string::npos;}
// A single CI run may share only SDK runtime objects across independent builds.
// Publish immutable content first, then its small atomic index. A reader keeps
// the exact verified bytes even if two compilers finish the same key together.
void buildSharedRuntimeObject(const std::filesystem::path &cache,const std::filesystem::path &source,
                              const std::filesystem::path &destination,std::vector<std::string> flags,
                              const std::string &compilerStamp){
  namespace fs=std::filesystem;
  struct Scratch {
    fs::path path=createTemporaryDirectory("nex-runtime-compile");
    ~Scratch(){std::error_code ec;fs::remove_all(path,ec);}
  } scratch;
  auto ii=scratch.path/"runtime.ii",object=scratch.path/"runtime.o";
  auto preprocess=flags;
  preprocess.insert(preprocess.end(),{"-E",source.string(),"-o",ii.string()});
  if(executeNativeBuildTool(preprocess)!=0)throw Error("E_LINK","cannot preprocess SDK runtime: "+source.string());
  // Compile these exact bytes rather than opening headers again after hashing.
  // Keep the real source filename via Clang's preprocessor line markers.
  // Include search paths and preprocessor definitions have done their job in
  // the first invocation; do not emit unused-option warnings compiling .ii.
  std::vector<std::string> codegen;
  for(size_t i=0;i<flags.size();++i){
    if(flags[i]=="-I"){++i;continue;}
    if(!flags[i].starts_with("-D"))codegen.push_back(flags[i]);
  }
  codegen.insert(codegen.end(),{"-x","c++-cpp-output","-c"});
  auto planArgs=codegen;planArgs.insert(planArgs.end(),{"-","-o","/dev/null","-###"});
  auto plan=capture(planArgs);
  if(plan.code!=0)throw Error("E_TOOL","cannot identify runtime compiler invocation: "+plan.errors);
  llvm::json::Array args;for(const auto &flag:flags)args.push_back(flag);
  auto key=hash(json(llvm::json::Object{{"schema","nex.shared-runtime-object/1"},{"compiler",compilerStamp},
    {"args",std::move(args)},{"plan",plan.output+plan.errors},{"source",source.string()},
    {"preprocessed",hash(readFile(ii.string()))}},false));
  auto index=cache/"index"/key;
  if(fs::is_regular_file(index)&&fs::file_size(index)==65){
    auto id=readFile(index.string());
    if(id.size()==65&&id.back()=='\n'&&digest(id.substr(0,64))){
      auto cached=cache/"objects"/id.substr(0,64);
      if(fs::is_regular_file(cached)){
        auto contents=readFile(cached.string());
        if(hash(key+hash(contents))==id.substr(0,64)){writeFile(destination.string(),contents);return;}
      }
    }
  }
  codegen.insert(codegen.end(),{ii.string(),"-o",object.string()});
  if(executeNativeBuildTool(codegen)!=0)throw Error("E_LINK","cannot compile SDK runtime: "+source.string());
  auto contents=readFile(object.string());
  auto id=hash(key+hash(contents));
  captureFile(cache/"objects"/id,contents);
  atomicWrite(index,id+"\n");
  writeFile(destination.string(),contents);
}
struct NativeArtifact {std::string mlir,llvm,object,id;bool reused=false;};
std::string artifactID(const std::string &key,const NativeArtifact &artifact){return hash(key+hash(artifact.mlir)+hash(artifact.llvm)+hash(artifact.object));}
bool loadArtifact(const std::filesystem::path &root,const std::string &key,NativeArtifact &artifact){
  try{
    auto index=root/"native-cache"/(key+".json");
    if(!std::filesystem::is_regular_file(index)||std::filesystem::file_size(index)>65536)return false;
    auto value=llvm::json::parse(readFile(index.string()));
    if(!value){llvm::consumeError(value.takeError());return false;}
    auto record=value->getAsObject();
    if(!record||record->getString("schema")!="nex.native-object/1"||record->getString("input_key")!=key)return false;
    auto id=record->getString("artifact_key");if(!id||!digest(id->str()))return false;
    auto folder=root/"native-objects"/id->str();
    NativeArtifact candidate{readFile((folder/"program.mlir").string()),readFile((folder/"program.ll").string()),readFile((folder/"program.o").string()),id->str(),true};
    if(artifactID(key,candidate)!=candidate.id)return false;
    artifact=std::move(candidate);return true;
  }catch(const std::exception &){return false;}
}
void saveArtifact(const std::filesystem::path &root,const std::string &key,NativeArtifact &artifact){
  artifact.id=artifactID(key,artifact);auto folder=root/"native-objects"/artifact.id;
  captureFile(folder/"program.mlir",artifact.mlir);captureFile(folder/"program.ll",artifact.llvm);captureFile(folder/"program.o",artifact.object);
  // Publish the single index last. Concurrent writers may choose different
  // content objects for the same inputs; readers validate an entire snapshot.
  atomicWrite(root/"native-cache"/(key+".json"),json(llvm::json::Object{{"schema","nex.native-object/1"},{"input_key",key},{"artifact_key",artifact.id}})+"\n");
}
std::string linkIR(const std::vector<NativeArtifact> &artifacts,const std::string &source){
  llvm::LLVMContext context;std::unique_ptr<llvm::Module> combined;
  for(const auto &artifact:artifacts){
    llvm::SMDiagnostic diagnostic;auto buffer=llvm::MemoryBuffer::getMemBufferCopy(artifact.llvm,"NEX native unit");
    auto part=llvm::parseIR(buffer->getMemBufferRef(),diagnostic,context);
    if(!part){diagnostic.print("nex",llvm::errs());throw Error("E_LLVM","cannot read native unit IR");}
    if(!combined)combined=std::move(part);
    else if(llvm::Linker::linkModules(*combined,std::move(part)))throw Error("E_LLVM","cannot link native unit IR");
  }
  if(!combined||llvm::verifyModule(*combined,&llvm::errs()))throw Error("E_LLVM","combined native IR failed verification");
  combined->setSourceFileName(source);std::string text;llvm::raw_string_ostream stream(text);combined->print(stream,nullptr);return text;
}
}
static int executeWithEnvironment(const std::vector<std::string> &args,const std::optional<std::vector<std::string>> &environment) {
  if(args.empty())throw Error("E_PROCESS","empty command");
  auto program=llvm::sys::findProgramByName(args[0]);if(!program)throw Error("E_TOOL","cannot find executable "+args[0]);
  std::vector<llvm::StringRef> refs;for(const auto &a:args)refs.push_back(a);
  std::vector<llvm::StringRef> entries;std::optional<llvm::ArrayRef<llvm::StringRef>> selectedEnvironment;
  if(environment){for(const auto &entry:*environment)entries.push_back(entry);selectedEnvironment=llvm::ArrayRef<llvm::StringRef>(entries);}
  std::string error;bool failed=false;
  int status=llvm::sys::ExecuteAndWait(*program,refs,selectedEnvironment,{},0,0,&error,&failed);
  if(failed||status<0)throw Error("E_PROCESS",error.empty()?"process failed":error);return status;
}
int execute(const std::vector<std::string> &args){return executeWithEnvironment(args,std::nullopt);}
#ifdef _WIN32
static std::optional<std::vector<std::string>> windowsBuildToolEnvironment(std::filesystem::path &temporary){
  std::optional<std::vector<std::string>> environment;
  auto base=std::filesystem::canonical(std::filesystem::temp_directory_path());
  if(base.native().find(L'%')!=std::wstring::npos){
    temporary=createTemporaryDirectory("nex-native-tool");
    auto block=GetEnvironmentStringsW();if(!block)throw Error("E_PROCESS","cannot capture native tool environment");
    struct Release {wchar_t *value;~Release(){FreeEnvironmentStringsW(value);}} release{block};
    std::vector<std::wstring> entries;
    for(auto current=block;*current;current+=std::wcslen(current)+1){
      std::wstring entry(current);auto name=entry.substr(0,entry.find(L'='));
      if(_wcsicmp(name.c_str(),L"TEMP")&&_wcsicmp(name.c_str(),L"TMP")&&_wcsicmp(name.c_str(),L"TMPDIR")&&_wcsicmp(name.c_str(),L"TEMPDIR"))entries.push_back(std::move(entry));
    }
    for(const auto *name:{L"TEMP",L"TMP",L"TMPDIR",L"TEMPDIR"})entries.push_back(std::wstring(name)+L"="+temporary.native());
    std::sort(entries.begin(),entries.end(),[](const auto &a,const auto &b){return CompareStringOrdinal(a.c_str(),int(a.size()),b.c_str(),int(b.size()),TRUE)==CSTR_LESS_THAN;});
    environment.emplace();for(const auto &entry:entries)environment->push_back(nexrt::platform::utf8(entry));
  }
  return environment;
}
#endif
int executeNativeBuildTool(const std::vector<std::string> &arguments){
  if(arguments.empty())throw Error("E_PROCESS","empty native build command");
  std::vector<llvm::StringRef> refs;size_t bytes=0;
  for(const auto &argument:arguments){
    if(argument.find('\0')!=std::string::npos)throw Error("E_PROCESS","native build argument contains NUL");
    refs.push_back(argument);bytes+=argument.size()+1;
  }
  auto command=arguments;std::filesystem::path response;
  if(bytes>65536||!llvm::sys::commandLineFitsWithinSystemLimits(arguments[0],refs)){
    response=std::filesystem::path(createTemporaryDirectory("nex-native-response"))/"arguments.rsp";
    std::string text;
    for(size_t i=1;i<arguments.size();++i){
      text+='"';
      for(char c:arguments[i]){if(c=='\\'||c=='"')text+='\\';text+=c;}
      text+="\"\n";
    }
#ifdef _WIN32
    try{nexrt::host_windows::writePrivateFile(response,text);}
    catch(const nexrt::DataError &error){throw Error(error.code,error.message);}
#else
    std::filesystem::permissions(response.parent_path(),std::filesystem::perms::owner_all);
    writeFile(response.string(),text);
    std::filesystem::permissions(response,std::filesystem::perms::owner_read|std::filesystem::perms::owner_write);
#endif
    command={arguments[0],"@"+response.string()};
  }
  // LLVM tools create their own temporary files too (notably dsymutil).
  // Scope the workaround to build tools; application environments stay intact.
  std::optional<std::vector<std::string>> toolEnvironment;
  struct ToolTemporary {std::filesystem::path path;~ToolTemporary(){if(!path.empty()){std::error_code ignored;std::filesystem::remove_all(path,ignored);}}} toolTemporary;
#ifdef _WIN32
  toolEnvironment=windowsBuildToolEnvironment(toolTemporary.path);
#else
  auto base=std::filesystem::canonical(std::filesystem::temp_directory_path());
  if(base.string().find('%')!=std::string::npos){
    std::vector<std::string> scoped{"/usr/bin/env","TMPDIR=/tmp","TMP=/tmp","TEMP=/tmp","TEMPDIR=/tmp"};
    scoped.insert(scoped.end(),command.begin(),command.end());command=std::move(scoped);
  }
#endif
  try{
    auto status=executeWithEnvironment(command,toolEnvironment);
    if(!response.empty()){
      if(status!=0)throw Error("E_LINK","native build tool exited "+std::to_string(status)+"; response file retained at "+response.string());
      std::error_code ignored;std::filesystem::remove_all(response.parent_path(),ignored);
    }
    return status;
  }catch(const Error &error){
    if(response.empty()||error.code=="E_LINK")throw;
    throw Error(error.code,error.message+"; response file retained at "+response.string(),error.span);
  }
}
std::string createTemporaryDirectory(const std::string &prefix,const std::string &directory){
  namespace fs=std::filesystem;
  auto base=fs::canonical(directory.empty()?fs::temp_directory_path():fs::path(directory));
#ifdef _WIN32
  // LLVM expands '%' in its own temporary-file templates, including parents.
  // Reserve a private sibling under the closest usable ancestor instead.
  while(base.native().find(L'%')!=std::wstring::npos){auto parent=base.parent_path();if(parent==base)throw Error("E_FILE","Windows temporary root has no LLVM-safe ancestor");base=std::move(parent);}
  auto pattern=(base/(prefix+"-XXXXXX")).string();
  if(!::mkdtemp(pattern.data()))throw Error("E_FILE","cannot create a private Windows temporary directory");
  return pattern;
#else
  // LLVM expands '%' throughout temporary filename models, including parents.
  // Its object/archive writers also need a physical staging path without '%'.
  if(base.string().find('%')!=std::string::npos)base=fs::canonical("/tmp");
  llvm::SmallString<128> temporary;
  if(auto error=llvm::sys::fs::createUniqueDirectory((base/prefix).string(),temporary))throw Error("E_FILE",error.message());
  return temporary.str().str();
#endif
}
static ProcessResult captureWithEnvironment(const std::vector<std::string> &args,unsigned timeoutSeconds,const std::optional<std::vector<std::string>> &environment) {
  if(args.empty())throw Error("E_PROCESS","empty command");
  auto program=llvm::sys::findProgramByName(args[0]);if(!program)throw Error("E_TOOL","cannot find executable "+args[0]);
  std::filesystem::path folder(createTemporaryDirectory("nex-process"));
  try {
    auto stdoutPath=(folder/"stdout").string(),stderrPath=(folder/"stderr").string();
    std::vector<llvm::StringRef> refs;for(const auto &a:args)refs.push_back(a);
    std::vector<llvm::StringRef> entries;std::optional<llvm::ArrayRef<llvm::StringRef>> selectedEnvironment;
    if(environment){for(const auto &entry:*environment)entries.push_back(entry);selectedEnvironment=llvm::ArrayRef<llvm::StringRef>(entries);}
    std::optional<llvm::StringRef> redirects[]={llvm::StringRef(""),llvm::StringRef(stdoutPath),llvm::StringRef(stderrPath)};
    std::string error;bool failed=false;
    int status=llvm::sys::ExecuteAndWait(*program,refs,selectedEnvironment,redirects,timeoutSeconds,0,&error,&failed);
    if(failed||status<0)throw Error("E_PROCESS",error.empty()?"child process failed or timed out":error);
    ProcessResult result{status,readFile(stdoutPath),readFile(stderrPath)};std::filesystem::remove_all(folder);return result;
  }catch(...){std::filesystem::remove_all(folder);throw;}
}
ProcessResult capture(const std::vector<std::string> &args,unsigned timeoutSeconds){return captureWithEnvironment(args,timeoutSeconds,std::nullopt);}
ProcessResult captureNativeBuildTool(const std::vector<std::string> &args,unsigned timeoutSeconds){
  std::optional<std::vector<std::string>> environment;
  struct Temporary {std::filesystem::path path;~Temporary(){if(!path.empty()){std::error_code ignored;std::filesystem::remove_all(path,ignored);}}} temporary;
#ifdef _WIN32
  environment=windowsBuildToolEnvironment(temporary.path);
#endif
  return captureWithEnvironment(args,timeoutSeconds,environment);
}
namespace {
struct TaskNativeLinkage {
  const std::set<std::string> &local,&complete,&exports;
  const std::map<std::string,NativeTaskExport> &imports;
  bool fileReads=false,internalSteps=false;
  bool fileWrites=false;
  std::string profileRegistryAccessor{},profileComponent{},debugRegistryAccessor{},debugComponent{};
  bool fileStreams=false;
  bool foreign=false;
  int64_t privateExceptionABI=0;
};
TaskNativeStep emitTaskNative(const Program &p,const std::string &entry,bool application,bool optimized=false,const nexrt::TaskExecutionLimits &taskLimits={},bool profiling=false,bool taskDebug=false,const TaskNativeLinkage *linkage=nullptr,bool exceptionTasks=false,int64_t forcedExecutionABI=0,const ScopedKernels *kernels=nullptr){
  const bool managedTasks=nexrt::managedReferenceTaskABI(forcedExecutionABI);
  if(forcedExecutionABI&&(!isTypedSourceErrorLanguage(p.sourceLanguage)||(forcedExecutionABI!=nexrt::taskCodeTypedSourceExceptionABI&&!(managedTasks&&p.sourceLanguage==SourceLanguage::References030))))throw Error("E_TASK_PROVIDER","invalid typed task build cohort");
  const auto selectedExceptionABI=forcedExecutionABI?forcedExecutionABI:linkage?linkage->privateExceptionABI:0;
  exceptionTasks|=isPublicSourceExceptionLanguage(p.sourceLanguage);
  if(sourceExceptionTasksPrototype(p)&&!exceptionTasks)throw Error("E_EXCEPTION_BACKEND","native task exceptions require compiled-frame and physical scheduler integration");
  if(!p.taskPrototype)throw Error("E_TASK_STATE","native task steps require the private checked task frontend");
  const auto &function=p.function(entry);auto ir=lowerTaskFunction(p,function,exceptionTasks);
  if(!function.captures.empty()||function.realm=="client")throw Error("E_TASK_UNIMPLEMENTED","compiled task step entry cannot have captures or client realm",function.span);
  auto complete=linkage?linkage->complete:reachable(p,entry),pure=linkage?linkage->local:complete;std::vector<TaskFunctionIR> tasks;
  for(const auto &name:linkage?linkage->local:complete){
    const auto &f=p.function(name);
    validateNativeTaskFunction(p,f,managedTasks);
    if(f.foreign)continue;
    auto body=lowerTaskFunction(p,f,true,taskDebug);
    for(const auto &slot:body.slots)if(!supportsTaskFileStreams(p)&&(supportsTaskForeignCalls(p)?containsFile(p,slot.type):containsNonTaskResource(p,slot.type)))throw Error("E_TASK_UNIMPLEMENTED","compiled task step has no file authority bridge",slot.span);
    if(f.effects.contains("task"))pure.erase(name);
    tasks.push_back(std::move(body));
  }
  if(exceptionTasks&&linkage&&linkage->privateExceptionABI)pure.clear();
  TaskNativeStep result;result.descriptorABI=supportsSourceExceptionTasks(p)?(selectedExceptionABI?selectedExceptionABI:privateExceptionTaskABI(p,tasks)):supportsTaskFileStreams(p)?nexrt::taskCodeStreamABI:supportsTaskFileWrites(p)?nexrt::taskCodeWriteABI:nexrt::taskCodeABI;result.symbol=nativeSymbol(function.name)+"__task_step";result.descriptorSymbol=nativeSymbol(function.name)+"__task_code_address";result.parameters=ir.parameters;
  for(const auto &slot:ir.slots)result.slotKinds.push_back(slot.type.heap()?3:scalarTag(slot.type));
  result.mlir=Emitter(p,optimized,profiling,nullptr,false,nullptr,taskDebug,exceptionTasks).withKernels(kernels).run(entry,function.test,!application,&pure,&complete,bool(linkage),true,&tasks,taskLimits,linkage?&linkage->imports:nullptr,linkage?&linkage->exports:nullptr,linkage&&linkage->fileReads,linkage&&linkage->internalSteps,linkage?linkage->profileRegistryAccessor:std::string{},linkage?linkage->profileComponent:std::string{},linkage?linkage->debugRegistryAccessor:std::string{},linkage?linkage->debugComponent:std::string{},linkage&&linkage->fileWrites,linkage&&linkage->fileStreams,linkage&&linkage->foreign,selectedExceptionABI);return result;
}
}
void detail::validatePrivateTaskModuleFunction(const Program &p,const Function &f){validateNativeTaskFunction(p,f);}
void detail::validatePrivateTaskModuleEntry(const Program &p,const std::string &entry,bool application,bool http){
  if(http){if(!application)throw Error("E_HTTP_SIGNATURE","HTTP handler must be the private architecture root");validateNativeHttpHandler(p,entry,true);}
  (void)nativeEntry(p,entry,false,!application||http,false,true);
}
TaskNativeStep detail::emitPrivateTaskModule(const Program &p,const PrivateTaskModuleCodegen &module,bool optimized){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","private source modules require the explicit025 task parser");
  if(module.definitions.empty()||!module.definitions.contains(p.function(module.entry).name))throw Error("E_TASK_PROVIDER","private module entry must have one local machine definition");
  detail::validatePrivateTaskModuleEntry(p,module.entry,module.application,module.http);
  (void)analyzeTaskLifetimes(p,module.entry);
  auto exports=module.exports;if(module.http)exports.insert(module.entry);
  TaskNativeLinkage linkage{module.definitions,module.complete,exports,module.imports};
  linkage.fileReads=module.reads;linkage.fileWrites=module.writes;linkage.fileStreams=module.streams;linkage.foreign=module.foreign;
  linkage.internalSteps=true;linkage.privateExceptionABI=nexrt::taskCodeExceptionHostPrototypeABI;
  linkage.profileRegistryAccessor=module.profileAccessor;linkage.profileComponent=module.profileComponent;
  linkage.debugRegistryAccessor=module.debugAccessor;linkage.debugComponent=module.debugComponent;
  nexrt::TaskExecutionLimits limits;limits.timeoutMs=module.timeoutMs;
  return emitTaskNative(p,module.entry,module.application&&!module.http,optimized,limits,module.profiling,module.debugging,&linkage,true);
}
TaskNativeStep emitTypedErrorTasksDevelopmentNative(const Program &p,const std::string &entry,bool optimized){
  if(!isTypedSourceErrorLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","typed task development requires explicit027 selection");
  (void)nativeEntry(p,entry,false,false,false,true);(void)analyzeTaskLifetimes(p,entry);
  return emitTaskNative(p,entry,true,optimized,{},false,false,nullptr,true);
}
TaskNativeStep emitManagedReferenceTasksDevelopmentNative(const Program &p,const std::string &entry,bool optimized){
  if(p.sourceLanguage!=SourceLanguage::References030)throw Error("E_LANGUAGE_VERSION","managed native task development requires source0.30");
  for(const auto &f:p.functions){
    if(!f.checked&&!f.traitSignature)throw Error("E_CELL_STATE","managed native tasks require checked source",f.span);
    if(usesParallelMap(f))throw Error("E_CELL_CONCURRENCY","managed native tasks require owner-thread execution",f.span);
  }
  (void)nativeEntry(p,entry,false,false,false,true);(void)analyzeTaskLifetimes(p,entry);
  return emitTaskNative(p,entry,true,optimized,{},false,false,nullptr,true,nexrt::taskCodeManagedReferencesDevelopmentABI);
}
TaskNativeStep emitTaskNativeStep(const Program &p,const std::string &entry){return emitTaskNative(p,entry,false);}
TaskNativeStep emitSourceExceptionTasksPrototypeNative(const Program &p,const std::string &entry,bool optimized){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","native task exception experiment requires the separate private task parser");
  (void)nativeEntry(p,entry,false,false,false,true);
  (void)analyzeTaskLifetimes(p,entry);
  return emitTaskNative(p,entry,true,optimized,{},false,false,nullptr,true);
}
TaskNativeStep emitSourceExceptionTasksPrototypeNativeHttp(const Program &p,const std::string &entry,bool optimized){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","private HTTP exception emitter requires the separate private task parser");
  validateNativeHttpHandler(p,entry,true);(void)nativeEntry(p,entry,false,true,false,true);
  (void)analyzeTaskLifetimes(p,entry);
  return emitTaskNative(p,entry,false,optimized,{},false,false,nullptr,true);
}
TaskNativeStep emitSourceExceptionTasksPrototypeNativeProfile(const Program &p,const std::string &entry,bool optimized){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","native task exception profile experiment requires the separate private task parser");
  (void)nativeEntry(p,entry,false,false,false,true);(void)analyzeTaskLifetimes(p,entry);
  return emitTaskNative(p,entry,true,optimized,{},true,false,nullptr,true);
}
TaskNativeStep emitSourceExceptionTasksPrototypeNativeDebug(const Program &p,const std::string &entry,bool optimized,uint64_t timeoutMs){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","native task exception debug experiment requires the separate private task parser");
  (void)nativeEntry(p,entry,false,false,false,true);(void)analyzeTaskLifetimes(p,entry);
  nexrt::TaskExecutionLimits limits;limits.timeoutMs=timeoutMs;
  if(!nexrt::validTaskExecutionLimits(limits))throw Error("E_OPTION","invalid private task debug timeout ceiling");
  auto result=emitTaskNative(p,entry,true,optimized,limits,false,true,nullptr,true);
  llvm::json::Array functions,registry;size_t site=0;
  for(const auto &name:reachable(p,entry)){
    const auto &f=p.function(name);if(f.foreign)continue;
    auto metadata=taskDebugFunctionMetadata(p,f,p.location(f.span));metadata["site_id"]=++site;
    auto content=hash(json(canonical(f),false)),source=hash(p.definition(f));
    registry.push_back(llvm::json::Object{{"name",name},{"function_hash",content},{"function_source_hash",source},{"task_debug",llvm::json::Object(metadata)}});
    functions.push_back(llvm::json::Object{{"name",name},{"function_hash",content},{"function_source_hash",source},
      {"native_symbol",nativeSymbol(name)+"__task_step"},{"task_continuation_symbol",nativeSymbol(name)+"__task_step"},{"task_debug",std::move(metadata)}});
  }
  auto checkedSources=sourceExceptionTaskContext(p);auto sourceIdentity=hash(json(llvm::json::Object(checkedSources),false));
  result.debugContext=json(llvm::json::Object{{"schema","nex.private-task-debug/1"},{"archived",false},{"language","0.25-prototype"},
    {"runtime_view","nex.runtime-view/3"},{"expression_protocol","nex.private-task-debug-expression/1"},{"compiler_build",NEX_BUILD_ID},{"source_context",std::move(checkedSources)},
    {"source_hash",sourceIdentity},{"build_key",hash(result.mlir)},
    {"descriptor_abi",result.descriptorABI==nexrt::taskCodeExceptionHostPrototypeABI?"0x4e45585400002502":"0x4e45585400002501"},{"compiled_timeout_ms",int64_t(timeoutMs)},
    {"heap_types",llvm::json::Array{}},{"source_map",llvm::json::Array{}},{"functions",std::move(functions)},
    {"task_debug",llvm::json::Object{{"schema","nex.task-debug-view/1"},{"abi",nexrt::taskDebugCatalogABI},
      {"catalog_symbol","nex_task_debug_catalog_v1"},{"marker_symbol","nex_task_debug_stop_marker"},
      {"metadata_hash",hash(json(std::move(registry),false))},{"deadline_advances_while_stopped",true},
      {"maximum_codes",nexrt::maximumTaskDebugCodes},{"maximum_points",nexrt::maximumTaskDebugPoints},
      {"maximum_bindings",nexrt::maximumTaskDebugBindings},{"maximum_visible_bindings",nexrt::maximumTaskDebugVisibleBindings}}}});
  return result;
}
std::string emitMLIR(const Program &p,const std::string &entry,bool testEntry,bool libraryEntry){
  if(isTypedSourceErrorLanguage(p.sourceLanguage)){
    BuildOptions options;options.entry=entry;options.testEntry=testEntry;options.libraryEntry=libraryEntry;
    // An IR-only library projection never embeds a second runtime.
    if(p.sourceLanguage==SourceLanguage::References030&&libraryEntry)options.codeOnlyLibrary=true;
    validateNativeBuildEntry(p,options);
    if(usesNativeTasks(p,entry))return emitTaskNative(p,entry,!libraryEntry,false,{},false,false,nullptr,false,usesOwnerThreadTasks(p,{entry})?nexrt::taskCodeManagedReferencesABI:nexrt::taskCodeTypedSourceExceptionABI).mlir;
    return Emitter(p).run(entry,testEntry,libraryEntry);
  }
  if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require native lowering before publication");
  rejectUnloweredTasks(p,"MLIR emission");
  BuildOptions options;options.entry=entry;options.testEntry=testEntry;options.libraryEntry=libraryEntry;validateNativeBuildEntry(p,options);
  if(usesNativeTasks(p,entry)){
    return emitTaskNative(p,entry,true).mlir;
  }
  return Emitter(p).run(entry,testEntry,libraryEntry);
}
std::string emitSourceExceptionsPrototypeMLIR(const Program &p,const std::string &entry,bool optimized){
  if(sourceExceptionTasksPrototype(p))throw Error("E_EXCEPTION_BACKEND","source task exceptions require continuation lowering before native execution");
  if(p.sourceLanguage!=SourceLanguage::SourceExceptions025Prototype)throw Error("E_LANGUAGE_VERSION","experimental exception emitter requires the private identity");
  for(const auto &f:p.functions)if(f.foreign||usesParallelMap(f)||std::any_of(f.effects.begin(),f.effects.end(),[](const auto &effect){return effect!="io"&&effect!="throw";}))throw Error("E_EXCEPTION_STAGE","native exception experiment supports sequential pure/io/throw functions",f.span);
  return Emitter(p,optimized,false,nullptr,false,nullptr,false,true).run(entry,false,false);
}
std::string emitManagedReferencesPrototypeMLIR(const Program &p,const std::string &entry,bool optimized,nexrt::CellHeapLimits limits){
  if(p.sourceLanguage!=SourceLanguage::ManagedReferencesPrototype)throw Error("E_LANGUAGE_VERSION","private reference emission requires its dedicated frontend");
  for(const auto &f:p.functions)if(!f.checked&&!f.traitSignature)throw Error("E_CELL_STATE","private reference emission requires a fully checked program",f.span);
  const auto &main=p.function(entry);
  if(main.result!=Type::Unit&&main.result!=Type::I64)throw Error("E_CELL_ENTRY","private native application entry must return unit or an i64 process status",main.span);
  for(auto value:{limits.maximumCells,limits.maximumNodes,limits.maximumEdges})if(!value||value>uint64_t(std::numeric_limits<int64_t>::max()))throw Error("E_CELL_LIMIT","native managed heap limits must be positive i64 values");
  return Emitter(p,optimized,false,nullptr,false,nullptr,false,true,&limits).run(entry,false,false);
}
std::string emitManagedReferencesPrototypeRequestMLIR(const Program &p,const std::string &entry,bool optimized){
  if(p.sourceLanguage!=SourceLanguage::ManagedReferencesPrototype)throw Error("E_LANGUAGE_VERSION","private request emission requires its dedicated frontend");
  for(const auto &function:p.functions)if(!function.checked&&!function.traitSignature)throw Error("E_CELL_STATE","private request emission requires a fully checked program",function.span);
  const auto &function=p.function(entry);
  if(!function.params.empty()||!function.captures.empty()||(function.result!=Type::Unit&&function.result!=Type::I64))
    throw Error("E_CELL_ENTRY","private request entry takes no arguments and returns unit or an i64 status",function.span);
  return Emitter(p,optimized,false,nullptr,false,nullptr,false,true).request(entry);
}
std::string emitWasmMLIR(const Program &p,const std::string &entry,bool optimized){
  if(p.sourceLanguage==SourceLanguage::References030&&usesManagedReferences(p,{entry}))throw Error("E_CELL_TARGET","managed references have no Wasm value/context lowering",p.function(entry).span);
  if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions have no Wasm lowering");
  if(isPublicSourceExceptionLanguage(p.sourceLanguage))for(const auto &name:reachable(p,entry)){
    const auto &f=p.function(name);bool exceptions=f.effects.contains("throw");
    std::function<void(const std::vector<S>&)> inspect=[&](const auto &body){for(auto s:body){exceptions|=s->kind==Stmt::Try||s->kind==Stmt::Throw||s->kind==Stmt::TypedThrow;childBlocks(s,inspect);}};inspect(f.body);
    if(exceptions)throw Error("E_EXCEPTION_BACKEND","Wasm source exception lowering is pending",f.span);
  }
  rejectUnloweredTasks(p,"Wasm emission");
  if(usesNativeTasks(p,entry))throw Error("E_TASK_TARGET","task continuations require the standalone macOS/Linux native target",p.function(entry).span);
  return Emitter(p,optimized,false,nullptr,true).run(entry,false,true);
}
std::string lowerMLIRToLLVM(const std::string &source,const std::string &path,const std::string &triple,const std::string &layout){return lower(source,path,triple,layout);}
NativeTaskFileRequirements nativeTaskFileRequirements(const Program &p,const std::set<std::string> &selected){
  const auto result=nativeTaskFiles(p,selected);return {result.reads,result.writes,result.streams};
}
bool nativeTaskFileWrites(const Program &p,const std::set<std::string> &selected){
  if(!supportsTaskFileWrites(p))return false;
  return nativeTaskFiles(p,selected).writes;
}
NativeTaskExport nativeTaskExportInterface(const Program &p,const std::string &name,const std::string &contract){
  const auto &f=p.function(name);
  if(!isPublicTaskLanguage(p)||!f.exported||f.closure||!f.captures.empty()||(!supportsSourceExceptionTasks(p)&&!f.effects.contains("task"))||!f.typeParameters.empty()||
     std::any_of(f.typeArguments.begin(),f.typeArguments.end(),containsParameter)||!digestText(contract))
    throw Error("E_TASK_PROVIDER","static task exports require an explicit public concrete task function without captures",f.span);
  if(unsupportedStaticTaskValue(p,f.result)||std::any_of(f.params.begin(),f.params.end(),[&](const auto &v){return unsupportedStaticTaskValue(p,v.type);}))
    throw Error("E_TASK_PROVIDER",supportsTaskFileStreams(p)?"static task export values cannot contain external resources, task/scope/channel authority or callable types":"static task export values cannot contain File, task/scope/channel authority or callable types",f.span);
  validateNativeTaskFunction(p,f,p.sourceLanguage==SourceLanguage::References030);
  if(f.effects.contains("ffi"))throw Error("E_TASK_PROVIDER","task provider FFI authorization and suspension contracts remain unsupported",f.span);
  llvm::json::Array parameters,kinds,effects;
  for(const auto &v:f.params){parameters.push_back(typeName(v.type));kinds.push_back(v.type==Type::Unit?4:v.type.heap()?3:scalarTag(v.type));}
  for(const auto &effect:f.effects)effects.push_back(effect);
  auto signature=hash(json(llvm::json::Object{{"language",programLanguage(p)},{"parameters",std::move(parameters)},{"parameter_kinds",std::move(kinds)},
    {"result",typeName(f.result)},{"result_kind",f.result==Type::Unit?4:f.result.heap()?3:scalarTag(f.result)},{"realm",f.realm},{"effects",std::move(effects)},{"captures",0}},false));
  int64_t requirements=f.effects.contains("task")?nexrt::taskCodeDeclaredTask:0;
  if(supportsSourceExceptionTasks(p)&&f.effects.contains("throw"))requirements|=nexrt::taskCodeDeclaredThrow;
  if(p.sourceLanguage==SourceLanguage::References030&&f.effects.contains("state"))requirements|=nexrt::taskCodeDeclaredState;
  if(f.realm=="server")requirements|=nexrt::taskCodeServer;
  if(f.effects.contains("fs"))requirements|=nexrt::taskCodeDeclaredFs;
  if(supportsTaskFileReads(p)&&(requirements&7)==7)requirements|=nexrt::taskCodeFileRead;
  if(supportsTaskFileWrites(p)&&(requirements&7)==7)requirements|=nexrt::taskCodeFileWrite;
  if(supportsTaskFileStreams(p)&&(requirements&7)==7)requirements|=nexrt::taskCodeFileStream;
  return {contract,signature,nativeSymbol(f.name)+"__task_code_address",requirements};
}
NativeTaskLinkageMode effectiveNativeTaskLinkage(const BuildOptions &options){
  const auto mode=options.taskLinkageMode;
  if(mode!=NativeTaskLinkageMode::None&&mode!=NativeTaskLinkageMode::Static&&mode!=NativeTaskLinkageMode::SharedFixed)
    throw Error("E_TASK_PROVIDER","unknown native task linkage mode");
  if(options.staticTaskABI&&mode==NativeTaskLinkageMode::SharedFixed)
    throw Error("E_TASK_PROVIDER","static and fixed shared task linkage selections conflict");
  return options.staticTaskABI?NativeTaskLinkageMode::Static:mode;
}
namespace {
std::string taskArtifactName(NativeTaskArtifactKind kind){switch(kind){case NativeTaskArtifactKind::CodeArchive:return "code-archive";case NativeTaskArtifactKind::PicStage:return "pic-stage";case NativeTaskArtifactKind::SharedImage:return "shared-image";case NativeTaskArtifactKind::Application:return "application";}throw Error("E_TASK_PROVIDER","invalid task artifact kind");}
bool taskComponentName(const std::string &name){static const std::regex pattern("[A-Za-z_][A-Za-z_0-9]{0,63}");return std::regex_match(name,pattern);}
llvm::json::Object profileRegistryJSON(const NativeTaskProfileRegistry &r){llvm::json::Array sites;for(const auto &s:r.sites)sites.push_back(llvm::json::Object{{"name",s.name},{"function_hash",s.functionHash},{"function_source_hash",s.functionSourceHash},{"source_unit_hash",s.sourceUnitHash},{"debug_path",s.debugPath},{"contract",s.contract},{"line",s.line}});return llvm::json::Object{{"component",r.component},{"accessor",r.accessor},{"owner_image",r.ownerImage.empty()?llvm::json::Value(nullptr):llvm::json::Value(r.ownerImage)},{"sites",std::move(sites)}};}
llvm::json::Object profileInfoJSON(const NativeTaskProfileInfo &p){llvm::json::Array rows;for(const auto &r:p.registries)rows.push_back(llvm::json::Object{{"component",r.component},{"accessor",r.accessor},{"site_count",r.siteCount},{"text_bytes",r.textBytes},{"catalog_hash",r.catalogHash}});return llvm::json::Object{{"schema","nex.native-task-profile/1"},{"registry_abi",1},{"catalog_file",p.catalogFile},{"catalog_hash",p.catalogHash},{"registries",std::move(rows)}};}
NativeTaskProfileInfo parseProfileInfo(const llvm::json::Value &v){auto fail=[](){throw Error("E_TASK_PROVIDER","invalid task profile provider extension");};auto o=v.getAsObject();if(!o||o->size()!=5||o->getString("schema")!="nex.native-task-profile/1"||o->getInteger("registry_abi")!=1||o->getString("catalog_file")!="task-profile-catalog.json")fail();auto hash=o->getString("catalog_hash");auto rows=o->getArray("registries");if(!hash||!digestText(*hash)||!rows||rows->empty()||rows->size()>128)fail();NativeTaskProfileInfo result;result.catalogFile="task-profile-catalog.json";result.catalogHash=hash->str();uint64_t total=0,text=0;std::string previous;
 for(const auto &v:*rows){auto r=v.getAsObject();if(!r||r->size()!=5)fail();auto c=r->getString("component"),a=r->getString("accessor"),h=r->getString("catalog_hash");auto n=r->getInteger("site_count"),b=r->getInteger("text_bytes");if(!c||!taskComponentName(c->str())||c->str()<=previous||!a||*a!=nativeTaskProfileRegistryAccessor(c->str())||!h||!digestText(*h)||!n||*n<=0||uint64_t(*n)>16384-total||!b||*b<=0||uint64_t(*b)>16777216-text)fail();previous=c->str();total+=*n;text+=*b;result.registries.push_back({c->str(),a->str(),h->str(),uint64_t(*n),uint64_t(*b)});}return result;
}
}
std::string nativeTaskProfileRegistryAccessor(const std::string &component){if(!taskComponentName(component))throw Error("E_TASK_PROVIDER","invalid task profile component identity");return "nex_task_profile_registry_"+component+"_v1";}
llvm::json::Object nativeTaskProfileCatalogJSON(const NativeTaskProfileCatalog &c){llvm::json::Array registries;for(const auto &r:c.registries)registries.push_back(profileRegistryJSON(r));return llvm::json::Object{{"schema","nex.task-profile-catalog/1"},{"registry_abi",1},{"mode",c.mode==NativeTaskLinkageMode::Static?"static":c.mode==NativeTaskLinkageMode::SharedFixed?"shared-fixed":"none"},{"artifact_kind",taskArtifactName(c.artifact)},{"owner_image",c.ownerImage.empty()?llvm::json::Value(nullptr):llvm::json::Value(c.ownerImage)},{"registries",std::move(registries)}};}
NativeTaskProfileCatalog parseNativeTaskProfileCatalog(const llvm::json::Value &v){auto fail=[](){throw Error("E_TASK_PROVIDER","invalid task profile source catalog");};auto o=v.getAsObject();if(!o||o->size()!=6||o->getString("schema")!="nex.task-profile-catalog/1"||o->getInteger("registry_abi")!=1)fail();NativeTaskProfileCatalog c;auto mode=o->getString("mode"),kind=o->getString("artifact_kind");if(mode=="static")c.mode=NativeTaskLinkageMode::Static;else if(mode=="shared-fixed")c.mode=NativeTaskLinkageMode::SharedFixed;else fail();if(kind=="code-archive")c.artifact=NativeTaskArtifactKind::CodeArchive;else if(kind=="pic-stage")c.artifact=NativeTaskArtifactKind::PicStage;else if(kind=="shared-image")c.artifact=NativeTaskArtifactKind::SharedImage;else if(kind=="application")c.artifact=NativeTaskArtifactKind::Application;else fail();auto owner=o->get("owner_image");if(!owner)fail();if(auto text=owner->getAsString()){if(!taskComponentName(text->str()))fail();c.ownerImage=text->str();}else if(!owner->getAsNull())fail();
 if((c.mode==NativeTaskLinkageMode::Static&&(c.artifact==NativeTaskArtifactKind::PicStage||c.artifact==NativeTaskArtifactKind::SharedImage))||(c.mode==NativeTaskLinkageMode::SharedFixed&&c.artifact==NativeTaskArtifactKind::CodeArchive))fail();const bool stage=c.artifact==NativeTaskArtifactKind::CodeArchive||c.artifact==NativeTaskArtifactKind::PicStage;if(stage!=c.ownerImage.empty())fail();
 auto rows=o->getArray("registries");if(!rows||rows->empty()||rows->size()>128)fail();std::string previous;std::set<std::string> names;size_t total=0,bytes=0;
 for(const auto &v:*rows){auto r=v.getAsObject();if(!r||r->size()!=4)fail();auto component=r->getString("component"),accessor=r->getString("accessor");auto rowOwner=r->get("owner_image");auto sites=r->getArray("sites");if(!component||!taskComponentName(component->str())||component->str()<=previous||!accessor||*accessor!=nativeTaskProfileRegistryAccessor(component->str())||!sites||sites->empty()||sites->size()>16384-total||!rowOwner)fail();NativeTaskProfileRegistry registry;registry.component=component->str();registry.accessor=accessor->str();previous=registry.component;total+=sites->size();if(auto text=rowOwner->getAsString()){if(!taskComponentName(text->str()))fail();registry.ownerImage=text->str();}else if(!rowOwner->getAsNull())fail();if(stage?!registry.ownerImage.empty():registry.ownerImage.empty()||(c.artifact==NativeTaskArtifactKind::SharedImage&&registry.ownerImage!=c.ownerImage))fail();std::string prior;
  for(const auto &v:*sites){auto s=v.getAsObject();if(!s||s->size()!=7)fail();auto name=s->getString("name"),fh=s->getString("function_hash"),fs=s->getString("function_source_hash"),us=s->getString("source_unit_hash"),file=s->getString("debug_path"),contract=s->getString("contract");auto line=s->getInteger("line");if(!name||name->empty()||name->size()>4096||name->contains('\0')||name->str()<=prior||!names.insert(name->str()).second||!fh||!digestText(*fh)||!fs||!digestText(*fs)||!us||!digestText(*us)||!contract||!digestText(*contract)||!file||file->empty()||file->size()>32768||file->contains('\0')||!line||*line<1)fail();auto size=name->size()+file->size()+fh->size()+3;if(size>16777216-bytes)fail();bytes+=size;prior=name->str();registry.sites.push_back({name->str(),fh->str(),fs->str(),us->str(),file->str(),contract->str(),*line});}c.registries.push_back(std::move(registry));}
 return c;
}
NativeTaskProfileInfo nativeTaskProfileInfo(const NativeTaskProfileCatalog &c,const std::string &file){auto validated=parseNativeTaskProfileCatalog(llvm::json::Value(nativeTaskProfileCatalogJSON(c)));NativeTaskProfileInfo p;p.catalogFile=file;p.catalogHash=hash(json(nativeTaskProfileCatalogJSON(validated),false));for(const auto &r:validated.registries){size_t bytes=0;for(const auto &s:r.sites)bytes+=s.name.size()+s.debugPath.size()+s.functionHash.size()+3;p.registries.push_back({r.component,r.accessor,hash(json(profileRegistryJSON(r),false)),r.sites.size(),bytes});}return parseProfileInfo(llvm::json::Value(profileInfoJSON(p)));}
namespace {
[[noreturn]] void invalidDebugCatalog(){throw Error("E_TASK_PROVIDER","invalid task debugger catalog/source interface");}
llvm::json::Value debugOwnerJSON(const std::string &owner){return owner.empty()?llvm::json::Value(nullptr):llvm::json::Value(owner);}
void debugOwner(const llvm::json::Object &o,std::string &owner){auto v=o.get("owner_image");if(!v)invalidDebugCatalog();if(auto s=v->getAsString()){if(!taskComponentName(s->str()))invalidDebugCatalog();owner=s->str();}else if(!v->getAsNull())invalidDebugCatalog();}
template<class T> void debugHeader(const llvm::json::Object &o,T &result){auto mode=o.getString("mode"),kind=o.getString("artifact_kind");if(mode=="static")result.mode=NativeTaskLinkageMode::Static;else if(mode=="shared-fixed")result.mode=NativeTaskLinkageMode::SharedFixed;else invalidDebugCatalog();if(kind=="code-archive")result.artifact=NativeTaskArtifactKind::CodeArchive;else if(kind=="pic-stage")result.artifact=NativeTaskArtifactKind::PicStage;else if(kind=="shared-image")result.artifact=NativeTaskArtifactKind::SharedImage;else if(kind=="application")result.artifact=NativeTaskArtifactKind::Application;else invalidDebugCatalog();debugOwner(o,result.ownerImage);if((result.mode==NativeTaskLinkageMode::Static&&(result.artifact==NativeTaskArtifactKind::PicStage||result.artifact==NativeTaskArtifactKind::SharedImage))||(result.mode==NativeTaskLinkageMode::SharedFixed&&result.artifact==NativeTaskArtifactKind::CodeArchive))invalidDebugCatalog();if((result.artifact==NativeTaskArtifactKind::CodeArchive||result.artifact==NativeTaskArtifactKind::PicStage)!=result.ownerImage.empty())invalidDebugCatalog();}
template<class T> void debugRowOwner(const T &c,const std::string &owner){const bool stage=c.artifact==NativeTaskArtifactKind::CodeArchive||c.artifact==NativeTaskArtifactKind::PicStage;if(stage?!owner.empty():owner.empty()||(c.artifact==NativeTaskArtifactKind::SharedImage&&owner!=c.ownerImage)||(c.mode==NativeTaskLinkageMode::Static&&owner!=c.ownerImage))invalidDebugCatalog();}
std::string debugString(const llvm::json::Object &o,const char *key,size_t maximum=4096){auto v=o.getString(key);if(!v||v->empty()||v->size()>maximum||v->contains('\0'))invalidDebugCatalog();return v->str();}
std::string debugDigest(const llvm::json::Object &o,const char *key){auto v=o.getString(key);if(!v||!digestText(*v))invalidDebugCatalog();return v->str();}
struct DebugMetadataBudget {size_t codes=0,bindings=0,points=0,visible=0,text=0;};
void debugText(DebugMetadataBudget &b,const std::string &s){if(s.size()+1>nexrt::maximumTaskDebugTextBytes-b.text)invalidDebugCatalog();b.text+=s.size()+1;}
void debugMetadata(const llvm::json::Object &o,DebugMetadataBudget &budget,const std::string &file){if(o.size()!=4||o.getString("file")!=file)invalidDebugCatalog();auto slots=o.getInteger("slot_count");auto bindings=o.getArray("bindings"),points=o.getArray("points");if(!slots||*slots<0||uint64_t(*slots)>65536||!bindings||bindings->size()>nexrt::maximumTaskDebugBindings-budget.bindings||!points||points->empty()||points->size()>nexrt::maximumTaskDebugPoints-budget.points)invalidDebugCatalog();budget.bindings+=bindings->size();budget.points+=points->size();uint64_t expected=1;
 for(const auto &v:*bindings){auto b=v.getAsObject();if(!b||b->size()!=7||b->getInteger("id")!=int64_t(expected++))invalidDebugCatalog();auto slot=b->getInteger("slot"),scope=b->getInteger("scope"),depth=b->getInteger("depth");auto opaque=b->getBoolean("opaque");auto name=debugString(*b,"name"),type=debugString(*b,"type");if(!slot||*slot< -1||(*slot==-1?type!="unit":*slot>=*slots)||!scope||*scope<0||!depth||*depth<0||!opaque)invalidDebugCatalog();debugText(budget,name);debugText(budget,type);}
 static const char *phases[]={"entry","statement","loop_test","call_entry","resume","return"};expected=1;
 for(const auto &v:*points){auto p=v.getAsObject();if(!p||p->size()!=10||p->getInteger("id")!=int64_t(expected++))invalidDebugCatalog();auto pc=p->getInteger("pc"),line=p->getInteger("line"),column=p->getInteger("column"),begin=p->getInteger("begin"),end=p->getInteger("end"),kind=p->getInteger("kind");auto visible=p->getArray("visible");if(!pc||*pc<0||uint64_t(*pc)>=nexrt::maximumTaskDebugPoints||!line||*line<1||!column||*column<1||!begin||*begin<0||!end||*end<*begin||!kind||*kind<0||*kind>5||p->getString("phase")!=phases[*kind]||!visible||visible->size()>nexrt::maximumTaskDebugVisibleBindings-budget.visible)invalidDebugCatalog();auto site=debugDigest(*p,"site");debugText(budget,site);budget.visible+=visible->size();std::set<int64_t> ids;for(const auto &id:*visible){auto n=id.getAsInteger();if(!n||*n<1||uint64_t(*n)>bindings->size()||!ids.insert(*n).second)invalidDebugCatalog();}}
}
llvm::json::Object debugRegistryJSON(const NativeTaskDebugRegistry &r){llvm::json::Array codes;for(const auto &c:r.codes)codes.push_back(llvm::json::Object{{"name",c.name},{"function_hash",c.functionHash},{"function_source_hash",c.functionSourceHash},{"source_unit_hash",c.sourceUnitHash},{"debug_path",c.debugPath},{"contract",c.contract},{"task_debug",llvm::json::Object(c.metadata)}});return llvm::json::Object{{"component",r.component},{"accessor",r.accessor},{"owner_image",debugOwnerJSON(r.ownerImage)},{"codes",std::move(codes)}};}
NativeTaskDebugInfo parseDebugInfo(const llvm::json::Value &v){auto o=v.getAsObject();if(!o||o->size()!=7||o->getString("schema")!="nex.native-task-debug/1"||o->getInteger("registry_abi")!=1||o->getString("catalog_file")!="task-debug-catalog.json"||o->getString("source_union_file")!="task-debug-sources.json")invalidDebugCatalog();NativeTaskDebugInfo r;r.catalogFile="task-debug-catalog.json";r.sourceUnionFile="task-debug-sources.json";r.catalogHash=debugDigest(*o,"catalog_hash");r.sourceUnionHash=debugDigest(*o,"source_union_hash");auto rows=o->getArray("registries");if(!rows||rows->empty()||rows->size()>nexrt::maximumTaskDebugRegistries)invalidDebugCatalog();std::string previous;uint64_t total=0;for(const auto &v:*rows){auto row=v.getAsObject();if(!row||row->size()!=4)invalidDebugCatalog();auto component=debugString(*row,"component",64),accessor=debugString(*row,"accessor"),digest=debugDigest(*row,"catalog_hash");auto count=row->getInteger("code_count");if(!taskComponentName(component)||component<=previous||accessor!=nativeTaskDebugRegistryAccessor(component)||!count||*count<0||uint64_t(*count)>nexrt::maximumTaskDebugCodes-total)invalidDebugCatalog();total+=*count;previous=component;r.registries.push_back({component,accessor,digest,uint64_t(*count)});}return r;}
}
std::string nativeTaskDebugRegistryAccessor(const std::string &component){if(!taskComponentName(component))invalidDebugCatalog();return "nex_task_debug_registry_"+component+"_v1";}
llvm::json::Object nativeTaskDebugCatalogJSON(const NativeTaskDebugCatalog &c){llvm::json::Array rows;for(const auto &r:c.registries)rows.push_back(debugRegistryJSON(r));return llvm::json::Object{{"schema","nex.task-debug-catalog/1"},{"registry_abi",1},{"catalog_abi",2},{"mode",c.mode==NativeTaskLinkageMode::Static?"static":c.mode==NativeTaskLinkageMode::SharedFixed?"shared-fixed":"none"},{"artifact_kind",taskArtifactName(c.artifact)},{"owner_image",debugOwnerJSON(c.ownerImage)},{"registries",std::move(rows)}};}
NativeTaskDebugCatalog parseNativeTaskDebugCatalog(const llvm::json::Value &v){auto o=v.getAsObject();if(!o||o->size()!=7||o->getString("schema")!="nex.task-debug-catalog/1"||o->getInteger("registry_abi")!=1||o->getInteger("catalog_abi")!=2)invalidDebugCatalog();NativeTaskDebugCatalog c;debugHeader(*o,c);auto rows=o->getArray("registries");if(!rows||rows->empty()||rows->size()>nexrt::maximumTaskDebugRegistries)invalidDebugCatalog();std::string previous;std::set<std::string> names;DebugMetadataBudget budget;
 for(const auto &v:*rows){auto row=v.getAsObject();if(!row||row->size()!=4)invalidDebugCatalog();NativeTaskDebugRegistry r;r.component=debugString(*row,"component",64);r.accessor=debugString(*row,"accessor");debugOwner(*row,r.ownerImage);if(!taskComponentName(r.component)||r.component<=previous||r.accessor!=nativeTaskDebugRegistryAccessor(r.component))invalidDebugCatalog();previous=r.component;debugRowOwner(c,r.ownerImage);auto codes=row->getArray("codes");if(!codes||codes->size()>nexrt::maximumTaskDebugCodes-budget.codes)invalidDebugCatalog();budget.codes+=codes->size();std::string prior;
  for(const auto &v:*codes){auto code=v.getAsObject();if(!code||code->size()!=7)invalidDebugCatalog();NativeTaskDebugCode d;d.name=debugString(*code,"name");d.functionHash=debugDigest(*code,"function_hash");d.functionSourceHash=debugDigest(*code,"function_source_hash");d.sourceUnitHash=debugDigest(*code,"source_unit_hash");d.debugPath=debugString(*code,"debug_path",32768);d.contract=debugDigest(*code,"contract");auto metadata=code->getObject("task_debug");if(d.name<=prior||!names.insert(d.name).second||!metadata)invalidDebugCatalog();prior=d.name;debugText(budget,d.name);debugText(budget,d.debugPath);debugText(budget,d.functionHash);debugMetadata(*metadata,budget,d.debugPath);d.metadata=llvm::json::Object(*metadata);r.codes.push_back(std::move(d));}c.registries.push_back(std::move(r));}
 if(json(nativeTaskDebugCatalogJSON(c),false).size()>nexrt::maximumTaskDebugMetadataBytes)invalidDebugCatalog();return c;
}
llvm::json::Object nativeTaskDebugSourceUnionJSON(const NativeTaskDebugSourceUnion &s){llvm::json::Array rows;for(const auto &c:s.components){llvm::json::Array exports,definitions;for(const auto &name:c.exports)exports.push_back(name);for(const auto &d:c.definitions)definitions.push_back(llvm::json::Object{{"name",d.name},{"function_hash",d.functionHash},{"function_source_hash",d.functionSourceHash},{"source_unit_hash",d.sourceUnitHash},{"debug_path",d.debugPath},{"contract",d.contract},{"line",d.line},{"retained",d.retained}});rows.push_back(llvm::json::Object{{"component",c.component},{"owner_image",debugOwnerJSON(c.ownerImage)},{"entry",c.entry},{"exports",std::move(exports)},{"language",c.language},{"revision",c.revision},{"source_hash",c.sourceHash},{"bundle_file",c.bundleFile},{"bundle_hash",c.bundleHash},{"definitions",std::move(definitions)}});}return llvm::json::Object{{"schema","nex.task-debug-source-union/1"},{"mode",s.mode==NativeTaskLinkageMode::Static?"static":s.mode==NativeTaskLinkageMode::SharedFixed?"shared-fixed":"none"},{"artifact_kind",taskArtifactName(s.artifact)},{"owner_image",debugOwnerJSON(s.ownerImage)},{"components",std::move(rows)}};}
NativeTaskDebugSourceUnion parseNativeTaskDebugSourceUnion(const llvm::json::Value &v){auto o=v.getAsObject();if(!o||o->size()!=5||o->getString("schema")!="nex.task-debug-source-union/1")invalidDebugCatalog();NativeTaskDebugSourceUnion result;debugHeader(*o,result);auto rows=o->getArray("components");if(!rows||rows->empty()||rows->size()>nexrt::maximumTaskDebugRegistries)invalidDebugCatalog();std::string previous;size_t definitions=0;std::set<std::string> names;
 for(const auto &v:*rows){auto row=v.getAsObject();if(!row||row->size()!=10)invalidDebugCatalog();NativeTaskDebugSourceComponent c;c.component=debugString(*row,"component",64);debugOwner(*row,c.ownerImage);if(!taskComponentName(c.component)||c.component<=previous)invalidDebugCatalog();previous=c.component;debugRowOwner(result,c.ownerImage);c.entry=debugString(*row,"entry");c.language=debugString(*row,"language");if(c.language!="0.19"&&c.language!="0.20"&&c.language!="0.21"&&c.language!="0.22"&&c.language!="0.23"&&c.language!="0.24"&&(c.language!="0.25"&&c.language!="0.26"&&!isTypedSourceErrorVersion(c.language)))invalidDebugCatalog();c.revision=debugDigest(*row,"revision");c.sourceHash=debugDigest(*row,"source_hash");c.bundleHash=debugDigest(*row,"bundle_hash");c.bundleFile=debugString(*row,"bundle_file");if(c.bundleFile!="debugger/components/"+c.component+"/source-bundle.json")invalidDebugCatalog();auto exports=row->getArray("exports"),defs=row->getArray("definitions");if(!exports||exports->size()>65536||!defs||defs->empty()||defs->size()>65536-definitions)invalidDebugCatalog();definitions+=defs->size();std::string prior;for(const auto &v:*exports){auto name=v.getAsString();if(!name||name->empty()||name->size()>4096||name->contains('\0')||name->str()<=prior)invalidDebugCatalog();prior=name->str();c.exports.push_back(prior);}prior.clear();for(const auto &v:*defs){auto d=v.getAsObject();if(!d||d->size()!=8)invalidDebugCatalog();NativeTaskDebugDefinition definition;definition.name=debugString(*d,"name");definition.functionHash=debugDigest(*d,"function_hash");definition.functionSourceHash=debugDigest(*d,"function_source_hash");definition.sourceUnitHash=debugDigest(*d,"source_unit_hash");definition.debugPath=debugString(*d,"debug_path",32768);definition.contract=debugDigest(*d,"contract");auto line=d->getInteger("line");auto retained=d->getBoolean("retained");if(definition.name<=prior||!names.insert(definition.name).second||!line||*line<1||!retained)invalidDebugCatalog();prior=definition.name;definition.line=*line;definition.retained=*retained;c.definitions.push_back(std::move(definition));}result.components.push_back(std::move(c));}
 if(json(nativeTaskDebugSourceUnionJSON(result),false).size()>nexrt::maximumTaskDebugMetadataBytes)invalidDebugCatalog();return result;
}
llvm::json::Object nativeTaskDebugInfoJSON(const NativeTaskDebugInfo &p){llvm::json::Array rows;for(const auto &r:p.registries)rows.push_back(llvm::json::Object{{"component",r.component},{"accessor",r.accessor},{"code_count",r.codeCount},{"catalog_hash",r.catalogHash}});return llvm::json::Object{{"schema","nex.native-task-debug/1"},{"registry_abi",1},{"catalog_file",p.catalogFile},{"catalog_hash",p.catalogHash},{"source_union_file",p.sourceUnionFile},{"source_union_hash",p.sourceUnionHash},{"registries",std::move(rows)}};}
NativeTaskDebugInfo nativeTaskDebugInfo(const NativeTaskDebugCatalog &catalog,const NativeTaskDebugSourceUnion &sources,const std::string &catalogFile,const std::string &sourceFile){auto c=parseNativeTaskDebugCatalog(llvm::json::Value(nativeTaskDebugCatalogJSON(catalog)));auto s=parseNativeTaskDebugSourceUnion(llvm::json::Value(nativeTaskDebugSourceUnionJSON(sources)));if(c.mode!=s.mode||c.artifact!=s.artifact||c.ownerImage!=s.ownerImage||c.registries.size()!=s.components.size())invalidDebugCatalog();NativeTaskDebugInfo info;info.catalogFile=catalogFile;info.sourceUnionFile=sourceFile;info.catalogHash=hash(json(nativeTaskDebugCatalogJSON(c),false));info.sourceUnionHash=hash(json(nativeTaskDebugSourceUnionJSON(s),false));for(size_t i=0;i<c.registries.size();++i){const auto &r=c.registries[i];const auto &source=s.components[i];if(r.component!=source.component||r.ownerImage!=source.ownerImage)invalidDebugCatalog();std::map<std::string,const NativeTaskDebugDefinition*> retained;for(const auto &d:source.definitions)if(d.retained)retained[d.name]=&d;if(retained.size()!=r.codes.size())invalidDebugCatalog();for(const auto &code:r.codes){auto found=retained.find(code.name);if(found==retained.end())invalidDebugCatalog();const auto &d=*found->second;if(code.functionHash!=d.functionHash||code.functionSourceHash!=d.functionSourceHash||code.sourceUnitHash!=d.sourceUnitHash||code.debugPath!=d.debugPath||code.contract!=d.contract)invalidDebugCatalog();}info.registries.push_back({r.component,r.accessor,hash(json(debugRegistryJSON(r),false)),r.codes.size()});}return parseDebugInfo(llvm::json::Value(nativeTaskDebugInfoJSON(info)));}
llvm::json::Value nativeTaskApplicationStageJSON(const NativeTaskApplicationStage &stage){
  if(!stage.enabled)return nullptr;
  const bool managed=stage.executionABI==nexrt::taskCodeManagedReferencesABI,typed=managed||stage.executionABI==nexrt::taskCodeTypedSourceExceptionABI,exceptions=typed||stage.executionABI==nexrt::taskCodeSourceExceptionABI,streams=exceptions||stage.executionABI==nexrt::taskCodeStreamABI,writes=streams||stage.executionABI==nexrt::taskCodeWriteABI;
  if(!writes&&stage.executionABI!=nexrt::taskCodeABI)throw Error("E_TASK_PROVIDER","unknown task application stage ABI");
  if((stage.fileWrites&&!writes)||(stage.fileStreams&&!streams))throw Error("E_TASK_PROVIDER","retained application stage cannot acquire file requirements");
  llvm::json::Object result{{"entry",stage.entry},{"descriptor_accessor",stage.descriptorAccessor},{"configured",taskLimitsJSON(stage.configured,true)},{"task_file_reads",stage.fileReads}};
  if(writes){result["schema"]=managed?"nex.native-task-application/6":typed?"nex.native-task-application/5":exceptions?"nex.native-task-application/4":streams?"nex.native-task-application/3":"nex.native-task-application/2";result["execution_abi"]=stage.executionABI;result["task_file_writes"]=stage.fileWrites;}
  if(streams)result["task_file_streams"]=stage.fileStreams;
  return result;
}
NativeTaskApplicationStage parseNativeTaskApplicationStage(const llvm::json::Value &value){
  NativeTaskApplicationStage result;if(value.getAsNull())return result;
  auto invalid=[](){throw Error("E_TASK_PROVIDER","invalid task application stage contract");};
  auto o=value.getAsObject();if(!o)invalid();const bool managed=o->getString("schema")=="nex.native-task-application/6",typed=managed||o->getString("schema")=="nex.native-task-application/5",exceptions=typed||o->getString("schema")=="nex.native-task-application/4",streams=exceptions||o->getString("schema")=="nex.native-task-application/3",writes=streams||o->getString("schema")=="nex.native-task-application/2";
  if(o->size()!=(streams?8:writes?7:4))invalid();
  if(writes){auto enabled=o->getBoolean("task_file_writes");auto abi=managed?nexrt::taskCodeManagedReferencesABI:typed?nexrt::taskCodeTypedSourceExceptionABI:exceptions?nexrt::taskCodeSourceExceptionABI:streams?nexrt::taskCodeStreamABI:nexrt::taskCodeWriteABI;if(!enabled||o->getInteger("execution_abi")!=abi)invalid();result.fileWrites=*enabled;result.executionABI=abi;}
  if(streams){auto enabled=o->getBoolean("task_file_streams");if(!enabled)invalid();result.fileStreams=*enabled;}
  auto entry=o->getString("entry"),accessor=o->getString("descriptor_accessor");auto reads=o->getBoolean("task_file_reads");auto limits=o->getObject("configured");
  if(!entry||entry->empty()||entry->size()>4096||entry->contains('\0')||!accessor||*accessor!=nativeSymbol(entry->str())+"__task_code_address"||!reads||!limits||limits->size()!=3)invalid();
  auto steps=limits->getInteger("steps"),timeout=limits->getInteger("timeout_ms"),workers=limits->getInteger("workers");
  if(!steps||!timeout||!workers||*steps<1||*timeout<1||*workers<1||*workers>16)invalid();
  result.configured={uint64_t(*steps),uint64_t(*timeout),unsigned(*workers)};if(!nexrt::validTaskExecutionLimits(result.configured))invalid();
  result.enabled=true;result.entry=entry->str();result.descriptorAccessor=accessor->str();result.fileReads=*reads;return result;
}
llvm::json::Object nativeTaskProviderJSON(const NativeTaskProviderInfo &info){
  const bool managed=info.managedReferences,shared=info.mode==NativeTaskLinkageMode::SharedFixed,typed=isTypedSourceErrorVersion(info.language),exceptions=typed||(info.language=="0.25"||info.language=="0.26"),streams=exceptions||info.language=="0.24",writes=streams||info.language=="0.23";
  if(managed&&info.language!="0.30")throw Error("E_TASK_PROVIDER","reference task providers require030 owner-thread images");
  if(!writes&&(info.taskFileWrites||!info.componentFileWrites.empty()))throw Error("E_TASK_PROVIDER","retained provider records cannot acquire write requirements");
  if(!streams&&(info.taskFileStreams||!info.componentFileStreams.empty()))throw Error("E_TASK_PROVIDER","retained provider records cannot acquire stream requirements");
  llvm::json::Array definitions;for(const auto &name:info.definitions)definitions.push_back(name);
  llvm::json::Object exports;for(const auto &[name,f]:info.exports)exports[name]=llvm::json::Object{{"contract",f.contract},{"signature",f.signature},{"accessor",f.accessor},{"requirements",f.requirements}};
  llvm::json::Object result{{"schema",managed?"nex.native-task-provider/17":typed?"nex.native-task-provider/14":exceptions?"nex.native-task-provider/11":streams?"nex.native-task-provider/8":writes?"nex.native-task-provider/5":shared?"nex.native-task-provider/2":"nex.native-task-provider/1"},{"mode",shared?"shared-fixed":"static"},{"descriptor_abi",managed?nexrt::taskCodeManagedReferencesABI:typed?nexrt::taskCodeTypedSourceExceptionABI:exceptions?nexrt::taskCodeSourceExceptionABI:streams?nexrt::taskCodeStreamABI:writes?nexrt::taskCodeWriteABI:nexrt::taskCodeABI},{"descriptor_size",88},{"abi_offset",40},
    {"compiler_build",NEX_BUILD_ID},{"language",info.language},{"component",info.component},{"cohort",info.cohort},{"code_only",info.codeOnly},{"task_file_reads",info.taskFileReads},{"definitions",std::move(definitions)},{"exports",std::move(exports)}};
  if(shared){
    result["artifact_kind"]=info.artifact==NativeTaskArtifactKind::PicStage?"pic-stage":info.artifact==NativeTaskArtifactKind::SharedImage?"shared-image":info.artifact==NativeTaskArtifactKind::Application?"application":"invalid";
    result["owner_image"]=info.ownerImage.empty()?llvm::json::Value(nullptr):llvm::json::Value(info.ownerImage);
    llvm::json::Object owners,reads;for(const auto &[name,owner]:info.definitionOwners)owners[name]=owner;for(const auto &[name,enabled]:info.componentFileReads)reads[name]=enabled;
    result["definition_owners"]=std::move(owners);result["component_file_reads"]=std::move(reads);
    result["image"]=info.image?llvm::json::Value(llvm::json::Object{{"key",info.image->key},{"hash",info.image->digest},{"sha256",info.image->sha256},{"uuid",info.image->uuid},{"runtime_key",info.image->runtimeKey},{"runtime_hash",info.image->runtimeDigest}}):llvm::json::Value(nullptr);
  }
  if(writes){result["task_file_writes"]=info.taskFileWrites;if(shared){llvm::json::Object flags;for(const auto &[name,enabled]:info.componentFileWrites)flags[name]=enabled;result["component_file_writes"]=std::move(flags);}}
  if(streams){result["task_file_streams"]=info.taskFileStreams;if(shared){llvm::json::Object flags;for(const auto &[name,enabled]:info.componentFileStreams)flags[name]=enabled;result["component_file_streams"]=std::move(flags);}}
  if(info.profiling&&info.debugging)throw Error("E_TASK_PROVIDER","task profile and debugger provider extensions conflict");
  if(info.profiling){result["schema"]=managed?"nex.native-task-provider/19":typed?"nex.native-task-provider/15":exceptions?"nex.native-task-provider/12":streams?"nex.native-task-provider/9":writes?"nex.native-task-provider/6":"nex.native-task-provider/3";result["profiling"]=profileInfoJSON(*info.profiling);}
  if(info.debugging){result["schema"]=managed?"nex.native-task-provider/18":typed?"nex.native-task-provider/16":exceptions?"nex.native-task-provider/13":streams?"nex.native-task-provider/10":writes?"nex.native-task-provider/7":"nex.native-task-provider/4";result["debugging"]=nativeTaskDebugInfoJSON(*info.debugging);}
  return result;
}
NativeTaskProviderInfo parseNativeTaskProvider(const llvm::json::Value &value){
  auto invalid=[](){throw Error("E_TASK_PROVIDER","invalid or incompatible native task provider record");};
  const auto *o=value.getAsObject();if(!o)invalid();auto schema=o->getString("schema");
  const bool managed=schema=="nex.native-task-provider/17"||schema=="nex.native-task-provider/18"||schema=="nex.native-task-provider/19";
  const bool typed=managed||schema=="nex.native-task-provider/14"||schema=="nex.native-task-provider/15"||schema=="nex.native-task-provider/16";
  const bool exceptions=typed||schema=="nex.native-task-provider/11"||schema=="nex.native-task-provider/12"||schema=="nex.native-task-provider/13";
  const bool streams=exceptions||schema=="nex.native-task-provider/8"||schema=="nex.native-task-provider/9"||schema=="nex.native-task-provider/10";
  const bool writes=streams||schema=="nex.native-task-provider/5"||schema=="nex.native-task-provider/6"||schema=="nex.native-task-provider/7";
  const bool profiled=schema=="nex.native-task-provider/19"||schema=="nex.native-task-provider/15"||schema=="nex.native-task-provider/3"||schema=="nex.native-task-provider/6"||schema=="nex.native-task-provider/9"||schema=="nex.native-task-provider/12";
  const bool debugged=schema=="nex.native-task-provider/18"||schema=="nex.native-task-provider/16"||schema=="nex.native-task-provider/4"||schema=="nex.native-task-provider/7"||schema=="nex.native-task-provider/10"||schema=="nex.native-task-provider/13";
  const bool shared=(writes||profiled||debugged)?o->getString("mode")=="shared-fixed":schema=="nex.native-task-provider/2";
  const size_t baseSize=shared?(streams?22:writes?20:18):(streams?15:writes?14:13);
  if(profiled||debugged){
    if(o->size()!=baseSize+1||!o->get(profiled?"profiling":"debugging"))invalid();
    auto base=llvm::json::Object(*o);base.erase(profiled?"profiling":"debugging");base["schema"]=managed?"nex.native-task-provider/17":typed?"nex.native-task-provider/14":exceptions?"nex.native-task-provider/11":streams?"nex.native-task-provider/8":writes?"nex.native-task-provider/5":shared?"nex.native-task-provider/2":"nex.native-task-provider/1";
    auto result=parseNativeTaskProvider(llvm::json::Value(std::move(base)));
    std::map<std::string,uint64_t> expected;if(shared){for(const auto &[name,owner]:result.definitionOwners){(void)name;++expected[owner];}}else expected[result.component]=result.definitions.size();
    std::set<std::string> present;
    if(profiled){auto profile=parseProfileInfo(*o->get("profiling"));
      for(const auto &registry:profile.registries){present.insert(registry.component);if(auto count=expected.find(registry.component);count!=expected.end()){if(count->second!=registry.siteCount)invalid();}else if(shared||result.codeOnly)invalid();}
      result.profiling=std::move(profile);
    }else{auto debug=parseDebugInfo(*o->get("debugging"));
      for(const auto &registry:debug.registries){present.insert(registry.component);if(auto count=expected.find(registry.component);count!=expected.end()){if(registry.codeCount>count->second)invalid();}else if(shared||result.codeOnly)invalid();}
      result.debugging=std::move(debug);
    }
    for(const auto &[component,count]:expected){(void)count;if(!present.contains(component))invalid();}
    if((shared||result.codeOnly)&&present.size()!=expected.size())invalid();return result;
  }
  if(o->size()!=baseSize||schema!=(managed?"nex.native-task-provider/17":typed?"nex.native-task-provider/14":exceptions?"nex.native-task-provider/11":streams?"nex.native-task-provider/8":writes?"nex.native-task-provider/5":shared?"nex.native-task-provider/2":"nex.native-task-provider/1")||o->getString("mode")!=(shared?"shared-fixed":"static")||
    o->getInteger("descriptor_abi")!=(managed?nexrt::taskCodeManagedReferencesABI:typed?nexrt::taskCodeTypedSourceExceptionABI:exceptions?nexrt::taskCodeSourceExceptionABI:streams?nexrt::taskCodeStreamABI:writes?nexrt::taskCodeWriteABI:nexrt::taskCodeABI)||o->getInteger("descriptor_size")!=88||o->getInteger("abi_offset")!=40||o->getString("compiler_build")!=NEX_BUILD_ID)invalid();
  auto component=o->getString("component"),cohort=o->getString("cohort"),language=o->getString("language");auto codeOnly=o->getBoolean("code_only"),reads=o->getBoolean("task_file_reads");
  auto definitions=o->getArray("definitions");auto exports=o->getObject("exports");
  if(!component||component->empty()||component->size()>256||component->contains('\0')||!cohort||!digestText(*cohort)||!language||
    (managed?*language!="0.30":typed?!isTypedSourceErrorVersion(*language):exceptions?(*language!="0.25"&&*language!="0.26"):streams?*language!="0.24":writes?*language!="0.23":(*language!="0.19"&&*language!="0.20"&&*language!="0.21"&&*language!="0.22"))||!codeOnly||!reads||!definitions||definitions->empty()||definitions->size()>65536||!exports||exports->size()>65536)invalid();
  NativeTaskProviderInfo result;result.enabled=true;result.managedReferences=managed;result.codeOnly=*codeOnly;result.taskFileReads=*reads;result.component=component->str();result.cohort=cohort->str();result.language=language->str();
  if(exceptions&&!taskComponentName(result.component))invalid();
  if(writes){auto flag=o->getBoolean("task_file_writes");if(!flag)invalid();result.taskFileWrites=*flag;}
  if(streams){auto flag=o->getBoolean("task_file_streams");if(!flag)invalid();result.taskFileStreams=*flag;}
  for(const auto &entry:*definitions){auto name=entry.getAsString();if(!name||name->empty()||name->size()>4096||name->contains('\0')||!result.definitions.insert(name->str()).second)invalid();}
  if(shared){
    result.mode=NativeTaskLinkageMode::SharedFixed;static const std::regex identifier("[A-Za-z_][A-Za-z_0-9]{0,63}");
    if(!std::regex_match(result.component,identifier))invalid();
    auto kind=o->getString("artifact_kind");auto owner=o->get("owner_image"),image=o->get("image");auto owners=o->getObject("definition_owners"),flags=o->getObject("component_file_reads");
    if(!kind||!owner||!image||!owners||owners->size()!=result.definitions.size()||!flags||flags->empty()||flags->size()>128)invalid();
    if(*kind=="pic-stage")result.artifact=NativeTaskArtifactKind::PicStage;else if(*kind=="shared-image")result.artifact=NativeTaskArtifactKind::SharedImage;else if(*kind=="application")result.artifact=NativeTaskArtifactKind::Application;else invalid();
    std::set<std::string> components;for(const auto &[name,v]:*owners){auto from=v.getAsString();if(!result.definitions.contains(name.str())||!from||!std::regex_match(from->str(),identifier))invalid();result.definitionOwners[name.str()]=from->str();components.insert(from->str());}
    if(!components.contains(result.component)||components.size()!=flags->size())invalid();
    auto componentFlags=[&](const llvm::json::Object *values,std::map<std::string,bool> &target,bool expected){
      if(!values||values->size()!=components.size())invalid();bool any=false;
      for(const auto &[name,v]:*values){auto flag=v.getAsBoolean();if(!flag||!components.contains(name.str()))invalid();target[name.str()]=*flag;any|=*flag;}
      if(any!=expected)invalid();
    };
    componentFlags(flags,result.componentFileReads,result.taskFileReads);
    if(writes)componentFlags(o->getObject("component_file_writes"),result.componentFileWrites,result.taskFileWrites);
    if(streams)componentFlags(o->getObject("component_file_streams"),result.componentFileStreams,result.taskFileStreams);
    if(result.artifact==NativeTaskArtifactKind::PicStage){if(!result.codeOnly||!owner->getAsNull()||!image->getAsNull()||components.size()!=1)invalid();}
    else{auto from=owner->getAsString();auto identity=image->getAsObject();if(!from||*from!=result.component||!identity||identity->size()!=6||result.codeOnly!=(result.artifact==NativeTaskArtifactKind::SharedImage))invalid();
      auto key=identity->getString("key"),digest=identity->getString("hash"),sha=identity->getString("sha256"),uuid=identity->getString("uuid"),runtimeKey=identity->getString("runtime_key"),runtimeHash=identity->getString("runtime_hash");
      if(!key||!digestText(*key)||!digest||!digestText(*digest)||!sha||!digestText(*sha)||!runtimeKey||!digestText(*runtimeKey)||!runtimeHash||!digestText(*runtimeHash)||!uuid||(uuid->size()!=32&&uuid->size()!=40)||!std::all_of(uuid->begin(),uuid->end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))invalid();
      result.ownerImage=from->str();result.image=NativeTaskImageIdentity{key->str(),digest->str(),sha->str(),uuid->str(),runtimeKey->str(),runtimeHash->str()};
    }
  }
  const auto mask=managed?nexrt::taskManagedReferenceProviderRequirementsMask:exceptions?nexrt::taskSourceExceptionProviderRequirementsMask:streams?nexrt::taskStreamProviderRequirementsMask:writes?nexrt::taskWriteProviderRequirementsMask:nexrt::taskProviderRequirementsMask;
  for(const auto &[name,entry]:*exports){const auto *f=entry.getAsObject();if(!f||f->size()!=4||!result.definitions.contains(name.str()))invalid();
    auto contract=f->getString("contract"),signature=f->getString("signature"),accessor=f->getString("accessor");auto requirements=f->getInteger("requirements");
    const bool componentReads=shared?result.componentFileReads.at(result.definitionOwners.at(name.str())):result.taskFileReads;
    const bool componentWrites=writes&&(shared?result.componentFileWrites.at(result.definitionOwners.at(name.str())):result.taskFileWrites);
    const bool componentStreams=streams&&(shared?result.componentFileStreams.at(result.definitionOwners.at(name.str())):result.taskFileStreams);
    if(!contract||!digestText(*contract)||!signature||!digestText(*signature)||!accessor||*accessor!=nativeSymbol(name.str())+"__task_code_address"||!requirements||(!exceptions&&!(*requirements&nexrt::taskCodeDeclaredTask))||(*requirements&~mask)||
      bool(*requirements&nexrt::taskCodeImageFileRead)!=componentReads||bool(*requirements&nexrt::taskCodeImageFileWrite)!=componentWrites||bool(*requirements&nexrt::taskCodeImageFileStream)!=componentStreams||
      (writes&&bool(*requirements&nexrt::taskCodeFileWrite)!=bool(*requirements&nexrt::taskCodeDeclaredFs))||
      (streams&&bool(*requirements&nexrt::taskCodeFileStream)!=bool(*requirements&nexrt::taskCodeDeclaredFs))||
      ((*requirements&nexrt::taskCodeFileRead)&&((*requirements&7)!=7||result.language=="0.19"))||
      ((*requirements&nexrt::taskCodeDeclaredFs)&&((*requirements&7)!=7||!(*requirements&nexrt::taskCodeFileRead)||result.language=="0.19")))invalid();
    result.exports[name.str()]={contract->str(),signature->str(),accessor->str(),*requirements};
  }
  return result;
}
void validateNativeBuildEntry(const Program &p,const BuildOptions &options) {
  rejectUnloweredTasks(p,"native entry preparation");
  std::set<std::string> referenceEntries(options.libraryExports.begin(),options.libraryExports.end());referenceEntries.insert(options.entry);
  validateManagedReferenceExecution(p,referenceEntries);
  const bool managedReferences=p.sourceLanguage==SourceLanguage::References030&&(usesManagedReferences(p,referenceEntries)||usesOwnerThreadTasks(p,referenceEntries));
  if(managedReferences){
    if(options.libraryEntry&&!options.codeOnlyLibrary)throw Error("E_CELL_TARGET","reference libraries require code-only output and one enclosing host/application runtime",p.function(options.entry).span);
  }
  const auto taskMode=effectiveNativeTaskLinkage(options);const bool taskProviders=taskMode!=NativeTaskLinkageMode::None;
  bool server=options.target=="server";
  bool tasks=usesNativeTasks(p,options.entry);
  for(const auto &entry:options.libraryExports)tasks|=usesNativeTasks(p,entry);
  auto names=reachable(p,options.entry);for(const auto &entry:options.libraryExports){auto more=reachable(p,entry);names.insert(more.begin(),more.end());}
  if(options.managedTaskABI&&(!taskProviders||p.sourceLanguage!=SourceLanguage::References030))throw Error("E_TASK_PROVIDER","owner-thread provider selection requires a checked030 provider cohort");
  if(taskProviders&&managedReferences&&!options.managedTaskABI)throw Error("E_TASK_PROVIDER","reference provider images require an explicit connected owner-thread cohort",p.function(options.entry).span);
  if(options.managedTaskABI)for(const auto &name:names)if(usesParallelMap(p.function(name)))throw Error("E_CELL_CONCURRENCY","reference provider continuations require one owner thread",p.function(name).span);
  if(taskProviders){
    if(!isPublicTaskLanguage(p)||!options.projectLibraryABI||options.taskComponent.empty()||options.taskComponent.size()>256||options.taskComponent.find('\0')!=std::string::npos||
       (options.taskDebug&&options.profile!="debug")||server||!options.foreignCatalogue.empty()||(options.libraryEntry&&!options.codeOnlyLibrary)||
       (taskMode==NativeTaskLinkageMode::Static&&(options.deferredLink||options.functionsOnly))||
       (taskMode==NativeTaskLinkageMode::SharedFixed&&(!options.positionIndependent||(!options.libraryEntry&&(!options.deferredLink||!options.functionsOnly)))))
      throw Error("E_TASK_PROVIDER","task providers require checked static or fixed shared PIC staging; profile+logical-debug/HTTP/foreign integration remains pending",p.function(options.entry).span);
    if((supportsSourceExceptionTasks(p)||taskMode==NativeTaskLinkageMode::SharedFixed||options.profile=="profile"||options.taskDebug)&&!taskComponentName(options.taskComponent))throw Error("E_TASK_PROVIDER","task provider component identity must be a bounded machine identifier");
    for(const auto &name:names)if(p.function(name).foreign)throw Error("E_TASK_PROVIDER","foreign task provider cohorts remain pending",p.function(name).span);
    if(!options.libraryEntry&&!tasks&&(taskMode==NativeTaskLinkageMode::SharedFixed||!options.libraries.empty()))throw Error("E_TASK_PROVIDER","a pure application cannot consume a task-provider cohort; no implicit task executor is created",p.function(options.entry).span);
    auto roots=options.libraryExports;if(options.libraryEntry)roots.push_back(options.entry);
    std::set<std::string> boundaries(roots.begin(),roots.end());
    // Pure helpers retain their synchronous calling convention, but their
    // values still cross this new cohort boundary. In particular a factory
    // cannot export an ordinary closure and later present it as a task callback.
    // Private helpers entirely inside one component are not boundary exports.
    for(const auto &name:names)if(!options.taskImportedFunctions.contains(name))
      for(const auto &dependency:p.function(name).dependencies)if(options.taskImportedFunctions.contains(dependency))boundaries.insert(dependency);
    for(const auto &entry:boundaries){
      const auto &f=p.function(entry);
      if(unsupportedStaticTaskValue(p,f.result)||std::any_of(f.params.begin(),f.params.end(),[&](const auto &v){return unsupportedStaticTaskValue(p,v.type);})||
         std::any_of(f.captures.begin(),f.captures.end(),[&](const auto &v){return unsupportedStaticTaskValue(p,v.type);}))
        throw Error("E_TASK_PROVIDER",supportsTaskFileStreams(p)?"static task-cohort signatures cannot transport external resources, callable values or task/scope/channel authority":"static task-cohort signatures must carry only pure values; callable, File and task authority transport remains pending",f.span);
      if(f.effects.contains("task")||supportsSourceExceptionTasks(p))(void)nativeTaskExportInterface(p,f.name,std::string(64,'0'));
    }
    std::function<void(E)> expression=[&](E e){if(!e)return;
      if((e->kind==Expr::FunctionRef||e->kind==Expr::Lambda)&&options.taskImportedFunctions.contains(p.function(e->text).name))
        throw Error("E_TASK_PROVIDER","imported static task-cohort functions cannot be used as function values or callbacks; call the concrete export directly",e->span);
      for(auto child:e->args)expression(child);
    };
    std::function<void(const std::vector<S>&)> block=[&](const auto &body){for(auto s:body){expression(s->expr);childBlocks(s,block);}};
    for(const auto &name:names)if(!options.taskImportedFunctions.contains(name))block(p.function(name).body);
  }else if(!options.taskComponent.empty()||!options.taskImportedFunctions.empty()||std::any_of(options.libraries.begin(),options.libraries.end(),[](const auto &v){return !v.taskProviderPath.empty()||!v.taskProviderDigest.empty();}))
    throw Error("E_TASK_PROVIDER","task provider pins require the checked static task linkage mode");
  if(options.taskDebug&&((!tasks&&!taskProviders)||options.profile!="debug"))
    throw Error("E_OPTION","logical task debugging requires a task debug-profile application",p.function(options.entry).span);
  if(!nexrt::validTaskExecutionLimits(options.taskLimits))throw Error("E_OPTION","invalid task execution limits");
  if(!tasks&&(options.taskLimitsSpecified||options.taskLimits!=nexrt::TaskExecutionLimits{}))
    throw Error("E_OPTION","task execution limits require a reachable task effect",p.function(options.entry).span);
  // projectLibraryABI is also source-only application metadata. A real image
  // boundary comes from library exports/staging or linked provider archives.
  if(isPublicTaskLanguage(p)&&(options.libraryEntry||options.codeOnlyLibrary||options.deferredLink||options.functionsOnly||!options.libraries.empty()||!options.libraryExports.empty())){
    auto entries=options.libraryExports;entries.push_back(options.entry);
    for(const auto &entry:entries){
      const auto &function=p.function(entry);
      if((!taskProviders||!function.effects.contains("task"))&&(unsupportedTaskBoundaryType(p,function.result)||std::any_of(function.params.begin(),function.params.end(),[&](const auto &parameter){return unsupportedTaskBoundaryType(p,parameter.type);})||std::any_of(function.captures.begin(),function.captures.end(),[&](const auto &capture){return unsupportedTaskBoundaryType(p,capture.type);})))
        throw Error("E_TASK_PROVIDER","native binary entry signatures cannot carry task authority or task-effect callables; provider ABI/lifetime remains pending",function.span);
    }
  }
  if(tasks){
    if(server&&!supportsTaskFileStreams(p))throw Error("E_TASK_TARGET","task HTTP handlers require language0.24; explicitly migrate retained source history",p.function(options.entry).span);
    if(server&&(options.taskDebug||options.profile=="profile")&&!managedReferences)
      throw Error("E_OPTION","task HTTP profiling and logical debugging require source0.30 owner-thread execution",p.function(options.entry).span);
    if(!taskProviders&&(options.libraryEntry||options.codeOnlyLibrary||options.deferredLink||options.functionsOnly||!options.libraries.empty()||!options.libraryExports.empty()))
      throw Error("E_TASK_PROVIDER","task descriptors require one standalone image; native libraries, project providers and deferred linking remain pending",p.function(options.entry).span);
    for(const auto &name:names){
      const auto &function=p.function(name);
      validateNativeTaskFunction(p,function,managedReferences);
    }
  }
  if(options.deferredLink&&(!options.positionIndependent||!options.projectLibraryABI))
    throw Error("E_OPTION","deferred native linking requires PIC and the checked project ABI");
  if(options.functionsOnly&&(!options.deferredLink||options.libraryEntry))
    throw Error("E_OPTION","function-only staging requires a deferred executable");
  if(server){
    validateNativeHttpHandler(p,options.entry);
    if(options.libraryEntry)throw Error("E_OPTION","HTTP server target produces an executable; --library is for a native function archive");
  }
  // Entry validation is independent of emission, including warm cache hits.
  nativeEntry(p,options.entry,options.testEntry,options.libraryEntry||server);
  for(const auto &entry:options.libraryExports)nativeEntry(p,entry,false,true);
  if((options.codeOnlyLibrary&&!options.libraryEntry)||(!options.libraryExports.empty()&&!options.libraryEntry))
    throw Error("E_OPTION","additional library exports and code-only output require a native library");
}
std::vector<std::string> nativeCompletionInputs(const llvm::json::Object &metadata){
  auto schema=metadata.get("completion_schema"),inputs=metadata.get("completion_inputs");
  if(!schema&&!inputs)return {};
  auto values=inputs?inputs->getAsArray():nullptr;
  if(schema&&schema->getAsString()=="nex.native-completion/7"){
    auto invalid=[](){throw Error("E_CORE_BUILD","invalid task debugger completion input shape/order");};
    auto mode=metadata.getString("completion_mode");const bool shared=mode=="shared-image"||mode=="shared-application";
    if(!mode||(!shared&&mode!="static-archive"&&mode!="static-application"&&mode!="pic-stage")||!values||values->size()<7||values->size()>16384)invalid();
    size_t next=0;std::vector<std::string> result;llvm::json::Array base;
    auto kind=[&](){if(next>=values->size())return llvm::StringRef();auto o=(*values)[next].getAsObject();return o?o->getString("kind").value_or(""):llvm::StringRef();};
    auto take=[&](const std::string &kind,const std::string &path,bool keep=true){if(next>=values->size())invalid();auto o=(*values)[next++].getAsObject();if(!o||o->size()!=2||o->getString("kind")!=kind||o->getString("path")!=path)invalid();result.push_back(path);if(keep)base.push_back(llvm::json::Object(*o));};
    auto path=[&](){if(next>=values->size())invalid();auto o=(*values)[next].getAsObject();if(!o)invalid();auto s=o->getString("path");if(!s)invalid();return s->str();};
    take("abi","library-abi.json");take("task_provider","task-provider.json");take("debug_catalog","task-debug-catalog.json",false);take("debug_sources","task-debug-sources.json",false);
    std::string previous;size_t bundles=0,projections=0;static const std::regex bundle("debugger/components/[A-Za-z_][A-Za-z_0-9]{0,63}/source-bundle\\.json"),projection("debugger/source-cache/[0-9a-f]{64}/source\\.nex");
    while(kind()=="debug_source_bundle"){auto p=path();if(++bundles>128||p<=previous||!std::regex_match(p,bundle))invalid();previous=p;take("debug_source_bundle",p,false);}if(!bundles)invalid();previous.clear();
    while(kind()=="debug_source_projection"){auto p=path();if(++projections>8192||p<=previous||!std::regex_match(p,projection))invalid();previous=p;take("debug_source_projection",p,false);}if(!projections)invalid();
    if(shared){take("link_inputs","image-inputs.json");take("objects","objects.a");}
    size_t archives=0;while(kind()=="static_library"){if(archives>=128)invalid();auto prefix="libraries/"+std::to_string(archives++);take("static_library",prefix+".a");take("static_task_provider",prefix+".task-provider.json");take("static_debug_catalog",prefix+".task-debug-catalog.json",false);take("static_debug_sources",prefix+".task-debug-sources.json",false);}
    if(shared){while(kind()=="owned_image"){auto p=path();take("owned_image",p);}while(kind()=="import_library"){auto p=path();take("import_library",p);}while(kind()=="owned_task_provider"){auto p=path();if(!llvm::StringRef(p).ends_with(".task-provider.json"))invalid();auto image=p.substr(0,p.size()-std::string(".task-provider.json").size());take("owned_task_provider",p);take("owned_debug_catalog",image+".task-debug-catalog.json",false);take("owned_debug_sources",image+".task-debug-sources.json",false);}while(kind()=="owned_symbols"){auto p=path();take("owned_symbols",p);}}
    take("debug_manifest","debug.json",false);take("debug_formatter","debugger/lldb_nex.py",false);take("debug_adapter","debugger/nex_dap.py",false);
    const bool rootSymbols=(mode=="static-application"||mode=="shared-application")&&llvm::Triple(metadata.getString("compiler_target").value_or("")).isOSDarwin();
    if(rootSymbols){take("root_symbols","debug-symbols.complete",false);take("root_symbols","app.dSYM/Contents/Info.plist",false);take("root_symbols","app.dSYM/Contents/Resources/DWARF/app",false);}
    if(next!=values->size())invalid();
    if(shared){auto translated=llvm::json::Object(metadata);translated["completion_schema"]="nex.native-completion/5";translated["completion_inputs"]=std::move(base);(void)nativeCompletionInputs(translated);}return result;
  }
  if(schema&&schema->getAsString()=="nex.native-completion/6"){
    auto invalid=[](){throw Error("E_CORE_BUILD","invalid profiled task completion input shape/order");};
    auto mode=metadata.getString("completion_mode");const bool shared=mode=="shared-image"||mode=="shared-application";
    if(!mode||(!shared&&mode!="static-archive"&&mode!="static-application"&&mode!="pic-stage")||!values||values->size()<3||values->size()>2048)invalid();
    size_t next=0;std::vector<std::string> result;llvm::json::Array base;
    auto take=[&](const std::string &kind,const std::string &path,bool keep=true){if(next>=values->size())invalid();auto o=(*values)[next++].getAsObject();if(!o||o->size()!=2||o->getString("kind")!=kind||o->getString("path")!=path)invalid();result.push_back(path);if(keep)base.push_back(llvm::json::Object(*o));};
    auto kind=[&](){if(next>=values->size())return llvm::StringRef();auto o=(*values)[next].getAsObject();return o?o->getString("kind").value_or(""):llvm::StringRef();};
    take("abi","library-abi.json");take("task_provider","task-provider.json");take("profile_catalog","task-profile-catalog.json",false);
    if(shared){take("link_inputs","image-inputs.json");take("objects","objects.a");}
    size_t archives=0;while(kind()=="static_library"){if(archives>=128)invalid();auto prefix="libraries/"+std::to_string(archives++);take("static_library",prefix+".a");take("static_task_provider",prefix+".task-provider.json");take("static_profile_catalog",prefix+".task-profile-catalog.json",false);}
    if(!shared){if(next!=values->size())invalid();return result;}
    while(kind()=="owned_image"){auto path=(*values)[next].getAsObject()->getString("path");if(!path)invalid();take("owned_image",path->str());}
    while(kind()=="import_library"){auto path=(*values)[next].getAsObject()->getString("path");if(!path)invalid();take("import_library",path->str());}
    while(kind()=="owned_task_provider"){auto path=(*values)[next].getAsObject()->getString("path");if(!path||!path->ends_with(".task-provider.json"))invalid();auto image=path->drop_back(std::string(".task-provider.json").size()).str();take("owned_task_provider",path->str());take("owned_profile_catalog",image+".task-profile-catalog.json",false);}
    while(next<values->size()){auto path=(*values)[next].getAsObject()?(*values)[next].getAsObject()->getString("path"):std::nullopt;if(!path)invalid();take("owned_symbols",path->str());}
    auto translated=llvm::json::Object(metadata);translated["completion_schema"]="nex.native-completion/5";translated["completion_inputs"]=std::move(base);(void)nativeCompletionInputs(translated);return result;
  }
  if(schema&&schema->getAsString()=="nex.native-completion/4"){
    if(!values||values->size()<2||values->size()>258||(values->size()-2)%2||(*values)[0].getAsString()!="library-abi.json"||(*values)[1].getAsString()!="task-provider.json")
      throw Error("E_CORE_BUILD","invalid static task completion input schema/order");
    std::vector<std::string> result{"library-abi.json","task-provider.json"};
    for(size_t i=2;i<values->size();i+=2){auto base="libraries/"+std::to_string((i-2)/2);
      if((*values)[i].getAsString()!=base+".a"||(*values)[i+1].getAsString()!=base+".task-provider.json")throw Error("E_CORE_BUILD","invalid static task dependency completion order");
      result.push_back(base+".a");result.push_back(base+".task-provider.json");
    }return result;
  }
  if(schema&&(schema->getAsString()=="nex.native-completion/3"||schema->getAsString()=="nex.native-completion/5")){
    const bool taskImages=schema->getAsString()=="nex.native-completion/5";
    auto invalid=[](){throw Error("E_CORE_BUILD","invalid native image completion input path/kind/order");};
    if(!values||values->size()<(taskImages?5:4)||values->size()>1024)invalid();
    std::vector<std::string> result;size_t next=0;
    auto take=[&](const std::string &kind,const std::string &path){
      const auto *o=(*values)[next++].getAsObject();
      if(!o||o->size()!=2||o->getString("kind")!=kind||o->getString("path")!=path)invalid();
      result.push_back(path);
    };
    take("abi","library-abi.json");if(taskImages)take("task_provider","task-provider.json");take("link_inputs","image-inputs.json");take("objects","objects.a");
    auto kind=[&](){auto *o=(*values)[next].getAsObject();return o?o->getString("kind").value_or(""):llvm::StringRef();};
    size_t archives=0;
    while(next<values->size()&&kind()=="static_library"){
      if(archives>=128)invalid();auto base="libraries/"+std::to_string(archives++);take("static_library",base+".a");
      if(taskImages){if(next>=values->size())invalid();take("static_task_provider",base+".task-provider.json");}
    }
    static const std::regex image("(images/libnex_[A-Za-z_][A-Za-z_0-9]{0,63}_[0-9a-f]{64}\\.(so|dylib)|libnex_[A-Za-z_][A-Za-z_0-9]{0,63}_[0-9a-f]{64}\\.dll)");
    std::set<std::string> images;std::string previous;
    while(next<values->size()&&kind()=="owned_image"){
      auto path=(*values)[next].getAsObject()->getString("path");
      if(!path||!std::regex_match(path->str(),image)||path->str()<=previous||images.size()>=129)invalid();
      previous=path->str();images.insert(previous);take("owned_image",previous);
    }
    if(images.empty())invalid();previous.clear();
    size_t importCount=0;
    while(next<values->size()&&kind()=="import_library"){
      auto path=(*values)[next].getAsObject()->getString("path");
      if(!path||!llvm::Triple(metadata.getString("compiler_target").value_or("")).isOSWindows()||
         !path->ends_with(".dll.a")||!std::regex_match(path->drop_back(2).str(),image)||path->str()<=previous||++importCount>130)invalid();
      previous=path->str();take("import_library",previous);
    }previous.clear();
    if(taskImages){
      size_t providers=0;const std::string suffix=".task-provider.json";
      while(next<values->size()&&kind()=="owned_task_provider"){
        auto path=(*values)[next].getAsObject()->getString("path");
        if(!path||!path->ends_with(suffix)||path->str()<=previous||++providers>128||!images.contains(path->drop_back(suffix.size()).str()))invalid();
        previous=path->str();take("owned_task_provider",previous);
      }previous.clear();
    }
    while(next<values->size()){
      auto *o=(*values)[next].getAsObject();auto path=o?o->getString("path"):std::nullopt;
      if(!path||path->str()<=previous)invalid();previous=path->str();bool allowed=false;
      for(const auto &owned:images){
        if(!owned.ends_with(".dylib"))continue;
        auto prefix=owned+".dSYM/Contents/",basename=std::filesystem::path(owned).filename().string();
        allowed|=previous==prefix+"Info.plist"||previous==prefix+"Resources/DWARF/"+basename;
        auto relocation=prefix+"Resources/Relocations/";
        if(previous.starts_with(relocation)){
          auto tail=previous.substr(relocation.size());auto slash=tail.find('/');
          allowed|=slash!=std::string::npos&&slash>0&&tail.substr(slash+1)==basename+".yml"&&
            std::all_of(tail.begin(),tail.begin()+slash,[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';});
        }
      }
      if(!allowed)invalid();take("owned_symbols",previous);
    }
    return result;
  }
  if(!schema||schema->getAsString()!="nex.native-completion/2"||!values||values->empty()||values->size()>129)
    throw Error("E_CORE_BUILD","invalid native completion input schema/limit");
  std::vector<std::string> result;
  for(size_t i=0;i<values->size();++i){
    auto expected=i?"libraries/"+std::to_string(i-1)+".a":"library-abi.json";
    if((*values)[i].getAsString()!=expected)throw Error("E_CORE_BUILD","invalid native completion input path/order");
    result.push_back(std::move(expected));
  }
  return result;
}
BuildResult build(const Program &p,const std::string &directory,const BuildOptions &options) {
  rejectUnloweredTasks(p,"native build");
  const auto taskMode=effectiveNativeTaskLinkage(options);const bool taskProviders=taskMode!=NativeTaskLinkageMode::None;
  if(options.profile!="debug"&&options.profile!="profile"&&options.profile!="release")throw Error("E_OPTION","profile must be debug, profile or release");
  validateNativeBuildEntry(p,options);
  auto checkedPlan=planNative(p,options.entry,options.libraryExports,options.projectLibraryABI);
  std::map<std::string,std::string> checkedContracts;
  for(const auto &unit:checkedPlan.units){auto contract=llvm::json::parse(unit.contract);if(!contract)throw Error("E_INTERNAL","invalid native contract");contract->getAsObject()->erase("unit");checkedContracts[unit.identity]=hash(json(*contract,false));}
  std::vector<NativeTaskProviderInfo> providers;std::vector<std::string> capturedProviderRecords,capturedLibraries,capturedProfileRecords;std::vector<NativeTaskProfileCatalog> importedProfileCatalogs;
  std::vector<std::string> capturedDebugCatalogRecords,capturedDebugSourceRecords;
  std::vector<NativeTaskDebugCatalog> importedDebugCatalogs;std::vector<NativeTaskDebugSourceUnion> importedDebugSources;
  std::map<std::string,std::string> pendingDebugBundles;
  std::map<std::string,NativeTaskExport> importedTaskExports;std::set<std::string> importedDefinitions;
  if(taskProviders){
    if(options.libraries.size()>128)throw Error("E_PROJECT_LIMIT","native build accepts at most128 dependency archives");
    std::set<std::string> components;
    for(const auto &library:options.libraries){
      if(library.taskProviderPath.empty()||!digestText(library.taskProviderDigest))throw Error("E_TASK_PROVIDER","static task linkage requires a completed versioned provider record");
      auto bytes=readFile(library.path);if(hash(bytes)!=library.digest)throw Error("E_PROJECT_INPUT_CHANGED","native dependency archive changed: "+library.path);capturedLibraries.push_back(std::move(bytes));
      auto record=readFile(library.taskProviderPath);if(record.size()>16*1048576||hash(record)!=library.taskProviderDigest)throw Error("E_PROJECT_INPUT_CHANGED","static task provider record changed: "+library.taskProviderPath);
      auto parsed=llvm::json::parse(record);if(!parsed)throw Error("E_TASK_PROVIDER","invalid static task provider JSON");auto provider=parseNativeTaskProvider(*parsed);
      if(provider.mode!=taskMode||(taskMode==NativeTaskLinkageMode::SharedFixed&&provider.artifact!=NativeTaskArtifactKind::PicStage)||!provider.codeOnly||provider.language!=programLanguage(p)||provider.managedReferences!=options.managedTaskABI||provider.cohort!=library.abi||provider.component==options.taskComponent||!components.insert(provider.component).second)
        throw Error("E_TASK_PROVIDER","static task provider cohort, owner or source language differs");
      if(bool(provider.profiling)!=(options.profile=="profile")||bool(provider.debugging)!=options.taskDebug)throw Error("E_TASK_PROVIDER","instrumented and uninstrumented task providers cannot be mixed");
      if(provider.profiling){auto bytes=readFile((std::filesystem::path(library.taskProviderPath).parent_path()/provider.profiling->catalogFile).string());
        if(bytes.size()>64*1048576)throw Error("E_TASK_PROVIDER","task profile catalog exceeds bound");auto parsed=llvm::json::parse(bytes);if(!parsed||hash(json(*parsed,false))!=provider.profiling->catalogHash)throw Error("E_TASK_PROVIDER","task profile catalog pin differs");auto catalog=parseNativeTaskProfileCatalog(*parsed);
        if(catalog.mode!=taskMode||json(profileInfoJSON(nativeTaskProfileInfo(catalog)),false)!=json(profileInfoJSON(*provider.profiling),false)||catalog.registries.size()!=1||catalog.registries.front().component!=provider.component)throw Error("E_TASK_PROVIDER","task provider profile catalog differs from checked stage");
        std::set<std::string> definitions;for(const auto &site:catalog.registries.front().sites){definitions.insert(site.name);auto contract=library.contracts.find(site.name);if(contract==library.contracts.end()||contract->second!=site.contract)throw Error("E_TASK_PROVIDER","task profile source contract differs");}
        if(definitions!=provider.definitions)throw Error("E_TASK_PROVIDER","task profile catalog definition partition differs");capturedProfileRecords.push_back(std::move(bytes));importedProfileCatalogs.push_back(std::move(catalog));
      }
      if(provider.debugging){
        auto base=std::filesystem::path(library.taskProviderPath).parent_path();
        auto catalogBytes=readFile((base/provider.debugging->catalogFile).string()),sourceBytes=readFile((base/provider.debugging->sourceUnionFile).string());
        if(catalogBytes.size()>64*1048576||sourceBytes.size()>64*1048576)throw Error("E_TASK_PROVIDER","task debug catalog/source union exceeds bound");
        auto cv=llvm::json::parse(catalogBytes),sv=llvm::json::parse(sourceBytes);if(!cv||!sv)throw Error("E_TASK_PROVIDER","invalid task debugger catalog/source JSON");
        auto catalog=parseNativeTaskDebugCatalog(*cv);auto sources=parseNativeTaskDebugSourceUnion(*sv);
        if(catalog.mode!=taskMode||catalog.artifact!=provider.artifact||json(nativeTaskDebugInfoJSON(nativeTaskDebugInfo(catalog,sources)),false)!=json(nativeTaskDebugInfoJSON(*provider.debugging),false)||catalog.registries.size()!=1||catalog.registries.front().component!=provider.component)throw Error("E_TASK_PROVIDER","task debugger catalog differs from checked provider stage");
        std::set<std::string> definitions;for(const auto &source:sources.components){for(const auto &definition:source.definitions){definitions.insert(definition.name);auto contract=library.contracts.find(definition.name);if(contract==library.contracts.end()||contract->second!=definition.contract)throw Error("E_TASK_PROVIDER","task debugger checked source contract differs");}auto bundle=readFile((base/source.bundleFile).string());if(bundle.size()>16*1048576||hash(bundle)!=source.bundleHash||!pendingDebugBundles.emplace(source.component,std::move(bundle)).second)throw Error("E_TASK_PROVIDER","task debugger source bundle pin/owner differs");}
        if(definitions!=provider.definitions)throw Error("E_TASK_PROVIDER","task debugger physical source partition differs");
        capturedDebugCatalogRecords.push_back(std::move(catalogBytes));capturedDebugSourceRecords.push_back(std::move(sourceBytes));importedDebugCatalogs.push_back(std::move(catalog));importedDebugSources.push_back(std::move(sources));
      }
      for(const auto &name:provider.definitions){
        if(!importedDefinitions.insert(name).second)throw Error("E_TASK_PROVIDER","duplicate physical static task provider definition: "+name);
        auto source=library.contracts.find(name);if(source==library.contracts.end())throw Error("E_TASK_PROVIDER","provider definition has no checked source contract: "+name);
        if(auto consumer=checkedContracts.find(name);consumer!=checkedContracts.end()&&consumer->second!=source->second)throw Error("E_PROJECT_ABI","static task provider source contract differs: "+name);
      }
      for(const auto &[name,f]:provider.exports){
        auto source=library.contracts.find(name);if(source==library.contracts.end()||source->second!=f.contract)throw Error("E_TASK_PROVIDER","task export contract differs from checked provider: "+name);
        if(checkedContracts.contains(name)){
          auto expected=nativeTaskExportInterface(p,name,checkedContracts.at(name));if(provider.taskFileReads)expected.requirements|=nexrt::taskCodeImageFileRead;if(provider.taskFileWrites)expected.requirements|=nexrt::taskCodeImageFileWrite;if(provider.taskFileStreams)expected.requirements|=nexrt::taskCodeImageFileStream;
          if(expected.signature!=f.signature||expected.accessor!=f.accessor||expected.requirements!=f.requirements)throw Error("E_TASK_PROVIDER","static task export signature or requirements differ: "+name);
          importedTaskExports.emplace(name,f);
        }
      }
      capturedProviderRecords.push_back(std::move(record));providers.push_back(std::move(provider));
    }
    auto actual=options;actual.taskImportedFunctions=importedDefinitions;validateNativeBuildEntry(p,actual);
    for(const auto &name:options.taskImportedFunctions)if(checkedContracts.contains(name)&&!importedDefinitions.contains(name))throw Error("E_TASK_PROVIDER","planned static import has no physical provider definition: "+name);
    for(const auto &[name,contract]:checkedContracts)if(!importedDefinitions.contains(name))for(const auto &callee:p.function(name).dependencies)
      if(importedDefinitions.contains(callee)&&(supportsSourceExceptionTasks(p)||p.function(callee).effects.contains("task"))&&!importedTaskExports.contains(callee))throw Error("E_TASK_PROVIDER","missing concrete static task descriptor export: "+callee,p.function(name).span);
  }
  auto host=llvm::sys::getDefaultTargetTriple();
  auto toolchain=configureNative(options);auto target=toolchain.target;
  auto toolchainFingerprint=options.projectLibraryABI||options.deferredLink?inspectNativeToolchain(options).hash:std::string();
  auto verifyToolchain=[&](){if(!toolchainFingerprint.empty()&&inspectNativeToolchain(options).hash!=toolchainFingerprint)
    throw Error("E_PROJECT_INPUT_CHANGED","native toolchain changed while building checked project component");};
  bool server=options.target=="server";
  validateNativeBuildEntry(p,options);
  llvm::Triple configuredABI(toolchain.target);
  const bool fileHttp=server&&fileHttpHandler(p.function(options.entry));
  if(fileHttp&&!configuredABI.isMacOSX()&&!configuredABI.isOSLinux())
    throw Error("E_TARGET","native HTTP file handlers currently require Linux or macOS");
  if(taskMode==NativeTaskLinkageMode::SharedFixed&&!configuredABI.isMacOSX()&&!configuredABI.isOSLinux()&&!configuredABI.isOSWindows())throw Error("E_TASK_TARGET","fixed shared task providers require macOS, Linux or Windows");
  bool windows=configuredABI.isWindowsGNUEnvironment();
  bool tasks=usesNativeTasks(p,options.entry);for(const auto &entry:options.libraryExports)tasks|=usesNativeTasks(p,entry);
  tasks|=taskProviders&&supportsSourceExceptionTasks(p);
  if(tasks&&!configuredABI.isMacOSX()&&!configuredABI.isOSLinux()&&!windows)throw Error("E_TASK_TARGET","compiled task applications require macOS, Linux or the configured Windows GNU/UCRT target",p.function(options.entry).span);

  const bool objectArchive=options.libraryEntry||options.deferredLink;
  if(options.deferredLink&&!configuredABI.isMacOSX()&&!configuredABI.isOSLinux()&&!windows)
    throw Error("E_TARGET","deferred image staging requires macOS, Linux or Windows GNU/UCRT");
  if(configuredABI.getOS()==llvm::Triple::IOS&&(!options.libraryEntry||options.profile=="profile"))
    throw Error("E_TARGET","iOS currently supports --library with debug/release; application packaging and device/simulator execution remain pending");
  auto compiler=toolchain.compiler;
  auto command=[&](std::initializer_list<std::string> arguments){auto result=toolchain.driver;result.insert(result.end(),arguments);return result;};
  auto identity=capture({compiler,"--version"});if(identity.code!=0)throw Error("E_TOOL","cannot identify native compiler");
  // Probe the driver's actual IR ABI, including SDK/deployment normalization.
  // In particular Darwin host triples and macOS driver triples need not spell
  // the same OS version. Never silently cache code for a different host ABI.
  auto probe=capture(command({"-S","-emit-llvm","-x","c++","-","-o","-"}));
  if(probe.code!=0)throw Error("E_TOOL","cannot identify native compiler target: "+probe.errors);
  llvm::LLVMContext probeContext;llvm::SMDiagnostic probeDiagnostic;
  auto probeBuffer=llvm::MemoryBuffer::getMemBufferCopy(probe.output,"native compiler target probe");
  auto probeModule=llvm::parseIR(probeBuffer->getMemBufferRef(),probeDiagnostic,probeContext);
  if(!probeModule)throw Error("E_TOOL","native compiler did not produce readable LLVM target information");
  auto compilerTarget=probeModule->getTargetTriple().str(),dataLayout=probeModule->getDataLayoutStr();
  llvm::Triple driverABI(compilerTarget),requestedABI(target);
  llvm::VersionTuple requestedVersion,driverVersion;
  auto version=[](const llvm::VersionTuple &v){return std::tuple(v.getMajor(),v.getMinor().value_or(0),v.getSubminor().value_or(0));};
  bool deploymentSelected=(!options.target.empty()&&options.target!="server"&&options.target!="native")||!options.toolchain.empty();
  bool wrongDeployment=deploymentSelected&&requestedABI.getOS()==llvm::Triple::MacOSX&&requestedABI.getOSMajorVersion()!=0&&requestedABI.getMacOSXVersion(requestedVersion)&&driverABI.getMacOSXVersion(driverVersion)&&version(requestedVersion)!=version(driverVersion);
  if(requestedABI.getOS()==llvm::Triple::IOS)
    wrongDeployment=version(requestedABI.getOSVersion())!=version(driverABI.getOSVersion())||driverABI.getVendor()!=llvm::Triple::Apple;
  if(!driverABI.isArch64Bit()||driverABI.getArch()!=requestedABI.getArch()||driverABI.getEnvironment()!=requestedABI.getEnvironment()||
     !(driverABI.getOS()==requestedABI.getOS()||(driverABI.isMacOSX()&&requestedABI.isMacOSX()))||wrongDeployment||dataLayout.empty()||probeModule->getDataLayout().getPointerSizeInBits()!=64||driverABI.getSubArch()!=requestedABI.getSubArch())
    throw Error("E_TARGET","native compiler target "+compilerTarget+" does not match configured target "+target+" or has no data layout");
  if(windows){
    auto macros=capture(command({"-dM","-E","-x","c++","-include","_mingw.h","-"}));
    if(macros.code!=0||macros.output.find("#define __MINGW64__ 1\n")==std::string::npos||
       (macros.output.find("#define _UCRT\n")==std::string::npos&&macros.output.find("#define _UCRT \n")==std::string::npos))
      throw Error("E_TARGET","Windows compiler must select the configured 64-bit MinGW/UCRT headers: "+macros.errors);
  }
  auto environment=[](const char *name){const char *v=std::getenv(name);return v?std::string(v):std::string();};
  // Keep semantic identity separate from toolchain and source-projection identity.
  bool wire=server,storage=server,files=fileHttp,parallel=false,resourceOperations=false;auto names=reachable(p,options.entry);
  for(const auto &entry:options.libraryExports){auto more=reachable(p,entry);names.insert(more.begin(),more.end());}
  auto callableTargets=nativeFunctionBridges(p,names);
  if(options.projectLibraryABI)for(const auto &name:names)if(!p.function(name).closure)callableTargets.insert(name);
  std::string standaloneExternal;
  bool sdkDenseRuntime=false,sdkDataRuntime=false,sdkSystemRuntime=false,sdkIcuRuntime=false,sdkSqlRuntime=false;
  std::function<void(const std::vector<S>&)> inspectBlock;
  std::function<void(E)> inspect=[&](E e){
    if(!e)return;
    if(e->kind==Expr::Call){
      if(e->text.starts_with('$')){
        // Optional SDK operations use dlopen/LoadLibrary. A successful static
        // link alone cannot certify that these work on a clean machine.
        if(options.standalone && (icuIntrinsicIndex(e->text)>=0 ||
           (dataIntrinsicIndex(e->text)>=0 && e->text!="$parse_toml") ||
           e->text.starts_with("$postgres_") || e->text.starts_with("$sql_") ||
           e->text=="$run_process"))
          standaloneExternal=e->text.substr(1);
        sdkDenseRuntime|=denseIntrinsicIndex(e->text)>=0;
        sdkDataRuntime|=dataIntrinsicIndex(e->text)>=0;
        sdkIcuRuntime|=icuIntrinsicIndex(e->text)>=0;
        sdkSqlRuntime|=sqlIntrinsicIndex(e->text)>=0||isAsyncSql(e->text);
        files|=fileUtility(utilityIntrinsicIndex(e->text));
      }
      if(e->text=="$os_random_bytes"||e->text=="$run_process")sdkSystemRuntime=true;
      if(e->text=="encode_json"||e->text=="decode_json"||e->text.ends_with("_external_json"))wire=true;
      if(e->text.starts_with("store_")||e->text=="$http_public_query")storage=true;
      if(e->text=="$fs_publish_bytes"||e->text=="$scan_files"||e->text=="$map_readonly"||e->text=="file_read_text"||e->text=="file_write_text"||
         e->text=="file_read_bytes"||e->text=="file_write_bytes"||streamFileBuiltins().contains(e->text))files=true;
    }
    for(auto arg:e->args)inspect(arg);
    for(auto arm:e->arms)inspectBlock(arm->body);
  };
  inspectBlock=[&](const auto &body){for(auto s:body){
    inspect(s->expr);
    if(s->kind!=Stmt::Match)childBlocks(s,inspectBlock);
  }};
  for(const auto &f:p.functions)if(names.contains(f.name))inspectBlock(f.body);
  for(const auto &f:p.functions)if(names.contains(f.name)&&usesParallelMap(f))parallel=true;
  for(const auto &library:options.libraries)parallel|=library.parallelCalls;
  for(const auto &name:names){const auto &fn=p.function(name);if(supportsExternalResources(p)){
    std::function<void(E)> visit;std::function<void(const std::vector<S>&)> body;
    visit=[&](E e){if(!e)return;if(e->kind==Expr::Call&&externalResourceBuiltins().contains(e->text))resourceOperations=true;for(auto a:e->args)visit(a);for(auto arm:e->arms)body(arm->body);};
    body=[&](const auto &statements){for(auto s:statements){visit(s->expr);if(s->kind!=Stmt::Match)childBlocks(s,body);}};body(fn.body);
  }}
  bool foreign=resourceOperations;for(const auto &name:names)foreign|=p.function(name).foreign.has_value();if(foreign){wire=true;files=true;}
  const auto taskFiles=tasks?nativeTaskFiles(p,names):TaskFileRequirements{};
  // Retained ABI3/4 build metadata keeps its historical files-based read flag.
  // ABI5 uses the same checked operation classification as emitted descriptors.
  const bool taskFileReads=tasks&&(supportsTaskFileStreams(p)?taskFiles.reads:files);
  const bool taskFileWrites=tasks&&taskFiles.writes;
  const bool managedTasks=tasks&&p.sourceLanguage==SourceLanguage::References030&&(options.managedTaskABI||usesManagedReferences(p,names)||usesOwnerThreadTasks(p,names));
  const auto taskExecutionABI=managedTasks?nexrt::taskCodeManagedReferencesABI:isTypedSourceErrorLanguage(p.sourceLanguage)?nexrt::taskCodeTypedSourceExceptionABI:isPublicSourceExceptionLanguage(p.sourceLanguage)?nexrt::taskCodeSourceExceptionABI:supportsTaskFileStreams(p)?nexrt::taskCodeStreamABI:supportsTaskFileWrites(p)?nexrt::taskCodeWriteABI:nexrt::taskCodeABI;
  if(configuredABI.getOS()==llvm::Triple::IOS&&foreign)
    throw Error("E_TARGET","iOS source foreign-library loading is not configured");
  if(parallel&&!configuredABI.isMacOSX()&&!configuredABI.isOSLinux()&&!windows)
    throw Error("E_TARGET","native parallel_map requires macOS, Linux or Windows GNU/UCRT");
  storage|=sdkSqlRuntime;
  if(options.standalone){
    if(options.profile!="release"||objectArchive||options.testEntry||options.projectLibraryABI||
       options.taskDebug||options.functionsOnly||!options.libraries.empty()||
       !(driverABI.isMacOSX()||driverABI.isOSLinux()||windows))
      throw Error("E_OPTION","--standalone requires a final release executable for macOS, Linux or Windows");
    if(foreign||!standaloneExternal.empty())
      throw Error("E_STANDALONE","--standalone cannot bundle external runtime dependencies for "+
                  (foreign?std::string("foreign calls"):standaloneExternal));
  }
  if(storage&&(toolchain.sqliteInclude.empty()||toolchain.sqliteLibrary.empty()))throw Error("E_TARGET_LIBRARY","target storage requires sqlite include/library paths in --toolchain FILE; host libraries cannot be used for another architecture");
  if(server&&(toolchain.opensslInclude.empty()||toolchain.opensslSSL.empty()||toolchain.opensslCrypto.empty()))throw Error("E_TARGET_LIBRARY","target server requires openssl include/ssl/crypto paths in --toolchain FILE");
  if(foreign&&(toolchain.opensslInclude.empty()||toolchain.opensslCrypto.empty()))throw Error("E_TARGET_LIBRARY","foreign calls require target OpenSSL Crypto include/library paths");
  if(options.standalone)selectStandaloneLibraries(toolchain,options,storage,server);
  bool profiling=options.profile=="profile";
  const bool managedCells=p.sourceLanguage==SourceLanguage::References030&&(options.managedTaskABI||usesManagedReferences(p,names)||usesOwnerThreadTasks(p,names));
  std::vector<std::string> components={"runtime.cpp"},headers={"nex_clocks.h","nex_sdk_console.h","nex_sdk_float.h","nex_nms.h","nex_value.h","nex_value_owner.h","nex_bytes.h","nex_reduce.h","nex_file_resource.h","nex_resource.h","nex_external_resource.h","nex_resource_executor.h","nex_resource_region.h","nex_error.h","nex_float.h","nex_host.h","nex_source_error.h","nex_io.h","nex_platform.h","nex_profile.h","third_party/dragonbox/dragonbox.h","third_party/dragonbox/manifest.json","third_party/dragonbox/LICENSE-Apache2-LLVM"};
  if(sdkIcuRuntime){
    components.push_back("sdk_icu.cpp");
    headers.push_back("nex_sdk_icu.h");
  }
  if(sdkDenseRuntime){
    components.push_back("sdk_dense.cpp");
    headers.insert(headers.end(),{"nex_dense.h","nex_dense_ops.h","nex_packed.h"});
  }
  if(sdkDataRuntime){
    components.push_back("sdk_data.cpp");
    headers.insert(headers.end(),{"nex_sdk_data.h","nex_sdk_library.h","third_party/tomlplusplus/toml.hpp","third_party/json.hpp"});
  }
  if(sdkSystemRuntime){
    components.push_back("sdk_system.cpp");
    headers.insert(headers.end(),{"nex_sdk_system.h","nex_sdk_library.h"});
  }
  if(managedCells)components.insert(components.end(),{"nex_cells.cpp","nex_cell_host.cpp"});
  if(managedTasks){components.push_back("nex_task_session.cpp");headers.push_back("nex_task_session.h");}
  if(p.sourceLanguage==SourceLanguage::References030)headers.insert(headers.end(),{"nex_cells.h","nex_cell_host.h","nex_storage.h","nex_storage_ops.h"});
  if(profiling)components.insert(components.end(),{"nex_profile.cpp","third_party/tracy/public/TracyClient.cpp"});
  if(parallel||tasks)headers.insert(headers.end(),{"nex_parallel.h","nex_parallel_value.h"});
  if(tasks){
    components.insert(components.end(),{"nex_task_frame.cpp","nex_task_application.cpp","nex_task_external.cpp","nex_resource_region.cpp","nex_external_resource.cpp","nex_resource_executor.cpp","nex_files.cpp"});
    headers.insert(headers.end(),{"nex_tasks.h","nex_tasks_impl.h","nex_task_external.h","nex_task_values.h","nex_task_values_impl.h","nex_task_protocol.h","nex_task_frame.h","nex_task_application.h","nex_task_limits.h","nex_task_profile_site.h","nex_files.h","nex_file_scan.h","nex_task_file_read.h","nex_task_file_write.h","nex_task_file_stream.h","nex_task_file_source.h"});
    if(profiling){components.push_back("nex_task_profile.cpp");headers.push_back("nex_task_profile.h");}
    if(options.taskDebug){components.push_back("nex_task_debug.cpp");headers.insert(headers.end(),{"nex_task_debug.h","nex_task_debug_site.h"});}
  }
  if(wire){components.insert(components.end(),{"nex_json.cpp","wire_runtime.cpp"});headers.insert(headers.end(),{"nex_json.h","third_party/json.hpp"});}
  // Regular HTTP hosts can opt into PostgreSQL sessions at startup. Keep
  // libpq optional and preserve the dependency-free standalone host.
  const bool oidcSql=server&&!fileHttp&&!options.standalone;
  if(sdkSqlRuntime||oidcSql){
    components.insert(components.end(),{"sdk_sql.cpp","nex_external_resource.cpp","nex_resource_region.cpp","nex_resource_executor.cpp"});
    headers.insert(headers.end(),{"nex_sdk_sql.h","nex_sdk_library.h","nex_task_external.h","nex_task_protocol.h"});
  }
  if(storage){
    components.insert(components.end(),{"nex_store.cpp","store_runtime.cpp"});
    headers.push_back("nex_sqlite.h");
  }
  if(files){components.insert(components.end(),{"nex_files.cpp","files_runtime.cpp","nex_resource_region.cpp","nex_external_resource.cpp","nex_resource_executor.cpp"});headers.insert(headers.end(),{"nex_files.h","nex_file_scan.h","nex_file_abi.h"});}
  if(foreign){components.insert(components.end(),{"foreign_runtime.cpp","nex_foreign.cpp","nex_ffi_loader.cpp","nex_ffi.cpp","nex_ffi_types.cpp","nex_ffi_resources.cpp","nex_external_resource.cpp","nex_resource_region.cpp","nex_resource_executor.cpp"});headers.insert(headers.end(),{"nex_foreign.h","nex_foreign_abi.h","nex_ffi_loader.h","nex_ffi_module.h","nex_ffi.h","nex_ffi_host.h","nex_ffi_types.h","nex_ffi_resources.h","nex_task_foreign.h"});}
  if(windows){
    headers.push_back("nex_windows.manifest");
    // File and task cohorts share the host ACL adapter, including providers
    // whose captured cohort contains files without a direct source operation.
    if(tasks||files||taskProviders)headers.push_back("nex_files_windows.h");
    if(foreign||server||tasks||files||taskProviders)headers.push_back("nex_host_windows.h");
  }
  if(server){components.push_back("http_main.cpp");headers.insert(headers.end(),{"third_party/httplib.h","nex_auth.h","nex_http_queue.h","nex_oidc.h","nex_oidc_store.h"});}
  headers.push_back("nex_incident.h");
  if(server&&apiHttpHandler(p.function(options.entry)))headers.push_back("nex_http_realtime.h");
  if(fileHttp)headers.insert(headers.end(),{"nex_http_files.h","nex_http_catalog.h","nex_http_forms.h","nex_http_media.h","nex_http_media_probe.h","nex_http_realtime.h","nex_http_jobs.h"});
  {std::set<std::string> seen;std::erase_if(components,[&](const auto &component){return !seen.insert(component).second;});}
  std::map<std::string,std::string> runtimeFiles;
  for(const auto &file:components)runtimeFiles[file]=readFile(resourceFile("runtime/"+file));for(const auto &file:headers)runtimeFiles[file]=readFile(resourceFile("runtime/"+file));
  // One030 runtime cohort also covers reference-free libraries consumed by a
  // reference application. Only reachable cells select compiled components;
  // the cohort identity must not vary with the caller's local effect set.
  if(p.sourceLanguage==SourceLanguage::References030)for(const auto *file:{"nex_cells.cpp","nex_cell_host.cpp"})runtimeFiles[file]=readFile(resourceFile("runtime/"+std::string(file)));
  const std::vector<std::string> taskCohortFiles={"nex_incident.h","nex_resource.h","nex_resource_region.h","nex_resource_region.cpp","nex_external_resource.h","nex_external_resource.cpp","nex_resource_executor.h","nex_resource_executor.cpp","nex_tasks.h","nex_tasks_impl.h","nex_task_external.h","nex_task_external.cpp","nex_task_values.h","nex_task_values_impl.h","nex_task_protocol.h","nex_task_frame.h","nex_task_frame.cpp","nex_task_application.h","nex_task_application.cpp","nex_task_limits.h","nex_task_profile_site.h","nex_files.h","nex_files.cpp","nex_task_file_read.h","nex_task_file_write.h","nex_task_file_stream.h","nex_task_file_source.h","nex_parallel.h","nex_parallel_value.h"};
  if(taskProviders&&profiling){for(const auto &file:{"nex_task_profile.h","nex_task_profile.cpp","nex_task_profile_site.h"})runtimeFiles[file]=readFile(resourceFile("runtime/"+std::string(file)));if(std::find(components.begin(),components.end(),"nex_task_profile.cpp")==components.end())components.push_back("nex_task_profile.cpp");}
  if(taskProviders&&options.taskDebug)for(const auto &file:{"nex_task_debug.h","nex_task_debug_site.h","nex_task_debug.cpp"})runtimeFiles[file]=readFile(resourceFile("runtime/"+std::string(file)));
  if(taskProviders)for(const auto &file:taskCohortFiles)if(!runtimeFiles.contains(file))runtimeFiles[file]=readFile(resourceFile("runtime/"+file));
  std::string notices;
  auto license=[&](const std::string &name,const std::string &file){
    auto text=readFile(resourceFile("runtime/third_party/"+file));
    runtimeFiles["third_party/"+file]=text;
    notices+=name+"\n\n"+text+"\n\n";
  };
  license("Dragonbox 1.1.3", "dragonbox/LICENSE-Boost");
  if(windows){auto text=readFile(toolchain.windowsNotices);runtimeFiles["third_party/windows-runtime-notices.txt"]=text;notices+="Operator-supplied Windows UCRT/static C++ runtime notices\n\n"+text+"\n\n";}
  if(sdkDataRuntime)license("toml++ 3.4.0","tomlplusplus/LICENSE");
  if(wire||sdkDataRuntime)license("nlohmann/json 3.12.0", "JSON-LICENSE.MIT");
  if(server)license("cpp-httplib 0.61.0", "HTTPLIB-LICENSE");
  if(options.standalone&&server)license("OpenSSL (Apache-2.0)", "OPENSSL-LICENSE.txt");
  if(profiling){
    license("Tracy 0.14.1 (client and embedded dependencies)","TRACY-NOTICES.txt");
    auto manifest=readFile(resourceFile("runtime/third_party/tracy/manifest.json"));runtimeFiles["third_party/tracy/manifest.json"]=manifest;
    auto parsed=llvm::json::parse(manifest);if(!parsed)throw Error("E_RESOURCE","invalid bundled Tracy manifest");
    auto object=parsed->getAsObject();auto files=object?object->getObject("files"):nullptr;
    if(!files)throw Error("E_RESOURCE","missing bundled Tracy inventory");
    for(const auto &[name,value]:*files){
      auto path=std::filesystem::path(name.str());if(path.is_absolute()||std::any_of(path.begin(),path.end(),[](const auto &part){return part=="..";}))throw Error("E_RESOURCE","invalid bundled Tracy path");
      runtimeFiles["third_party/tracy/"+name.str()]=readFile(resourceFile("runtime/third_party/tracy/"+name.str()));
    }
  }
  if(storage)runtimeFiles["sqlite3.h"]=readFile((std::filesystem::path(toolchain.sqliteInclude)/"sqlite3.h").string());
  if(windows&&(server||foreign)){
    // The Windows producer can share a distribution prefix with OpenSSL.
    // Capture the selected library's header namespace without adding that
    // prefix's C system headers to the target compiler's search path.
    const auto headers=std::filesystem::path(toolchain.opensslInclude)/"openssl";
    for(const auto &entry:std::filesystem::recursive_directory_iterator(headers))
      if(entry.is_regular_file())
        runtimeFiles["openssl/"+entry.path().lexically_relative(headers).generic_string()]=readFile(entry.path().string());
  }
  if(!options.foreignCatalogue.empty()&&(!foreign||options.libraryEntry||options.foreignCatalogue!="../foreign/host.json"))
    throw Error("E_PACKAGE","invalid packaged foreign catalogue build configuration");
  std::string runtimeIdentity=options.foreignCatalogue+":files="+std::to_string(files)+":parallel="+std::to_string(parallel)+":tasks="+std::to_string(tasks)+":managed_tasks="+std::to_string(managedTasks)+":task_debug="+std::to_string(options.taskDebug);for(const auto &[file,source]:runtimeFiles)runtimeIdentity+=file+source;
  if(options.standalone)runtimeIdentity+=":standalone/1";
  std::string windowsResources,windowsResourceConverter;
  if(windows&&!options.libraryEntry&&!options.deferredLink){
#ifdef _WIN32
    constexpr auto resourceSuffix=".exe";
#else
    constexpr auto resourceSuffix="";
#endif
    windowsResources=(std::filesystem::path(compiler).parent_path()/(std::string("llvm-rc")+resourceSuffix)).string();
    windowsResourceConverter=(std::filesystem::path(compiler).parent_path()/(std::string("llvm-cvtres")+resourceSuffix)).string();
    for(const auto &tool:{windowsResources,windowsResourceConverter}){
      if(!std::filesystem::is_regular_file(tool))throw Error("E_TOOLCHAIN","Windows executables require matching LLVM resource tools: "+tool);
      runtimeIdentity+=tool+hash(readFile(tool));
    }
  }
  if(storage)runtimeIdentity+=std::string(toolchain.sqliteInclude)+toolchain.sqliteLibrary+hash(readFile(toolchain.sqliteLibrary))+hash(readFile((std::filesystem::path(toolchain.sqliteInclude)/"sqlite3.h").string()));
  if(server)runtimeIdentity+=std::string(toolchain.opensslInclude)+toolchain.opensslSSL+toolchain.opensslCrypto+hash(readFile(toolchain.opensslSSL))+hash(readFile(toolchain.opensslCrypto))+hash(readFile((std::filesystem::path(toolchain.opensslInclude)/"openssl/ssl.h").string()));
  auto formatter=readFile(resourceFile("debug/lldb_nex.py"));auto dapAdapter=readFile(resourceFile("debug/nex_dap.py"));
  llvm::json::Array libraryInputs;std::map<std::string,std::string> externalContracts;
  if(options.libraries.size()>128)throw Error("E_PROJECT_LIMIT","native build accepts at most128 dependency archives");
  for(size_t i=0;i<options.libraries.size();++i){const auto &library=options.libraries[i];
    if(!taskProviders){auto bytes=readFile(library.path);if(hash(bytes)!=library.digest)throw Error("E_PROJECT_INPUT_CHANGED","native dependency archive changed: "+library.path);capturedLibraries.push_back(std::move(bytes));}
    llvm::json::Object contracts;for(const auto &[name,contract]:library.contracts){
      if(auto old=externalContracts.find(name);old!=externalContracts.end()&&old->second!=contract)throw Error("E_PROJECT_ABI","conflicting native dependency definition: "+name);
      externalContracts[name]=contract;contracts[name]=contract;
    }
    auto input=llvm::json::Object{{"path",library.path},{"hash",library.digest},{"abi",library.abi},{"contracts",std::move(contracts)},{"parallel",library.parallelCalls}};
    if(taskProviders){input["task_provider_path"]=library.taskProviderPath;input["task_provider_hash"]=library.taskProviderDigest;input["task_provider"]=nativeTaskProviderJSON(providers[i]);
      if(profiling){input["task_profile_catalog_path"]=(std::filesystem::path(library.taskProviderPath).parent_path()/providers[i].profiling->catalogFile).string();input["task_profile_catalog_hash"]=hash(capturedProfileRecords[i]);}}
    if(taskProviders&&options.taskDebug){auto base=std::filesystem::path(library.taskProviderPath).parent_path();input["task_debug_catalog_path"]=(base/providers[i].debugging->catalogFile).string();input["task_debug_catalog_hash"]=hash(capturedDebugCatalogRecords[i]);input["task_debug_sources_path"]=(base/providers[i].debugging->sourceUnionFile).string();input["task_debug_sources_hash"]=hash(capturedDebugSourceRecords[i]);}
    libraryInputs.push_back(std::move(input));
  }
  auto buildRoot=std::filesystem::absolute(directory);
  auto sourcePaths=[&](const std::string &module,const std::string &source){
    auto sourceKey=hash(json(llvm::json::Object{{"schema","nex.native-source/2"},{"module",module},{"source",source}},false));
    auto projection=(buildRoot/"source-cache"/sourceKey/"source.nex").string();
    auto anchor=(buildRoot/"source-anchors"/hash(json(llvm::json::Array{"nex.native-source-anchor/2",module},false))/"source.nex").string();
    return std::pair{projection,anchor};
  };
  std::map<std::string,llvm::json::Object> taskDebugFunctions;
  llvm::json::Array debugRegistry;std::string taskDebugHash;
  if(options.taskDebug&&!taskProviders){
    if(names.size()>nexrt::maximumTaskDebugCodes)throw Error("E_DEBUG_INIT","task debugger code table exceeds its bound");
    size_t totalPoints=0,totalBindings=0,totalVisible=0,textBytes=0;
    auto text=[&](const std::string &value){if(value.size()+1>nexrt::maximumTaskDebugTextBytes-textBytes)throw Error("E_DEBUG_INIT","task debugger text exceeds its bound");textBytes+=value.size()+1;};
    for(const auto &name:names){
      const auto &function=p.function(name);auto module=p.units.contains(function.unit)?p.units.at(function.unit).module:p.module;
      auto source=p.units.contains(function.unit)?p.units.at(function.unit).source:p.source;
      auto file=sourcePaths(module,source).second;
      auto metadata=taskDebugFunctionMetadata(p,function,file);metadata["site_id"]=taskDebugFunctions.size()+1;
      auto points=metadata.getArray("points"),bindings=metadata.getArray("bindings");
      totalPoints+=points->size();totalBindings+=bindings->size();
      auto content=hash(p.definition(function)),canonicalHash=hash(json(canonical(function),false));
      for(const auto &value:{name,file,content,canonicalHash})text(value);
      for(const auto &value:*points){const auto &point=*value.getAsObject();totalVisible+=point.getArray("visible")->size();text(point.getString("site")->str());}
      for(const auto &value:*bindings){const auto &binding=*value.getAsObject();text(binding.getString("name")->str());text(binding.getString("type")->str());}
      if(totalPoints>nexrt::maximumTaskDebugPoints||totalBindings>nexrt::maximumTaskDebugBindings||totalVisible>nexrt::maximumTaskDebugVisibleBindings)
        throw Error("E_DEBUG_INIT","task debugger source table exceeds its bound",function.span);
      debugRegistry.push_back(llvm::json::Object{{"name",name},{"function_hash",canonicalHash},{"function_source_hash",content},{"task_debug",llvm::json::Object(metadata)}});
      taskDebugFunctions.emplace(name,std::move(metadata));
    }
    auto bytes=json(llvm::json::Value(std::move(debugRegistry)),false);
    auto storage=names.size()*sizeof(nexrt::TaskDebugCodeSite)+totalPoints*sizeof(nexrt::TaskDebugPoint)+totalBindings*sizeof(nexrt::TaskDebugBinding)+totalVisible*sizeof(int64_t)+textBytes;
    if(storage>nexrt::maximumTaskDebugMetadataBytes||bytes.size()>nexrt::maximumTaskDebugMetadataBytes)throw Error("E_DEBUG_INIT","task debugger metadata exceeds its storage bound");
    taskDebugHash=hash(bytes);
  }
  llvm::json::Array exportInputs;for(const auto &entry:options.libraryExports)exportInputs.push_back(entry);
  llvm::json::Array plannedImports;for(const auto &name:options.taskImportedFunctions)plannedImports.push_back(name);
  std::string linkageIdentity=json(llvm::json::Object{{"static_task_abi",taskMode==NativeTaskLinkageMode::Static},{"task_linkage_mode",taskMode==NativeTaskLinkageMode::SharedFixed?"shared-fixed":taskMode==NativeTaskLinkageMode::Static?"static":"none"},{"task_component",options.taskComponent},{"task_imports",std::move(plannedImports)},{"task_limits",taskLimitsJSON(options.taskLimits,tasks)},{"task_file_reads",taskFileReads},{"task_file_writes",taskFileWrites},{"task_execution_abi",tasks?taskExecutionABI:0},{"task_debug",options.taskDebug},{"task_debug_abi",options.taskDebug?int64_t(taskProviders?nexrt::taskDebugProviderCatalogABI:nexrt::taskDebugCatalogABI):0},{"task_debug_metadata_hash",taskDebugHash},{"task_limits_specified",options.taskLimitsSpecified},{"project_library_abi",options.projectLibraryABI},{"position_independent",options.positionIndependent},{"deferred_link",options.deferredLink},{"functions_only",options.functionsOnly},{"code_only",options.codeOnlyLibrary},{"exports",std::move(exportInputs)},{"libraries",llvm::json::Array(libraryInputs)}},false);
  std::string profileCatalogText;NativeTaskProfileCatalog pendingProfileCatalog;
  if(taskProviders&&profiling){
    auto &catalog=pendingProfileCatalog;catalog.mode=taskMode;catalog.artifact=taskMode==NativeTaskLinkageMode::SharedFixed?NativeTaskArtifactKind::PicStage:options.libraryEntry?NativeTaskArtifactKind::CodeArchive:NativeTaskArtifactKind::Application;
    if(!options.libraryEntry&&taskMode==NativeTaskLinkageMode::Static)catalog.ownerImage=options.taskComponent;
    NativeTaskProfileRegistry local;local.component=options.taskComponent;local.accessor=nativeTaskProfileRegistryAccessor(options.taskComponent);local.ownerImage=catalog.ownerImage;
    for(const auto &name:names)if(!importedDefinitions.contains(name)){const auto &f=p.function(name);const auto *unit=p.units.contains(f.unit)?&p.units.at(f.unit):nullptr;const auto &source=unit?unit->source:p.source;local.sites.push_back({name,hash(json(canonical(f),false)),hash(p.definition(f)),hash(source),sourcePaths(unit?unit->module:p.module,source).second,checkedContracts.at(name),int64_t(f.span.line)});}
    catalog.registries.push_back(std::move(local));
    if(!options.libraryEntry&&taskMode==NativeTaskLinkageMode::Static)for(const auto &imported:importedProfileCatalogs)for(auto registry:imported.registries){registry.ownerImage=options.taskComponent;catalog.registries.push_back(std::move(registry));}
    std::sort(catalog.registries.begin(),catalog.registries.end(),[](const auto &a,const auto &b){return a.component<b.component;});(void)nativeTaskProfileInfo(catalog);
    profileCatalogText=json(nativeTaskProfileCatalogJSON(catalog))+"\n";linkageIdentity+=":task-profile-catalog="+hash(profileCatalogText);
  }
  NativeTaskDebugCatalog pendingDebugCatalog;NativeTaskDebugSourceUnion pendingDebugSources;std::string debugCatalogText,debugSourcesText;
  if(taskProviders&&options.taskDebug){
    auto &catalog=pendingDebugCatalog;catalog.mode=taskMode;catalog.artifact=taskMode==NativeTaskLinkageMode::SharedFixed?NativeTaskArtifactKind::PicStage:options.libraryEntry?NativeTaskArtifactKind::CodeArchive:NativeTaskArtifactKind::Application;
    if(!options.libraryEntry&&taskMode==NativeTaskLinkageMode::Static)catalog.ownerImage=options.taskComponent;
    auto &sources=pendingDebugSources;sources.mode=catalog.mode;sources.artifact=catalog.artifact;sources.ownerImage=catalog.ownerImage;
    NativeTaskDebugRegistry registry;registry.component=options.taskComponent;registry.accessor=nativeTaskDebugRegistryAccessor(options.taskComponent);registry.ownerImage=catalog.ownerImage;
    NativeTaskDebugSourceComponent source;source.component=options.taskComponent;source.ownerImage=catalog.ownerImage;source.entry=p.function(options.entry).name;source.exports=options.libraryExports;std::sort(source.exports.begin(),source.exports.end());source.exports.erase(std::unique(source.exports.begin(),source.exports.end()),source.exports.end());source.language=programLanguage(p);source.revision=revision(p);source.sourceHash=hash(json(sourceBundle(p),false));source.bundleFile="debugger/components/"+options.taskComponent+"/source-bundle.json";
    auto bundle=json(sourceBundle(p))+"\n";source.bundleHash=hash(bundle);if(!pendingDebugBundles.emplace(options.taskComponent,std::move(bundle)).second)throw Error("E_TASK_PROVIDER","duplicate task debugger source component");
    for(const auto &name:names)if(!importedDefinitions.contains(name)){const auto &f=p.function(name);const auto *unit=p.units.contains(f.unit)?&p.units.at(f.unit):nullptr;const auto &text=unit?unit->source:p.source;auto path=sourcePaths(unit?unit->module:p.module,text).second;
      NativeTaskDebugDefinition definition{name,hash(json(canonical(f),false)),hash(p.definition(f)),hash(text),path,checkedContracts.at(name),int64_t(f.span.line),tasks};
      if(tasks){auto metadata=taskDebugFunctionMetadata(p,f,path);taskDebugFunctions.emplace(name,llvm::json::Object(metadata));registry.codes.push_back({name,definition.functionHash,definition.functionSourceHash,definition.sourceUnitHash,path,definition.contract,std::move(metadata)});}source.definitions.push_back(std::move(definition));
    }
    catalog.registries.push_back(std::move(registry));sources.components.push_back(std::move(source));
    if(!options.libraryEntry&&taskMode==NativeTaskLinkageMode::Static){for(const auto &imported:importedDebugCatalogs)for(auto registry:imported.registries){registry.ownerImage=options.taskComponent;catalog.registries.push_back(std::move(registry));}for(const auto &imported:importedDebugSources)for(auto source:imported.components){source.ownerImage=options.taskComponent;sources.components.push_back(std::move(source));}}
    std::sort(catalog.registries.begin(),catalog.registries.end(),[](const auto &a,const auto &b){return a.component<b.component;});std::sort(sources.components.begin(),sources.components.end(),[](const auto &a,const auto &b){return a.component<b.component;});
    // A PIC/code archive describes its own physical definitions. Imported
    // bundles were checked above, but belong to the provider images rather
    // than this stage. A static application instead merged those registries
    // and must retain their bundles too. Keep the strict source-union reader
    // bound to exactly the catalog that this artifact actually publishes.
    std::map<std::string,std::string> selectedDebugBundles;
    for(const auto &source:sources.components){
      auto bundle=pendingDebugBundles.find(source.component);
      if(bundle==pendingDebugBundles.end())throw Error("E_TASK_PROVIDER","missing task debugger component source bundle");
      selectedDebugBundles.emplace(source.component,bundle->second);
    }
    pendingDebugBundles=std::move(selectedDebugBundles);
    (void)nativeTaskDebugInfo(catalog,sources);(void)validateNativeTaskDebugSources(catalog,sources,pendingDebugBundles);
    debugCatalogText=json(nativeTaskDebugCatalogJSON(catalog))+"\n";debugSourcesText=json(nativeTaskDebugSourceUnionJSON(sources))+"\n";taskDebugHash=nativeTaskDebugMetadataHash(catalog,sources);linkageIdentity+=":task-debug-catalog="+hash(debugCatalogText)+":task-debug-sources="+hash(debugSourcesText)+":task-debug-metadata="+taskDebugHash;
  }
  // Only final host executables may inherit opt-in local tuning. Archive ABI,
  // profiling/debug builds and cross compilation retain their selected settings.
  const auto lto=environment("NEX_NATIVE_LTO");
  const auto pgo=environment("NEX_NATIVE_PGO");
  if(options.standalone&&pgo=="generate")
    throw Error("E_OPTION","--standalone cannot generate external profiling data");
  const auto cpu=environment("NEX_NATIVE_CPU");
  const auto level=environment("NEX_NATIVE_OPT");
  const bool tuned=!lto.empty() || !pgo.empty() || !cpu.empty() || !level.empty();
  std::string tuning,profileBytes,profileDigest;
  std::vector<std::string> compileTuning,linkTuning;
  if(tuned){
    if(options.profile!="release" || objectArchive || options.functionsOnly ||
       !toolchain.hostCompatible || options.projectLibraryABI || taskProviders ||
       !(driverABI.isMacOSX() || driverABI.isOSLinux()) ||
       identity.output.find("clang")==std::string::npos)
      throw Error("E_OPTION","native tuning requires a final release build with host Clang on Linux or macOS");
    if(!level.empty() && level!="2" && level!="3")
      throw Error("E_OPTION","NEX_NATIVE_OPT must be 2 or 3");
    if(!cpu.empty()){
      if(cpu!="native")throw Error("E_OPTION","NEX_NATIVE_CPU must be native");
      compileTuning.push_back(driverABI.getArch()==llvm::Triple::aarch64?"-mcpu=native":"-march=native");
    }
    if(!lto.empty()){
      if(lto!="thin" && lto!="full")throw Error("E_OPTION","NEX_NATIVE_LTO must be thin or full");
      compileTuning.push_back("-flto="+lto);
      linkTuning.push_back("-flto="+lto);
    }
    if(pgo=="generate"){
      compileTuning.push_back("-fprofile-generate");
      linkTuning.push_back("-fprofile-generate");
    }else if(!pgo.empty()){
      if(!std::filesystem::path(pgo).is_absolute() || !std::filesystem::is_regular_file(pgo))
        throw Error("E_OPTION","NEX_NATIVE_PGO must be generate or an absolute path to a merged .profdata file");
      profileBytes=readFile(pgo);
      if(profileBytes.empty())throw Error("E_OPTION","empty PGO profile");
      profileDigest=llvm::toHex(llvm::SHA256::hash(llvm::arrayRefFromStringRef(profileBytes)),true);
    }
    tuning=json(llvm::json::Object{{"schema","nex.native-tuning/1"},{"lto",lto},
      {"level",level.empty()?"2":level},{"cpu",cpu},
      {"host_cpu",cpu.empty()?std::string():llvm::sys::getHostCPUName().str()},
      {"profile_sha256",profileDigest},
      {"pgo",pgo.empty()?"off":pgo=="generate"?"generate":"use"}},false);
  }
  std::filesystem::path sharedRuntime;
  if(auto selected=std::getenv("NEX_RUNTIME_CACHE_DIR");selected&&*selected){
    std::filesystem::path requested(selected);
    if(!requested.is_absolute())throw Error("E_OPTION","NEX_RUNTIME_CACHE_DIR must be an absolute directory");
    // Only ordinary Release host builds. Archived/overridden resources and
    // foreign catalogue packaging keep their independent, local projections.
    bool injectedInputs=false;
    for(auto name:{"CPATH","CPLUS_INCLUDE_PATH","C_INCLUDE_PATH","OBJC_INCLUDE_PATH","CCC_OVERRIDE_OPTIONS",
                   "COMPILER_PATH","GCC_EXEC_PREFIX","CLANG_CONFIG_FILE_USER_DIR","CLANG_CONFIG_FILE_SYSTEM_DIR"})
      if(auto value=std::getenv(name);value&&*value)injectedInputs=true;
    if(!tuned&&!injectedInputs&&options.profile=="release"&&toolchain.hostCompatible&&!windows&&!options.taskDebug&&
       !options.deferredLink&&!options.codeOnlyLibrary&&options.foreignCatalogue.empty()&&
       options.toolchain.empty()&&!std::getenv("NEX_CLANG")&&!std::getenv("NEX_RESOURCE_DIR")&&
       identity.output.find("clang")!=std::string::npos)
      sharedRuntime=std::filesystem::weakly_canonical(requested)/"nex-runtime-v1";
  }
  std::string key=hash(revision(p)+json(sourceBundle(p),false)+p.path+options.profile+target+toolchain.identity+toolchainFingerprint+compilerTarget+dataLayout+options.entry+std::to_string(options.libraryEntry)+std::to_string(server)+NEX_BUILD_ID+LLVM_VERSION_STRING+compiler+identity.output+runtimeIdentity+hash(formatter)+hash(dapAdapter)+environment("SDKROOT")+environment("MACOSX_DEPLOYMENT_TARGET")+linkageIdentity);
  if(tuned)key=hash(key+tuning);
  if(!sharedRuntime.empty())key=hash(key+sharedRuntime.string());
  auto folder=std::filesystem::absolute(std::filesystem::path(directory)/key);
  // The linkage key pins the original checked inputs. Profile reports and
  // retained receipts inspect the closed, byte-identical captured frontier.
  // Leave historical unprofiled inventory path semantics unchanged.
  if(taskProviders&&profiling)for(size_t i=0;i<libraryInputs.size();++i){auto &input=*libraryInputs[i].getAsObject();auto prefix=folder/"libraries"/std::to_string(i);input["path"]=prefix.string()+".a";input["task_provider_path"]=prefix.string()+".task-provider.json";input["task_profile_catalog_path"]=prefix.string()+".task-profile-catalog.json";}
  if(taskProviders&&options.taskDebug)for(size_t i=0;i<libraryInputs.size();++i){auto &input=*libraryInputs[i].getAsObject();auto prefix=folder/"libraries"/std::to_string(i);input["path"]=prefix.string()+".a";input["task_provider_path"]=prefix.string()+".task-provider.json";input["task_debug_catalog_path"]=prefix.string()+".task-debug-catalog.json";input["task_debug_sources_path"]=prefix.string()+".task-debug-sources.json";}
  auto plan=std::move(checkedPlan);
  BuildResult result{(folder/(options.deferredLink?"objects.a":options.libraryEntry?"libnex.a":windows?"app.exe":"app")).string(),(folder/"program.mlir").string(),(folder/"program.ll").string(),key,false,(options.standalone||notices.empty())?"":(folder/"THIRD_PARTY_NOTICES.txt").string(),(folder/"compilation.json").string(),0,0,target,compilerTarget,toolchain.hostCompatible,0,0,false,{},{}};
  result.profileCatalog=std::move(pendingProfileCatalog);result.debugCatalog=std::move(pendingDebugCatalog);result.debugSources=std::move(pendingDebugSources);result.debugSourceBundles=std::move(pendingDebugBundles);
  result.foreignCalls=foreign;
  result.parallelCalls=parallel;
  auto snapshot=p;
  llvm::json::Array debugSources,debugFunctions,heapTypes,debugSourceMap;std::set<std::string> debugTypes;
  OperationIndex operationIndex;
  std::map<std::string,std::string> debugAnchors;
  std::function<void(Type)> collectType=[&](Type type){
    if(!type.heap()||!debugTypes.insert(typeName(type)).second)return;
    heapTypes.push_back(typeName(type));
    if(type.element)collectType(*type.element);
    if(type.kind==Type::Function)for(const auto &argument:type.arguments)collectType(argument);
    if(type.kind==Type::Record)for(auto field:p.structure(type.name).members())collectType(field->type);
  };
  std::function<void(const std::vector<S>&)> collectLocals=[&](const auto &body){for(auto s:body){collectType(s->type);childBlocks(s,collectLocals);}};
  for(const auto &f:p.functions)if(names.contains(f.name)){
    collectType(f.result);for(const auto &param:f.params)collectType(param.type);for(const auto &capture:f.captures)collectType(capture.type);collectLocals(f.body);
    auto operations=operationTree(p,f);for(const auto &operation:operations)if(operation.ast)operationIndex[operation.ast]=operation.site;
    auto function=llvm::json::Object{{"name",f.name},{"function_hash",hash(json(canonical(f),false))},{"function_source_hash",hash(p.definition(f))},{"native_symbol",nativeSymbol(f.name)+(tasks&&(supportsSourceExceptionTasks(p)||f.effects.contains("task"))?"__task_step":"")},{"callable_symbol",tasks&&(supportsSourceExceptionTasks(p)||f.effects.contains("task"))?"":f.closure||callableTargets.contains(f.name)?closureSymbol(f):""},{"task_continuation_symbol",tasks?nativeSymbol(f.name)+"__task_step":""},{"operation_sites",operationSites(f,operations)}};
    if(options.taskDebug&&taskDebugFunctions.contains(f.name))function["task_debug"]=llvm::json::Object(taskDebugFunctions.at(f.name));
    debugFunctions.push_back(std::move(function));
  }
  for(auto &[unitKey,unit]:snapshot.units){
    auto [projection,anchor]=sourcePaths(unit.module,unit.source);
    auto original=unit.path;unit.path=projection;
    if(unitKey==snapshot.entryUnit)snapshot.path=unit.path;
    debugAnchors[unitKey]=anchor;
    debugSourceMap.push_back(llvm::json::Array{std::filesystem::path(anchor).parent_path().string(),std::filesystem::path(unit.path).parent_path().string()});
    debugSources.push_back(llvm::json::Object{{"original",original},{"projection",unit.path},{"debug_path",anchor},{"hash",hash(unit.source)}});
  }
  if(snapshot.units.empty()){
    auto [projection,anchor]=sourcePaths(p.module,p.source);
    snapshot.path=projection;debugAnchors[""]=anchor;
    debugSourceMap.push_back(llvm::json::Array{std::filesystem::path(debugAnchors.at("")).parent_path().string(),std::filesystem::path(snapshot.path).parent_path().string()});
    debugSources.push_back(llvm::json::Object{{"original",p.path},{"projection",snapshot.path},{"debug_path",debugAnchors.at("")},{"hash",hash(p.source)}});
  }
  // Objects refer to stable virtual paths. A session maps these paths to its
  // immutable complete sources, so sibling edits need not invalidate DWARF.
  auto codeSnapshot=snapshot;
  for(auto &[unitKey,unit]:codeSnapshot.units)unit.path=debugAnchors.at(unitKey);
  codeSnapshot.path=debugAnchors.at(snapshot.units.empty()?"":snapshot.entryUnit);
  auto nativeSeed=json(llvm::json::Object{{"schema","nex.native-toolchain/1"},{"compiler_build",NEX_BUILD_ID},{"llvm",LLVM_VERSION_STRING},
    {"position_independent",options.positionIndependent},{"parallel_call_scopes",parallel||options.projectLibraryABI||tasks},{"task_continuations",tasks},{"task_profiling",tasks&&profiling},{"task_debug",options.taskDebug},{"task_debug_metadata_hash",taskDebugHash},{"task_debug_abi",options.taskDebug?int64_t(taskProviders?nexrt::taskDebugProviderCatalogABI:nexrt::taskDebugCatalogABI):0},{"task_limits",taskLimitsJSON(options.taskLimits,tasks)},{"task_file_reads",taskFileReads},{"task_file_writes",taskFileWrites},{"task_execution_abi",tasks?taskExecutionABI:0},{"toolchain_fingerprint",toolchainFingerprint},{"compiler",compiler},{"compiler_identity",identity.output},{"compiler_target",compilerTarget},{"data_layout",dataLayout},{"profile",options.profile},{"target",target},{"host",host},{"host_compatible",toolchain.hostCompatible},{"toolchain_inputs",toolchain.identity},
    {"sdkroot",environment("SDKROOT")},{"deployment",environment("MACOSX_DEPLOYMENT_TARGET")}},false);
  if(tuned)nativeSeed+=tuning;
  if(options.standalone)nativeSeed+=":standalone/1";
  std::string coreABI;for(const auto &file:{"runtime.cpp","nex_clocks.h","nex_sdk_console.h","nex_sdk_float.h","nex_nms.h","nex_host.h","nex_source_error.h","nex_value.h","nex_value_owner.h","nex_bytes.h","nex_reduce.h","nex_file_resource.h","nex_resource.h","nex_external_resource.h","nex_resource_executor.h","nex_resource_region.h","nex_error.h","nex_float.h","nex_io.h","nex_platform.h","nex_profile.h"})coreABI+=file+hash(runtimeFiles.at(file));
  // Contracts028 is an independently versioned source cohort, even though
  // its lowered checks reuse the typed source/task ABI7 packet representation.
  if(p.sourceLanguage==SourceLanguage::References030)coreABI+=":source_language=0.30";else if(p.sourceLanguage==SourceLanguage::Contracts029)coreABI+=":source_language=0.29";else if(p.sourceLanguage==SourceLanguage::Contracts028)coreABI+=":source_language=0.28";
  if(p.sourceLanguage==SourceLanguage::References030)for(const auto *file:{"nex_cells.cpp","nex_cells.h","nex_cell_host.cpp","nex_cell_host.h","nex_storage.h","nex_storage_ops.h"})coreABI+=file+hash(runtimeFiles.at(file));
  result.libraryABI=hash(nativeSeed+coreABI+(tasks?runtimeIdentity:std::string()));
  if(taskProviders){
    std::string cohort=coreABI;for(const auto &file:taskCohortFiles)cohort+=file+hash(runtimeFiles.at(file));if(profiling)for(const auto &[file,data]:runtimeFiles)if(file=="nex_profile.cpp"||file=="nex_task_profile.cpp"||file=="nex_task_profile.h"||file.starts_with("third_party/tracy/"))cohort+=file+hash(data);if(profiling)cohort+=":instrumentation=task-profile/1:registry=1";if(options.taskDebug){for(const auto &file:{"nex_task_debug.h","nex_task_debug_site.h","nex_task_debug.cpp"})cohort+=file+hash(runtimeFiles.at(file));cohort+=":instrumentation=task-debug/1:registry=1:catalog=2";}
    result.libraryABI=hash(json(llvm::json::Object{{"schema",taskMode==NativeTaskLinkageMode::SharedFixed?(options.taskDebug?"nex.shared-task-cohort/3":profiling?"nex.shared-task-cohort/2":"nex.shared-task-cohort/1"):(options.taskDebug?"nex.static-task-cohort/3":profiling?"nex.static-task-cohort/2":"nex.static-task-cohort/1")},{"compiler_build",NEX_BUILD_ID},{"llvm",LLVM_VERSION_STRING},{"compiler",compiler},{"compiler_identity",identity.output},{"target",target},{"compiler_target",compilerTarget},{"data_layout",dataLayout},{"toolchain_inputs",toolchain.identity},{"toolchain_fingerprint",toolchainFingerprint},{"sdkroot",environment("SDKROOT")},{"deployment",environment("MACOSX_DEPLOYMENT_TARGET")},{"execution_abi",taskExecutionABI},{"runtime",hash(cohort)}},false));
  }
  for(const auto &library:options.libraries)if(library.abi!=result.libraryABI)throw Error("E_PROJECT_ABI","native dependency target/toolchain/runtime ABI differs: "+library.path);
  std::set<std::string> localNames=names;
  for(const auto &unit:plan.units){
    auto contract=llvm::json::parse(unit.contract);if(!contract)throw Error("E_INTERNAL","invalid native contract");
    // A physical package alias may spell the same checked source unit differently.
    contract->getAsObject()->erase("unit");auto digest=hash(json(*contract,false));
    result.functionContracts[unit.identity]=digest;
    if(auto found=externalContracts.find(unit.identity);found!=externalContracts.end()&&(!taskProviders||importedDefinitions.contains(unit.identity))){
      if(found->second!=digest)throw Error("E_PROJECT_ABI","native dependency function/type context differs: "+unit.identity);
      localNames.erase(unit.identity);
    }
  }
  std::erase_if(plan.units,[&](const auto &unit){return !localNames.contains(unit.identity);});
  std::set<std::string> taskExportNames;
  std::string taskProviderText;
  if(taskProviders){
    auto &info=result.taskProvider;info.enabled=true;info.managedReferences=options.managedTaskABI;info.mode=taskMode;info.artifact=taskMode==NativeTaskLinkageMode::SharedFixed?NativeTaskArtifactKind::PicStage:NativeTaskArtifactKind::CodeArchive;info.codeOnly=taskMode==NativeTaskLinkageMode::SharedFixed||options.codeOnlyLibrary;info.component=options.taskComponent;info.cohort=result.libraryABI;info.language=programLanguage(p);info.definitions=localNames;info.taskFileReads=taskFileReads;info.taskFileWrites=taskFileWrites;info.taskFileStreams=taskFiles.streams;
    auto exports=options.libraryExports;if(options.libraryEntry)exports.push_back(options.entry);
    for(const auto &entry:exports){const auto &f=p.function(entry);if(f.effects.contains("task")||supportsSourceExceptionTasks(p)){
      if(!localNames.contains(f.name))throw Error("E_TASK_PROVIDER","a task export must be physically owned by this component: "+f.name,f.span);
      auto surface=nativeTaskExportInterface(p,f.name,result.functionContracts.at(f.name));if(taskFileReads)surface.requirements|=nexrt::taskCodeImageFileRead;if(taskFileWrites)surface.requirements|=nexrt::taskCodeImageFileWrite;if(taskFiles.streams)surface.requirements|=nexrt::taskCodeImageFileStream;
      info.exports[f.name]=surface;taskExportNames.insert(f.name);
    }}
    if(taskMode==NativeTaskLinkageMode::SharedFixed){for(const auto &name:localNames)info.definitionOwners[name]=options.taskComponent;info.componentFileReads[options.taskComponent]=taskFileReads;if(supportsTaskFileWrites(p))info.componentFileWrites[options.taskComponent]=taskFileWrites;if(supportsTaskFileStreams(p))info.componentFileStreams[options.taskComponent]=taskFiles.streams;}
    if(profiling)info.profiling=nativeTaskProfileInfo(result.profileCatalog);
    if(options.taskDebug)info.debugging=nativeTaskDebugInfo(result.debugCatalog,result.debugSources);
    taskProviderText=json(nativeTaskProviderJSON(info))+"\n";result.taskProviderFile=(folder/"task-provider.json").string();result.taskProviderDigest=hash(taskProviderText);
  }
  if(taskMode==NativeTaskLinkageMode::SharedFixed&&!options.libraryEntry){
    result.taskApplication={true,p.function(options.entry).name,nativeSymbol(p.function(options.entry).name)+"__task_code_address",options.taskLimits,taskFileReads,taskFileWrites,taskExecutionABI,taskFiles.streams};
  }
  if(tasks){
    NativeUnit image;image.identity=p.function(options.entry).name;image.unit=p.function(options.entry).unit;image.module=p.module;image.functions=localNames;
    llvm::json::Array contracts,sources;
    for(const auto &unit:plan.units){contracts.push_back(unit.contract);sources.push_back(unit.source);image.wire|=unit.wire;image.storage|=unit.storage;image.files|=unit.files;image.foreign|=unit.foreign;}
    image.contract=json(llvm::json::Object{{"schema",taskProviders?"nex.native-task-component/1":"nex.native-task-image/1"},{"component",options.taskComponent},{"language",programLanguage(p)},{"units",std::move(contracts)}},false);
    image.source=json(std::move(sources),false);plan.units={std::move(image)};
  }
  // An invocation-local cell does not install a host request or a callback.
  // Keep its lifetime and quotas under ApplicationScope without penalizing
  // unrelated loops. Library, request and task paths keep their own guards.
  // This entry has no host request, imported code, worker or foreign callback.
  // Never share its units with an embedding host: they rely on the entry guard
  // and have no request budget to poll. All other contexts keep checked helpers.
  const bool numericApplication=options.profile=="release" && !tasks && !parallel &&
    !foreign && !server && !options.libraryEntry && !options.functionsOnly &&
    !options.deferredLink && options.libraries.empty() && !options.projectLibraryABI &&
    (configuredABI.isMacOSX() || configuredABI.isOSLinux() || windows) &&
    (configuredABI.getArch()==llvm::Triple::aarch64 || configuredABI.getArch()==llvm::Triple::x86_64);
  const bool mixed=!numericApplication && options.profile=="release" && !profiling &&
    !options.taskDebug && !options.libraryEntry && !options.functionsOnly && !options.deferredLink &&
    !options.projectLibraryABI && !taskProviders && options.libraries.empty() &&
    (configuredABI.isMacOSX() || configuredABI.isOSLinux() || windows) &&
    (configuredABI.getArch()==llvm::Triple::aarch64 || configuredABI.getArch()==llvm::Triple::x86_64);
  auto pinned=[&](const std::string &unit,const std::string &digest){
    return (numericApplication || mixed) && !profiling && p.units.contains(unit) &&
      llvm::toHex(llvm::SHA256::hash(llvm::arrayRefFromStringRef(p.units.at(unit).source)),true)==digest;
  };
  const bool standardSort=pinned("@std/list.nex","04be7257ced138fc83cb67cb9c220eac8ded09ccdfaa2a71861a02dda3beb63a");
  const bool standardRound=pinned("@std/float_math.nex","c7cf0cdf52bb6d3297e1ea9fb9336e8fe027abac94507e0047089f5556be8744");
  const bool standardNms=standardSort && standardRound &&
    pinned("@std/nms.nex","389ab3932c79ead14b614ffa02881c6413632d173580f6ae10c6bba3ddd4afb0");
  ScopedKernels scoped;
  scoped.directMapping=numericApplication &&
    pinned("@std/mapped.nex","4d23f8d2d6ca3d6f2b0eec55d88f88ec0334bd997369096e23c239b0be6d0729");
  scoped.localWindows=scoped.directMapping;
  scoped.directClock=(numericApplication || (mixed && !tasks && !server)) && pinned("@std/time.nex","5a74ef12498b0a7baa65da08b418b4f50a42a164d1bc0f6d82acdf0dc5bdab9f");
  scoped.directAffine=numericApplication &&
    pinned("@std/dense.nex","322f308b5ed4d8f6fd44ac3e87f7e77b9c79399d543abc30c5aa28b3c06b5148");
  scoped.directStorage=numericApplication && managedCells &&
    pinned("@std/storage.nex","0eec7644c92a01460d21721ca24b17a6d10a779ac1a9433ab7a26348700e1f5d");
  scoped.privateCollections=numericApplication && managedCells &&
    pinned("@std/mutable.nex","2df45af2844e9aef5885e11b1641430d60762d41d293b0a73507a17f21f30fef") &&
    pinned("@std/hash_map.nex","3c2a3a4bfe332ee7824bfda5cee153fa5c444f498f76e0a18940c89dee377b6e");
  if(scoped.directStorage || scoped.privateCollections)
    scoped.helperPlans=local_collections::boundedHelpers(p,p.function(options.entry),scoped.privateCollections,scoped.directStorage);
  if(mixed){
    scoped.nms=standardNms;
    scoped.localValues=true;
    for(const auto &name:localNames)
      if(scoped.select(p.function(name)) || scopedArithmetic(p.function(name)))scoped.arithmetic.insert(name);
  }
  std::map<std::string,FloatSelector> selectors;
  std::set<std::string> packed;
  if(numericApplication && !profiling){
    const auto &entry=p.function(options.entry);
    for(const auto &f:p.functions)
      if(localNames.contains(f.name) && !callableTargets.contains(f.name) &&
         f.name!=entry.name && numericCallee(p,f))packed.insert(f.name);
  }
  if(numericApplication)for(const auto &function:p.functions)
    if(localNames.contains(function.name))if(auto value=floatSelector(function))
      selectors.emplace(function.name,*value);
  ArrayReaders readers;
  if(numericApplication && !profiling)for(const auto &name:localNames){
    auto alias=arrayReader(p,p.function(name),packed);
    if(!alias.empty())readers[name]=std::move(alias);
  }
  RecordPlan records;
  std::set<std::string> leaves;
  std::map<std::string,std::string> leafKeys;
  std::vector<std::set<std::string>> inlineBodies(plan.units.size());
  if(numericApplication && !profiling && localNames.size()<=256){
    NumericParents parents;
    for(const auto &name:localNames)
      for(const auto &dep:p.function(name).dependencies)parents[dep].push_back(name);
    for(const auto &unit:plan.units){
      if(!localNames.contains(unit.identity) || callableTargets.contains(unit.identity) ||
         unit.identity==p.function(options.entry).name)continue;
      const auto &f=p.function(unit.identity);
      if(f.foreign || f.exported || f.closure || f.test || f.sourceRequires || f.sourceEnsures ||
         !f.effects.empty() || f.params.size()>8)continue;
      if(scalarFactory(p,f,selectors,standardRound) &&
         boundedNumericGraph(p,parents,callableTargets,f.name)){
        records.outputs[f.name]=numericWords(p,f.result);
        if(f.params.size()==1 && f.params[0].type.kind==Type::Record &&
           onlyRecordReads(p,f,f.params[0].name,nullptr,{}))records.views.insert(f.name);
        leafKeys[f.name]=hash(unit.contract)+hash(unit.source);
      }else if(readers.contains(f.name) && !f.result.heap() && f.params.size()>=2 &&
               f.params[1].type.kind==Type::Record && numericWords(p,f.params[1].type) &&
               std::none_of(f.params.begin()+2,f.params.end(),[](const Param &a){return a.type.heap();}) &&
               projectedOnly(f.body,f.params[1].name,packed)){
        records.probes.insert(f.name);
      }
    }
    for(const auto &unit:plan.units)if(packed.contains(unit.identity) &&
        numericLeaf(p.function(unit.identity),selectors) &&
        boundedNumericGraph(p,parents,callableTargets,unit.identity)){
      leaves.insert(unit.identity);
      leafKeys[unit.identity]=hash(unit.contract)+hash(unit.source);
    }
    for(size_t i=0;i<plan.units.size();++i){
      const auto &unit=plan.units[i];
      for(const auto &name:unit.functions)for(const auto &dep:p.function(name).dependencies)
        if(leafKeys.contains(dep) && p.function(dep).unit==unit.unit && inlineBodies[i].size()<8)
          inlineBodies[i].insert(dep);
    }
  }
  std::vector<std::string> unitKeys;std::vector<llvm::json::Value> unitInputs;std::vector<NativeArtifact> unitArtifacts(plan.units.size());
  bool nativeIntact=true;std::set<std::string> sourceUnits,compiledSourceUnits;
  if(tasks)for(const auto &name:names)sourceUnits.insert(p.function(name).unit);
  for(size_t i=0;i<plan.units.size();++i){
    const auto &unit=plan.units[i];auto source=codeSnapshot.units.contains(unit.unit)?codeSnapshot.units.at(unit.unit).path:codeSnapshot.path;sourceUnits.insert(unit.unit);
    std::string runtimeABI;
    for(const auto &file:{"runtime.cpp","nex_clocks.h","nex_sdk_console.h","nex_sdk_float.h","nex_nms.h","nex_value.h","nex_value_owner.h","nex_bytes.h","nex_reduce.h","nex_file_resource.h","nex_resource.h","nex_external_resource.h","nex_resource_executor.h","nex_resource_region.h","nex_error.h","nex_float.h","third_party/dragonbox/dragonbox.h","nex_host.h","nex_source_error.h","nex_io.h","nex_platform.h","nex_profile.h"})runtimeABI+=file+hash(runtimeFiles.at(file));
    if(profiling)runtimeABI+="nex_profile.cpp"+hash(runtimeFiles.at("nex_profile.cpp"));
    if(p.sourceLanguage==SourceLanguage::References030)for(const auto *file:{"nex_cells.cpp","nex_cells.h","nex_cell_host.cpp","nex_cell_host.h","nex_storage.h","nex_storage_ops.h"})runtimeABI+=file+hash(runtimeFiles.at(file));
    if(unit.wire)for(const auto &file:{"wire_runtime.cpp","nex_json.h"})runtimeABI+=file+hash(runtimeFiles.at(file));
    if(unit.storage)runtimeABI+="store_runtime.cpp"+hash(runtimeFiles.at("store_runtime.cpp"));
    if(unit.foreign)for(const auto &file:{"foreign_runtime.cpp","nex_foreign.cpp","nex_ffi_loader.cpp","nex_ffi.cpp","nex_ffi_types.cpp","nex_ffi_resources.cpp","nex_external_resource.cpp","nex_resource_region.cpp","nex_resource_executor.cpp","nex_foreign.h","nex_foreign_abi.h","nex_ffi_loader.h","nex_ffi_module.h","nex_ffi.h","nex_ffi_host.h","nex_ffi_types.h","nex_ffi_resources.h","nex_task_foreign.h"})runtimeABI+=file+hash(runtimeFiles.at(file));
    if(unit.files)for(const auto &file:{"files_runtime.cpp","nex_files.h","nex_file_scan.h","nex_file_abi.h"})runtimeABI+=file+hash(runtimeFiles.at(file));
    if(tasks)runtimeABI+=runtimeIdentity;
    auto wrapper=!options.libraryEntry&&!server&&!options.functionsOnly&&unit.functions.contains(p.function(options.entry).name)?p.function(options.entry).name:"";
    unitInputs.push_back(llvm::json::Object{{"schema","nex.native-unit/2"},{"toolchain_key",hash(nativeSeed)},{"semantic_key",hash(unit.contract)},
      {"source_hash",hash(unit.source)},{"debug_path",source},{"runtime_abi_key",hash(runtimeABI)},{"wrapper_entry",wrapper},{"numeric_application",numericApplication}});
    // A caller-only change can change a private helper's proven capacity.
    for(const auto &fn:unit.functions)if(scoped.helperPlans.contains(fn)){
      llvm::json::Object capacities;
      for(const auto &[name,bound]:scoped.helperPlans.at(fn)){
        llvm::json::Object sizes;
        for(auto [arg,n]:bound.byArgument)sizes[std::to_string(arg)]=n;
        capacities[name]=std::move(sizes);
      }
      (*unitInputs.back().getAsObject())["bounded_arguments/"+fn]=std::move(capacities);
    }
    if(scoped.directMapping)(*unitInputs.back().getAsObject())["direct_mapping"]=true;
    if(scoped.directClock)(*unitInputs.back().getAsObject())["direct_clock"]=true;
    if(scoped.directAffine)(*unitInputs.back().getAsObject())["direct_affine"]=true;
    if(scoped.directStorage)(*unitInputs.back().getAsObject())["direct_storage"]=true;
    if(scoped.privateCollections){
      llvm::json::Object callbacks;
      for(const auto &name:unit.functions){
        const auto &fn=p.function(name);
        if(!fn.effects.contains("state"))continue;
        for(const auto &dep:fn.dependencies)if(callableTargets.contains(dep) || p.function(dep).closure)
          callbacks[dep]=hash(json(canonical(p.function(dep)),false));
      }
      (*unitInputs.back().getAsObject())["private_collection_callbacks"]=std::move(callbacks);
    }
    if(mixed){
      (*unitInputs.back().getAsObject())["local_values"]=true;
      llvm::json::Array enabled;
      for(const auto &name:unit.functions)
        if(scoped.arithmetic.contains(name)||scoped.select(p.function(name)))enabled.push_back(name);
      if(!enabled.empty())(*unitInputs.back().getAsObject())["scoped_numeric"]=std::move(enabled);
    }
    if(leaves.contains(unit.identity))(*unitInputs.back().getAsObject())["numeric_leaf"]=true;
    if(!records.outputs.empty() || !records.probes.empty()){
      llvm::json::Object layout;
      auto describe=[&](const std::string &name){
        if(auto item=records.outputs.find(name);item!=records.outputs.end())
          layout[name]=int64_t(item->second);
        if(records.probes.contains(name))layout[name]="probe";
        if(records.views.contains(name))layout[name]=llvm::json::Object{
          {"output_words",int64_t(records.outputs.at(name))},{"borrowed_input",true}};
      };
      for(const auto &name:unit.functions){
        describe(name);
        for(const auto &dep:p.function(name).dependencies)describe(dep);
      }
      if(!layout.empty())(*unitInputs.back().getAsObject())["numeric_record_storage"]=std::move(layout);
    }
    if(!readers.empty()){
      llvm::json::Object borrowed;
      for(const auto &name:unit.functions){
        if(readers.contains(name))borrowed[name]=readers.at(name);
        for(const auto &dep:p.function(name).dependencies)if(readers.contains(dep))borrowed[dep]=true;
      }
      if(!borrowed.empty())(*unitInputs.back().getAsObject())["numeric_array_readers"]=std::move(borrowed);
    }
    if(!inlineBodies[i].empty()){
      llvm::json::Object definitions;
      for(const auto &name:inlineBodies[i]){
        definitions[name]=leafKeys.at(name);
        for(const auto &dep:p.function(name).dependencies)
          definitions[dep]=hash(json(canonical(p.function(dep)),false));
      }
      (*unitInputs.back().getAsObject())["numeric_inline"]=std::move(definitions);
    }
    // A new address-taken use can switch a target back to the handle ABI.
    // Invalidate both sides, including callers in a different source unit.
    if(!packed.empty()){
      llvm::json::Object signatures;
      for(const auto &name:unit.functions){
        if(packed.contains(name))signatures[name]=true;
        for(const auto &dep:p.function(name).dependencies)
          if(packed.contains(dep))signatures[dep]=true;
      }
      if(!signatures.empty())(*unitInputs.back().getAsObject())["numeric_record_abi"]=std::move(signatures);
    }
    if(standardSort || standardRound){
      llvm::json::Object lowering;
      if(standardNms && unit.functions.contains("std::nms::select"))lowering["nms"]=true;
      bool sorting=false;
      for(const auto &name:unit.functions)for(const auto &dep:p.function(name).dependencies){
        if(standardSort && dep.starts_with("std::lists::sort_by<"))sorting=true;
        if(standardRound && dep=="std::float_math::round_f32")lowering["round_f32"]=true;
      }
      if(sorting){
        lowering["sort_by"]=true;
        for(const auto &name:unit.functions)for(const auto &dep:p.function(name).dependencies)
          lowering[dep]=hash(json(canonical(p.function(dep)),false));
      }
      if(!lowering.empty())(*unitInputs.back().getAsObject())["numeric_stdlib"]=std::move(lowering);
    }
    if(!selectors.empty()){
      llvm::json::Object inlined;
      for(const auto &name:unit.functions)for(const auto &dep:p.function(name).dependencies)
        if(selectors.contains(dep))inlined[dep]=hash(json(canonical(p.function(dep)),false));
      if(!inlined.empty())(*unitInputs.back().getAsObject())["inlined_selectors"]=std::move(inlined);
    }
    // Accessor publication and imported descriptor ownership are code inputs
    // even when the source closure was already reachable before an export was
    // selected. Never reuse an object with a different advertised interface.
    if(taskProviders)(*unitInputs.back().getAsObject())["static_task_linkage_key"]=hash(linkageIdentity);
    auto unitKey=hash(json(unitInputs.back(),false));unitKeys.push_back(unitKey);
    if(!loadArtifact(buildRoot,unitKey,unitArtifacts[i]))nativeIntact=false;
    else{
      auto local=folder/"units"/hash(unit.identity),object=folder/("nex-unit-"+hash(unit.identity)+".o");
      if(!std::filesystem::is_regular_file(object)||readFile(object.string())!=unitArtifacts[i].object||
         !std::filesystem::is_regular_file(local/"program.mlir")||readFile((local/"program.mlir").string())!=unitArtifacts[i].mlir||
         !std::filesystem::is_regular_file(local/"program.ll")||readFile((local/"program.ll").string())!=unitArtifacts[i].llvm)nativeIntact=false;
    }
  }
  auto debugFile=(folder/"debug.json").string(),formatterFile=(folder/"debugger/lldb_nex.py").string(),adapterFile=(folder/"debugger/nex_dap.py").string();
  llvm::json::Array completionInputs;completionInputs.push_back("library-abi.json");
  if(taskProviders)completionInputs.push_back("task-provider.json");
  for(size_t i=0;i<capturedLibraries.size();++i){completionInputs.push_back("libraries/"+std::to_string(i)+".a");if(taskProviders)completionInputs.push_back("libraries/"+std::to_string(i)+".task-provider.json");}
  if(taskProviders&&profiling){completionInputs.clear();auto item=[&](const std::string &kind,const std::string &path){completionInputs.push_back(llvm::json::Object{{"kind",kind},{"path",path}});};item("abi","library-abi.json");item("task_provider","task-provider.json");item("profile_catalog","task-profile-catalog.json");for(size_t i=0;i<capturedLibraries.size();++i){auto prefix="libraries/"+std::to_string(i);item("static_library",prefix+".a");item("static_task_provider",prefix+".task-provider.json");item("static_profile_catalog",prefix+".task-profile-catalog.json");}}
  if(taskProviders&&options.taskDebug){completionInputs.clear();auto item=[&](const std::string &kind,const std::string &path){completionInputs.push_back(llvm::json::Object{{"kind",kind},{"path",path}});};item("abi","library-abi.json");item("task_provider","task-provider.json");item("debug_catalog","task-debug-catalog.json");item("debug_sources","task-debug-sources.json");
    auto sourceInputs=nativeTaskDebugSourceInputs(result.debugCatalog,result.debugSources,result.debugSourceBundles);for(auto &row:sourceInputs)completionInputs.push_back(std::move(row));
    for(size_t i=0;i<capturedLibraries.size();++i){auto prefix="libraries/"+std::to_string(i);item("static_library",prefix+".a");item("static_task_provider",prefix+".task-provider.json");item("static_debug_catalog",prefix+".task-debug-catalog.json");item("static_debug_sources",prefix+".task-debug-sources.json");}item("debug_manifest","debug.json");item("debug_formatter","debugger/lldb_nex.py");item("debug_adapter","debugger/nex_dap.py");
    if(!objectArchive&&driverABI.isOSDarwin())for(const auto &path:{"debug-symbols.complete","app.dSYM/Contents/Info.plist","app.dSYM/Contents/Resources/DWARF/app"})item("root_symbols",path);
  }
  auto debugRecord=llvm::json::Object{{"schema",options.taskDebug?"nex.debug/2":"nex.debug/1"},{"toolchain",NEX_VERSION},{"language",programLanguage(p)},{"runtime_view","nex.runtime-view/3"},{"expression_protocol",options.taskDebug?"nex.task-debug-expression/1":"nex.debug-expression/3"},{"compiler_build",NEX_BUILD_ID},{"source_hash",hash(json(sourceBundle(p),false))},{"revision",revision(p)},{"build_key",key},{"program",result.executable},{"profile",options.profile},{ "target",target},{"compiler_target",compilerTarget},{"host_compatible",toolchain.hostCompatible},{"formatter",formatterFile},{"formatter_hash",hash(formatter)},{"dap_adapter",adapterFile},{"dap_adapter_hash",hash(dapAdapter)},{"heap_types",std::move(heapTypes)},{"sources",std::move(debugSources)},{"source_map",std::move(debugSourceMap)},{"functions",std::move(debugFunctions)}};
  if(options.taskDebug&&managedTasks)debugRecord["execution_task_abi"]="0x4e45585400000008";
  if(options.taskDebug&&!taskProviders)debugRecord["task_debug"]=llvm::json::Object{{"schema","nex.task-debug-view/1"},{"abi",nexrt::taskDebugCatalogABI},
    {"catalog_symbol","nex_task_debug_catalog_v1"},{"marker_symbol","nex_task_debug_stop_marker"},{"metadata_hash",taskDebugHash},
    {"image_sha256",""},{"image_uuid",""},{"deadline_advances_while_stopped",true},
    {"maximum_codes",nexrt::maximumTaskDebugCodes},{"maximum_points",nexrt::maximumTaskDebugPoints},
    {"maximum_bindings",nexrt::maximumTaskDebugBindings},{"maximum_visible_bindings",nexrt::maximumTaskDebugVisibleBindings}};
  auto debugTextFor=[&]{auto record=llvm::json::Object(debugRecord);
    if(taskProviders&&options.taskDebug&&!objectArchive&&std::filesystem::is_regular_file(result.executable))try{
      auto data=readFile(result.executable);auto image=llvm::json::Object{{"component",options.taskComponent},{"path",result.executable},{"key",result.key},{"hash",hash(data)},{"sha256",llvm::toHex(llvm::SHA256::hash(llvm::arrayRefFromStringRef(data)),true)},{"uuid",nativeImageUUID(result.executable)},{"kind","application"}};
      llvm::json::Array images;images.push_back(llvm::json::Object(image));record=finalizeNativeTaskDebugManifest(std::move(record),result.debugCatalog,result.debugSources,result.debugSourceBundles,std::move(images),std::move(image));
    }catch(const Error &){} // Invalid cached images are relinked below.
    if(options.taskDebug&&!taskProviders&&!objectArchive&&std::filesystem::is_regular_file(result.executable))try{
      auto data=readFile(result.executable);auto &task=*record.getObject("task_debug");
      task["image_sha256"]=llvm::toHex(llvm::SHA256::hash(llvm::arrayRefFromStringRef(data)),true);
      task["image_uuid"]=nativeImageUUID(result.executable);
    }catch(const Error &){} // A corrupted cached image is repaired below.
    return json(llvm::json::Value(std::move(record)))+"\n";
  };
  auto debugText=debugTextFor();
  auto debugIntact=[&](){
    if(!std::filesystem::is_regular_file(debugFile)||readFile(debugFile)!=debugText||!std::filesystem::is_regular_file(formatterFile)||readFile(formatterFile)!=formatter||!std::filesystem::is_regular_file(adapterFile)||readFile(adapterFile)!=dapAdapter)return false;
    for(const auto &[unitKey,unit]:snapshot.units){
      auto mirror=unitKey==snapshot.entryUnit?folder/"source.nex":folder/"sources"/unitKey;
      if(!std::filesystem::is_regular_file(unit.path)||readFile(unit.path)!=unit.source||!std::filesystem::is_regular_file(mirror)||readFile(mirror.string())!=unit.source)return false;
    }
    if(snapshot.units.empty()&&(!std::filesystem::is_regular_file(snapshot.path)||readFile(snapshot.path)!=snapshot.source))return false;
    if(!objectArchive&&!options.standalone&&driverABI.isOSDarwin()){
      auto symbols=result.executable+".dSYM/Contents/Resources/DWARF/app";auto marker=folder/"debug-symbols.complete";
      if(!std::filesystem::is_regular_file(symbols)||!std::filesystem::is_regular_file(marker)||readFile(marker.string())!=hash(readFile(symbols))+"\n")return false;
    }
    return true;
  };
  auto completion=[&](){
    std::string contents=key;
    for(const auto &file:{std::filesystem::path(result.executable),std::filesystem::path(result.mlir),std::filesystem::path(result.llvm),std::filesystem::path(result.compilation),folder/"build.json",folder/"source-bundle.json"})contents+=hash(readFile(file.string()));
    for(const auto &file:completionInputs){auto name=file.getAsString();auto path=name?name->str():file.getAsObject()->getString("path")->str();contents+=hash(readFile((folder/path).string()));}
    return hash(contents)+"\n";
  };
  auto buildIntact=[&](){try{return readFile((folder/"complete").string())==completion();}catch(const std::exception &){return false;}};
  auto taskIntact=[&](){if(taskProviders&&options.taskDebug&&(!std::filesystem::is_regular_file(folder/"task-debug-catalog.json")||readFile((folder/"task-debug-catalog.json").string())!=debugCatalogText||!std::filesystem::is_regular_file(folder/"task-debug-sources.json")||readFile((folder/"task-debug-sources.json").string())!=debugSourcesText))return false;if(taskProviders&&profiling&&(!std::filesystem::is_regular_file(folder/"task-profile-catalog.json")||readFile((folder/"task-profile-catalog.json").string())!=profileCatalogText))return false;return !taskProviders||(std::filesystem::is_regular_file(result.taskProviderFile)&&readFile(result.taskProviderFile)==taskProviderText);};
  auto entryABIIntact=[&](){
    if(!options.libraryEntry)return true;
    try{
      result.nativeEntryABI=nativeEntryABI(p,options,result,readFile(result.llvm),tasks);
      auto metadata=llvm::json::parse(readFile((folder/"build.json").string()));
      const auto *record=metadata?metadata->getAsObject():nullptr;
      const auto *abi=record?record->get("native_entry_abi"):nullptr;
      return abi&&json(*abi,false)==result.nativeEntryABI;
    }catch(const Error &){return false;}
  };
  if(buildIntact()&&taskIntact()&&(result.notices.empty()||(std::filesystem::is_regular_file(result.notices)&&readFile(result.notices)==notices))&&debugIntact()&&nativeIntact&&entryABIIntact()){verifyToolchain();result.cached=true;result.reusedModules=sourceUnits.size();result.reusedFunctions=tasks?localNames.size():plan.units.size();return result;}
  std::filesystem::create_directories(folder);
  // Compile the exact captured runtime inputs, even if a development checkout changes meanwhile.
  auto runtimeProjection=std::filesystem::absolute(std::filesystem::path(directory)/"runtime-inputs"/hash(runtimeIdentity));
  for(const auto &[file,source]:runtimeFiles){
    auto target=runtimeProjection/file;
    captureFile(target,source);
  }
  // Debuggers refer to an immutable projection, not a subsequently edited working file.
  for(const auto &[unitKey,unit]:snapshot.units){captureFile(unit.path,unit.source);writeFile((unitKey==snapshot.entryUnit?folder/"source.nex":folder/"sources"/unitKey).string(),unit.source);}
  if(snapshot.units.empty()){captureFile(snapshot.path,snapshot.source);writeFile((folder/"source.nex").string(),snapshot.source);}
  writeFile(debugFile,debugText);writeFile(formatterFile,formatter);writeFile(adapterFile,dapAdapter);
  writeFile((folder/"source-bundle.json").string(),json(sourceBundle(p))+"\n");
  const NativeEmissionContext emissionContext{records,readers,callableTargets,parallel,numericApplication,selectors,packed,standardSort,standardRound,standardNms,leaves};
  auto emittedTaskAccessors=taskExportNames;if(taskMode==NativeTaskLinkageMode::SharedFixed&&options.functionsOnly)emittedTaskAccessors.insert(p.function(options.entry).name);
  const TaskNativeLinkage taskLinkage{localNames,names,emittedTaskAccessors,importedTaskExports,taskFileReads,taskMode==NativeTaskLinkageMode::SharedFixed,taskFileWrites,taskProviders&&profiling?nativeTaskProfileRegistryAccessor(options.taskComponent):std::string{},options.taskComponent,taskProviders&&options.taskDebug?nativeTaskDebugRegistryAccessor(options.taskComponent):std::string{},options.taskComponent,taskFiles.streams};
  auto mlir=tasks?emitTaskNative(snapshot,options.entry,!options.libraryEntry&&!options.functionsOnly&&!server,options.profile!="debug",options.taskLimits,profiling,options.taskDebug,taskProviders?&taskLinkage:nullptr,false,isTypedSourceErrorLanguage(p.sourceLanguage)?taskExecutionABI:0,&scoped).mlir:Emitter(snapshot,options.profile!="debug",profiling,&operationIndex,false,&emissionContext).withKernels(&scoped).run(options.entry,options.testEntry,options.libraryEntry||server||options.functionsOnly,&localNames,&names,options.projectLibraryABI,parallel);writeFile(result.mlir,mlir);
  std::string optimization=options.profile=="debug"?"-O0":level=="3"?"-O3":"-O2";
  if(!profileDigest.empty()){
    // Capture the exact bytes used to derive the cache key before invoking Clang.
    auto path=folder/"training.profdata";
    captureFile(path,profileBytes);
    compileTuning.push_back("-fprofile-use="+path.string());
    compileTuning.push_back("-Werror=profile-instr-out-of-date");
  }
  if(!lto.empty() && driverABI.isMacOSX()){
    auto ltoOutput=folder/"lto";
    std::filesystem::create_directories(ltoOutput);
    linkTuning.insert(linkTuning.end(),{"-Xlinker","-object_path_lto","-Xlinker",
      (ltoOutput/(lto=="thin"?"":"linked.o")).string()});
  }
  auto link=toolchain.driver;llvm::json::Array compiledUnits;
  if(options.standalone){
    compileTuning.push_back("-g0");
    compileTuning.push_back("-ffile-prefix-map="+runtimeProjection.string()+"=runtime");
  }
  link.insert(link.end(),linkTuning.begin(),linkTuning.end());
  for(size_t i=0;i<plan.units.size();++i){
    const auto &unit=plan.units[i];auto &artifact=unitArtifacts[i];
    if(!artifact.reused){
      std::filesystem::path stage(createTemporaryDirectory("nex-native-unit"));
      try{
        auto unitSnapshot=codeSnapshot;if(unitSnapshot.units.contains(unit.unit))unitSnapshot.path=unitSnapshot.units.at(unit.unit).path;
        auto emitted=unit.functions;
        emitted.insert(inlineBodies[i].begin(),inlineBodies[i].end());
        artifact.mlir=tasks?emitTaskNative(unitSnapshot,options.entry,!options.libraryEntry&&!options.functionsOnly&&!server,options.profile!="debug",options.taskLimits,profiling,options.taskDebug,taskProviders?&taskLinkage:nullptr,false,isTypedSourceErrorLanguage(p.sourceLanguage)?taskExecutionABI:0,&scoped).mlir:Emitter(unitSnapshot,options.profile!="debug",profiling,&operationIndex,false,&emissionContext).withKernels(&scoped).run(options.entry,options.testEntry,options.libraryEntry||server||options.functionsOnly,&emitted,&names,options.projectLibraryABI,parallel);
        writeFile((stage/"program.mlir").string(),artifact.mlir);artifact.llvm=lower(artifact.mlir,unitSnapshot.path,compilerTarget,dataLayout,inlineBodies[i],records.outputs);writeFile((stage/"program.ll").string(),artifact.llvm);
        auto compile=command({"-c",(stage/"program.ll").string(),"-o",(stage/"program.o").string(),"-g",optimization});
        compile.insert(compile.end(),compileTuning.begin(),compileTuning.end());
        if(options.profile=="profile")compile.push_back("-fno-omit-frame-pointer");
        if(options.positionIndependent)compile.push_back("-fPIC");
        if(executeNativeBuildTool(compile)!=0)throw Error("E_LINK","native unit compiler failed");
        artifact.object=readFile((stage/"program.o").string());saveArtifact(buildRoot,unitKeys[i],artifact);std::filesystem::remove_all(stage);
      }catch(const Error &error){throw Error(error.code,error.message+"; intermediate files retained at "+stage.string(),error.span);}
      result.compiledFunctions+=tasks?unit.functions.size():1;
      if(tasks)for(const auto &name:unit.functions)compiledSourceUnits.insert(p.function(name).unit);
      else compiledSourceUnits.insert(unit.unit);
    }else result.reusedFunctions+=tasks?unit.functions.size():1;
    auto destination=folder/"units"/hash(unit.identity);writeFile((destination/"program.mlir").string(),artifact.mlir);writeFile((destination/"program.ll").string(),artifact.llvm);
    auto object=folder/("nex-unit-"+hash(unit.identity)+".o");writeFile(object.string(),artifact.object);link.push_back(object.string());
    llvm::json::Array functions;for(const auto &name:unit.functions)functions.push_back(name);
    compiledUnits.push_back(llvm::json::Object{{"identity",unit.identity},{"unit",unit.unit},{"module",unit.module},{"input_key",unitKeys[i]},{"artifact_key",artifact.id},{"reused",artifact.reused},
      {"inputs",std::move(unitInputs[i])},
      {"functions",std::move(functions)},{"object",object.string()},{"object_hash",hash(artifact.object)},{"mlir",(destination/"program.mlir").string()},{"llvm",(destination/"program.ll").string()},
      {"cache_record",(buildRoot/"native-cache"/(unitKeys[i]+".json")).string()},{"source",snapshot.units.contains(unit.unit)?snapshot.units.at(unit.unit).path:snapshot.path}});
  }
  result.compiledModules=compiledSourceUnits.size();result.reusedModules=sourceUnits.size()-compiledSourceUnits.size();
  writeFile(result.llvm,unitArtifacts.empty()&&options.functionsOnly?lower(mlir,snapshot.path,compilerTarget,dataLayout):linkIR(unitArtifacts,snapshot.path));
  if(options.libraryEntry)result.nativeEntryABI=nativeEntryABI(p,options,result,readFile(result.llvm),tasks);
  writeFile(result.compilation,json(llvm::json::Object{{"schema","nex.compilation/1"},{"granularity",tasks?"continuation_image":"function"},{"revision",revision(p)},{"build_key",key},
    {"compiled_modules",result.compiledModules},{"reused_modules",result.reusedModules},{"compiled_functions",result.compiledFunctions},{"reused_functions",result.reusedFunctions},{"units",std::move(compiledUnits)},{"dependencies",std::move(plan.dependencies)},{"static_libraries",llvm::json::Array(libraryInputs)}})+"\n");
  if(taskProviders&&profiling){
    if(!tasks){const auto &registry=result.profileCatalog.registries.front();std::string code="#include \"nex_task_profile_site.h\"\nstatic const nexrt::TaskProfileCodeSite sites[]={\n";
      for(const auto &site:registry.sites)code+="{"+json(site.name,false)+","+json(site.debugPath,false)+","+json(site.functionHash,false)+","+std::to_string(site.line)+"},\n";
      code+="};\nstatic const nexrt::TaskProfileCodeRegistry registry={1,sites,"+std::to_string(registry.sites.size())+","+json(registry.component,false)+"};\nextern \"C\" const nexrt::TaskProfileCodeRegistry *"+registry.accessor+"(){return &registry;}\n";
      auto source=folder/"task-profile-registry.cpp",object=folder/"task-profile-registry.o";writeFile(source.string(),code);auto args=command({"-std=c++20","-c",source.string(),"-I",runtimeProjection.string(),"-o",object.string(),"-g",optimization});if(options.positionIndependent)args.push_back("-fPIC");if(executeNativeBuildTool(args)!=0)throw Error("E_LINK","task profile registry compilation failed");link.push_back(object.string());
    }
    if(!options.libraryEntry&&!options.deferredLink){std::string code="#include \"nex_task_profile_site.h\"\n";for(const auto &r:result.profileCatalog.registries)code+="extern \"C\" const nexrt::TaskProfileCodeRegistry *"+r.accessor+"();\n";
      code+="extern \"C\" void nex_task_profile_prepare_application_v1(){const nexrt::TaskProfileCodeRegistry *registries[]={";for(const auto &r:result.profileCatalog.registries)code+=r.accessor+"(),";code+="};nex_task_profile_prepare_registries(registries,"+std::to_string(result.profileCatalog.registries.size())+");}\n";
      auto source=folder/"task-profile-entry.cpp",object=folder/"task-profile-entry.o";writeFile(source.string(),code);auto args=command({"-std=c++20","-c",source.string(),"-I",runtimeProjection.string(),"-o",object.string(),"-g",optimization});if(options.positionIndependent)args.push_back("-fPIC");if(executeNativeBuildTool(args)!=0)throw Error("E_LINK","task profile preparation bridge compilation failed");link.push_back(object.string());
    }
  }
  if(taskProviders&&options.taskDebug){
    if(!tasks){auto found=std::find_if(result.debugCatalog.registries.begin(),result.debugCatalog.registries.end(),[&](const auto &r){return r.component==options.taskComponent;});if(found==result.debugCatalog.registries.end()||!found->codes.empty())throw Error("E_TASK_PROVIDER","pure component debugger registry differs");const auto &registry=*found;
      std::string code="#include \"nex_task_debug_site.h\"\nstatic const nexrt::TaskDebugCodeRegistry registry={1,nullptr,0,"+json(registry.component,false)+"};\nextern \"C\" const nexrt::TaskDebugCodeRegistry *"+registry.accessor+"(){return &registry;}\n";
      auto source=folder/"task-debug-registry.cpp",object=folder/"task-debug-registry.o";writeFile(source.string(),code);auto args=command({"-std=c++20","-c",source.string(),"-I",runtimeProjection.string(),"-o",object.string(),"-g",optimization});if(options.positionIndependent)args.push_back("-fPIC");if(executeNativeBuildTool(args)!=0)throw Error("E_LINK","task debugger registry compilation failed");link.push_back(object.string());
    }
    if(!options.libraryEntry&&!options.deferredLink){std::string code="#include \"nex_task_debug_site.h\"\n";for(const auto &r:result.debugCatalog.registries)code+="extern \"C\" const nexrt::TaskDebugCodeRegistry *"+r.accessor+"();\n";
      code+="extern \"C\" void nex_task_debug_prepare_application_v1(){const nexrt::TaskDebugCodeRegistry *registries[]={";for(const auto &r:result.debugCatalog.registries)code+=r.accessor+"(),";code+="};nex_task_debug_prepare_registries(registries,"+std::to_string(result.debugCatalog.registries.size())+");}\n";
      auto source=folder/"task-debug-entry.cpp",object=folder/"task-debug-entry.o";writeFile(source.string(),code);auto args=command({"-std=c++20","-c",source.string(),"-I",runtimeProjection.string(),"-o",object.string(),"-g",optimization});if(options.positionIndependent)args.push_back("-fPIC");if(executeNativeBuildTool(args)!=0)throw Error("E_LINK","task debugger preparation bridge compilation failed");link.push_back(object.string());
    }
  }
  auto compileProjection=runtimeProjection;
  std::string compilerStamp;
  if(!sharedRuntime.empty()){
    llvm::json::Object inputs;for(const auto &[file,source]:runtimeFiles)inputs[file]=hash(source);
    compileProjection=sharedRuntime/"sources"/hash(json(std::move(inputs),false));
    for(const auto &[file,source]:runtimeFiles)captureFile(compileProjection/file,source);
    auto driver=llvm::sys::findProgramByName(compiler);
    if(!driver)throw Error("E_TOOL","cannot identify SDK runtime compiler: "+compiler);
    compilerStamp=hash(json(llvm::json::Object{{"compiler_binary",hash(readFile(*driver))},{"compiler_build",NEX_BUILD_ID},
      {"driver_version",identity.output},{"target",target},{"driver_target",compilerTarget},{"layout",dataLayout},
      {"toolchain",toolchain.identity},{"profile",options.profile},{"sdkroot",environment("SDKROOT")},
      {"deployment",environment("MACOSX_DEPLOYMENT_TARGET")}},false));
  }
  for(const auto &component:components){
    if(options.codeOnlyLibrary||options.deferredLink)continue;
    auto destination=folder/std::filesystem::path(component).replace_extension(".o");
    std::filesystem::create_directories(destination.parent_path());
    auto runtimeFlags=[&](std::vector<std::string> arguments){
      arguments.insert(arguments.end(),compileTuning.begin(),compileTuning.end());
      if(options.standalone){
        arguments.push_back("-DNEX_STANDALONE");
        if(!sharedRuntime.empty())arguments.push_back("-ffile-prefix-map="+compileProjection.string()+"=runtime");
      }
      if(foreign){
        if(!windows)arguments.insert(arguments.end(),{"-I",toolchain.opensslInclude});
        arguments.insert(arguments.end(),{"-pthread","-DNEX_FOREIGN_ENABLED"});
      }
      if(parallel||tasks)arguments.insert(arguments.end(),{"-pthread","-DNEX_STRUCTURED_WORKERS"});
      if(component=="nex_resource_executor.cpp"&&!windows)arguments.push_back("-pthread");
      if(tasks)arguments.push_back("-DNEX_ASYNC_TASKS");
      if(managedTasks)arguments.push_back("-DNEX_MANAGED_TASKS");
      if(sdkSqlRuntime&&tasks)arguments.push_back("-DNEX_ASYNC_SQL_ENABLED");
      if(options.taskDebug)arguments.push_back("-DNEX_TASK_DEBUG_ENABLED");
      if(!options.foreignCatalogue.empty())arguments.push_back("-DNEX_FOREIGN_DEFAULT="+json(options.foreignCatalogue,false));
      if(component=="http_main.cpp"){
        if(oidcSql)arguments.push_back("-DNEX_OIDC_POSTGRES");
        if(!windows&&!foreign)arguments.insert(arguments.end(),{"-I",toolchain.opensslInclude});
        arguments.push_back("-pthread");
      }
      if(component=="http_main.cpp"&&files)arguments.push_back("-DNEX_HTTP_FILES_ENABLED");
      if(component=="http_main.cpp"&&server&&apiHttpHandler(p.function(options.entry)))arguments.push_back("-DNEX_HTTP_API_HANDLER");
      if(component=="http_main.cpp"&&fileHttp)arguments.push_back("-DNEX_HTTP_FILE_HANDLER");
      if(component=="http_main.cpp"&&options.taskDebug)arguments.push_back("-DNEX_PUBLIC_HTTP_TASK_DEBUG");
      if(options.profile=="profile")arguments.push_back("-fno-omit-frame-pointer");
      if(options.positionIndependent)arguments.push_back("-fPIC");
      if(profiling){
        arguments.insert(arguments.end(),{"-DNEX_PROFILE_ENABLED","-DTRACY_ENABLE","-DTRACY_ON_DEMAND","-DTRACY_DELAYED_INIT","-DTRACY_MANUAL_LIFETIME","-DTRACY_ONLY_LOCALHOST","-DTRACY_NO_BROADCAST","-DTRACY_NO_CODE_TRANSFER","-DTRACY_NO_CALLSTACK","-DTRACY_NO_SYSTEM_TRACING","-DTRACY_NO_SAMPLING","-DTRACY_NO_CRASH_HANDLER","-DTRACY_NO_FRAME_IMAGE","-pthread"});
        if(tasks)arguments.push_back("-DNEX_TASK_PROFILE_ENABLED");
      }
      return arguments;
    };
    if(!sharedRuntime.empty()){
      auto args=runtimeFlags(command({"-std=c++20","-I",compileProjection.string(),"-g",optimization,
                                      "-ffile-compilation-dir="+compileProjection.string()}));
      buildSharedRuntimeObject(sharedRuntime,compileProjection/component,destination,std::move(args),compilerStamp);
      link.push_back(destination.string());continue;
    }
    auto source=(runtimeProjection/component).string();auto runtimeKey=hash("nex.runtime-object/2"+runtimeProjection.string()+runtimeIdentity+component+(component=="nex_resource_executor.cpp"&&!windows?"pthread/1":"")+compiler+identity.output+optimization+options.profile+std::to_string(options.positionIndependent)+target+toolchain.identity+toolchainFingerprint+compilerTarget+dataLayout+environment("SDKROOT")+environment("MACOSX_DEPLOYMENT_TARGET"));
    if(tuned)runtimeKey=hash(runtimeKey+tuning);
    auto cache=std::filesystem::absolute(std::filesystem::path(directory)/"runtime-cache"/runtimeKey);auto cached=cache/"runtime.o",marker=cache/"complete";
    std::filesystem::create_directories(cache);
    if(!std::filesystem::is_regular_file(cached)||!std::filesystem::is_regular_file(marker)||readFile(marker.string())!=hash(readFile(cached.string()))+"\n"){
      auto temporary=cache/("runtime-"+std::to_string(std::random_device{}())+".o");
      auto arguments=runtimeFlags(command({"-std=c++20","-c",source,"-I",runtimeProjection.string(),"-o",temporary.string(),"-g",optimization}));
      if(executeNativeBuildTool(arguments)!=0)throw Error("E_LINK","runtime compilation failed; artifacts retained at "+cache.string());
      auto digest=hash(readFile(temporary.string()));std::filesystem::rename(temporary,cached);writeFile(marker.string(),digest+"\n");
    }
    copyFile(cached.string(),destination.string(),true);link.push_back(destination.string());
  }
  if(server&&!options.deferredLink){
    auto bridge=(folder/"server-bridge.cpp").string(),bridgeObject=(folder/"server-bridge.o").string();auto name=nativeSymbol(p.function(options.entry).name);
    if(tasks){
      auto accessor=nativeSymbol(p.function(options.entry).name)+"__task_code_address";
      writeFile(bridge,"#include \"nex_task_application.h\"\nextern \"C\" const nexrt::TaskCodeDescriptor *"+accessor+"();\nstatic const nexrt::TaskExecutionLimits limits{"+std::to_string(options.taskLimits.steps)+","+std::to_string(options.taskLimits.timeoutMs)+","+std::to_string(options.taskLimits.workers)+"};\nextern \"C\" const nexrt::TaskExecutionLimits *nex_server_task_limits(){return &limits;}\nextern \"C\" nexrt::Handle *nex_server_task_dispatch(nexrt::Handle *value,unsigned workers){"+std::string(managedTasks?"try{":"")+"return nexrt::"+std::string(fileHttp?"executeConfiguredTaskFileHttpRequest":"executeConfiguredTaskHttpRequest")+"(*"+accessor+"(),value,workers);"+std::string(managedTasks?"}catch(const nexrt::NativeSourceException &failure){auto diagnostic=failure;diagnostic.payload.reset();throw diagnostic;}":"")+" }\n");
    }else if(managedCells){
      std::string code="#include \"nex_cell_host.h\"\nextern \"C\" nexrt::Handle *"+name+"(nexrt::Handle*";
      const bool throwing=p.function(options.entry).effects.contains("throw");
      code+=throwing?",nexrt::Handle**);\n":");\n";
      code+="extern \"C\" nexrt::Handle *nex_server_dispatch(nexrt::Handle *value){nex_cell_request_enter(0);";
      if(throwing)code+="nexrt::Handle *error=nullptr;auto result="+name+"(value,&error);if(error){auto diagnostic=nexrt::readSourceErrorHandle(error);diagnostic.payload.reset();nex_release(error);throw diagnostic;}return result;}\n";
      else code+="return "+name+"(value);}\n";
      writeFile(bridge,code);
    }else if(p.function(options.entry).effects.contains("throw")){
      writeFile(bridge,"#include \"nex_host.h\"\nextern \"C\" nexrt::Handle *"+name+"(nexrt::Handle*,nexrt::Handle**);\nextern \"C\" void nex_source_error_unhandled(nexrt::Handle*);\nextern \"C\" nexrt::Handle *nex_server_dispatch(nexrt::Handle *value){nexrt::Handle *error=nullptr;auto result="+name+"(value,&error);if(error)nex_source_error_unhandled(error);return result;}\n");
    }else writeFile(bridge,"#include \"nex_host.h\"\nextern \"C\" nexrt::Handle *"+name+"(nexrt::Handle*);\nextern \"C\" nexrt::Handle *nex_server_dispatch(nexrt::Handle *value){ return "+name+"(value); }\n");
    auto bridgeCompile=command({"-std=c++20","-c",bridge,"-I",runtimeProjection.string(),"-o",bridgeObject,"-g",optimization});
    if(profiling)bridgeCompile.push_back("-DNEX_PROFILE_ENABLED");
    if(tasks&&profiling)bridgeCompile.push_back("-DNEX_TASK_PROFILE_ENABLED");
    if(options.taskDebug)bridgeCompile.push_back("-DNEX_TASK_DEBUG_ENABLED");
    if(options.positionIndependent)bridgeCompile.push_back("-fPIC");
    if(executeNativeBuildTool(bridgeCompile)!=0)throw Error("E_LINK","HTTP bridge compilation failed");
    link.push_back(bridgeObject);link.push_back(toolchain.opensslSSL);link.push_back(toolchain.opensslCrypto);link.push_back("-pthread");
  }
  if(!objectArchive){
    // Whole-program provenance is linked separately from reusable function objects.
    auto identity=json(llvm::json::Object{{"schema","nex.native-application/1"},{"toolchain",NEX_VERSION},{"language",programLanguage(p)},
      {"revision",revision(p)},{"source_hash",hash(json(sourceBundle(p),false))},{"build_key",key},{"compiler_build",NEX_BUILD_ID},{"task_limits",taskLimitsJSON(options.taskLimits,tasks)},{"task_file_reads",taskFileReads},{"task_file_writes",taskFileWrites},{"task_execution_abi",tasks?taskExecutionABI:0}},false);
    auto source=(folder/"application-identity.cpp").string(),object=(folder/"application-identity.o").string();
    std::string code="extern \"C\" const char *nex_application_identity()noexcept{return "+json(identity,false)+";}\n";
    if(options.standalone){
      code+="extern \"C\" const char nex_embedded_notices[]="+
            json("BEGIN NEX THIRD PARTY NOTICES\n"+notices+"END NEX THIRD PARTY NOTICES\n",false)+";\n";
      link.push_back(driverABI.isMacOSX()?"-Wl,-u,_nex_embedded_notices":"-Wl,-u,nex_embedded_notices");
    }
    writeFile(source,code);
    if(executeNativeBuildTool(command({"-std=c++20","-c",source,"-o",object,optimization}))!=0)throw Error("E_LINK","application identity compilation failed");link.push_back(object);
  }
  if(profiling&&!options.codeOnlyLibrary&&!options.deferredLink){
    // Whole-build identity lives in a tiny link unit, preserving reuse of NEX
    // module objects across unrelated body edits and different entry programs.
    auto identityObject=llvm::json::Object{{"schema",taskProviders?"nex.profile-build/2":"nex.profile-build/1"},{"toolchain",NEX_VERSION},{"language",programLanguage(p)},{"revision",revision(p)},{"build_key",key},{"entry",p.function(options.entry).name},
      {"compiler_build",NEX_BUILD_ID},{"source_hash",hash(json(sourceBundle(p),false))},{"task_limits",taskLimitsJSON(options.taskLimits,tasks)}};if(taskProviders)identityObject["task_profile_catalog"]=result.taskProvider.profiling->catalogHash;auto identity=json(llvm::json::Value(std::move(identityObject)),false);
    auto source=(folder/"profile-identity.cpp").string(),object=(folder/"profile-identity.o").string();
    writeFile(source,"extern \"C\" const char *nex_profile_build_info(){return "+json(identity,false)+";}\n");
    if(executeNativeBuildTool(command({"-std=c++20","-c",source,"-o",object,optimization}))!=0)throw Error("E_LINK","profile identity compilation failed");link.push_back(object);
  }
  if(server&&!objectArchive&&driverABI.isMacOSX())
    link.insert(link.end(),{"-framework","Security","-framework","CoreFoundation"});
  if(foreign&&!objectArchive){link.push_back(toolchain.opensslCrypto);link.push_back("-pthread");if(driverABI.isOSLinux())link.push_back("-ldl");}
  if(profiling&&!objectArchive)link.push_back("-pthread");
  if((profiling||sdkIcuRuntime||sdkDataRuntime||sdkSqlRuntime||oidcSql)&&!objectArchive&&driverABI.isOSLinux()&&!foreign)link.push_back("-ldl");
  // Owned cleanup uses std::thread even when source has fs/resource effects
  // without task or parallel operations. Older glibc needs explicit pthread
  // linkage; newer glibc's merged libc must not hide this runtime dependency.
  bool ownedRuntimeThreads=!windows&&std::find(components.begin(),components.end(),"nex_resource_executor.cpp")!=components.end();
  if((parallel||tasks||ownedRuntimeThreads)&&!objectArchive)link.push_back("-pthread");
  // LLVM ELF/archive writers use '%' as a temporary-file template marker.
  // Stage their output in an independent directory so literal project paths
  // (including percent signs) are never interpreted as that template.
  std::filesystem::path linkStage;auto linkOutput=result.executable;
  for(size_t i=0;i<capturedLibraries.size();++i){writeFile((folder/"libraries"/(std::to_string(i)+".a")).string(),capturedLibraries[i]);if(taskProviders)writeFile((folder/"libraries"/(std::to_string(i)+".task-provider.json")).string(),capturedProviderRecords[i]);if(taskProviders&&profiling)writeFile((folder/"libraries"/(std::to_string(i)+".task-profile-catalog.json")).string(),capturedProfileRecords[i]);if(taskProviders&&options.taskDebug){writeFile((folder/"libraries"/(std::to_string(i)+".task-debug-catalog.json")).string(),capturedDebugCatalogRecords[i]);writeFile((folder/"libraries"/(std::to_string(i)+".task-debug-sources.json")).string(),capturedDebugSourceRecords[i]);}}
  if(driverABI.isOSLinux()||windows||objectArchive){
    linkStage=createTemporaryDirectory("nex-link");linkOutput=(linkStage/std::filesystem::path(result.executable).filename()).string();
  }
  if(objectArchive){
    std::vector<std::string> archive={toolchain.archiver,"rcs",linkOutput};archive.insert(archive.end(),link.begin()+toolchain.driver.size(),link.end());link=std::move(archive);
  }else {
    for(size_t i=0;i<capturedLibraries.size();++i){auto archive=(folder/"libraries"/(std::to_string(i)+".a")).string();
      // The registered profile catalog describes the full checked machine
      // footprint, including zero-call pure exports. Force these code-only
      // archives into the final static application rather than registering
      // metadata for archive members the linker never extracted.
      if(taskProviders&&(profiling||options.taskDebug)){if(driverABI.isOSDarwin())link.insert(link.end(),{"-Xlinker","-force_load","-Xlinker",archive});else link.insert(link.end(),{"-Xlinker","--whole-archive",archive,"-Xlinker","--no-whole-archive"});}
      else link.push_back(archive);
    }
    if(windows){
      if(!windowsResources.empty()){
        auto rc=folder/"application.rc",object=folder/"application-resource.o";
        writeFile(rc.string(),"1 24 "+json((runtimeProjection/"nex_windows.manifest").generic_string(),false)+"\n");
        struct ResourceStage {std::filesystem::path path=createTemporaryDirectory("nex-resource");~ResourceStage(){std::error_code ignored;std::filesystem::remove_all(path,ignored);}} resourceStage;
        auto res=resourceStage.path/"application.res",coff=resourceStage.path/"application.o";
        if(executeNativeBuildTool({windowsResources,"/no-preprocess","/X","/C","65001","/FO",res.string(),rc.string()})!=0)
          throw Error("E_LINK","Windows application resource compilation failed");
        auto machine=configuredABI.getArch()==llvm::Triple::aarch64?"ARM64":"X64";
        if(executeNativeBuildTool({windowsResourceConverter,std::string("/MACHINE:")+machine,"/TIMESTAMP:0","/OUT:"+coff.string(),res.string()})!=0)
          throw Error("E_LINK","Windows application resource COFF conversion failed");
        copyFile(coff.string(),object.string(),true);
        link.push_back(object.string());
      }
      link.insert(link.end(),{"-static","-Wl,--stack,8388608","-Wl,--build-id"});if(tasks||files)link.insert(link.end(),{"-lntdll","-lbcrypt","-ladvapi32"});
      if(foreign||server)link.insert(link.end(),{"-lcrypt32","-lws2_32"});
      else if(sdkSqlRuntime)link.push_back("-lws2_32");
      if(profiling)link.insert(link.end(),{"-lws2_32","-lsecur32","-ldbghelp","-ldwmapi"});
    }
    if(!toolchain.linker.empty())link.push_back("--ld-path="+toolchain.linker);
    // Profiles and captured application images also require physical identity.
    // A Clang distribution need not request an ELF build ID by default.
    if(driverABI.isOSLinux())link.push_back("-Wl,--build-id=sha1");
    if(storage)link.push_back(toolchain.sqliteLibrary);
    if(options.standalone){
      if(driverABI.isMacOSX())link.push_back("-Wl,-S,-x,-dead_strip");
      else{
        if(driverABI.isOSLinux())link.insert(link.end(),{"-static","-pthread","-ldl","-lm"});
        link.push_back("-Wl,-s");
      }
    }else if(driverABI.isOSDarwin()||driverABI.isOSLinux()) {
      // Select configured dynamic dependencies at execution time as well as
      // link time. Separate arguments keep commas/Unicode literal.
      for(const auto &path:nativeRuntimeSearchPaths(toolchain,storage,foreign,server)){
        link.insert(link.end(),{"-Xlinker","-rpath","-Xlinker",path});
      }
    }
    link.insert(link.end(),{"-o",linkOutput,options.standalone?"-g0":"-g"});
  }
  if(executeNativeBuildTool(link)!=0)throw Error("E_LINK","native linker failed; intermediate files retained at "+folder.string()+(linkStage.empty()?"":"; link output at "+linkStage.string()));
  if(!linkStage.empty()){
    try{copyFile(linkOutput,result.executable,true);std::filesystem::remove_all(linkStage);}
    catch(const Error &e){throw Error(e.code,e.message+"; link output retained at "+linkStage.string(),e.span);}
  }
  if(options.standalone)verifyStandalone(result.executable,toolchain,p.path,notices);
  if(!objectArchive&&!options.standalone&&driverABI.isOSDarwin()) {
    auto dsym=toolchain.debugPackager;
    if(executeNativeBuildTool({dsym,result.executable,"-o",result.executable+".dSYM"})!=0)throw Error("E_DEBUG","debug-symbol packaging failed");
    writeFile((folder/"debug-symbols.complete").string(),hash(readFile(result.executable+".dSYM/Contents/Resources/DWARF/app"))+"\n");
  }
  if(!result.notices.empty())writeFile(result.notices,notices);
  if(options.taskDebug){
    if(taskProviders){(void)writeNativeTaskDebugSources(folder.string(),result.debugCatalog,result.debugSources,result.debugSourceBundles);}
    debugText=debugTextFor();auto verified=llvm::json::parse(debugText);
    if(!taskProviders){auto image=verified->getAsObject()->getObject("task_debug");if(image->getString("image_sha256")->empty()||image->getString("image_uuid")->empty())throw Error("E_DEBUG_INIT","linked task debug image has no verified identity");}
    else if(!objectArchive&&verified->getAsObject()->getString("schema")!="nex.debug/3")throw Error("E_DEBUG_INIT","linked provider debugger has no verified image closure");
    writeFile(debugFile,debugText);
  }
  llvm::json::Array runtimeComponents;for(const auto &component:components)runtimeComponents.push_back(component);
  llvm::json::Object runtimeInputs;for(const auto &[file,contents]:runtimeFiles)runtimeInputs[file]=hash(contents);
  llvm::json::Object functionContracts;for(const auto &[name,digest]:result.functionContracts)functionContracts[name]=digest;
  if(taskProviders)writeFile(result.taskProviderFile,taskProviderText);if(taskProviders&&profiling)writeFile((folder/"task-profile-catalog.json").string(),profileCatalogText);if(taskProviders&&options.taskDebug){writeFile((folder/"task-debug-catalog.json").string(),debugCatalogText);writeFile((folder/"task-debug-sources.json").string(),debugSourcesText);}
  auto abiRecord=llvm::json::Object{{"schema","nex.native-library-abi/1"},{"abi",result.libraryABI},{"compiler_build",NEX_BUILD_ID},{"target",target},{"code_only",options.codeOnlyLibrary},{"function_contracts",std::move(functionContracts)},{"static_libraries",llvm::json::Array(libraryInputs)}};
  if(taskProviders){abiRecord["task_provider"]=nativeTaskProviderJSON(result.taskProvider);abiRecord["task_provider_hash"]=result.taskProviderDigest;}
  writeFile((folder/"library-abi.json").string(),json(llvm::json::Value(std::move(abiRecord)))+"\n");
  auto buildRecord=llvm::json::Object{{"schema","nex.build/1"},{"task_limits",taskLimitsJSON(options.taskLimits,tasks)},{"task_file_reads",taskFileReads},{"task_file_writes",taskFileWrites},{"task_execution_abi",tasks?taskExecutionABI:0},{"task_debug",options.taskDebug},{"task_debug_metadata_hash",taskDebugHash},{"task_limits_specified",options.taskLimitsSpecified},{"revision",revision(p)},{"key",key},{"compiler_build",NEX_BUILD_ID},{"profile",options.profile},{"target",target},{"host",host},{"host_compatible",toolchain.hostCompatible},{"toolchain_inputs",toolchain.identity},{"compiler_target",compilerTarget},{"data_layout",dataLayout},{"linker",toolchain.linker},{"kind",options.deferredLink?"object_archive":server?"http_server":options.libraryEntry?"static_library":"executable"},{"final_kind",server?"http_server":options.libraryEntry?"static_library":"executable"},{"position_independent",options.positionIndependent},{"deferred_link",options.deferredLink},{"entry",options.entry},{"foreign_catalogue",options.foreignCatalogue},{"compiler",compiler},{"compiler_identity",identity.output},{"llvm",LLVM_VERSION_STRING},{"source_projection",snapshot.path},{"runtime_source_projection",runtimeProjection.string()},{"toolchain_fingerprint",toolchainFingerprint},{"runtime_components",std::move(runtimeComponents)},{"runtime_inputs",std::move(runtimeInputs)},{"runtime_requirements",llvm::json::Object{{"wire",wire},{"storage",storage},{"files",files},{"foreign",foreign},{"profiling",profiling},{"parallel",parallel},{"tasks",tasks},{"task_file_reads",taskFileReads},{"task_file_writes",taskFileWrites},{"task_execution_abi",tasks?taskExecutionABI:0},{"task_debug",options.taskDebug}}},{"notices",result.notices},{"compilation",result.compilation},{"compiled_modules",result.compiledModules},{"reused_modules",result.reusedModules},{"completion_schema",taskProviders?"nex.native-completion/4":"nex.native-completion/2"},{"completion_inputs",llvm::json::Array(completionInputs)}};
  buildRecord["static_link_inputs"]=nativeStaticLinkInputs(toolchain,!options.deferredLink&&storage,!options.deferredLink&&foreign,!options.deferredLink&&server,options.standalone);
  if(options.standalone){
    buildRecord["standalone"]=true;
    buildRecord["notices_embedded"]=true;
  }
  if(tuned)buildRecord["native_tuning"]=std::move(*llvm::json::parse(tuning));
  buildRecord["numeric_application"]=numericApplication;
  buildRecord["scoped_numeric_functions"]=int64_t(scoped.arithmetic.size());
  buildRecord["native_nms"]=standardNms && localNames.contains("std::nms::select");
  if(server&&managedCells)buildRecord["reference_context"]=llvm::json::Object{
    {"schema","nex.reference-http-context/1"},{"owner","one RequestScope per HTTP request"},
    {"thread_affine",true},{"shared_between_requests",false},{"task_transfer",tasks},
    {"source_errors","copy diagnostics and retire live payload before leaving request context"},
    {"response","ordinary std::http::Response; no live references"},
    {"guide","docs/reference-http.md"}};
  if(options.libraryEntry){
    auto abi=llvm::json::parse(result.nativeEntryABI);
    if(!abi)throw Error("E_NATIVE_ABI","invalid native entry ABI record");
    buildRecord["native_entry_abi"]=std::move(*abi);
  }
  if(supportsTaskFileStreams(p)){
    buildRecord["task_file_streams"]=taskFiles.streams;
    (*buildRecord.getObject("runtime_requirements"))["task_file_streams"]=taskFiles.streams;
  }
  if(taskProviders){buildRecord["static_task_abi"]=taskMode==NativeTaskLinkageMode::Static;buildRecord["task_linkage_mode"]=taskMode==NativeTaskLinkageMode::SharedFixed?"shared-fixed":"static";buildRecord["task_application"]=nativeTaskApplicationStageJSON(result.taskApplication);buildRecord["task_component"]=options.taskComponent;buildRecord["task_provider"]=nativeTaskProviderJSON(result.taskProvider);buildRecord["task_provider_record"]="task-provider.json";buildRecord["task_provider_hash"]=result.taskProviderDigest;}
  if(taskProviders&&profiling){buildRecord["completion_schema"]="nex.native-completion/6";buildRecord["completion_mode"]=taskMode==NativeTaskLinkageMode::SharedFixed?"pic-stage":options.libraryEntry?"static-archive":"static-application";buildRecord["task_profile_catalog"]=result.taskProvider.profiling->catalogHash;}
  if(taskProviders&&options.taskDebug){buildRecord["completion_schema"]="nex.native-completion/7";buildRecord["completion_mode"]=taskMode==NativeTaskLinkageMode::SharedFixed?"pic-stage":options.libraryEntry?"static-archive":"static-application";buildRecord["task_debug_catalog"]=result.taskProvider.debugging->catalogHash;buildRecord["task_debug_sources"]=result.taskProvider.debugging->sourceUnionHash;}
  writeFile((folder/"build.json").string(),json(llvm::json::Value(std::move(buildRecord))));
  verifyToolchain();writeFile((folder/"complete").string(),completion());return result;
}
}
