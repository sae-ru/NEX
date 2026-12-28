#include "nex/sdk_intrinsics.h"
#include "nex/task_frontend.h"
#include "nex/task_typescript.h"
#include "nex/operations.h"
#include "nex/managed_references.h"
#include <algorithm>
#include <functional>
#include <filesystem>
#include <cctype>
#include <sstream>

namespace nex {
namespace {
void validateManagedValueEntries(const Program &,const std::map<std::string,std::string> &,nexrt::CellHeapLimits);
std::string quote(const std::string &text){return json(llvm::json::Value(text),false);}
std::string symbol(const std::string &name){return nativeSymbol(name);}
std::string typescriptType(const Type &t,bool tasks,bool managed=false){
  switch(t.kind){
  case Type::I64:return "bigint";
  case Type::F64:return "number";
  case Type::Bool:return "boolean";
  case Type::Str:return managed?"nex.Text":"string";
  case Type::Bytes:return "nex.ByteBuffer";
  case Type::File:throw Error("E_REALM","file resources cannot enter a browser module");
  case Type::Unit:return "void";
  case Type::List:return std::string(managed?"nex.List<":"ReadonlyArray<")+typescriptType(*t.element,tasks,managed)+">";
  case Type::Result:return "nex.Result<"+typescriptType(*t.element,tasks,managed)+">";
  case Type::Cell:if(managed)return "nex.Cell<"+typescriptType(*t.element,tasks,true)+">";break;
  case Type::Record:return "T_"+symbol(t.name);
  case Type::Function:{
    if(managed){std::string result="nex.Closure<[";for(size_t i=0;i<t.arguments.size();++i){if(i)result+=", ";result+=typescriptType(t.arguments[i],tasks,true);}auto output=typescriptType(*t.element,tasks,true);return result+"], "+(tasks?"task.Call<"+output+">":output)+">";}
    std::string result="((";for(size_t i=0;i<t.arguments.size();++i){if(i)result+=", ";result+="argument"+std::to_string(i)+": "+typescriptType(t.arguments[i],tasks);}auto output=typescriptType(*t.element,tasks);return result+") => "+(tasks?"task.Call<"+output+">":output)+")";}
  case Type::TaskScope:if(tasks)return managed?"nex.TaskScope":"task.Scope";break;
  case Type::Task:if(tasks)return std::string(managed?"nex.Task<":"task.Future<")+typescriptType(*t.element,tasks,managed)+">";break;
  case Type::Channel:if(tasks)return std::string(managed?"nex.Channel<":"task.Channel<")+typescriptType(*t.element,tasks,managed)+">";break;
  default:throw Error("E_INTERNAL","unresolved TypeScript type");
  }
  throw Error("E_TASK_UNIMPLEMENTED","standalone synchronous TypeScript exports cannot carry task authority; emit a task-effect entry that owns the execution scope");
}
std::string hostValueType(const Type &type){
  switch(type.kind){
  case Type::I64:return "bigint";case Type::Bool:return "boolean";
  case Type::F64:return "number";case Type::Str:return "string";
  case Type::Bytes:return "host.ByteBuffer";case Type::Unit:return "void";
  case Type::List:return "ReadonlyArray<"+hostValueType(*type.element)+">";
  case Type::Result:return "host.Result<"+hostValueType(*type.element)+">";
  case Type::Record:return "H_"+symbol(type.name);
  default:throw Error("E_CELL_ENTRY","managed host entry requires immutable wire values");
  }
}
class Generator {
  const Program &p;
  bool taskMode=false;
  bool privateSource=false;
  bool exceptionPrototype=false;
  bool managedMode=false;
  bool hostValues=false;
  bool applicationMode=false;
  nexrt::CellHeapLimits managedLimits;
  std::vector<std::string> caughtSourceErrors;
  std::set<std::string> functions,structures;
  std::map<std::string,std::pair<std::string,std::string>> sourceContracts;
  std::vector<std::map<std::string,std::string>> scopes;
  unsigned unique=0,depth=0,line=1;
  bool parallelEnabled=false;
  std::ostringstream out;
  llvm::json::Array mappings;
  std::map<const void*,std::string> sites;
  std::string type(const Type &t){return typescriptType(t,taskMode,managedMode);}
  std::string taskTypes(const std::string &output){return "<task.Request, task.Item, "+output+">";}
  std::pair<std::string,std::string> payloadShape(const Type &t){
    switch(t.kind){
    case Type::I64:return {"i64",""};case Type::Bool:return {"bool",""};case Type::F64:return {"f64",""};
    case Type::Str:return {"str",""};case Type::Bytes:return {"bytes",""};case Type::List:return {"list",""};
    case Type::Result:return {"result",""};
    case Type::Cell:if(managedMode)return {"cell",""};break;
    case Type::Function:return {"function",""};case Type::TaskScope:return {"task_scope",""};
    case Type::Task:return {"task",""};case Type::Channel:return {"channel",""};
    case Type::Record:return {p.structure(t.name).enumeration?"enum":"record",t.name};
    default:break;
    }
    throw Error("E_TYPED_EXCEPTION_AUTHORITY","typed TypeScript payload authority integration is pending");
  }
  void write(const std::string &text){out<<text;line+=std::count(text.begin(),text.end(),'\n');}
  void statement(const std::string &text){write(std::string(depth*2,' ')+text+"\n");}
  std::string site(E e){const auto &s=e->span;return "["+quote(s.file)+", "+std::to_string(s.line)+", "+std::to_string(s.column)+", "+quote(sites.at(e.get()))+"]";}
  std::string site(S statement){const auto &s=statement->span;return "["+quote(s.file)+", "+std::to_string(s.line)+", "+std::to_string(s.column)+", "+quote(sites.at(statement.get()))+"]";}
  void needed(const Type &t){
    if(containsExternalResource(p,t)||(managedMode&&containsNonTaskResource(p,t)))throw Error("E_REALM","resource authority cannot enter a browser module");
    if(t.element)needed(*t.element);if(t.kind==Type::Function)for(const auto &argument:t.arguments)needed(argument);
    if(t.kind==Type::Record&&structures.insert(t.name).second)for(auto field:p.structure(t.name).members())needed(field->type);
  }
  void visit(const Function &f){
    if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype&&(usesParallelMap(f)||std::any_of(f.effects.begin(),f.effects.end(),[&](const auto &effect){return effect!="io"&&effect!="throw"&&!(taskMode&&sourceExceptionTasksPrototype(p)&&effect=="task");})))throw Error("E_EXCEPTION_STAGE","TypeScript exception experiment supports pure/io/throw and dedicated task mode; parallel_map and host-resource effects remain pending",f.span);
    if(f.foreign)throw Error("E_REALM","external functions cannot enter a browser module",f.span);
    if(!f.typeParameters.empty()||std::any_of(f.typeArguments.begin(),f.typeArguments.end(),containsParameter))throw Error("E_GENERIC_ENTRY","browser entry/closure must be concrete",f.span);
    if(f.realm=="server")throw Error("E_REALM","server function cannot be emitted to the browser: "+f.name,f.span);
    if(!functions.insert(f.name).second)return;
    needed(f.result);for(const auto &param:f.params)needed(param.type);for(const auto &capture:f.captures)needed(capture.type);
    std::function<void(E)> expression=[&](E e){if(e){needed(e->type);for(auto a:e->args)expression(a);}};
    std::function<void(const std::vector<S>&)> block=[&](const auto &body){for(auto s:body){needed(s->type);expression(s->expr);
      if(isTypedSourceErrorLanguage(p.sourceLanguage)&&(s->kind==Stmt::TypedThrow||(s->kind==Stmt::CatchClause&&s->type!=Type::Unknown))){
        sourceContracts.emplace(s->errorTypeKey,payloadShape(s->type));
        if(sourceContracts.size()>4096)throw Error("E_LIMIT","TypeScript source-error contract count exceeds4096",s->span);
      }
      childBlocks(s,block);}};
    block(f.body);for(const auto &name:f.dependencies)visit(p.function(name));
  }
  std::string local(const std::string &name){
    for(auto i=scopes.rbegin();i!=scopes.rend();++i)if(i->contains(name))return i->at(name);
    throw Error("E_INTERNAL","TypeScript local not found: "+name);
  }
  std::string declare(const std::string &name){auto result="v"+std::to_string(++unique)+"_"+name;scopes.back()[name]=result;return result;}
  std::string patternChild(P p,size_t index,const std::string &subject,const std::string &location){
    if(p->kind==Pattern::List)return "nex.index("+subject+", "+std::to_string(index)+"n, "+location+")";
    if(p->type.kind==Type::Result)return p->ordinal?"nex.unwrap("+subject+", "+location+")":std::string(index?"nex.errorMessage(":"nex.errorCode(")+subject+")";
    if(managedMode)return "nex.field<"+type(p->args[index]->type)+">("+subject+", "+std::to_string(index)+")";
    const auto &record=this->p.structure(p->type.name);const auto &fields=record.enumeration?record.variants.at(p->ordinal).fields:record.fields;
    return "(("+subject+")["+quote(fields.at(index).name)+"] as "+type(p->args[index]->type)+")";
  }
  std::string patternCondition(P p,const std::string &subject,const std::string &location){
    if(p->kind==Pattern::Binding||p->kind==Pattern::Wildcard)return "true";
    if(p->kind==Pattern::Integer)return "("+subject+" === ("+std::to_string(p->number)+"n))";
    if(p->kind==Pattern::Boolean)return "("+subject+" === "+(p->number?"true":"false")+")";
    if(p->kind==Pattern::String)return std::string(managedMode?"nex.textEqual(":"nex.equal(")+subject+", "+quote(p->text)+")";
    std::string test="true";
    if(p->kind==Pattern::List)test="(nex.length("+subject+") === "+std::to_string(p->args.size())+"n)";
    else if(p->type.kind==Type::Result)test=std::string(p->ordinal?"":"!")+"nex.isOk("+subject+")";
    else if(this->p.structure(p->type.name).enumeration)test=(managedMode?"(nex.caseName("+subject+")":"(("+subject+")[nex.CASE]")+" === "+quote(this->p.structure(p->type.name).variants.at(p->ordinal).name)+")";
    for(size_t i=0;i<p->args.size();++i)if(p->args[i]->kind!=Pattern::Binding&&p->args[i]->kind!=Pattern::Wildcard)test+=" && "+patternCondition(p->args[i],patternChild(p,i,subject,location),location);
    return "("+test+")";
  }
  std::string patternBindings(P p,const std::string &subject,const std::string &location){
    if(p->kind==Pattern::Binding){auto name=declare(p->text);return "const "+name+": "+type(p->type)+" = "+subject+"; "+(managedMode?"nex.root(() => "+name+"); ":"");}
    std::string code;for(size_t i=0;i<p->args.size();++i)code+=patternBindings(p->args[i],patternChild(p,i,subject,location),location);return code;
  }
  std::string matchExpression(E e){
    if(managedMode&&taskMode){
      auto subject="match_"+std::to_string(++unique),location=site(e);
      std::string code="(yield* (function* (): task.Step<"+type(e->type)+"> { const "+subject+" = "+expr(e->args[0])+"; ";
      for(auto arm:e->arms){
        scopes.emplace_back();auto accepted="accepted_"+std::to_string(++unique),value="selected_"+std::to_string(++unique);
        code+="if ("+patternCondition(arm->pattern,subject,location)+") { let "+accepted+" = false; const "+value+" = yield* nex.scopeTask"+taskTypes(type(e->type)+" | undefined")+"(function* (): task.Step<"+type(e->type)+" | undefined> { "+patternBindings(arm->pattern,subject,location);
        if(arm->guard)code+="if (!(yield* nex.conditionTask(function* (): task.Step<boolean> { return "+expr(e->args[arm->guard])+"; }))) return undefined; ";
        code+=accepted+" = true; return "+expr(e->args[arm->value])+"; }); if ("+accepted+") return "+value+" as "+type(e->type)+"; } ";scopes.pop_back();
      }return code+"return nex.invalidEnum("+location+"); })())";
    }
    if(managedMode){
      auto subject="match_"+std::to_string(++unique),location=site(e);std::string code="((): "+type(e->type)+" => { const "+subject+" = "+expr(e->args[0])+"; ";
      for(auto arm:e->arms){
        scopes.emplace_back();auto accepted="accepted_"+std::to_string(++unique),value="selected_"+std::to_string(++unique);
        code+="if ("+patternCondition(arm->pattern,subject,location)+") { let "+accepted+" = false; const "+value+" = nex.scope(() => { "+patternBindings(arm->pattern,subject,location);
        if(arm->guard)code+="if (!nex.condition(() => "+expr(e->args[arm->guard])+")) return undefined; ";
        code+=accepted+" = true; return "+expr(e->args[arm->value])+"; }); if ("+accepted+") return "+value+" as "+type(e->type)+"; } ";scopes.pop_back();
      }return code+"return nex.invalidEnum("+location+"); })()";
    }
    auto subject="match_"+std::to_string(++unique),location=site(e);std::string code=taskMode?"(yield* (function* (): task.Step<"+type(e->type)+"> { const ":"((): "+type(e->type)+" => { const ";code+=subject+" = "+expr(e->args[0])+"; ";
    for(auto arm:e->arms){scopes.emplace_back();code+="if ("+patternCondition(arm->pattern,subject,location)+") { "+patternBindings(arm->pattern,subject,location);if(arm->guard)code+="if ("+expr(e->args[arm->guard])+") { ";code+="return "+expr(e->args[arm->value])+"; ";if(arm->guard)code+="} ";code+="} ";scopes.pop_back();}
    return code+"return nex.invalidEnum("+location+"); })()"+(taskMode?")":"");
  }
  std::string expr(E e){auto value=expressionBody(e);
    if(e->type.narrow()&&(e->kind==Expr::Binary||e->kind==Expr::Unary||e->kind==Expr::Floating||
       (e->kind==Expr::Call&&e->text.starts_with("$cast_"))))
      value="nex.scalarWidth("+quote(e->type.name)+", "+value+", "+site(e)+")";
    if(managedMode&&taskMode)return "(yield* nex.expressionTask"+taskTypes(type(e->type))+"("+site(e)+", function* (): task.Step<"+type(e->type)+"> { return "+value+"; }))";return managedMode?"nex.expression<"+type(e->type)+">("+site(e)+", () => "+value+")":value;}
  std::string expressionBody(E e){
    switch(e->kind){
    case Expr::FunctionRef:case Expr::Lambda:{
      const auto &fn=p.function(e->text);std::string captureParams,captureValues,parameters,arguments,captures;
      for(size_t i=0;i<e->args.size();++i){auto name="capture_"+std::to_string(++unique);if(i){captureParams+=", ";captureValues+=", ";arguments+=", ";captures+=", ";}captureParams+=name+": "+type(fn.captures[i].type);captureValues+=expr(e->args[i]);arguments+=name;captures+=name;}
      for(size_t i=0;i<fn.params.size();++i){auto name="argument_"+std::to_string(++unique);if(i)parameters+=", ";if(!arguments.empty())arguments+=", ";parameters+=name+": "+type(fn.params[i].type);arguments+=name;}
      auto invocation=symbol(fn.name)+"("+arguments+")";
      if(taskMode)invocation="task.call(() => "+invocation+(managedMode?", ["+arguments+"]":std::string{})+")";
      return "(("+captureParams+"): "+type(e->type)+" => nex.captured(["+captures+"], ("+parameters+"): "+(taskMode?"task.Call<"+type(fn.result)+">":type(fn.result))+" => "+invocation+"))("+captureValues+")";
    }
    case Expr::Invoke:{auto text=managedMode?"nex.invoke("+expr(e->args[0])+", [":"("+expr(e->args[0])+")(";for(size_t i=1;i<e->args.size();++i){if(i>1)text+=", ";text+=expr(e->args[i]);}text+=managedMode?"])":")";return taskMode?"(yield* task.invoke("+text+", "+site(e)+"))":text;}
    case Expr::Propagate:return "nex.propagate("+expr(e->args[0])+")";
    case Expr::Match:return matchExpression(e);
    case Expr::Integer:return "("+std::to_string(e->number)+"n)";
    case Expr::Floating:return "("+floatLiteral(e->number)+")";
    case Expr::Boolean:return e->number?"true":"false";
    case Expr::String:return managedMode?"nex.text("+quote(e->text)+")":quote(e->text);
    case Expr::Name:return local(e->text);
    case Expr::List:{std::string text="nex.list<"+type(*e->type.element)+">([";for(size_t i=0;i<e->args.size();++i){if(i)text+=", ";text+=expr(e->args[i]);}return text+"])";}
    case Expr::Field:return managedMode?"nex.field<"+type(e->type)+">("+expr(e->args[0])+", "+std::to_string(e->number)+")":"("+expr(e->args[0])+")["+quote(e->text)+"]";
    case Expr::Index:return "nex."+std::string(e->args[0]->type==Type::Str?"character":e->args[0]->type==Type::Bytes?"bytesIndex":"index")+"("+expr(e->args[0])+", "+expr(e->args[1])+", "+site(e)+")";
    case Expr::Unary:return e->text=="!"?"(!"+expr(e->args[0])+")":"nex."+std::string(e->type==Type::F64?"floatNeg":"neg")+"("+expr(e->args[0])+", "+site(e)+")";
    case Expr::Binary:{
      auto a=expr(e->args[0]),b=expr(e->args[1]);const auto &op=e->text;
      if(op=="=="||op=="!=")return (op=="!="?"!":"")+std::string("nex.equal(")+a+", "+b+")";
      if(op=="+"&&e->type==Type::Str)return managedMode?"nex.textConcat("+a+", "+b+")":"("+a+" + "+b+")";
      if(op=="+"&&e->type.kind==Type::List)return "nex.concat("+a+", "+b+")";
      if(op=="+"&&e->type==Type::Bytes)return "nex.bytesConcat("+a+", "+b+", "+site(e)+")";
      const std::map<std::string,std::string> arithmetic={{"+","add"},{"-","sub"},{"*","mul"},{"/","div"},{"%","rem"}};
      if(e->type==Type::F64){const std::map<std::string,std::string> floats={{"+","floatAdd"},{"-","floatSub"},{"*","floatMul"},{"/","floatDiv"},{"%","floatRem"}};return "nex."+floats.at(op)+"("+a+", "+b+", "+site(e)+")";}
      if(arithmetic.contains(op))return "nex."+arithmetic.at(op)+"("+a+", "+b+", "+site(e)+")";
      return "("+a+" "+op+" "+b+")";
    }
    case Expr::Call:{
      if(e->text.starts_with("$cast_"))return expr(e->args[0]);
      if(managedMode){
        const std::map<std::string,std::string> cells={{"cell_new","cellNew"},{"cell_read","cellRead"},{"cell_write","cellWrite"},{"cell_collect","cellCollect"}};
        if(cells.contains(e->text)){std::string result="nex."+cells.at(e->text)+"(";for(size_t i=0;i<e->args.size();++i){if(i)result+=", ";result+=expr(e->args[i]);}return result+")";}
      }
      if(e->text=="$list_start")return "nex.listBuilderStart<"+type(*e->type.element)+">()";
      if(e->text=="$os_random_bytes"||e->text=="$run_process")throw Error("E_REALM","native system operation cannot run in the browser",e->span);
      if(e->text.starts_with('$')&&dataIntrinsicIndex(e->text)>=0)throw Error("E_REALM","native data operation cannot run in the browser",e->span);
      if(e->text.starts_with('$')&&icuIntrinsicIndex(e->text)>=0)throw Error("E_REALM","native ICU operation cannot run in the browser",e->span);
      if(const auto op=collectionIntrinsicIndex(e->text);e->text.starts_with('$')&&op>=0){
        std::string call="nex.collectionOperation<"+type(*e->type.element)+">("+std::to_string(op);
        for(const auto &a:e->args)call+=", "+expr(a);
        return call+")";
      }
      if(const auto storage=storageIntrinsicIndex(e->text);e->text.starts_with('$')&&storage>=0){
        std::string call="nex.storageOperation<"+type(*e->type.element)+">("+quote(e->text.substr(9));
        for(const auto &a:e->args)call+=", "+expr(a);
        return call+")";
      }
      if(const auto buffer=bufferIntrinsicIndex(e->text);e->text.starts_with('$')&&buffer>=0){
        const auto operand=e->args.size()>1?expr(e->args[1]):"0n";
        const auto item=e->args.size()>2?expr(e->args[2]):"0n";
        return "nex.bufferOperation<"+type(*e->type.element)+">("+std::to_string(buffer)+", "+expr(e->args[0])+", "+operand+", "+item+")";
      }
      if(e->text.starts_with('$')&&(sqlIntrinsicIndex(e->text)>=0||isAsyncSql(e->text)))throw Error("E_REALM","SQL cannot run in the browser",e->span);
      if(const auto op=denseIntrinsicIndex(e->text);e->text.starts_with('$')&&op>=0){
        std::string call="nex.dense<"+type(*e->type.element)+">("+quote(e->text.substr(7));
        for(const auto &a:e->args)call+=", "+expr(a);
        return call+")";
      }
      if(const auto utility=utilityIntrinsicIndex(e->text);e->text.starts_with('$')&&utility>=0){
        if(utility<firstFloatUtility||utility==httpOperationUtility)throw Error("E_REALM","native SDK operation cannot run in the browser",e->span);
        return "nex.floatMath("+std::to_string(utility-firstFloatUtility)+", "+expr(e->args[0])+")";
      }
      if(e->text=="$http_public_query")throw Error("E_REALM","native HTTP catalog cannot run in the browser",e->span);
      if(e->text=="$scan_files"||e->text=="$map_readonly")throw Error("E_REALM","native filesystem scan cannot run in the browser",e->span);
      if(e->text=="$read_utc_millis")return "nex.utcMilliseconds()";
      if(e->text=="$read_monotonic_nanos")return "nex.monotonicNanoseconds()";
      if(e->text=="$list_append")return "nex.listBuilderAppend("+expr(e->args[0])+", "+expr(e->args[1])+")";
      if(e->text=="$list_finish")return "nex.listBuilderFinish("+expr(e->args[0])+")";
      if(e->text=="$text_join")return "nex.textBuilderJoin("+expr(e->args[0])+")";
      if(e->text=="$bytes_finish")return "nex.bytesBuilderFinish("+expr(e->args[0])+", "+site(e)+")";
      if(taskMode&&taskBuiltins().contains(e->text)){
        std::string args="[";for(size_t i=0;i<e->args.size();++i){if(i)args+=", ";args+=expr(e->args[i]);}
        return "((yield task.request("+quote(e->text)+", "+args+"], "+site(e)+")) as "+type(e->type)+")";
      }
      if(e->text=="parallel_map")return (taskMode?"(yield* task.parallelMap(":"nex.parallelMap(")+expr(e->args[0])+", "+expr(e->args[1])+", "+expr(e->args[2])+", "+site(e)+")"+(taskMode?")":"");
      const std::map<std::string,std::string> binary={{"bytes","bytesFromIntegers"},{"utf8_bytes","utf8Bytes"},{"decode_utf8","decodeUTF8"},{"encode_base64","encodeBase64"},{"decode_base64","decodeBase64"}};
      if(binary.contains(e->text))return "nex."+binary.at(e->text)+"("+expr(e->args[0])+(e->text=="utf8_bytes"?", "+site(e):"")+")";
      if((e->text=="push"||e->text=="set"||e->text=="slice")&&e->args[0]->type==Type::Bytes){
        std::string text="nex."+std::string(e->text=="push"?"bytesPush":e->text=="set"?"bytesSet":"bytesSlice")+"(";
        for(size_t i=0;i<e->args.size();++i){if(i)text+=", ";text+=expr(e->args[i]);}return text+", "+site(e)+")";
      }
      if(e->text=="as_f64"||e->text=="as_i64")return "nex."+std::string(e->text=="as_f64"?"asFloat":"asInteger")+"("+expr(e->args[0])+")";
      if(e->text=="err")return "nex.err<"+type(*e->type.element)+">("+expr(e->args[0])+", "+expr(e->args[1])+")";
      if(e->text=="decode_json")return "nex.decodeJSON<"+type(e->annotation)+">("+expr(e->args[0])+", "+json(wireSchema(p,e->annotation),false)+")";
      if(const Structure *owner=nullptr;auto variant=p.variant(e->text,&owner)){
        std::string text="nex.enumeration<"+type(e->type)+">("+quote(owner->name)+", "+quote(variant->name)+", [";
        for(size_t i=0;i<e->args.size();++i){if(i)text+=", ";text+="["+quote(variant->fields[i].name)+", "+expr(e->args[i])+"]";}return text+"])";
      }
      if(p.hasStructure(e->text)){
        const auto &s=p.structure(e->text);std::string text="nex.record<"+type(e->type)+">("+quote(s.name)+", [";
        for(size_t i=0;i<e->args.size();++i){if(i)text+=", ";text+="["+quote(s.fields[i].name)+", "+expr(e->args[i])+"]";}return text+"])";
      }
      const std::map<std::string,std::string> builtins={{"print","print"},{"assert","assert"},{"len","length"},{"str","str"},{"push","push"},{"set","set"},{"slice","slice"},{"contains","contains"},{"ok","ok"},{"is_ok","isOk"},{"unwrap","unwrap"},{"error_code","errorCode"},{"error_message","errorMessage"},{"encode_json","encodeJSON"}};
      std::string text=(builtins.contains(e->text)?"nex."+builtins.at(e->text):symbol(e->text))+"(";
      for(size_t i=0;i<e->args.size();++i){if(i)text+=", ";text+=expr(e->args[i]);}
      if(e->text=="assert"||e->text=="set"||e->text=="slice"||e->text=="unwrap"||e->text=="encode_json")text+=", "+site(e);
      text+=")";
      return taskMode&&!builtins.contains(e->text)?"(yield* "+text+")":text;
    }
    }
    throw Error("E_INTERNAL","unsupported TypeScript expression");
  }
  void managedHandler(S s){
    if(taskMode){
      auto error="source_error_"+std::to_string(++unique),payload="source_payload_"+std::to_string(++unique);
      statement("yield* nex.handleTask(function* (): task.Step<void> {");++depth;block(s->body);--depth;
      statement("}, function* ("+error+"): task.Step<boolean> {");++depth;
      statement("const "+payload+" = sourceException.details("+error+")!;");
      auto clause=[&](S handler,const std::vector<S> &body,bool typed){
        statement("if (yield* nex.scopeTask"+taskTypes("boolean")+"(function* (): task.Step<boolean> {");++depth;scopes.emplace_back();
        auto name=declare(handler->name);
        if(typed){auto shape=payloadShape(handler->type);statement("const "+name+": "+type(handler->type)+" = sourceException.readTyped<"+type(handler->type)+">("+payload+", "+quote(handler->errorTypeKey)+", "+quote(shape.first)+", "+quote(shape.second)+", "+site(handler)+");");}
        else{statement("const "+name+": nex.Text = nex.text("+payload+".code);");auto message=declare(handler->catchMessage);statement("const "+message+": nex.Text = nex.text("+payload+".message);");statement("nex.root(() => "+message+");");}
        statement("nex.root(() => "+name+");");caughtSourceErrors.push_back(error);
        if(handler->expr)statement("if (!(yield* nex.conditionTask(function* (): task.Step<boolean> { return "+expr(handler->expr)+"; }))) return false;");
        block(body,false);statement("return true;");caughtSourceErrors.pop_back();scopes.pop_back();--depth;statement("})) return true;");
      };
      if(s->kind==Stmt::Try)clause(s,s->alternative,false);
      else for(auto handler:s->alternative){
        bool typed=handler->type!=Type::Unknown;
        statement("if ("+(typed?"sourceException.matches("+payload+", "+quote(handler->errorTypeKey)+")":std::string("true"))+") {");++depth;
        clause(handler,handler->body,typed);--depth;statement("}");
      }
      statement("return false;");--depth;statement("});");return;
    }
    auto error="source_error_"+std::to_string(++unique),payload="source_payload_"+std::to_string(++unique);
    statement("nex.handle(() => {");++depth;block(s->body);--depth;
    statement("}, ("+error+"): boolean => {");++depth;
    statement("const "+payload+" = sourceException.details("+error+")!;");
    auto clause=[&](S handler,const std::vector<S> &body,bool typed){
      statement("if (nex.scope(() => {");++depth;scopes.emplace_back();
      auto name=declare(handler->name);
      if(typed){auto shape=payloadShape(handler->type);statement("const "+name+": "+type(handler->type)+" = sourceException.readTyped<"+type(handler->type)+">("+payload+", "+quote(handler->errorTypeKey)+", "+quote(shape.first)+", "+quote(shape.second)+", "+site(handler)+");");}
      else{statement("const "+name+": nex.Text = nex.text("+payload+".code);");auto message=declare(handler->catchMessage);statement("const "+message+": nex.Text = nex.text("+payload+".message);");statement("nex.root(() => "+message+");");}
      statement("nex.root(() => "+name+");");caughtSourceErrors.push_back(error);
      if(handler->expr)statement("if (!nex.condition(() => "+expr(handler->expr)+")) return false;");
      block(body,false);statement("return true;");caughtSourceErrors.pop_back();scopes.pop_back();--depth;
      statement("})) return true;");
    };
    if(s->kind==Stmt::Try)clause(s,s->alternative,false);
    else for(auto handler:s->alternative){
      bool typed=handler->type!=Type::Unknown;
      statement("if ("+(typed?"sourceException.matches("+payload+", "+quote(handler->errorTypeKey)+")":std::string("true"))+") {");++depth;
      clause(handler,handler->body,typed);--depth;statement("}");
    }
    statement("return false;");--depth;statement("});");
  }
  void managedTaskBlock(const std::vector<S> &body,bool scoped){
    if(scoped){scopes.emplace_back();statement("yield* nex.scopeTask"+taskTypes("void")+"(function* (): task.Step<void> {");++depth;}
    for(auto s:body){
      auto start=line;statement("yield* task.checkpoint("+site(s)+");");
      bool simple=s->kind==Stmt::Let||s->kind==Stmt::Var||s->kind==Stmt::Assign||s->kind==Stmt::Expression||s->kind==Stmt::Return||s->kind==Stmt::Throw||s->kind==Stmt::TypedThrow;
      if(simple)statement("nex.beginStatement();");
      switch(s->kind){
      case Stmt::Let:case Stmt::Var:{auto value=expr(s->expr),name=declare(s->name);statement(std::string(s->kind==Stmt::Let?"const ":"let ")+name+": "+type(s->type)+" = "+value+";");statement("nex.root(() => "+name+");");break;}
      case Stmt::Assign:statement(local(s->name)+" = "+expr(s->expr)+";");break;
      case Stmt::Expression:statement(expr(s->expr)+";");break;
      case Stmt::Return:statement("nex.returned("+(s->expr?expr(s->expr):std::string{})+");");break;
      case Stmt::TypedThrow:{auto shape=payloadShape(s->type);statement("sourceException.raiseTyped("+quote(s->errorTypeKey)+", "+quote(typeName(s->type))+", "+expr(s->expr)+", "+quote(shape.first)+", "+quote(shape.second)+", "+site(s)+");");break;}
      case Stmt::Throw:
        if(s->expr)statement("sourceException.raise("+expr(s->expr->args[0])+", "+expr(s->expr->args[1])+", "+site(s)+");");
        else{if(caughtSourceErrors.empty())throw Error("E_INTERNAL","managed task rethrow lost its lexical handler",s->span);statement("sourceException.rethrow("+caughtSourceErrors.back()+");");}break;
      case Stmt::TypedTry:case Stmt::Try:managedHandler(s);break;
      case Stmt::CatchClause:throw Error("E_INTERNAL","handler clause outside managed task protected statement",s->span);
      case Stmt::Finally:
        statement("yield* nex.finalizeTask(function* (): task.Step<void> {");++depth;block(s->body);--depth;
        statement("}, function* (): task.Step<void> {");++depth;block(s->alternative);--depth;statement("});");break;
      case Stmt::If:
        statement("if (yield* nex.conditionTask(function* (): task.Step<boolean> { return "+expr(s->expr)+"; })) {");++depth;block(s->body);--depth;
        if(!s->alternative.empty()){statement("} else {");++depth;block(s->alternative);--depth;}statement("}");break;
      case Stmt::While:
        statement("while (yield* nex.conditionTask(function* (): task.Step<boolean> { return "+expr(s->expr)+"; })) {");++depth;
        statement("yield* task.checkpoint("+site(s)+");");block(s->body);--depth;statement("}");break;
      case Stmt::Match:{
        auto e=s->expr;auto subject="match_"+std::to_string(++unique),end="match_end_"+std::to_string(++unique),location=site(e->args[0]);
        statement("yield* nex.scopeTask"+taskTypes("void")+"(function* (): task.Step<void> {");++depth;
        statement("const "+subject+" = "+expr(e->args[0])+";");statement("nex.root(() => "+subject+");");statement(end+": {");++depth;
        for(auto arm:e->arms){
          statement("if ("+patternCondition(arm->pattern,subject,location)+") {");++depth;
          statement("if (yield* nex.scopeTask"+taskTypes("boolean")+"(function* (): task.Step<boolean> {");++depth;scopes.emplace_back();statement(patternBindings(arm->pattern,subject,location));
          if(arm->guard)statement("if (!(yield* nex.conditionTask(function* (): task.Step<boolean> { return "+expr(e->args[arm->guard])+"; }))) return false;");
          block(arm->body,false);statement("return true;");scopes.pop_back();--depth;statement("})) break "+end+";");--depth;statement("}");
        }
        statement("nex.invalidEnum("+location+");");--depth;statement("}");--depth;statement("});");break;
      }
      }
      if(simple&&s->kind!=Stmt::Return&&s->kind!=Stmt::Throw&&s->kind!=Stmt::TypedThrow)statement("nex.endStatement();");
      mappings.push_back(llvm::json::Object{{"site",sites.at(s.get())},{"generated_line",int64_t(start)},{"file",s->span.file},{"line",int64_t(s->span.line)},{"column",int64_t(s->span.column)}});
    }
    if(scoped){--depth;statement("});");scopes.pop_back();}
  }
  void managedBlock(const std::vector<S> &body,bool scoped){
    if(taskMode){managedTaskBlock(body,scoped);return;}
    if(scoped){scopes.emplace_back();statement("nex.scope(() => {");++depth;}
    for(auto s:body){
      auto start=line;
      bool simple=s->kind==Stmt::Let||s->kind==Stmt::Var||s->kind==Stmt::Assign||s->kind==Stmt::Expression||s->kind==Stmt::Return||s->kind==Stmt::Throw||s->kind==Stmt::TypedThrow;
      if(simple)statement("nex.beginStatement();");
      switch(s->kind){
      case Stmt::Let:case Stmt::Var:{auto value=expr(s->expr),name=declare(s->name);statement(std::string(s->kind==Stmt::Let?"const ":"let ")+name+": "+type(s->type)+" = "+value+";");statement("nex.root(() => "+name+");");break;}
      case Stmt::Assign:statement(local(s->name)+" = "+expr(s->expr)+";");break;
      case Stmt::Expression:statement(expr(s->expr)+";");break;
      case Stmt::Return:statement("nex.returned("+(s->expr?expr(s->expr):std::string{})+");");break;
      case Stmt::TypedThrow:{auto shape=payloadShape(s->type);statement("sourceException.raiseTyped("+quote(s->errorTypeKey)+", "+quote(typeName(s->type))+", "+expr(s->expr)+", "+quote(shape.first)+", "+quote(shape.second)+", "+site(s)+");");break;}
      case Stmt::Throw:
        if(s->expr)statement("sourceException.raise("+expr(s->expr->args[0])+", "+expr(s->expr->args[1])+", "+site(s)+");");
        else{if(caughtSourceErrors.empty())throw Error("E_INTERNAL","managed rethrow lost its lexical handler",s->span);statement("sourceException.rethrow("+caughtSourceErrors.back()+");");}break;
      case Stmt::TypedTry:case Stmt::Try:managedHandler(s);break;
      case Stmt::CatchClause:throw Error("E_INTERNAL","handler clause outside managed protected statement",s->span);
      case Stmt::Finally:
        statement("nex.finalize(() => {");++depth;block(s->body);--depth;
        statement("}, () => {");++depth;block(s->alternative);--depth;statement("});");break;
      case Stmt::If:
        statement("if (nex.condition(() => "+expr(s->expr)+")) {");++depth;block(s->body);--depth;
        if(!s->alternative.empty()){statement("} else {");++depth;block(s->alternative);--depth;}statement("}");break;
      case Stmt::While:
        statement("while (nex.condition(() => "+expr(s->expr)+")) {");++depth;block(s->body);--depth;statement("}");break;
      case Stmt::Match:{
        auto e=s->expr;auto subject="match_"+std::to_string(++unique),end="match_end_"+std::to_string(++unique),location=site(e->args[0]);
        statement("nex.scope(() => {");++depth;statement("const "+subject+" = "+expr(e->args[0])+";");statement("nex.root(() => "+subject+");");statement(end+": {");++depth;
        for(auto arm:e->arms){
          statement("if ("+patternCondition(arm->pattern,subject,location)+") {");++depth;
          statement("if (nex.scope(() => {");++depth;scopes.emplace_back();statement(patternBindings(arm->pattern,subject,location));
          if(arm->guard)statement("if (!nex.condition(() => "+expr(e->args[arm->guard])+")) return false;");
          block(arm->body,false);statement("return true;");scopes.pop_back();--depth;statement("})) break "+end+";");--depth;statement("}");
        }
        statement("nex.invalidEnum("+location+");");--depth;statement("}");--depth;statement("});");break;
      }
      }
      if(simple&&s->kind!=Stmt::Return&&s->kind!=Stmt::Throw&&s->kind!=Stmt::TypedThrow)statement("nex.endStatement();");
      mappings.push_back(llvm::json::Object{{"site",sites.at(s.get())},{"generated_line",int64_t(start)},{"file",s->span.file},{"line",int64_t(s->span.line)},{"column",int64_t(s->span.column)}});
    }
    if(scoped){--depth;statement("});");scopes.pop_back();}
  }
  void block(const std::vector<S> &body,bool scoped=true){
    if(managedMode){managedBlock(body,scoped);return;}
    if(scoped)scopes.emplace_back();
    for(auto s:body){
      auto start=line;
      if(taskMode)statement("yield* task.checkpoint("+site(s)+");");
      switch(s->kind){
      case Stmt::TypedThrow:{
        if(!isTypedSourceErrorLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","typed raise requires language0.27",s->span);
        auto shape=payloadShape(s->type);
        statement("sourceException.raiseTyped("+quote(s->errorTypeKey)+", "+quote(typeName(s->type))+", "+expr(s->expr)+", "+quote(shape.first)+", "+quote(shape.second)+", "+site(s)+");");
        break;
      }
      case Stmt::TypedTry:{
        if(!isTypedSourceErrorLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","typed handlers require language0.27",s->span);
        auto done="handler_done_"+std::to_string(++unique),error="source_error_"+std::to_string(++unique),payload="source_payload_"+std::to_string(++unique);
        statement(done+": {");++depth;statement("try {");++depth;block(s->body);--depth;statement("} catch ("+error+") {");++depth;
        statement("const "+payload+" = sourceException.details("+error+");");
        statement("if ("+payload+" === undefined) throw "+error+";");
        for(auto clause:s->alternative){
          bool typed=clause->type!=Type::Unknown;
          statement("if ("+(typed?"sourceException.matches("+payload+", "+quote(clause->errorTypeKey)+")":std::string("true"))+") {");++depth;scopes.emplace_back();
          auto name=declare(clause->name);
          if(typed){auto shape=payloadShape(clause->type);statement("const "+name+": "+type(clause->type)+" = sourceException.readTyped<"+type(clause->type)+">("+payload+", "+quote(clause->errorTypeKey)+", "+quote(shape.first)+", "+quote(shape.second)+", "+site(clause)+");");}
          else{statement("const "+name+": string = "+payload+".code;");auto message=declare(clause->catchMessage);statement("const "+message+": string = "+payload+".message;");}
          caughtSourceErrors.push_back(error);
          if(clause->expr){statement("if ("+expr(clause->expr)+") {");++depth;}
          block(clause->body,false);statement("break "+done+";");
          if(clause->expr){--depth;statement("}");}
          caughtSourceErrors.pop_back();scopes.pop_back();--depth;statement("}");
        }
        statement("throw "+error+";");--depth;statement("}");--depth;statement("}");break;
      }
      case Stmt::CatchClause:throw Error("E_INTERNAL","handler clause outside protected statement",s->span);
      case Stmt::Finally:{
        auto run="finally_run_"+std::to_string(++unique),error="finally_error_"+std::to_string(++unique),fatal="finally_fatal_"+std::to_string(++unique);
        statement("let "+run+" = true;");statement("let "+fatal+": unknown = undefined;");
        statement("try {");++depth;block(s->body);--depth;
        statement("} catch ("+error+") {");++depth;
        statement(run+" = sourceException.details("+error+") !== undefined || nex.propagatedFailure("+error+") !== undefined;");
        statement(fatal+" = "+error+";");statement("throw "+error+";");--depth;
        statement("} finally {");++depth;statement("if ("+run+(taskMode?" && task.finalizerEnabled()":"")+") {");++depth;
        block(s->alternative);--depth;statement("} else if (!"+run+") {");++depth;statement("throw "+fatal+";");--depth;statement("}");--depth;statement("}");break;
      }
      case Stmt::Try:{
        if(!exceptionPrototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require the experimental TypeScript emitter",s->span);
        auto error="source_error_"+std::to_string(++unique),payload="source_payload_"+std::to_string(++unique);
        statement("try {");++depth;block(s->body);--depth;statement("} catch ("+error+") {");++depth;
        statement("const "+payload+" = sourceException.details("+error+");");
        statement("if ("+payload+" === undefined) throw "+error+";");
        scopes.emplace_back();
        auto code=declare(s->name);statement("const "+code+": string = "+payload+".code;");
        auto message=declare(s->catchMessage);statement("const "+message+": string = "+payload+".message;");
        caughtSourceErrors.push_back(error);
        if(s->expr)statement("if (!("+expr(s->expr)+")) throw "+error+";");
        block(s->alternative,false);caughtSourceErrors.pop_back();scopes.pop_back();
        --depth;statement("}");break;
      }
      case Stmt::Throw:{
        if(!exceptionPrototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require the experimental TypeScript emitter",s->span);
        if(s->expr)statement("sourceException.raise("+expr(s->expr->args[0])+", "+expr(s->expr->args[1])+", "+site(s)+");");
        else{if(caughtSourceErrors.empty())throw Error("E_INTERNAL","rethrow lost its lexical TypeScript catch",s->span);statement("throw "+caughtSourceErrors.back()+";");}
        break;
      }
      case Stmt::Let:case Stmt::Var:{auto value=expr(s->expr);auto name=declare(s->name);statement(std::string(s->kind==Stmt::Let?"const ":"let ")+name+": "+type(s->type)+" = "+value+";");break;}
      case Stmt::Assign:statement(local(s->name)+" = "+expr(s->expr)+";");break;
      case Stmt::Expression:statement(expr(s->expr)+";");break;
      case Stmt::Return:statement(s->expr?"return "+expr(s->expr)+";":"return;");break;
      case Stmt::If:
        statement("if ("+expr(s->expr)+") {");++depth;block(s->body);--depth;
        if(!s->alternative.empty()){statement("} else {");++depth;block(s->alternative);--depth;}statement("}");break;
      case Stmt::Match:{
        auto e=s->expr;auto subject="match_"+std::to_string(++unique),end="match_end_"+std::to_string(++unique),location=site(e->args[0]);statement(end+": {");++depth;statement("const "+subject+" = "+expr(e->args[0])+";");
        for(auto arm:e->arms){statement("if ("+patternCondition(arm->pattern,subject,location)+") {");++depth;scopes.emplace_back();statement(patternBindings(arm->pattern,subject,location));if(arm->guard){statement("if ("+expr(e->args[arm->guard])+") {");++depth;}
          block(arm->body,false);statement("break "+end+";");if(arm->guard){--depth;statement("}");}scopes.pop_back();--depth;statement("}");}
        statement("nex.invalidEnum("+location+");");--depth;statement("}");break;
      }
      case Stmt::While:statement("while ("+expr(s->expr)+") {");++depth;if(taskMode)statement("yield* task.checkpoint("+site(s)+");");else if(parallelEnabled)statement("nex.parallelPoll("+site(s->expr)+");");block(s->body);--depth;statement("}");break;
      }
      mappings.push_back(llvm::json::Object{{"site",sites.at(s.get())},{"generated_line",int64_t(start)},{"file",s->span.file},{"line",int64_t(s->span.line)},{"column",int64_t(s->span.column)}});
    }
    if(scoped)scopes.pop_back();
  }
public:
  explicit Generator(const Program &p,bool tasks=false,bool staging=false,bool exceptions=false,const nexrt::CellHeapLimits *managed=nullptr,bool hostValues=false,bool application=false):p(p),taskMode(tasks),privateSource(staging),exceptionPrototype(exceptions||isPublicSourceExceptionLanguage(p.sourceLanguage)),managedMode(managed!=nullptr),hostValues(hostValues),applicationMode(application),managedLimits(managed?*managed:nexrt::CellHeapLimits{}){
    if(p.sourceLanguage==SourceLanguage::ManagedReferencesPrototype&&!managedMode)throw Error("E_CELL_BACKEND","managed source requires its dedicated TypeScript emitter");
    if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype&&!exceptionPrototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require the dedicated experimental TypeScript emitter");
    if(!privateSource){for(const auto &f:p.functions)for(const auto &o:operationTree(p,f))if(o.ast)sites[o.ast]=o.site;return;}
    size_t sequence=0;std::function<void(E)> expression;std::function<void(const std::vector<S>&)> body;
    body=[&](const auto &statements){for(auto s:statements){
      sites.try_emplace(s.get(),"private-"+std::to_string(++sequence));
      expression(s->expr);
      if(s->kind!=Stmt::Match)childBlocks(s,body);
    }};
    expression=[&](E e){if(!e)return;sites.try_emplace(e.get(),"private-"+std::to_string(++sequence));for(auto a:e->args)expression(a);for(auto arm:e->arms)body(arm->body);};
    for(const auto &f:p.functions)body(f.body);
  }
  WebModule run(const std::map<std::string,std::string> &entries){
    if(entries.empty())throw Error("E_ENTRY","TypeScript requires at least one entry");
    for(const auto &[alias,name]:entries){
      if(alias.empty()||!std::all_of(alias.begin(),alias.end(),[](unsigned char c){return std::isalnum(c)||c=='_';})||std::isdigit(static_cast<unsigned char>(alias[0])))throw Error("E_INTERNAL","invalid TypeScript export name");
      visit(p.function(name));
    }
    write("// Generated from checked NEX "+std::string(programLanguage(p))+"; edit NEX sources.\nimport * as nex from './"+std::string(managedMode?"nex-managed-runtime.ts":"nex-runtime.ts")+"';\n\n");
    if(hostValues||applicationMode)write("import * as host from './nex-runtime.ts';\n\n");
    if(privateSource||p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype)write("// Private staging only; this module has no public source revision.\n");
    if(exceptionPrototype)write("import * as sourceException from './"+std::string(managedMode?"nex-managed-runtime.ts":"nex-source-exception-runtime.ts")+"';\n\n");
    if(taskMode)write("import * as task from './"+std::string(managedMode?"nex-managed-task-runtime.ts":"nex-task-runtime.ts")+"';\n\n");
    for(const auto &name:functions)if(usesParallelMap(p.function(name)))parallelEnabled=true;
    for(const auto &name:structures){
      const auto &s=p.structure(name);
      if(s.opaqueResource)throw Error("E_REALM","opaque resource declarations cannot be emitted to the browser",s.span);
      if(managedMode){write("type "+type(Type::record(name))+" = nex.RecordValue & { readonly [nex.TYPE]: "+quote(name)+" };\n\n");continue;}
      if(s.enumeration){write("export type "+type(Type::record(name))+" =\n");for(size_t i=0;i<s.variants.size();++i){const auto &variant=s.variants[i];write("  "+std::string(i?"| ":"  ")+"(nex.RecordValue & { readonly [nex.TYPE]: "+quote(name)+"; readonly [nex.CASE]: "+quote(variant.name)+"; ");for(const auto &field:variant.fields)write("readonly "+quote(field.name)+": "+type(field.type)+"; ");write("})\n");}write(";\n\n");continue;}
      write("export type "+type(Type::record(name))+" = nex.RecordValue & {\n  readonly [nex.TYPE]: "+quote(name)+";\n");
      for(const auto &field:s.fields)write("  readonly "+quote(field.name)+": "+type(field.type)+";\n");write("};\n\n");
    }
    if(hostValues||applicationMode){
      std::set<std::string> records;
      std::function<void(const Type&)> needed=[&](const Type &type){
        if(type.element)needed(*type.element);
        if(type.kind==Type::Record&&records.insert(type.name).second)
          for(auto field:p.structure(type.name).members())needed(field->type);
      };
      if(applicationMode){
        needed(p.function(entries.at("view")).result);needed(p.function(entries.at("update")).params.at(1).type);
        for(const auto &alias:{"commands","worker_commands"})if(entries.contains(alias))needed(p.function(entries.at(alias)).result);
      }else for(const auto &[alias,name]:entries){const auto &function=p.function(name);needed(function.result);for(const auto &parameter:function.params)needed(parameter.type);}
      for(const auto &name:records){
        const auto &record=p.structure(name);
        auto fields=[&](const auto &members){for(const auto &field:members)write("readonly "+quote(field.name)+": "+hostValueType(field.type)+"; ");};
        write("export type "+hostValueType(Type::record(name))+" = ");
        if(record.enumeration){
          for(size_t i=0;i<record.variants.size();++i){const auto &variant=record.variants[i];
            write(std::string(i?" | ":"")+"(host.RecordValue & { readonly [host.TYPE]: "+quote(name)+"; readonly [host.CASE]: "+quote(variant.name)+"; ");fields(variant.fields);write("})");}
        }else{write("host.RecordValue & { readonly [host.TYPE]: "+quote(name)+"; ");fields(record.fields);write("}");}
        write(";\n\n");
      }
    }
    llvm::json::Array included;
    for(const auto &name:functions){
      const auto &f=p.function(name);scopes.clear();scopes.emplace_back();unique=0;caughtSourceErrors.clear();
      auto start=line;std::string signature=std::string(managedMode?"function":"export function")+(taskMode?"* ":" ")+symbol(f.name)+"(";
      for(size_t i=0;i<f.captures.size();++i){if(i)signature+=", ";signature+=declare(f.captures[i].name)+": "+type(f.captures[i].type);}
      for(size_t i=0;i<f.params.size();++i){if(i||!f.captures.empty())signature+=", ";signature+=declare(f.params[i].name)+": "+type(f.params[i].type);}
      write(signature+"): "+(taskMode?"task.Step<"+type(f.result)+">":type(f.result))+" {\n");depth=1;
      if(managedMode){
        std::string inputs;
        for(const auto &capture:f.captures){if(!inputs.empty())inputs+=", ";inputs+=local(capture.name);}
        for(const auto &param:f.params){if(!inputs.empty())inputs+=", ";inputs+=local(param.name);}
        if(taskMode){statement("task.enterTyped(["+quote(f.span.file)+", "+std::to_string(f.span.line)+", "+std::to_string(f.span.column)+"]);");statement("try {");++depth;}
        statement(taskMode?"return yield* nex.functionTaskBody"+taskTypes(type(f.result))+"(["+inputs+"], function* (): task.Step<void> {":"return nex.functionBody<"+type(f.result)+">(["+inputs+"], () => {");++depth;
        block(f.body,false);
        if(f.result!=Type::Unit)statement("throw new nex.NexError(\"E_INTERNAL\", \"checked function completed without a result\", ["+quote(f.span.file)+", "+std::to_string(f.span.line)+", "+std::to_string(f.span.column)+"]);");
        --depth;statement("});");
        if(taskMode){--depth;statement("} finally { task.leave(); }");}
      }else{
      if(taskMode){statement(std::string(isTypedSourceErrorLanguage(p.sourceLanguage)?"task.enterTyped([":"task.enter([")+quote(f.span.file)+", "+std::to_string(f.span.line)+", "+std::to_string(f.span.column)+"]);");statement("try {");++depth;}
      else if(parallelEnabled){statement("nex.parallelEnter(["+quote(f.span.file)+", "+std::to_string(f.span.line)+", "+std::to_string(f.span.column)+"]);");statement("try {");++depth;}
      bool propagation=propagatesResult(f);
      if(propagation&&!taskMode){statement("return nex.resultScope<"+type(*f.result.element)+">((): "+type(f.result)+" => {");++depth;}
      block(f.body,false);
      // The checker proves non-unit source functions cannot fall through. JS
      // cancellation guards and branded throw helpers obscure that proof from
      // TypeScript's flow analysis. Keep an explicit fatal unreachable edge;
      // never fabricate a value or weaken the generated result type.
      if(f.result!=Type::Unit)statement("throw new nex.NexError(\"E_INTERNAL\", \"checked function completed without a result\", ["+quote(f.span.file)+", "+std::to_string(f.span.line)+", "+std::to_string(f.span.column)+"]);");
      if(propagation&&!taskMode){--depth;statement("});");}
      if(taskMode){--depth;if(propagation){statement("} catch (error) {");++depth;statement("const failure = nex.propagatedFailure(error);");statement("if (failure !== undefined) return failure;");statement("throw error;");--depth;}statement("} finally { task.leave(); }");}
      else if(parallelEnabled){--depth;statement("} finally { nex.parallelLeave(); }");}
      }
      depth=0;write("}\n\n");
      if(privateSource)included.push_back(llvm::json::Object{{"name",name},{"file",f.unit},{"source_line",int64_t(f.span.line)},{"generated_start",int64_t(start)},{"generated_end",int64_t(line-1)},{"private_location_hash",hash(name+":"+f.span.file+":"+std::to_string(f.span.begin)+":"+std::to_string(f.span.end))}});
      else included.push_back(llvm::json::Object{{"name",name},{"file",f.unit},{"source_line",int64_t(f.span.line)},{"generated_start",int64_t(start)},{"generated_end",int64_t(line-1)},{"hash",hash(json(canonical(f),false))},{"operations",operationSites(p,f)}});
    }
    if(isTypedSourceErrorLanguage(p.sourceLanguage)&&!managedMode){
      if(entries.contains("sourceErrorContracts"))throw Error("E_ENTRY","sourceErrorContracts is reserved for the compiler's checked type contracts");
      write("export const sourceErrorContracts: ReadonlyArray<sourceException.TransferContract> = sourceException.checkedTransferContracts([\n");
      for(const auto &[key,shape]:sourceContracts)write("  {key: "+quote(key)+", kind: "+quote(shape.first)+", nominal: "+quote(shape.second)+"},\n");
      write("]);\n");
    }
    llvm::json::Object hostContracts;
    for(const auto &[alias,name]:entries){
      if(applicationMode)continue;
      const auto limits="{maximumCells: "+std::to_string(managedLimits.maximumCells)+", maximumNodes: "+std::to_string(managedLimits.maximumNodes)+", maximumEdges: "+std::to_string(managedLimits.maximumEdges)+"}";
      if(hostValues){
        const auto &function=p.function(name);std::string parameters,arguments;llvm::json::Array inputs;
        for(size_t i=0;i<function.params.size();++i){const auto &parameter=function.params[i];auto schema=wireSchema(p,parameter.type);
          if(i){parameters+=", ";arguments+=", ";}
          parameters+="argument"+std::to_string(i)+": "+hostValueType(parameter.type);
          arguments+="nex.importValue<"+type(parameter.type)+">(argument"+std::to_string(i)+", "+json(schema,false)+")";
          inputs.push_back(std::move(schema));
        }
        llvm::json::Value result=nullptr;if(function.result!=Type::Unit)result=wireSchema(p,function.result);
        if(taskMode){
          if(!parameters.empty())parameters+=", ";parameters+="options: import('./nex-task-runtime.ts').Options = {}";
          write("export function "+alias+"("+parameters+"): Promise<"+hostValueType(function.result)+"> { return task.invokeValue<"+hostValueType(function.result)+">(function* (): task.Step<"+type(function.result)+"> { return yield* nex.scopeTask"+taskTypes(type(function.result))+"(function* (): task.Step<"+type(function.result)+"> { return yield* "+symbol(function.name)+"("+arguments+"); }); }, "+limits+", "+(function.result==Type::Unit?"undefined":json(result,false))+", options); }\n");
        }else write("export function "+alias+"("+parameters+"): "+hostValueType(function.result)+" { return nex.invokeValue<"+hostValueType(function.result)+">(() => "+symbol(function.name)+"("+arguments+"), "+limits+(function.result==Type::Unit?"":", "+json(result,false))+"); }\n");
        hostContracts[alias]=llvm::json::Object{{"symbol",function.name},{"parameters",std::move(inputs)},{"result",std::move(result)}};
      }
      else if(managedMode){
        if(taskMode)write("export function "+alias+"(options: import('./nex-task-runtime.ts').Options = {}): Promise<nex.Execution> { return task.run(() => "+symbol(p.function(name).name)+"(), "+limits+", options); }\n");
        else write("export function "+alias+"(): nex.Execution { return nex.run(() => "+symbol(p.function(name).name)+"(), "+limits+"); }\n");
      }
      else write("export { "+symbol(p.function(name).name)+" as "+alias+" };\n");
    }
    if(managedMode){auto mapping=llvm::json::Object{{"schema",hostValues?"nex.private-typescript-managed-value-map/1":"nex.private-typescript-managed-map/1"},{"language",programLanguage(p)},
      {"public_source_enabled",false},{"public_revision",false},{"entry_text_hash",hash(p.source)},
      {"functions",std::move(included)},{"statements",std::move(mappings)},{"execution","sequential-owned-heap"}};
      if(hostValues){mapping["host_entry_contracts"]=std::move(hostContracts);mapping["host_values"]="immutable snapshots; no live reference escapes; one heap per call";}
      if(taskMode){mapping["schema"]="nex.private-typescript-reference-tasks/1";mapping["execution"]="owner-task-generator";mapping["checked_revision"]=revision(p);mapping["ordinary_CLI"]=false;}
      if(p.sourceLanguage==SourceLanguage::References030&&(!taskMode||hostValues)){
        mapping["schema"]=taskMode?"nex.typescript-map/4":"nex.typescript-map/3";mapping["revision"]=revision(p);mapping["source_hash"]=hash(json(sourceBundle(p),false));
        mapping["public_revision"]=true;mapping["source_version_selected"]=true;
        mapping["public_source_enabled"]=true;
        mapping["ordinary_CLI"]=true;
      }
      if(applicationMode){
        mapping["schema"]="nex.typescript-application/1";mapping["revision"]=revision(p);mapping["source_hash"]=hash(json(sourceBundle(p),false));
        mapping["public_revision"]=true;mapping["source_version_selected"]=true;mapping["public_source_enabled"]=true;mapping["ordinary_CLI"]=true;
        mapping["execution"]="serialized-application-generators";
        mapping["state_boundary"]="application-owned opaque state; copied wire events/views/commands";
        llvm::json::Object roots;for(const auto &[alias,name]:entries)roots[alias]=name;mapping["application_entries"]=std::move(roots);
      }
      if(!p.units.empty()){
        llvm::json::Object units;
        for(const auto &name:functions){const auto &unit=p.function(name).unit;if(p.units.contains(unit))units[unit]=hash(p.units.at(unit).source);}
        for(const auto &name:structures){const auto &unit=p.structure(name).unit;if(p.units.contains(unit))units[unit]=hash(p.units.at(unit).source);}
        mapping["reachable_source_units"]=std::move(units);
      }
      return {out.str(),std::move(mapping),taskMode,true,true};
    }
    if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype)return {out.str(),llvm::json::Object{{"schema","nex.private-typescript-exception-map/1"},{"language",programLanguage(p)},{"source_support",false},{"public_revision",false},{"entry_text_hash",hash(p.source)},{"functions",std::move(included)},{"statements",std::move(mappings)},{"execution",taskMode?"task-generator":"synchronous"},{"task_source_exceptions",taskMode}},taskMode,true};
    if(privateSource)return {out.str(),llvm::json::Object{{"schema","nex.private-typescript-task-map/1"},{"language",programLanguage(p)},{"public_source_tasks",false},{"entry_text_hash",hash(p.source)},{"functions",std::move(included)},{"statements",std::move(mappings)}},taskMode};
    if(isTypedSourceErrorLanguage(p.sourceLanguage))return {out.str(),llvm::json::Object{{"schema",isContractsLanguage(p.sourceLanguage)?"nex.development-typescript/028-1":"nex.development-typescript/027-3"},{"language",programLanguage(p)},{"public_revision",false},{"source027_delivery_accepted",false},{"entry_text_hash",hash(p.source)},{"functions",std::move(included)},{"statements",std::move(mappings)},{"execution",taskMode?"task-generator":"synchronous"},{"source_exceptions","nex.source-errors/2"},{"source_transfer_contracts",int64_t(sourceContracts.size())}},taskMode,true};
    auto mapping=llvm::json::Object{{"schema","nex.typescript-map/1"},{"language",programLanguage(p)},{"revision",revision(p)},{"source_hash",hash(json(sourceBundle(p),false))},{"functions",std::move(included)},{"statements",std::move(mappings)},{"execution",taskMode?"task-generator":"synchronous"}};
    if(exceptionPrototype){mapping["source_exceptions"]="nex.source-errors/1";mapping["task_source_exceptions"]=taskMode;}
    return {out.str(),std::move(mapping),taskMode,exceptionPrototype};
  }
};
}
WebModule emitTypeScript(const Program &p,const std::map<std::string,std::string> &entries){

  if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype)throw Error("E_EXCEPTION_BACKEND","private source exceptions require TypeScript lowering before publication");
  rejectUnloweredTasks(p,"TypeScript emission");
  std::set<std::string> roots;for(const auto &[alias,name]:entries)roots.insert(name);
  validateManagedReferenceExecution(p,roots);
  const bool managed=p.sourceLanguage==SourceLanguage::References030&&usesManagedReferences(p,roots);
  bool tasks=false;
  if(isPublicTaskLanguage(p)){
    std::set<std::string> visited;
    std::function<void(const Function&)> visit=[&](const Function &function){
      if(!visited.insert(function.name).second)return;
      tasks|=function.effects.contains("task");
      for(const auto &dependency:function.dependencies)visit(p.function(dependency));
    };
    for(const auto &[alias,name]:entries){(void)alias;visit(p.function(name));}
  }
  if(managed){
    nexrt::CellHeapLimits limits;validateManagedValueEntries(p,entries,limits);
    return Generator(p,tasks,false,true,&limits,true).run(entries);
  }
  return Generator(p,tasks).run(entries);
}
WebModule emitTypeScriptDelivery(const Program &p,const std::map<std::string,std::string> &entries){
  auto module=emitTypeScript(p,entries);
  if(module.managedReferences){
    const auto *mapping=module.mapping.getAsObject();
    if(p.sourceLanguage!=SourceLanguage::References030||!mapping||mapping->getString("schema")!=(module.asynchronous?"nex.typescript-map/4":"nex.typescript-map/3")||mapping->getString("revision")!=revision(p))throw Error("E_CELL_BACKEND","managed delivery requires a checked versioned reference source map");
    return module;
  }
  if(!isTypedSourceErrorLanguage(p.sourceLanguage))return module;
  const auto *old=module.mapping.getAsObject();
  if(!old||old->getString("schema")!=(isContractsLanguage(p.sourceLanguage)?"nex.development-typescript/028-1":"nex.development-typescript/027-3")||
     old->getString("language")!=programLanguage(p)||!old->getArray("functions")||
     !old->getArray("statements")||!old->getInteger("source_transfer_contracts"))
    throw Error("E_INTERNAL","checked027 delivery requires its matching generated source map");
  module.mapping=llvm::json::Object{{"schema","nex.typescript-map/2"},{"language",programLanguage(p)},
    {"revision",revision(p)},{"source_hash",hash(json(sourceBundle(p),false))},
    {"functions",llvm::json::Array(*old->getArray("functions"))},
    {"statements",llvm::json::Array(*old->getArray("statements"))},
    {"execution",module.asynchronous?"task-generator":"synchronous"},
    {"source_exceptions","nex.source-errors/2"},{"task_source_exceptions",module.asynchronous},
    {"source_transfer_contracts",*old->getInteger("source_transfer_contracts")}};
  return module;
}
WebModule emitSourceExceptionsPrototypeTypeScript(const Program &p,const std::map<std::string,std::string> &entries){
  if(sourceExceptionTasksPrototype(p))throw Error("E_EXCEPTION_BACKEND","source task exceptions require generator/scheduler integration before TypeScript execution");
  if(p.sourceLanguage!=SourceLanguage::SourceExceptions025Prototype)throw Error("E_LANGUAGE_VERSION","experimental TypeScript exception emitter requires the private identity");
  return Generator(p,false,false,true).run(entries);
}
WebModule emitSourceExceptionTasksPrototypeTypeScript(const Program &p,const std::map<std::string,std::string> &entries){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","task exception TypeScript emitter requires the separate private task parser");
  return Generator(p,true,false,true).run(entries);
}
WebModule emitTaskTypeScript(const Program &p,const std::map<std::string,std::string> &entries){if(!p.taskPrototype)throw Error("E_TASK_STATE","private TypeScript tasks require checked prototype source");return Generator(p,true,true).run(entries);}
WebModule emitManagedReferencesPrototypeTypeScript(const Program &p,const std::string &entry,nexrt::CellHeapLimits limits){
  if(p.sourceLanguage!=SourceLanguage::ManagedReferencesPrototype)throw Error("E_LANGUAGE_VERSION","managed TypeScript requires its dedicated private frontend");
  for(const auto &function:p.functions)if(!function.checked&&!function.traitSignature)throw Error("E_CELL_STATE","managed TypeScript requires a fully checked program",function.span);
  const auto &function=p.function(entry);
  if(!function.params.empty()||!function.captures.empty())throw Error("E_CELL_ENTRY","managed TypeScript entry must take no arguments",function.span);
  if(function.result!=Type::Unit&&!satisfiesConstraint(p,function.result,"wire"))throw Error("E_CELL_ENTRY","managed TypeScript result must be unit or an immutable wire value",function.span);
  for(auto value:{limits.maximumCells,limits.maximumNodes,limits.maximumEdges})if(!value||value>9007199254740991ULL)throw Error("E_CELL_LIMIT","TypeScript managed heap limits must be positive safe integers",function.span);
  return Generator(p,false,true,true,&limits).run({{"main",entry}});
}
WebModule emitManagedApplicationTypeScript(const Program &p,const std::map<std::string,std::string> &entries,nexrt::CellHeapLimits limits){
  if(p.sourceLanguage!=SourceLanguage::References030)throw Error("E_LANGUAGE_VERSION","persistent browser applications require source0.30");
  for(const auto &f:p.functions)if(!f.checked&&!f.traitSignature)throw Error("E_CELL_STATE","persistent browser applications require checked source",f.span);
  for(auto value:{limits.maximumCells,limits.maximumNodes,limits.maximumEdges})if(!value||value>9007199254740991ULL)throw Error("E_CELL_LIMIT","application heap limits must be positive safe integers");
  for(const auto *alias:{"initial","update","view","title"})if(!entries.contains(alias))throw Error("E_WEB_SIGNATURE",std::string("missing application entry ")+alias);
  for(const auto &[alias,name]:entries)if(alias!="initial"&&alias!="update"&&alias!="view"&&alias!="title"&&alias!="commands"&&alias!="worker_commands")throw Error("E_WEB_SIGNATURE","unknown persistent application entry "+alias);
  const auto &initial=p.function(entries.at("initial")),&update=p.function(entries.at("update")),&view=p.function(entries.at("view")),&title=p.function(entries.at("title"));
  const auto state=initial.result,event=Type::record("std::web::Event");
  auto signature=[&](const Function &f,const std::vector<Type> &parameters,const Type &result){
    bool valid=!f.test&&f.realm!="server"&&f.captures.empty()&&f.typeParameters.empty()&&f.params.size()==parameters.size()&&f.result==result;
    if(valid)for(size_t i=0;i<parameters.size();++i)valid&=f.params[i].type==parameters[i];
    for(const auto &effect:f.effects)valid&=effect=="state"||effect=="task"||effect=="throw";
    if(!valid)throw Error("E_WEB_SIGNATURE","invalid persistent application entry "+f.name,f.span);
  };
  if(state==Type::Unit||containsTaskAuthority(p,state))throw Error("E_WEB_SIGNATURE","persistent state must be non-unit and cannot retain task/scope/channel authority",initial.span);
  signature(initial,{},state);signature(update,{state,event},state);signature(view,{state},Type::record("std::web::View"));signature(title,{},Type::Str);
  for(const auto *alias:{"commands","worker_commands"})if(entries.contains(alias)){
    const auto &f=p.function(entries.at(alias));signature(f,{state,state,event},f.result);
    if(f.result.kind!=Type::List)throw Error("E_WEB_SIGNATURE","application commands must return a wire list",f.span);
    (void)wireSchema(p,f.result);
  }
  std::set<std::string> visited;
  std::function<void(const Function&)> visit=[&](const Function &f){if(!visited.insert(f.name).second)return;if(usesParallelMap(f))throw Error("E_CELL_CONCURRENCY","persistent application source uses one cooperative heap owner",f.span);for(const auto &name:f.dependencies)visit(p.function(name));};
  for(const auto &[alias,name]:entries)visit(p.function(name));
  auto module=Generator(p,true,false,true,&limits,false,true).run(entries);
  const auto eventSchema=json(wireSchema(p,event),false),viewSchema=json(wireSchema(p,view.result),false),textSchema=json(wireSchema(p,Type::Str),false);
  const auto hasCommands=entries.contains("commands"),hasWorkers=entries.contains("worker_commands");
  const auto commandType=hasCommands?hostValueType(*p.function(entries.at("commands")).result.element):std::string("host.RecordValue & {readonly kind:string; readonly id:string; readonly method:string; readonly path:string; readonly body:string; readonly token:string; readonly action:string; readonly timeout_ms:bigint}");
  const auto workerType=hasWorkers?hostValueType(*p.function(entries.at("worker_commands")).result.element):std::string("host.RecordValue & {readonly kind:string; readonly id:string; readonly input:host.Result<host.Value>; readonly action:string; readonly timeout_ms:bigint}");
  auto &out=module.source;
  out+="\nimport {Application} from './nex-managed-application.ts';\n";
  out+="export type View = "+hostValueType(view.result)+";\nexport type Event = "+hostValueType(event)+";\n";
  out+="export type Command = "+commandType+";\nexport type WorkerCommand = "+workerType+";\n";
  out+="export type ApplicationSnapshot = Readonly<{title:string; view:View; commands:ReadonlyArray<Command>; worker_commands:ReadonlyArray<WorkerCommand>}>;\n";
  out+="export function makeEvent(name:string,value:string,path:string):Event {return host.record<Event>('std::web::Event', [['name',host.string(name)],['value',host.string(value)],['path',host.string(path)]]);}\n";
  out+="export function createApplication(options:import('./nex-managed-application.ts').ApplicationOptions = {}):Application<Event,ApplicationSnapshot> {\n";
  out+=" return new Application<Event,ApplicationSnapshot>({\n";
  out+="  copyEvent: event => nex.copyHostValue<Event>(event,"+eventSchema+"),\n";
  auto bundle=[&](bool first){
    std::string code="";
    if(first)code+="const next = yield* "+symbol(initial.name)+"(); ";
    else code+="const before = state as "+typescriptType(state,true,true)+"; const input = nex.importValue<"+typescriptType(event,true,true)+">(event,"+eventSchema+"); const next = yield* "+symbol(update.name)+"(before,input); ";
    code+="const work = "+std::string(!first&&hasCommands?"yield* "+symbol(entries.at("commands"))+"(before,next,input)":"nex.list<nex.Value>([])")+"; ";
    code+="const worker = "+std::string(!first&&hasWorkers?"yield* "+symbol(entries.at("worker_commands"))+"(before,next,input)":"nex.list<nex.Value>([])")+"; ";
    code+="const heading = yield* "+symbol(title.name)+"(); const tree = yield* "+symbol(view.name)+"(next); ";
    return code+"return nex.record('$nex.application.frame', [['state',next],['title',heading],['view',tree],['commands',work],['worker_commands',worker]]);";
  };
  out+="  initial: function* ():task.Step<nex.Value> {return yield* nex.scopeTask<task.Request,task.Item,nex.Value>(function* ():task.Step<nex.Value> {"+bundle(true)+"});},\n";
  out+="  update: function* (state,event):task.Step<nex.Value> {return yield* nex.scopeTask<task.Request,task.Item,nex.Value>(function* ():task.Step<nex.Value> {"+bundle(false)+"});},\n";
  out+="  accept: value => {const frame=value as nex.RecordValue; const state=nex.field<nex.Value>(frame,0); const snapshot=Object.freeze({title:nex.exportValue<string>(nex.field(frame,1),"+textSchema+"),view:nex.exportValue<View>(nex.field(frame,2),"+viewSchema+"),commands:";
  out+=hasCommands?"nex.exportValue<ReadonlyArray<Command>>(nex.field(frame,3),"+json(wireSchema(p,p.function(entries.at("commands")).result),false)+")":"Object.freeze([])";
  out+=",worker_commands:";
  out+=hasWorkers?"nex.exportValue<ReadonlyArray<WorkerCommand>>(nex.field(frame,4),"+json(wireSchema(p,p.function(entries.at("worker_commands")).result),false)+")":"Object.freeze([])";
  out+="});return {state,snapshot};}\n },{maximumCells:"+std::to_string(limits.maximumCells)+",maximumNodes:"+std::to_string(limits.maximumNodes)+",maximumEdges:"+std::to_string(limits.maximumEdges)+"},options);\n}\n";
  return module;
}

WebModule emitManagedReferenceTasksDevelopmentTypeScript(const Program &p,const std::string &entry,nexrt::CellHeapLimits limits){
  if(p.sourceLanguage!=SourceLanguage::References030)throw Error("E_LANGUAGE_VERSION","managed TypeScript tasks require source0.30");
  for(const auto &function:p.functions)if(!function.checked&&!function.traitSignature)throw Error("E_CELL_STATE","managed TypeScript tasks require checked source",function.span);
  const auto &function=p.function(entry);
  if(!function.params.empty()||!function.captures.empty()||(function.result!=Type::Unit&&!satisfiesConstraint(p,function.result,"wire")))throw Error("E_CELL_ENTRY","managed task entry takes no arguments and returns unit or an immutable wire value",function.span);
  for(auto value:{limits.maximumCells,limits.maximumNodes,limits.maximumEdges})if(!value||value>9007199254740991ULL)throw Error("E_CELL_LIMIT","TypeScript managed heap limits must be positive safe integers",function.span);
  std::set<std::string> seen;std::function<void(const Function&)> visit=[&](const Function &f){
    if(!seen.insert(f.name).second)return;
    if(usesParallelMap(f))throw Error("E_CELL_CONCURRENCY","managed TypeScript tasks require cooperative owner execution",f.span);
    for(const auto &dependency:f.dependencies)visit(p.function(dependency));
  };visit(function);
  return Generator(p,true,true,true,&limits).run({{"main",entry}});
}
namespace {
void validateManagedValueEntries(const Program &p,const std::map<std::string,std::string> &entries,nexrt::CellHeapLimits limits){
  for(const auto &function:p.functions)if(!function.checked&&!function.traitSignature)throw Error("E_CELL_STATE","managed value exports require a fully checked program",function.span);
  for(auto value:{limits.maximumCells,limits.maximumNodes,limits.maximumEdges})if(!value||value>9007199254740991ULL)throw Error("E_CELL_LIMIT","TypeScript managed heap limits must be positive safe integers");
  static const std::set<std::string> reserved={"await","break","case","catch","class","const","continue","debugger","default","delete","do","else","enum","export","extends","false","finally","for","function","if","import","in","instanceof","new","null","return","super","switch","this","throw","true","try","typeof","var","void","while","with","yield","implements","interface","let","package","private","protected","public","static","arguments","eval","nex","host","sourceException","task"};
  std::set<std::string> internal;for(const auto &function:p.functions)internal.insert(symbol(function.name));
  for(const auto &[alias,name]:entries){
    if(alias.empty()||std::isdigit(static_cast<unsigned char>(alias[0]))||!std::all_of(alias.begin(),alias.end(),[](unsigned char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_';})||reserved.contains(alias)||internal.contains(alias))throw Error("E_ENTRY","managed host export alias is invalid or conflicts with a generated binding: "+alias);
    const auto &function=p.function(name);
    if(!function.captures.empty()||(function.result!=Type::Unit&&!satisfiesConstraint(p,function.result,"wire")))throw Error("E_CELL_ENTRY","managed host result must be unit or an immutable wire value",function.span);
    for(const auto &parameter:function.params)if(!satisfiesConstraint(p,parameter.type,"wire"))throw Error("E_CELL_ENTRY","managed host arguments must be immutable wire values",parameter.span);
  }
}
}
WebModule emitManagedReferencesValueTypeScript(const Program &p,const std::map<std::string,std::string> &entries,nexrt::CellHeapLimits limits){
  if(p.sourceLanguage!=SourceLanguage::ManagedReferencesPrototype)throw Error("E_LANGUAGE_VERSION","managed value exports require the private reference frontend");
  validateManagedValueEntries(p,entries,limits);
  return Generator(p,false,true,true,&limits,true).run(entries);
}
void writeWebModule(const WebModule &module,const std::string &directory){
  auto output=std::filesystem::path(directory);
  writeFile((output/"program.ts").string(),module.source);
  writeFile((output/"nex-runtime.ts").string(),readFile(resourceFile("web/nex-runtime.ts")));
  writeFile((output/"nex-bytes.ts").string(),readFile(resourceFile("web/nex-bytes.ts")));
  if(module.managedReferences){
    for(const auto *name:{"nex-managed-heap.ts","nex-managed-context.ts","nex-managed-runtime.ts"})
      writeFile((output/name).string(),readFile(resourceFile(std::string("web/")+name)));
    if(module.asynchronous)for(const auto *name:{"nex-managed-task-runtime.ts","nex-task-runtime.ts","nex-source-exception-runtime.ts"})
      writeFile((output/name).string(),readFile(resourceFile(std::string("web/")+name)));
    if(module.mapping.getAsObject()&&module.mapping.getAsObject()->getString("schema")=="nex.typescript-application/1")
      writeFile((output/"nex-managed-application.ts").string(),readFile(resourceFile("web/nex-managed-application.ts")));
  }else if(module.privateSourceExceptions||module.asynchronous){
    writeFile((output/"nex-source-exception-runtime.ts").string(),readFile(resourceFile("web/nex-source-exception-runtime.ts")));
    writeFile((output/"nex-task-runtime.ts").string(),readFile(resourceFile("web/nex-task-runtime.ts")));
  }
  writeFile((output/"nex-map.json").string(),json(module.mapping)+"\n");
}
void writeTaskTypeScriptModule(const WebModule &module,const std::string &directory){
  writeWebModule(module,directory);
}
std::string webRuntimeInputs(const WebModule &module){
  auto source=readFile(resourceFile("web/nex-runtime.ts"))+readFile(resourceFile("web/nex-bytes.ts"));
  if(module.managedReferences){for(const auto *name:{"nex-managed-heap.ts","nex-managed-context.ts","nex-managed-runtime.ts"})source+=readFile(resourceFile(std::string("web/")+name));if(module.asynchronous)for(const auto *name:{"nex-managed-task-runtime.ts","nex-task-runtime.ts","nex-source-exception-runtime.ts"})source+=readFile(resourceFile(std::string("web/")+name));}
  else if(module.asynchronous||module.privateSourceExceptions)source+=readFile(resourceFile("web/nex-task-runtime.ts"))+readFile(resourceFile("web/nex-source-exception-runtime.ts"));
  if(module.mapping.getAsObject()&&module.mapping.getAsObject()->getString("schema")=="nex.typescript-application/1")source+=readFile(resourceFile("web/nex-managed-application.ts"));
  return source;
}
}
