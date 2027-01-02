#include "nex/sdk_intrinsics.h"
#include "nex/task_frontend.h"
#include "nex/task_lifetime.h"
#include "nex/language.h"
#include "nex/verification.h"
#include "local_usage.h"
#include "nex/frontend_diagnostics.h"
#include "nex/diagnostic_catalogue.h"
#include "nex/standard_library.h"
#include "nex/managed_references.h"
#include "nex/formatting.h"
#include "nex/cli.h"
#include "nex/list_build.h"
#include "nex/text_build.h"
#include "nex/bytes_build.h"
#include "nex/executable_path.h"
#include "nex/traits.h"
#include "llvm/Support/BLAKE3.h"
#include "llvm/ADT/APFloat.h"
#include "llvm/Support/FormatVariadic.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <cstdlib>
#include <functional>
#include "nex_value.h"
#ifdef _WIN32
#include "nex_host_windows.h"
#endif
#include "llvm/Support/Error.h"

namespace nex {
static bool effectParameterName(const std::string &effect){return effect.size()>1&&effect[0]=='?';}
static void collectEffectParameters(const Type &type,std::set<std::string> &result){
  if(type.kind==Type::Function)for(const auto &effect:type.effects)if(effectParameterName(effect))result.insert(effect);
  if(type.element)collectEffectParameters(*type.element,result);
  for(const auto &argument:type.arguments)collectEffectParameters(argument,result);
}
std::string floatLiteral(int64_t bits){return nexrt::formatFloat(nexrt::floatValue(bits));}
std::string typeName(Type t) {
  if(t.narrow())return t.name;
  if(t.fixed())return "Array<"+typeName(*t.element)+","+t.name+">";
  switch (t.kind) { case Type::I64: return "i64"; case Type::Bool: return "bool";
    case Type::F64:return "f64";case Type::Bytes:return "bytes";case Type::File:return "file";
    case Type::Unit: return "unit";case Type::Str:return "str";
    case Type::List:return "list<"+typeName(*t.element)+">";
    case Type::Result:return "result<"+typeName(*t.element)+">";
    case Type::Task:return "task<"+typeName(*t.element)+">";
    case Type::Channel:return "channel<"+typeName(*t.element)+">";
    case Type::Cell:return "cell<"+typeName(*t.element)+">";
    case Type::TaskScope:return "task_scope";
    case Type::Function:{std::string result=t.realm=="shared"?"fn(":t.realm+" fn(";for(size_t i=0;i<t.arguments.size();++i){if(i)result+=",";result+=typeName(t.arguments[i]);}result+=")->"+(t.element->kind==Type::Function?"("+typeName(*t.element)+")":typeName(*t.element));if(!t.effects.empty()){result+="!{";for(const auto &effect:t.effects){if(result.back()!='{')result+=",";result+=effect;}result+="}";}return result;}
    case Type::Record:return t.arguments.empty()?t.name:genericName(t.name,t.arguments);
    case Type::Parameter:return t.arguments.empty()?"$"+t.name:genericName("$"+t.name,t.arguments);
    case Type::Projection:return genericName(t.name,t.arguments);
    case Type::Constructor:{auto name=t.name=="$cell"?"cell":t.name;return t.arguments.empty()?name:genericName(name,t.arguments);}
    default: return "unknown"; }
}
static const std::array<std::string,7> effectNames={"io","db","fs","ffi","task","throw","state"};
bool supportsEffect(const Program &p,const std::string &effect){
  if(effect=="task")return p.taskPrototype;
  if(effect=="throw")return supportsSourceExceptions(p);
  if(effect=="state")return supportsManagedReferences(p);
  return std::find(effectNames.begin(),effectNames.end(),effect)!=effectNames.end();
}
const std::set<std::string> &builtinNames(bool tasks,bool resources){
  static const std::set<std::string> names=[] {
    std::set<std::string> result={"as_f64","as_i64","print","assert","len","str","push","set","slice","contains","ok","err","is_ok","unwrap","error_code","error_message","encode_json","decode_json","read_env","store_get","store_put","store_remove","store_keys","file_read_text","file_write_text","bytes","utf8_bytes","decode_utf8","encode_base64","decode_base64","file_read_bytes","file_write_bytes","file"};
    result.insert({"$cast_i32","$cast_u8","$cast_f32","$cast_i64","$cast_f64"});
    result.insert({"$read_external_json","$write_external_json","$select_external_json","$format_external_json"});
    result.insert("parallel_map");result.insert({"list","$list_start","$list_append","$list_finish","$text_join","$bytes_finish","$read_utc_millis","$read_monotonic_nanos","$scan_files","$fs_publish_bytes","$map_readonly","$http_public_query","$os_random_bytes","$run_process"});result.insert(streamFileBuiltins().begin(),streamFileBuiltins().end());
    for(const auto &builtin:nexrt::dense::signatures)result.insert("$"+std::string(builtin.name));
    for(const auto &builtin:icuIntrinsics)result.insert("$"+std::string(builtin.name));
    for(const auto &builtin:dataIntrinsics)result.insert("$"+std::string(builtin.name));
    for(auto name:collectionOps)result.insert("$"+std::string(name));
    for(const auto &builtin:nexrt::storage::signatures)result.insert("$"+std::string(builtin.name));
    for(const auto &builtin:bufferIntrinsics)result.insert("$"+std::string(builtin.name));
    for(const auto &builtin:sqlAsyncIntrinsics)result.insert("$"+std::string(builtin.name));
    for(const auto &builtin:sqlIntrinsics)result.insert("$"+std::string(builtin.name));
    for(const auto &builtin:utilityIntrinsics)result.insert("$"+std::string(builtin.name));
    return result;
  }();
  static const std::set<std::string> extended=[&]{auto result=names;result.insert(taskBuiltins().begin(),taskBuiltins().end());result.insert({"task","channel","task_scope"});return result;}();
  static const std::set<std::string> owned=[&]{auto result=names;result.insert(externalResourceBuiltins().begin(),externalResourceBuiltins().end());return result;}();
  static const std::set<std::string> all=[&]{auto result=extended;result.insert(externalResourceBuiltins().begin(),externalResourceBuiltins().end());return result;}();

  return resources?(tasks?all:owned):(tasks?extended:names);
}

size_t editDistance(const std::string &left,const std::string &right){
  std::vector<size_t> previous(right.size()+1),current(right.size()+1);
  for(size_t j=0;j<=right.size();++j)previous[j]=j;
  for(size_t i=1;i<=left.size();++i){
    current[0]=i;
    for(size_t j=1;j<=right.size();++j)current[j]=std::min({previous[j]+1,current[j-1]+1,previous[j-1]+(left[i-1]==right[j-1]?0:1)});
    previous.swap(current);
  }
  return previous.back();
}
std::string closestName(const std::string &name,const std::vector<std::string> &candidates){
  if(name.empty()||name.find("::")!=std::string::npos)return {};
  const size_t limit=std::max<size_t>(1,std::min<size_t>(3,name.size()/3+1));
  size_t best=limit+1,count=0;std::string selected;
  for(const auto &candidate:candidates){
    if(candidate.empty()||candidate==name)continue;
    auto distance=editDistance(name,candidate);
    if(distance<best){best=distance;count=1;selected=candidate;}
    else if(distance==best)++count;
  }
  return count==1&&best<=limit?selected:std::string{};
}
const std::set<std::string> &externalResourceBuiltins(){static const std::set<std::string> names={"resource_close","resource_is_open"};return names;}
bool supportsExternalResources(const Program &p){return supportsManagedReferences(p)||supportsSourceExceptionTasks(p)||p.sourceLanguage==SourceLanguage::OwnedResources021||p.sourceLanguage==SourceLanguage::TaskForeign022||p.sourceLanguage==SourceLanguage::TaskWrites023||p.sourceLanguage==SourceLanguage::TaskStreams024;}
const std::set<std::string> &streamFileBuiltins(){
  static const std::set<std::string> names={"file_open_read","file_open_write","file_open_append","file_read","file_write","file_seek","file_size","file_flush","file_close","file_is_open"};return names;
}
std::string readFile(const std::string &path) {
#ifdef _WIN32
  std::wstring native;
  try{native=nexrt::platform::wide(path);}
  catch(const nexrt::DataError &error){throw Error(error.code,error.message);}
  // An atomic publisher can still hold DELETE access after the new name is
  // visible. Full sharing also keeps an existing reader valid across rename.
  nexrt::host_windows::Handle in(CreateFileW(native.c_str(),GENERIC_READ,
      FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
  if(in.value==INVALID_HANDLE_VALUE)throw Error("E_FILE","cannot read "+path+"; Windows error "+std::to_string(GetLastError()));
  std::array<char,64*1024> buffer;std::string text;
  for(;;){
    DWORD count=0;auto ok=ReadFile(in.value,buffer.data(),DWORD(buffer.size()),&count,nullptr);
    if(!ok){auto error=GetLastError();if(error==ERROR_BROKEN_PIPE)return text;
      if(error!=ERROR_MORE_DATA)throw Error("E_FILE","cannot read "+path+"; Windows error "+std::to_string(error));}
    text.append(buffer.data(),count);if(!count)return text;
  }
#else
  std::unique_ptr<std::FILE,decltype(&std::fclose)> in(std::fopen(path.c_str(),"rb"),&std::fclose);
  if (!in) throw Error("E_FILE", "cannot read " + path);
  // Read raw bytes without requiring a seekable file or trusting its reported
  // size. Cache artifacts are large; per-character iterator work is expensive
  // in development compilers. A short final block still contributes its bytes.
  std::array<char,64*1024> buffer;
  std::string text;
  while(true){
    auto count=std::fread(buffer.data(),1,buffer.size(),in.get());
    if(std::ferror(in.get()))throw Error("E_FILE","cannot read "+path);
    text.append(buffer.data(),count);
    if(std::feof(in.get()))return text;
    if(!count)throw Error("E_FILE","cannot read "+path);
  }
#endif
}
void writeFile(const std::string &path, const std::string &text) {
  auto parent = std::filesystem::path(path).parent_path();
  if (!parent.empty()) std::filesystem::create_directories(parent);
  std::ofstream out(path, std::ios::binary);
  if (!out || !(out << text)) throw Error("E_FILE", "cannot write " + path);
}
void copyFile(const std::string &source,const std::string &destination,bool overwrite) {
  namespace fs=std::filesystem;
  if(!fs::is_regular_file(source))throw Error("E_FILE","copy source is not a regular file: "+source);
  if(fs::exists(destination)&&fs::equivalent(source,destination))throw Error("E_FILE","copy source and destination are the same file");
  auto permissions=fs::status(source).permissions();auto bytes=readFile(source);int descriptor=-1;
  auto error=llvm::sys::fs::openFileForWrite(destination,descriptor,overwrite?llvm::sys::fs::CD_CreateAlways:llvm::sys::fs::CD_CreateNew);
  if(error)throw Error("E_FILE","cannot create "+destination+": "+error.message());
  // Stream bytes rather than relying on copy_file_range/sendfile support in a
  // mounted filesystem. In particular Docker's shared mounts can reject those.
  llvm::raw_fd_ostream output(descriptor,true);output.write(bytes.data(),bytes.size());output.close();
  if(output.has_error()){auto failure=output.error();output.clear_error();throw Error("E_FILE","cannot copy to "+destination+": "+failure.message());}
  fs::permissions(destination,permissions);
}
std::string resourceFile(const std::string &relative) {
  std::vector<std::filesystem::path> roots;
  if(auto explicitRoot=std::getenv("NEX_RESOURCE_DIR"))roots.emplace_back(explicitRoot);
  else {
    auto executable=executablePath();
    if(!executable.empty())roots.push_back(std::filesystem::path(executable).parent_path().parent_path()/"share/nex");
    roots.emplace_back(NEX_RESOURCE_ROOT);
  }
  for(const auto &root:roots)if(std::filesystem::is_regular_file(root/relative))return (root/relative).string();
  throw Error("E_RESOURCE","cannot find NEX resource "+relative+"; check installation or NEX_RESOURCE_DIR");
}
std::string hash(const std::string &text) {
  llvm::BLAKE3 h; h.update(llvm::StringRef(text)); auto digest = h.final();
  const char *hex = "0123456789abcdef"; std::string out;
  for (auto c : digest) { out += hex[c >> 4]; out += hex[c & 15]; }
  return out;
}
static bool localSymbol(const std::string &name){auto separator=name.find("::"),arguments=name.find('<');return separator==std::string::npos||(arguments!=std::string::npos&&arguments<separator);}
const Function &Program::function(const std::string &name,Span span) const {
  for (const auto &f : functions) if (f.name == name || (localSymbol(name)&&f.owner==module&&f.localName==name)) return f;
  throw Error("E_NAME", "unknown function '" + name + "'",span);
}
const Structure &Program::structure(const std::string &name) const {
  for(const auto &s:structures)if(s.name==name||(localSymbol(name)&&s.owner==module&&s.localName==name))return s;
  throw Error("E_TYPE","unknown structure '"+name+"'");
}
bool Program::hasStructure(const std::string &name)const {
  return std::any_of(structures.begin(),structures.end(),[&](const auto &s){return s.name==name||(localSymbol(name)&&s.owner==module&&s.localName==name);});
}
const Variant *Program::variant(const std::string &name,const Structure **owner)const {
  auto separator=name.rfind("::");if(separator==std::string::npos)return nullptr;
  auto nominal=name.substr(0,separator),tag=name.substr(separator+2);
  for(const auto &type:structures)if(type.enumeration&&(type.name==nominal||(type.owner==module&&type.localName==nominal)))for(const auto &value:type.variants)if(value.name==tag){if(owner)*owner=&type;return &value;}return nullptr;
}
std::string Program::definition(const Function &f)const {
  const auto &text=units.contains(f.unit)?units.at(f.unit).source:source;return text.substr(f.span.begin,f.span.end-f.span.begin);
}
std::string Program::definition(const Structure &s)const {
  const auto &text=units.contains(s.unit)?units.at(s.unit).source:source;return text.substr(s.span.begin,s.span.end-s.span.begin);
}
std::string Program::definition(const Endpoint &e)const {
  const auto &text=units.contains(e.unit)?units.at(e.unit).source:source;return text.substr(e.span.begin,e.span.end-e.span.begin);
}
std::string Program::definition(const Trait &value)const {const auto &text=units.contains(value.unit)?units.at(value.unit).source:source;return text.substr(value.span.begin,value.span.end-value.span.begin);}
std::string Program::definition(const Implementation &value)const {const auto &text=units.contains(value.unit)?units.at(value.unit).source:source;return text.substr(value.span.begin,value.span.end-value.span.begin);}
bool propagatesResult(const Function &function){
  bool found=false;
  std::function<void(E)> expression;
  std::function<void(const std::vector<S>&)> block;
  expression=[&](E e){if(!e||found)return;if(e->kind==Expr::Propagate){found=true;return;}
    for(auto a:e->args)expression(a);for(auto arm:e->arms)block(arm->body);};
  block=[&](const std::vector<S> &body){for(auto s:body){
    if(found)return;
    expression(s->expr);
    // A statement match aliases its arms through Expr::Match as well. The
    // expression traversal already visited them; visiting both is exponential.
    if(s->kind!=Stmt::Match)childBlocks(s,block);
  }};
  block(function.body);return found;
}
bool usesParallelMap(const Function &function){
  bool found=false;std::function<void(E)> expression;std::function<void(const std::vector<S>&)> block;
  expression=[&](E e){if(!e||found)return;if(e->kind==Expr::Call&&e->text=="parallel_map"){found=true;return;}
    for(auto a:e->args)expression(a);for(auto arm:e->arms)block(arm->body);};
  block=[&](const std::vector<S>&body){for(auto s:body){if(found)return;expression(s->expr);if(s->kind!=Stmt::Match)childBlocks(s,block);}};
  block(function.body);return found;
}
std::string Program::location(const Span &span)const {
  if(units.contains(span.file))return units.at(span.file).path;return span.file.empty()?path:span.file;
}
std::string nativeSymbol(const std::string &name){
  if(name.find('<')!=std::string::npos||name.find('$')!=std::string::npos)return "nex_inst_"+hash(name);
  if(name.find("::")==std::string::npos)return "nex_user_"+name;
  std::string result="nex";size_t begin=0;
  for(;;){auto end=name.find("::",begin);auto part=name.substr(begin,end==std::string::npos?end:end-begin);result+="_"+std::to_string(part.size())+"_"+part;if(end==std::string::npos)break;begin=end+2;}
  return result;
}
namespace {
struct Token { std::string text; Span span; enum Kind { Id, Num, Symbol, End, String, Float } kind; };
class Lexer {
  const std::string &source; std::string file;size_t i = 0; unsigned line = 1, column = 1;
  char peek(size_t n = 0) const { return i+n < source.size() ? source[i+n] : '\0'; }
  char advance() { char c = source[i++]; if (c == '\n') { ++line; column = 1; } else ++column; return c; }
public:
  Lexer(const std::string &s,std::string file) : source(s),file(std::move(file)) {}
  Token next() {
    for (;;) {
      while (i < source.size() && std::isspace(static_cast<unsigned char>(peek()))) advance();
      if (peek() == '/' && peek(1) == '/') { while (i < source.size() && peek() != '\n') advance(); }
      else break;
    }
    Span s{line, column, i, i,file};
    if (i == source.size()) return {"<eof>", s, Token::End};
    char c = peek(); Token::Kind kind = Token::Symbol;
    if(c=='"') {
      kind=Token::String;advance();bool closed=false;
      while(i<source.size()) {auto ch=advance();if(ch=='"'){closed=true;break;}if(ch=='\\'&&i<source.size())advance();}
      if(!closed)throw Error("E_STRING","unterminated string literal",s);
    } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
      kind = Token::Id;
      while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') advance();
    } else if (std::isdigit(static_cast<unsigned char>(c))) {
      kind = Token::Num; while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
      if(peek()=='.'&&std::isdigit(static_cast<unsigned char>(peek(1)))){
        kind=Token::Float;advance();while(std::isdigit(static_cast<unsigned char>(peek())))advance();
      }
      if(peek()=='e'||peek()=='E'){
        kind=Token::Float;advance();if(peek()=='+'||peek()=='-')advance();
        if(!std::isdigit(static_cast<unsigned char>(peek())))throw Error("E_FLOAT_LITERAL","floating exponent requires decimal digits",s);
        while(std::isdigit(static_cast<unsigned char>(peek())))advance();
      }
      if(kind==Token::Float&&i-s.begin>4096)throw Error("E_FLOAT_LITERAL","floating literal exceeds 4096 bytes",s);
    } else {
      std::string pair = source.substr(i, 2);
      if (pair == "=>" || pair == "->" || pair == "==" || pair == "!=" || pair == "<=" || pair == ">=" || pair == "&&" || pair == "||" || pair=="::") { advance(); advance(); }
      else if (std::string("(){}[]:;.,+-*/%<>=!?").find(c) != std::string::npos) advance();
      else throw Error("E_LEX", "unexpected character", s);
    }
    s.end = i; return {source.substr(s.begin, i-s.begin), s, kind};
  }
};
class Parser {
  SourceFormatHints *formatHints=nullptr;
  Program p; std::string inputKind,diagnosticLanguage; std::vector<Token> tokens; size_t i = 0; unsigned typeDepth=0,lambdaCounter=0,lambdaDepth=0,syntaxDepth=0;std::map<std::string,unsigned> parameters;
  bool captureNames=false,captureDetails=false,sourceExceptions=false,handlerFilters=false,typedErrors=false,contracts029=false,sourceCells=false;std::map<std::string,Span> parameterOrigins;
  std::set<std::string> generatedNames;
  unsigned contractLoopCounter=0;
  std::map<const Stmt*,std::vector<S>> loopPrefixes;
  bool sourceContracts=false;
  std::string freshContractName(const std::string &stem){
    auto candidate=stem;
    for(unsigned n=1;!generatedNames.insert(candidate).second;++n)candidate=stem+"_"+std::to_string(n);
    return candidate;
  }
  E generatedExpression(Expr::Kind kind,Span span,std::string text={},std::vector<E> args={}){
    auto value=std::make_shared<Expr>();value->kind=kind;value->span=span;value->text=std::move(text);value->args=std::move(args);return value;
  }
  S generatedStatement(Stmt::Kind kind,Span span,E expression={}){
    auto value=std::make_shared<Stmt>();value->kind=kind;value->span=span;value->expr=std::move(expression);return value;
  }
  S contractAssertion(E predicate){
    return generatedStatement(Stmt::Expression,predicate->span,generatedExpression(Expr::Call,predicate->span,"assert",{predicate}));
  }
  E contractClause(){
    expect("(");auto value=expression();expect(")");
    if(value->sourceRange.end-value->sourceRange.begin>4096)
      throw Error("E_CONTRACT_LIMIT","source contract clause exceeds4096 bytes",value->span);
    return value;
  }
  struct Postcondition {std::string result;Span binding;E predicate;};
  void lowerFunctionContracts(Function &function,const std::vector<E> &pre,const std::vector<Postcondition> &post){
    if(pre.empty()&&post.empty())return;
    auto makeHelper=[&](const std::string &purpose){
      auto result=function;result.name=freshContractName("nex_source_contract_"+purpose+"_"+function.name);
      result.exported=false;result.test=false;result.body.clear();result.foreign.reset();
      result.resultTypeSource={};result.sourceContractClauses={};result.sourceContractOrigin=function.name;
      result.span.begin=result.span.end=0;
      result.result=substituteType(function.result,{});
      for(auto &parameter:result.params)parameter.type=substituteType(parameter.type,{});
      return result;
    };
    auto call=[&](const Function &target,bool withResult,const std::string &resultName){
      std::vector<E> arguments;
      for(const auto &param:function.params)arguments.push_back(generatedExpression(Expr::Name,param.span,param.name));
      if(withResult)arguments.push_back(generatedExpression(Expr::Name,function.span,resultName));
      auto expression=generatedExpression(Expr::Call,function.span,target.name,std::move(arguments));
      for(const auto &name:function.typeParameters){auto argument=Type::record(name);argument.kind=Type::Parameter;expression->typeArguments.push_back(std::move(argument));}
      return expression;
    };
    auto implementation=makeHelper("body");implementation.body=std::move(function.body);
    std::vector<S> guarded;
    size_t ordinal=0;
    for(auto predicate:pre){
      auto helper=makeHelper("pre"+std::to_string(++ordinal));helper.effects.clear();helper.result=Type::Bool;
      helper.body={generatedStatement(Stmt::Return,predicate->span,predicate)};
      auto invocation=call(helper,false,"");invocation->span=predicate->span;
      guarded.push_back(contractAssertion(invocation));p.functions.push_back(std::move(helper));
    }
    auto resultName=freshContractName("nex_source_contract_result_"+function.name);
    auto invocation=call(implementation,false,"");
    if(function.result==Type::Unit)guarded.push_back(generatedStatement(Stmt::Expression,function.span,invocation));
    else{
      auto result=generatedStatement(Stmt::Let,function.span,invocation);result->name=resultName;result->type=substituteType(function.result,{});guarded.push_back(std::move(result));
    }
    ordinal=0;
    for(const auto &condition:post){
      auto helper=makeHelper("post"+std::to_string(++ordinal));helper.effects.clear();helper.result=Type::Bool;
      if(function.result!=Type::Unit)helper.params.push_back({condition.result,substituteType(function.result,{}),condition.binding});
      helper.body={generatedStatement(Stmt::Return,condition.predicate->span,condition.predicate)};
      auto invocation=call(helper,function.result!=Type::Unit,resultName);invocation->span=condition.predicate->span;
      guarded.push_back(contractAssertion(invocation));p.functions.push_back(std::move(helper));
    }
    guarded.push_back(generatedStatement(Stmt::Return,function.span,function.result==Type::Unit?E{}:generatedExpression(Expr::Name,function.span,resultName)));
    p.functions.push_back(std::move(implementation));function.body=std::move(guarded);
    function.sourceRequires=pre.size();function.sourceEnsures=post.size();
  }
  E cloneContractObservation(E source){
    auto value=cloneSourceExpression(source);
    std::function<void(E)> expression;
    std::function<void(const std::vector<S>&)> statements;
    statements=[&](const std::vector<S> &body){
      for(auto statement:body){
        expression(statement->expr);statements(statement->body);statements(statement->alternative);
        if(statement->kind!=Stmt::Match)for(auto arm:statement->arms)statements(arm->body);
      }
    };
    expression=[&](E node){
      if(!node)return;
      if(node->kind==Expr::Lambda){node->number=lambdaCounter++;statements(node->lambda->body);}
      if(!node->fieldNames.empty())node->number=lambdaCounter++;
      for(auto child:node->args)expression(child);
      for(auto arm:node->arms)statements(arm->body);
    };
    expression(value);return value;
  }
  void lowerLoopContract(const S &loop,const std::vector<E> &invariants,E ranking){
    if(invariants.empty()&&!ranking)return;
    if(invariants.empty()||!ranking)throw Error("E_CONTRACT_SYNTAX","annotated while requires invariants and one decreases clause",loop->span);
    std::vector<S> prefix,tail;
    for(auto predicate:invariants){
      predicate->contractPure=true;
      prefix.push_back(contractAssertion(predicate));tail.push_back(contractAssertion(cloneContractObservation(predicate)));
    }
    auto name=freshContractName("nex_source_contract_rank_"+std::to_string(++contractLoopCounter));
    auto zero=generatedExpression(Expr::Integer,loop->span);zero->number=0;
    auto previous=generatedStatement(Stmt::Var,loop->span,zero);previous->name=name;previous->type=Type::I64;prefix.push_back(previous);
    ranking->contractPure=true;
    auto save=generatedStatement(Stmt::Assign,loop->span,ranking);save->name=name;
    auto saved=generatedExpression(Expr::Name,loop->span,name);
    auto nonnegative=contractAssertion(generatedExpression(Expr::Binary,ranking->span,">=",{saved,zero}));
    auto strict=contractAssertion(generatedExpression(Expr::Binary,ranking->span,"<",{cloneContractObservation(ranking),generatedExpression(Expr::Name,loop->span,name)}));
    tail.push_back(strict);
    // A distinct lexical block keeps body-local shadows out of observations.
    // Its normal continuation exists in checked CFG even for an early-returning
    // body; actual return/throw/finally outcomes bypass the trailing checks.
    auto truth=generatedExpression(Expr::Boolean,loop->span);truth->number=1;
    auto body=generatedStatement(Stmt::If,loop->span,truth);body->body=std::move(loop->body);
    loop->body={save,nonnegative,body};loop->body.insert(loop->body.end(),tail.begin(),tail.end());
    loopPrefixes.emplace(loop.get(),std::move(prefix));
  }
  void editorName(std::string kind,const std::string &name,Span span,std::optional<Span> target={}){
    if(!captureNames)return;
    if(p.editorNames.size()>=200000)throw Error("E_ANALYSIS_LIMIT","editor names exceed 200000 entries",span);
    p.editorNames.push_back({std::move(kind),name,"",std::move(span),std::move(target)});
  }
  Span head(Span start)const{start.end=tokens.at(i-1).span.end;return start;}
  void clearParameters(){parameters.clear();parameterOrigins.clear();}
  struct SyntaxDepth {
    unsigned &depth;
    SyntaxDepth(unsigned &value,const Span &span):depth(value){if(depth>=256)throw Error("E_PARSE_LIMIT","syntax recursion exceeds 256 levels",span);++depth;}
    ~SyntaxDepth(){--depth;}
  };
  void annotate(Error &error)const{attachFrontendDiagnostic(error,{{p.path,p.source}},p.path,inputKind,"parse",true,diagnosticLanguage);}
  const Token &peek(size_t n=0) const { return tokens.at(std::min(i+n,tokens.size()-1)); }
  Token take() { return tokens.at(i++); }
  SourceRange syntaxRange(size_t begin)const{return {begin,tokens.at(i-1).span.end,true};}
  void boundExpression(const E &value){
    value->syntaxHeight=1;
    for(const auto &child:value->args){
      if(child->syntaxHeight>=256)throw Error("E_PARSE_LIMIT","expression tree exceeds 256 levels",value->span);
      value->syntaxHeight=std::max(value->syntaxHeight,child->syntaxHeight+1);
    }
  }
  bool accept(const std::string &s) { if (peek().text == s) { if(formatHints&&s=="<")formatHints->genericOpens.insert(peek().span.begin);take(); return true; } return false; }
  Token expect(const std::string &s) {
    if (peek().text != s) throw Error("E_PARSE", "expected '"+s+"', found '"+peek().text+"'", peek().span);
    if(formatHints&&s=="<")formatHints->genericOpens.insert(peek().span.begin);
    return take();
  }
  Token name() {
    static const std::set<std::string> reserved = {"module","fn","test","let","var","return","if","else","while","true","false","client","server","shared","i64","f64","bool","unit","str","list","struct","pub","import","as"};
    if (peek().kind != Token::Id || reserved.contains(peek().text) || (sourceExceptions&&(peek().text=="try"||peek().text=="catch"||peek().text=="throw")) || (handlerFilters&&peek().text=="finally"))
      throw Error("E_PARSE", "expected identifier", peek().span);
    return take();
  }
  std::string qualified(){auto result=name().text;while(accept("::"))result+="::"+name().text;return result;}
  void typeEnd(){if(formatHints)formatHints->genericCloses.insert(peek().span.begin);if(peek().text==">="){tokens[i].text="=";++tokens[i].span.begin;++tokens[i].span.column;}else expect(">");}
  unsigned constructorArity(std::vector<unsigned> *slots=nullptr){
    if(!accept("<"))return 0;unsigned count=0;
    do{expect("_");unsigned code=0;
      if(peek().text=="<"){
        if(!contracts029)throw Error("E_LANGUAGE_VERSION","higher-order kind signatures require language0.29",peek().span);
        std::vector<unsigned> inner;auto innerArity=constructorArity(&inner);
        if(!innerArity)throw Error("E_GENERIC_KIND","higher-order slot requires a constructor",peek().span);
        code=1;for(auto value:inner)code=std::max(code,value+1);
      }
      if(slots)slots->push_back(code);
      if(++count>64)throw Error("E_GENERIC_LIMIT","constructor arity exceeds64",peek().span);
    }while(accept(","));typeEnd();return count;
  }
  std::set<std::string> constraintNames(){
    std::set<std::string> result;
    do{auto span=peek().span;auto value=qualified();if(!std::set<std::string>{"add","ordered","integer","number","wire"}.contains(value))editorName("trait",value,head(span));else if(captureDetails)editorName("builtin_bound",value,head(span));if(!result.insert(value).second)throw Error("E_GENERIC_BOUND","duplicate generic constraint '"+value+"'",span);}while(accept("+"));return result;
  }
  std::vector<std::string> templateParameters(TypeBounds &bounds,std::vector<unsigned> &arities,bool keep=false,std::vector<Type> *defaults=nullptr,std::vector<unsigned> *codes=nullptr,std::vector<std::vector<unsigned>> *slotSets=nullptr){
    if(!keep)clearParameters();bounds.clear();arities.clear();if(defaults)defaults->clear();if(codes)codes->clear();if(slotSets)slotSets->clear();std::vector<std::string> result;if(!accept("<"))return result;
    bool sawDefault=false;
    do{auto parameter=name();std::vector<unsigned> slots;auto arity=constructorArity(&slots);
      unsigned code=0;for(auto value:slots)code=std::max(code,value+1);
      if(codes)codes->push_back(code);if(slotSets)slotSets->push_back(slots);
      if(parameter.text=="bytes"||parameter.text=="file"||(p.taskPrototype&&std::set<std::string>{"task","channel","task_scope"}.contains(parameter.text))||!parameters.emplace(parameter.text,arity).second)throw Error("E_DUPLICATE","duplicate or reserved generic parameter",parameter.span);
      if(result.size()>=64)throw Error("E_GENERIC_LIMIT","generic declarations support at most64 parameters",parameter.span);
      if(captureNames){parameterOrigins[parameter.text]=parameter.span;editorName("parameter_declaration",parameter.text,parameter.span,parameter.span);}
      result.push_back(parameter.text);arities.push_back(arity);bounds.emplace_back();if(accept(":"))bounds.back()=constraintNames();
      if(defaults){
        if(accept("=")){sawDefault=true;auto value=type();if(value==Type::Unit)throw Error("E_TYPE","type default cannot be unit",peek().span);defaults->push_back(value);}
        else{if(sawDefault)throw Error("E_GENERIC_DEFAULT","type parameters with defaults must be trailing",parameter.span);defaults->push_back(Type::Unknown);}
      }else if(peek().text=="=")throw Error("E_GENERIC_DEFAULT","type defaults are supported only on nominal type declarations",parameter.span);
    }while(accept(","));typeEnd();return result;
  }
  std::vector<Type> typeArguments(){std::vector<Type> result;expect("<");do{if(result.size()>=64)throw Error("E_GENERIC_LIMIT","generic calls support at most 64 arguments",peek().span);result.push_back(type());}while(accept(","));typeEnd();return result;}
  std::set<std::string> effects(){std::set<std::string> result;if(accept("!")){auto open=expect("{");if(!accept("}")){do{if(accept("?")){auto effect=name();effect.text="?"+effect.text;if(!result.insert(effect.text).second)throw Error("E_EFFECT","duplicate effect parameter",effect.span);}else{auto effect=sourceExceptions&&peek().text=="throw"?take():name();if(!result.insert(effect.text).second)throw Error("E_EFFECT","duplicate effect",effect.span);}}while(accept(","));expect("}");}if(formatHints){formatHints->effectBraces.insert(open.span.begin);formatHints->effectBraces.insert(tokens.at(i-1).span.begin);}}return result;}
  Type type() {
    if(typeDepth>=128)throw Error("E_GENERIC_LIMIT","source type nesting exceeds limit",peek().span);
    struct Depth {unsigned &value;Depth(unsigned &v):value(v){++value;}~Depth(){--value;}} guard(typeDepth);
    if(peek().text=="_"){if(!contracts029)throw Error("E_LANGUAGE_VERSION","partial type lambdas require language0.29",peek().span);take();return Type::Unknown;}
    auto t = take();
    if(captureDetails&&(std::set<std::string>{"i64","f64","bool","unit","str","list"}.contains(t.text)||
        ((t.text=="bytes"||t.text=="file")&&peek().text!="::")||(t.text=="result"&&peek().text=="<")||
        (sourceCells&&t.text=="cell"&&peek().text!="::")))editorName("builtin_type",t.text,t.span);
    if(t.text=="("){auto result=type();expect(")");return result;}
    if(t.text=="fn"||t.text=="shared"||t.text=="client"||t.text=="server"){
      auto realm=t.text=="fn"?"shared":t.text;if(t.text!="fn")expect("fn");std::vector<Type> args;expect("(");if(!accept(")")){do{if(args.size()>=1024)throw Error("E_FUNCTION_LIMIT","function type exceeds 1024 parameters",peek().span);args.push_back(type());}while(accept(","));expect(")");}expect("->");auto result=type();return Type::function(std::move(args),std::move(result),realm,effects());
    }
    if (t.text=="i64") return Type::I64; if (t.text=="bool") return Type::Bool; if(t.text=="unit")return Type::Unit;if(t.text=="str")return Type::Str;
    if(t.text=="f64")return Type::F64;
    if(extendedSyntax()&&peek().text!="::"&&(t.text=="u8"||t.text=="i32"||t.text=="f32")){
      if(captureDetails)editorName("builtin_type",t.text,t.span);
      return Type::scalar(t.text);
    }
    if(extendedSyntax()&&t.text=="Array"&&peek().text=="<"){
      if(captureDetails)editorName("builtin_type",t.text,t.span);
      expect("<");auto item=type();expect(",");
      auto token=take();int64_t n=0;
      auto end=token.text.data()+token.text.size();
      auto parsed=std::from_chars(token.text.data(),end,n);
      if(token.kind!=Token::Num||parsed.ec!=std::errc()||parsed.ptr!=end||n<0)
        throw Error("E_TYPE","Array length must be a nonnegative i64 literal",token.span);
      typeEnd();return Type::array(std::move(item),n);
    }
    if(t.text=="bytes"&&peek().text!="::")return Type::Bytes;
    if(t.text=="file"&&peek().text!="::")return Type::File;
    if(sourceCells&&t.text=="cell"&&peek().text!="::"){
      if(peek().text!="<")return Type::constructor("$cell",1);
      expect("<");auto item=type();typeEnd();return Type::cell(std::move(item));
    }
    if(p.taskPrototype&&t.text=="task_scope"&&peek().text!="::")return Type::TaskScope;
    if(p.taskPrototype&&(t.text=="task"||t.text=="channel")&&peek().text!="::"){
      if(peek().text!="<")return Type::constructor(t.text,1);
      expect("<");auto item=type();typeEnd();
      return t.text=="task"?Type::task(std::move(item)):Type::channel(std::move(item));
    }
    if(t.text=="list"||(t.text=="result"&&peek().text=="<")) {
      if(t.text=="list"&&peek().text!="<")return Type::constructor("list",1);
      expect("<");auto item=type();
      typeEnd();
      return t.text=="list"?Type::list(std::move(item)):Type::result(std::move(item));
    }
    if(t.kind==Token::Id){auto text=t.text;while(accept("::"))text+="::"+name().text;auto value=Type::record(text);if(parameters.contains(text))value.kind=Type::Parameter;editorName(value.kind==Type::Parameter?"parameter":"type",text,head(t.span),parameterOrigins.contains(text)?std::optional<Span>(parameterOrigins.at(text)):std::nullopt);if(peek().text=="<"){auto arguments=typeArguments();unsigned holes=0;for(const auto &argument:arguments)if(argument.kind==Type::Unknown)++holes;if(holes){value=Type::constructor(text,holes);value.arguments=std::move(arguments);}else value.arguments=std::move(arguments);}return value;}
    throw Error("E_TYPE", "unknown type '"+t.text+"'",t.span);
  }
  static int precedence(const std::string &op) {
    if(op=="||")return 1; if(op=="&&")return 2;
    if(op=="=="||op=="!=")return 3; if(op=="<"||op=="<="||op==">"||op==">=")return 4;
    if(op=="+"||op=="-")return 5; if(op=="*"||op=="/"||op=="%")return 6; return 0;
  }
  bool genericAhead()const{
    if(peek().text!="<")return false;unsigned depth=0;
    for(size_t n=0;i+n<tokens.size();++n){
      const auto &text=peek(n).text;if(text=="!"&&peek(n+1).text=="{"){n+=2;while(i+n<tokens.size()&&peek(n).text!="}"){if(peek(n).text==";"||peek(n).text=="{")return false;++n;}if(i+n==tokens.size())return false;continue;}if(text=="<")++depth;
      else if(text==">"){if(--depth==0){auto after=peek(n+1).text;return after=="("||after=="::"||after==","||after==";"||after==")"||after=="]"||after=="}"||(after=="!"&&peek(n+2).text=="{");}}
      else if(text==";"||text=="{"||text=="}"||text=="=")break;
    }
    return false;
  }
  P pattern(unsigned depth,unsigned &nodes){
    if(depth>64||++nodes>10000)throw Error("E_MATCH_LIMIT","pattern exceeds its node/depth budget",peek().span);
    auto token=take();auto value=std::make_shared<Pattern>();value->span=token.span;
    if(formatHints&&token.text=="-")formatHints->prefixes.insert(token.span.begin);
    if(token.text=="["||token.kind==Token::Id){
      if(token.text=="true"||token.text=="false"){value->kind=Pattern::Boolean;value->number=token.text=="true";value->sourceRange=syntaxRange(token.span.begin);return value;}
      bool list=token.text=="[";if(!list){--i;token=name();value->text=token.text;while(accept("::"))value->text+="::"+name().text;}
      if(!list&&value->text.find("::")!=std::string::npos)editorName("value",value->text,head(token.span));
      if(list||accept("(")){value->kind=list?Pattern::List:Pattern::Constructor;auto end=list?"]":")";if(!accept(end)){do{if(value->args.size()>=1024)throw Error("E_MATCH_LIMIT","pattern payload exceeds 1024 entries",peek().span);value->args.push_back(pattern(depth+1,nodes));}while(accept(","));expect(end);}}
      else{if(value->text.find("::")!=std::string::npos)throw Error("E_PARSE","constructor pattern requires parentheses",token.span);value->kind=value->text=="_"?Pattern::Wildcard:Pattern::Binding;}
    }else if(token.kind==Token::String){value->kind=Pattern::String;try{value->text=nexrt::decodeLiteral(token.text);}catch(const nexrt::DataError &err){throw Error(err.code,err.message,token.span);}}
    else if(token.kind==Token::Num||token.text=="-"){
      auto text=token.text;if(token.text=="-"){auto number=take();if(number.kind!=Token::Num)throw Error("E_PARSE","negative pattern requires an integer literal",number.span);text+=number.text;}
      value->kind=Pattern::Integer;auto result=std::from_chars(text.data(),text.data()+text.size(),value->number);if(result.ec!=std::errc())throw Error("E_RANGE","integer pattern is outside i64",token.span);
    }else throw Error("E_PARSE","expected a pattern",token.span);value->sourceRange=syntaxRange(token.span.begin);return value;
  }
  E matchValue(Span span){
    auto value=std::make_shared<Expr>();value->kind=Expr::Match;value->span=span;value->args.push_back(expression(1,true));expect("{");unsigned nodes=0;bool first=true;
    while(!accept("}")){
      if(value->arms.size()>=4096)throw Error("E_MATCH_LIMIT","match exceeds 4096 arms",peek().span);
      auto arm=std::make_shared<MatchArm>();arm->span=peek().span;arm->pattern=pattern(0,nodes);
      if(accept("if")){arm->guard=value->args.size();value->args.push_back(expression());}
      expect("=>");bool blocks=peek().text=="{";
      if(first){value->statementMatch=blocks;first=false;}else if(blocks!=value->statementMatch)throw Error("E_PARSE","match cannot mix block and expression arms",peek().span);
      if(blocks)arm->body=block();else{arm->value=value->args.size();value->args.push_back(expression());}
      value->arms.push_back(std::move(arm));if(blocks)accept(",");else if(peek().text!="}")expect(",");
    }
    value->span.end=tokens.at(i-1).span.end;return value;
  }
  bool extendedSyntax()const { return sourceCells && diagnosticLanguage=="0.30"; }

  void namedFields(const E &node,const std::string &close){
    std::set<std::string> names;
    node->number=lambdaCounter++;
    do {
      auto label=name();
      if(!names.insert(label.text).second)throw Error("E_DUPLICATE","duplicate field '"+label.text+"'",label.span);
      expect(":");
      node->fieldNames.push_back(label.text);
      node->fieldOrigins.push_back(label.span);
      node->args.push_back(expression());
      if(node->args.size()>1024)throw Error("E_FUNCTION_LIMIT","field expression exceeds 1024 operands",label.span);
    }while(accept(",")&&peek().text!=close);
    expect(close);
  }

  E expression(int minimum=1,bool subject=false) {
    SyntaxDepth depth(syntaxDepth,peek().span);unsigned chain=0;
    bool matching=matchAhead()&&peek(1).text!="::"&&!(subject&&peek(1).kind==Token::Symbol&&peek(1).text!="!");E e; auto token=take();
    if(matching)e=matchValue(token.span);
    else if(token.text=="fn"||((token.text=="shared"||token.text=="client"||token.text=="server")&&peek().text=="fn")){
      if(lambdaDepth>=64)throw Error("E_FUNCTION_LIMIT","closure nesting exceeds 64",token.span);struct LambdaDepth{unsigned &value;LambdaDepth(unsigned &value):value(value){++value;}~LambdaDepth(){--value;}} depth(lambdaDepth);
      e=std::make_shared<Expr>();e->kind=Expr::Lambda;e->span=token.span;e->number=lambdaCounter++;e->lambda=std::make_shared<Function>();auto &fn=*e->lambda;fn.span=token.span;if(token.text!="fn"){fn.realm=token.text;expect("fn");}
      expect("(");if(!accept(")")){do{auto parameter=name();expect(":");fn.params.push_back({parameter.text,type(),parameter.span});if(fn.params.size()>1024)throw Error("E_FUNCTION_LIMIT","closure exceeds 1024 parameters",parameter.span);}while(accept(","));expect(")");}expect("->");fn.result=type();fn.effects=effects();fn.body=block();fn.span.end=e->span.end=tokens.at(i-1).span.end;
    }
    else if(token.kind==Token::String) {
      e=std::make_shared<Expr>();e->kind=Expr::String;e->span=token.span;
      try{e->text=nexrt::decodeLiteral(token.text);}catch(const nexrt::DataError &err){throw Error(err.code,err.message,token.span);}
    } else if(token.text=="[") {
      e=std::make_shared<Expr>();e->kind=Expr::List;e->span=token.span;
      if(!accept("]")){do{e->args.push_back(expression());}while(accept(","));expect("]");}
    } else if(token.text=="-" || token.text=="!") {
      if(formatHints)formatHints->prefixes.insert(token.span.begin);
      if(token.text=="-" && peek().text=="9223372036854775808") {
        take(); e=std::make_shared<Expr>(); e->kind=Expr::Integer; e->number=std::numeric_limits<int64_t>::min(); e->span=token.span;
      } else { e=std::make_shared<Expr>(); e->kind=Expr::Unary; e->text=token.text; e->span=token.span; e->args={expression(7)}; }
    } else if(token.text=="(") { e=expression(); expect(")"); }
    else if(token.kind==Token::Float){
      llvm::APFloat value(llvm::APFloat::IEEEdouble());
      auto converted=value.convertFromString(token.text,llvm::APFloat::rmNearestTiesToEven);
      if(!converted){llvm::consumeError(converted.takeError());throw Error("E_FLOAT_LITERAL","invalid f64 literal",token.span);}
      if(!value.isFinite())throw Error("E_RANGE","floating literal is outside finite f64",token.span);
      e=std::make_shared<Expr>();e->kind=Expr::Floating;e->span=token.span;
      e->number=value.isZero()?0:std::bit_cast<int64_t>(value.bitcastToAPInt().getZExtValue());
    }
    else if(token.kind==Token::Num) {
      e=std::make_shared<Expr>(); e->kind=Expr::Integer; e->span=token.span;
      auto result=std::from_chars(token.text.data(), token.text.data()+token.text.size(), e->number);
      if(result.ec!=std::errc())throw Error("E_RANGE","integer literal is outside i64",token.span);
    } else if(token.text=="true" || token.text=="false") {
      e=std::make_shared<Expr>(); e->kind=Expr::Boolean; e->span=token.span; e->number=token.text=="true";
    } else if(token.kind==Token::Id) {
      e=std::make_shared<Expr>(); e->kind=Expr::Name; e->span=token.span; e->text=token.text;
      while(accept("::"))e->text+="::"+name().text;
      if(genericAhead()){
        e->typeArguments=typeArguments();
        if(e->text=="decode_json"||e->text=="err"||(sourceCells&&e->text=="cell_new")){if(e->typeArguments.size()!=1)throw Error("E_GENERIC_ARITY","builtin requires one type argument",e->span);e->annotation=e->typeArguments[0];e->typeArguments.clear();}
        while(accept("::"))e->text+="::"+name().text;
        if(genericAhead())e->methodArguments=typeArguments();
      }
      if(peek().text=="!"&&peek(1).text=="{")e->effectArguments=effects();
      if(e->text.find("::")!=std::string::npos)editorName(peek().text=="("?"value_call":"value",e->text,head(token.span));
      if(accept("(")) {
        e->kind=Expr::Call;
        if(extendedSyntax()&&peek().kind==Token::Id&&peek(1).text==":")namedFields(e,")");
        else if(!accept(")")) { do {e->args.push_back(expression());}while(accept(",")); expect(")"); }
      }
    } else throw Error("E_PARSE","expected expression, found '"+token.text+"'",token.span);
    e->sourceRange=syntaxRange(token.span.begin);boundExpression(e);
    while(peek().text=="."||peek().text=="["||peek().text=="("||peek().text=="?"||
          (extendedSyntax()&&peek().text=="with"&&peek(1).text=="{")) {
      if(++chain>256)throw Error("E_PARSE_LIMIT","expression chain exceeds 256 operations",peek().span);
      auto op=take();auto b=std::make_shared<Expr>();b->span=op.span;b->args={e};
      if(op.text=="with"){
        auto open=expect("{");b->kind=Expr::Call;b->text="$with";namedFields(b,"}");
        if(formatHints){
          formatHints->updateBraces.insert(open.span.begin);
          formatHints->updateBraces.insert(tokens.at(i-1).span.begin);
        }
      }else if(op.text=="?"){b->kind=Expr::Propagate;b->text="?";}
      else if(op.text=="."){b->kind=Expr::Field;b->text=name().text;}
      else if(op.text=="("){b->kind=Expr::Invoke;if(!accept(")")){do{b->args.push_back(expression());}while(accept(","));expect(")");}}
      else {b->kind=Expr::Index;b->args.push_back(expression());expect("]");}
      b->sourceRange=syntaxRange(e->sourceRange.begin);boundExpression(b);e=b;
    }
    while(precedence(peek().text)>=minimum) {
      if(++chain>256)throw Error("E_PARSE_LIMIT","expression chain exceeds 256 operations",peek().span);
      auto op=take(); auto rhs=expression(precedence(op.text)+1);
      auto b=std::make_shared<Expr>(); b->kind=Expr::Binary; b->span=op.span; b->text=op.text; b->args={e,rhs};b->sourceRange={e->sourceRange.begin,rhs->sourceRange.end,true};boundExpression(b);e=b;
    }
    return e;
  }
  std::vector<S> block() {
    expect("{"); std::vector<S> body;
    while(!accept("}")) {
      if(peek().kind==Token::End)throw Error("E_PARSE","unterminated block",peek().span);
      auto item=statement();
      if(auto prefix=loopPrefixes.find(item.get());prefix!=loopPrefixes.end()){
        body.insert(body.end(),prefix->second.begin(),prefix->second.end());loopPrefixes.erase(prefix);
      }
      body.push_back(std::move(item));
    }
    return body;
  }
  bool matchAhead()const {
    if(peek().text!="match")return false;
    int depth=0,braces=0;bool update=false;
    for(size_t n=1;i+n<tokens.size();++n){
      const auto &text=peek(n).text;
      if(!depth&&!braces&&(text==";"||text=="="||text=="}"))return false;
      if(!depth&&text=="{"){
        if(!braces)update=extendedSyntax()&&n>2&&peek(n-1).text=="with"&&peek(n+1).kind==Token::Id&&peek(n+2).text==":";
        ++braces;
      }else if(!depth&&text=="}"&&braces){
        if(!--braces&&!update)return false;
      }
      if(!update&&braces==1&&text=="=>")return true;
      if(text=="("||text=="[")++depth;
      if(text==")"||text=="]")--depth;
      if(depth<0)return false;
    }
    return false;
  }
  // Introduce a private block so that the collection is snapshotted once,
  // the binder cannot leak, and the original return/throw/? boundary is retained.
  void forEach(const S &scope){
    const auto at=scope->span;
    auto item=name();auto keyword=expect("in");
    if(formatHints)formatHints->iterationIn.insert(keyword.span.begin);
    auto collection=expression();
    auto body=block();
    const auto id=std::to_string(++contractLoopCounter);
    const auto values=freshContractName("nex_iter_values_"+id);
    const auto index=freshContractName("nex_iter_index_"+id);
    auto local=[&](const std::string &n){return generatedExpression(Expr::Name,at,n);};
    auto bind=[&](Stmt::Kind kind,const std::string &n,E value){
      auto s=generatedStatement(kind,at,std::move(value));s->name=n;return s;
    };
    auto snapshot=bind(Stmt::Let,values,collection);
    auto counter=bind(Stmt::Var,index,generatedExpression(Expr::Integer,at));
    counter->type=Type::I64;
    auto length=generatedExpression(Expr::Call,at,"len",{local(values)});
    auto loop=generatedStatement(Stmt::While,at,generatedExpression(Expr::Binary,at,"<",{local(index),length}));
    auto current=bind(Stmt::Let,item.text,generatedExpression(Expr::Index,at,"",{local(values),local(index)}));
    current->span=item.span;current->iterationBinding=true;
    auto one=generatedExpression(Expr::Integer,at);one->number=1;
    auto step=bind(Stmt::Assign,index,generatedExpression(Expr::Binary,at,"+",{local(index),one}));
    loop->body={current,step};
    loop->body.insert(loop->body.end(),body.begin(),body.end());
    scope->kind=Stmt::If;scope->expr=generatedExpression(Expr::Boolean,at);
    scope->expr->number=1;scope->body={snapshot,counter,loop};
  }
  S statement() {
    SyntaxDepth depth(syntaxDepth,peek().span);
    auto s=std::make_shared<Stmt>(); s->span=peek().span;
    if(peek().text=="let" || peek().text=="var") {
      s->kind=take().text=="let" ? Stmt::Let : Stmt::Var; s->name=name().text;
      if(!extendedSyntax()||peek().text!="="){expect(":");s->type=type();}
      expect("="); s->expr=expression(); expect(";");
    } else if(extendedSyntax()&&peek().text=="for"&&peek(1).kind==Token::Id&&peek(2).text=="in"){
      take();forEach(s);
    } else if(extendedSyntax()&&peek().text=="discard"&&peek(1).text==":"){
      take();take();s->kind=Stmt::Expression;s->explicitDiscard=true;s->expr=expression();expect(";");
    } else if(sourceExceptions&&accept("try")) {
      s->kind=typedErrors?Stmt::TypedTry:Stmt::Try;s->body=block();bool caught=false;
      if(typedErrors){
        while(peek().text=="catch"){
          if(s->alternative.size()>=256)throw Error("E_PARSE_LIMIT","handler chain exceeds256 clauses",peek().span);
          auto clause=std::make_shared<Stmt>();clause->kind=Stmt::CatchClause;clause->span=take().span;
          expect("(");clause->name=name().text;
          if(accept(":"))clause->type=type();else{expect(",");clause->catchMessage=name().text;}
          expect(")");if(accept("if"))clause->expr=expression();clause->body=block();
          clause->sourceRange=syntaxRange(clause->span.begin);s->alternative.push_back(std::move(clause));caught=true;
        }
        if(!caught&&peek().text!="finally")expect("catch");
      }else if((caught=accept("catch"))){
        expect("(");s->name=name().text;expect(",");s->catchMessage=name().text;expect(")");
        if(handlerFilters&&accept("if"))s->expr=expression();
        s->alternative=block();s->sourceRange=syntaxRange(s->span.begin);
      }else if(!handlerFilters||peek().text!="finally")expect("catch");
      if(handlerFilters&&accept("finally")){
        auto finalizer=std::make_shared<Stmt>();finalizer->kind=Stmt::Finally;finalizer->span=s->span;
        finalizer->body=caught?std::vector<S>{s}:s->body;finalizer->alternative=block();s=std::move(finalizer);
      }
    } else if(sourceExceptions&&accept("throw")) {
      s->kind=Stmt::Throw;
      if(!accept(";")){
        expect("(");auto value=expression();
        if(typedErrors&&accept(")")){s->kind=Stmt::TypedThrow;s->expr=std::move(value);expect(";");}
        else{
          s->expr=std::make_shared<Expr>();s->expr->kind=Expr::List;s->expr->span=s->span;
          s->expr->args.push_back(std::move(value));expect(",");s->expr->args.push_back(expression());
          expect(")");expect(";");s->expr->sourceRange=syntaxRange(s->span.begin);boundExpression(s->expr);
        }
      }
    } else if(accept("return")) {
      s->kind=Stmt::Return; if(!accept(";")){s->expr=expression();expect(";");}
    } else if(accept("if")) {
      s->kind=Stmt::If; s->expr=expression(); s->body=block();
      if(accept("else")) { if(peek().text=="if")s->alternative={statement()}; else s->alternative=block(); }
    } else if(accept("while")) {
      s->kind=Stmt::While;s->expr=expression();std::vector<E> invariants;E ranking;
      if(sourceContracts){
        while(accept("invariant")){
          if(invariants.size()>=64)throw Error("E_CONTRACT_LIMIT","while exceeds64 invariants",peek().span);
          invariants.push_back(contractClause());
        }
        if(accept("decreases"))ranking=contractClause();
      }
      s->body=block();if(sourceContracts)lowerLoopContract(s,invariants,ranking);
    } else if(peek().kind==Token::Id && peek(1).text=="=") {
      s->kind=Stmt::Assign; s->name=take().text; take(); s->expr=expression();expect(";");
    } else {s->kind=Stmt::Expression;s->expr=expression();if(s->expr->kind==Expr::Match&&s->expr->statementMatch){s->kind=Stmt::Match;s->arms=s->expr->arms;}else expect(";");}
    s->sourceRange=syntaxRange(s->span.begin);return s;
  }
public:
  void formatting(SourceFormatHints &hints){formatHints=&hints;}
  Parser(std::string source,std::string path,unsigned maxTokens=0,std::string kind="unit",bool names=false,bool details=false,bool tasks=false,bool resources=false,bool exceptions=false,bool filters=false,bool typed=false,bool contracts=false,bool contracts29=false,std::string selectedLanguage=languageVersion,bool cells=false):inputKind(std::move(kind)),diagnosticLanguage(std::move(selectedLanguage)),captureNames(names||details),captureDetails(details),sourceExceptions(exceptions),handlerFilters(filters),typedErrors(typed),contracts029(contracts29),sourceCells(cells) {
    sourceContracts=contracts;
    p.source=std::move(source);p.path=std::move(path);p.taskPrototype=tasks;
    if(resources)p.sourceLanguage=SourceLanguage::OwnedResources021;
    if(exceptions)p.sourceLanguage=SourceLanguage::SourceExceptions025Prototype;
    if(cells)p.sourceLanguage=diagnosticLanguage=="0.30"?SourceLanguage::References030:SourceLanguage::ManagedReferencesPrototype;
    try{Lexer lex(p.source,p.path);
      do {tokens.push_back(lex.next());if(maxTokens&&tokens.size()>maxTokens)throw Error("E_DEBUG_LIMIT","expression exceeds its token budget",tokens.back().span);}while(tokens.back().kind!=Token::End);
    }catch(Error &error){annotate(error);throw;}
    if(sourceContracts)for(const auto &token:tokens)if(token.kind==Token::Id)generatedNames.insert(token.text);
  }
  E expressionOnly()try{auto value=expression();if(peek().kind!=Token::End)throw Error("E_PARSE","unexpected token after expression",peek().span);return value;}catch(Error &error){annotate(error);throw;}
  S statementOnly()try{auto value=statement();if(peek().kind!=Token::End)throw Error("E_PARSE","unexpected token after statement",peek().span);return value;}catch(Error &error){annotate(error);throw;}
  P patternOnly()try{unsigned nodes=0;auto value=pattern(0,nodes);if(peek().kind!=Token::End)throw Error("E_PARSE","unexpected token after pattern",peek().span);return value;}catch(Error &error){annotate(error);throw;}
  Type typeOnly()try{auto value=type();if(peek().kind!=Token::End)throw Error("E_TYPE","unexpected token after type",peek().span);return value;}catch(Error &error){annotate(error);throw;}
  Program run() try {
    expect("module");p.module=qualified();expect(";");
    while(peek().kind!=Token::End) {
      if(accept("endpoint")){
        Endpoint endpoint;endpoint.span=tokens.at(i-1).span;endpoint.name=name().text;
        auto literal=[&](){auto token=take();if(token.kind!=Token::String)throw Error("E_PARSE","endpoint requires quoted method/path",token.span);try{return nexrt::decodeLiteral(token.text);}catch(const nexrt::DataError &err){throw Error(err.code,err.message,token.span);}};
        expect("(");endpoint.method=literal();expect(",");endpoint.path=literal();
        if(accept(",")){auto token=take();auto [end,error]=std::from_chars(token.text.data(),token.text.data()+token.text.size(),endpoint.successStatus);if(token.kind!=Token::Num||error!=std::errc()||end!=token.text.data()+token.text.size())throw Error("E_PARSE","endpoint status must be an integer literal",token.span);}
        expect(")");expect("=");auto targetSpan=peek().span;endpoint.target=qualified();editorName("function",endpoint.target,head(targetSpan));endpoint.span.end=expect(";").span.end;p.endpoints.push_back(std::move(endpoint));continue;
      }
      if(accept("import")){
        Import dependency;dependency.span=tokens.at(i-1).span;auto token=take();
        if(token.kind!=Token::String)throw Error("E_PARSE","import path must be a quoted string",token.span);
        try{dependency.path=nexrt::decodeLiteral(token.text);}catch(const nexrt::DataError &err){throw Error(err.code,err.message,token.span);}
        expect("as");auto alias=name();dependency.alias=alias.text;editorName("alias",alias.text,alias.span);dependency.span.end=expect(";").span.end;p.imports.push_back(std::move(dependency));continue;
      }
      auto start=peek().span;bool exported=accept("pub");
      if(supportsExternalResources(p)&&(peek().text=="resource"||((peek().text=="server"||peek().text=="client"||peek().text=="shared")&&peek(1).text=="resource"))){
        auto realm=peek().text=="resource"?"shared":take().text;expect("resource");
        if(realm!="server")throw Error("E_REALM","opaque resource declarations require server realm",start);
        Structure s;s.span=start;s.exported=exported;s.opaqueResource=true;auto identifier=name();s.name=identifier.text;s.nameOrigin=identifier.span;s.typeParameters=templateParameters(s.typeBounds,s.typeArities,false,&s.typeDefaults,&s.typeParameterCodes,&s.typeParameterSlots);s.span.end=expect(";").span.end;
        p.structures.push_back(std::move(s));clearParameters();continue;
      }
      if(accept("trait")){
        Trait value;value.span=start;value.exported=exported;auto traitName=name();value.name=traitName.text;auto selfOrigin=traitName.span;
        if(accept("<")){auto self=expect("Self");selfOrigin=self.span;editorName("parameter_declaration","Self",self.span,self.span);value.selfArity=constructorArity(&value.selfSlots);for(auto slot:value.selfSlots)value.selfCode=std::max(value.selfCode,slot+1);typeEnd();}
        clearParameters();parameters["Self"]=value.selfArity;if(captureNames)parameterOrigins["Self"]=selfOrigin;expect("{");
        while(!accept("}")){
          if(accept("type")){auto item=name();editorName("member_declaration",value.name+"::"+item.text,item.span);std::set<std::string> bounds;if(accept(":"))bounds=constraintNames();expect(";");if(!value.associated.emplace(item.text,std::move(bounds)).second)throw Error("E_DUPLICATE","duplicate associated type",item.span);continue;}
          Function method;method.span=peek().span;
          if(peek().text=="shared"||peek().text=="server"||peek().text=="client")method.realm=take().text;
          expect("fn");auto methodName=name();method.name=methodName.text;editorName("member_declaration",value.name+"::"+method.name,methodName.span);method.typeParameters=templateParameters(method.typeBounds,method.typeArities,true);expect("(");
          if(!accept(")")){do{auto item=name();expect(":");method.params.push_back({item.text,type(),item.span});}while(accept(","));expect(")");}
          expect("->");method.result=type();method.effects=effects();method.span.end=expect(";").span.end;value.methods.push_back(std::move(method));clearParameters();parameters["Self"]=value.selfArity;if(captureNames)parameterOrigins["Self"]=selfOrigin;
        }
        value.span.end=tokens.at(i-1).span.end;p.traits.push_back(std::move(value));clearParameters();continue;
      }
      if(accept("impl")){
        Implementation value;value.span=start;value.exported=exported;value.name=name().text;
        value.typeParameters=templateParameters(value.typeBounds,value.typeArities,false,nullptr,&value.typeParameterCodes,&value.typeParameterSlots);expect(":");auto traitSpan=peek().span;value.trait=qualified();editorName("trait",value.trait,head(traitSpan));expect("for");value.self=type();expect("{");
        while(!accept("}")){
          if(peek().text=="type"&&peek(1).kind==Token::Id&&accept("type")){auto item=name();editorName("member_binding",value.trait+"::"+item.text,item.span);expect("=");auto typeValue=type();expect(";");if(!value.associated.emplace(item.text,std::move(typeValue)).second)throw Error("E_DUPLICATE","duplicate associated type binding",item.span);continue;}
          auto item=name();editorName("member_binding",value.trait+"::"+item.text,item.span);expect("=");ImplementationMethod method;method.span=item.span;auto targetSpan=peek().span;method.target=qualified();editorName("function",method.target,head(targetSpan));if(peek().text=="<")method.typeArguments=typeArguments();expect(";");
          if(!value.methods.emplace(item.text,std::move(method)).second)throw Error("E_DUPLICATE","duplicate implementation method",item.span);
        }
        value.span.end=tokens.at(i-1).span.end;p.implementations.push_back(std::move(value));clearParameters();continue;
      }
      if(peek().text=="enum") {
        Structure s;take();s.span=start;s.exported=exported;s.enumeration=true;s.name=name().text;s.typeParameters=templateParameters(s.typeBounds,s.typeArities,false,&s.typeDefaults,&s.typeParameterCodes,&s.typeParameterSlots);expect("{");if(s.name=="result"&&!s.typeParameters.empty())throw Error("E_GENERIC_NAME","generic nominal name conflicts with builtin result<T>",s.span);
        while(!accept("}")){
          auto tag=name();Variant v;v.name=tag.text;v.span=tag.span;v.ordinal=s.variants.size();
          if(accept("(")){if(!accept(")")){do{auto field=name();expect(":");v.fields.push_back({field.text,type(),field.span});}while(accept(","));expect(")");}}
          expect(";");s.variants.push_back(std::move(v));
        }
        s.span.end=tokens.at(i-1).span.end;p.structures.push_back(std::move(s));clearParameters();continue;
      }
      if(peek().text=="struct") {
        Structure s;take();s.span=start;s.exported=exported;s.name=name().text;s.typeParameters=templateParameters(s.typeBounds,s.typeArities,false,&s.typeDefaults,&s.typeParameterCodes,&s.typeParameterSlots);expect("{");if(s.name=="result"&&!s.typeParameters.empty())throw Error("E_GENERIC_NAME","generic nominal name conflicts with builtin result<T>",s.span);
        while(!accept("}")){auto field=name();expect(":");auto t=type();expect(";");s.fields.push_back({field.text,t,field.span});}
        s.span.end=tokens.at(i-1).span.end;p.structures.push_back(std::move(s));clearParameters();continue;
      }
      Function f; f.span=start;f.exported=exported;
      if(peek().text=="shared"||peek().text=="server"||peek().text=="client")f.realm=take().text;
      bool external=accept("extern");f.test=accept("test");expect("fn");f.name=name().text;f.typeParameters=templateParameters(f.typeBounds,f.typeArities,false,&f.typeDefaults,&f.typeParameterCodes,&f.typeParameterSlots);expect("(");
      if(!accept(")")) {do {auto n=name();expect(":");f.params.push_back({n.text,type(),n.span});}while(accept(","));expect(")");}
      expect("->");auto resultBegin=peek().span.begin;f.result=type();
      f.resultTypeSource={resultBegin,peek().span.begin,true};
      f.effects=effects();lambdaCounter=0;
      std::vector<E> pre;std::vector<Postcondition> post;
      if(sourceContracts)while(peek().text=="requires"||peek().text=="ensures"){
        auto clause=take();
        if(!f.sourceContractClauses.valid)f.sourceContractClauses={clause.span.begin,clause.span.end,true};
        if(external)throw Error("E_CONTRACT_SYNTAX","contracts require an ordinary source function body",clause.span);
        if(clause.text=="requires"){
          if(pre.size()>=64)throw Error("E_CONTRACT_LIMIT","function exceeds64 preconditions",clause.span);
          pre.push_back(contractClause());
        }else{
          if(post.size()>=64)throw Error("E_CONTRACT_LIMIT","function exceeds64 postconditions",clause.span);
          Postcondition condition;expect("(");
          if(f.result!=Type::Unit){
            auto binding=name();condition.result=binding.text;condition.binding=binding.span;expect("=>");
            for(const auto &parameter:f.params)if(parameter.name==condition.result)
              throw Error("E_CONTRACT_SYNTAX","postcondition result binding shadows a parameter",binding.span);
          }
          condition.predicate=expression();expect(")");
          if(condition.predicate->sourceRange.end-condition.predicate->sourceRange.begin>4096)
            throw Error("E_CONTRACT_LIMIT","source contract clause exceeds4096 bytes",condition.predicate->span);
          post.push_back(std::move(condition));
        }
      }
      if(f.sourceContractClauses.valid)f.sourceContractClauses.end=peek().span.begin;
      if(external){
        expect("=");expect("foreign");expect("(");
        auto literal=[&]{auto token=take();if(token.kind!=Token::String)throw Error("E_PARSE","foreign binding requires a string literal",token.span);try{return nexrt::decodeLiteral(token.text);}catch(const nexrt::DataError &e){throw Error(e.code,e.message,token.span);}};
        ForeignBinding binding;binding.library=literal();expect(",");binding.symbol=literal();expect(",");binding.manifestSpan=peek().span;binding.manifest=literal();expect(")");expect(";");f.foreign=std::move(binding);
      }else{f.body=block();}
      f.span.end=tokens.at(i-1).span.end;lowerFunctionContracts(f,pre,post);p.functions.push_back(std::move(f));clearParameters();
    }
    return std::move(p);
  }catch(Error &error){annotate(error);throw;}
};
struct Binding {Type type;bool mutableValue;const Stmt *origin=nullptr;};
class Checker {
  std::map<std::string,int64_t> listBuilderOrdinals;
  Program &p; Function *f=nullptr; std::vector<std::map<std::string,Binding>> scopes;
  unsigned exceptionHandlers=0,exceptionCatches=0;
  std::vector<Type> typedHandlers;
  void typedPayload(Type &type,Span span,std::string &key){
    validType(type,span);
    // Concrete keys include nested nominal/callable types. Exceptional lifetime
    // analysis and mandatory runtime snapshot checks carry their authority.
    std::set<std::string> seen;bool generic=false;
    std::function<void(const Type&)> visit=[&](const Type &t){
      generic|=t.kind==Type::Parameter||t.kind==Type::Projection;
      if(t.element)visit(*t.element);for(const auto &a:t.arguments)visit(a);
      if(t.kind==Type::Record&&p.hasStructure(t.name)&&seen.insert(t.name).second){
        for(const auto &a:p.structure(t.name).typeArguments)visit(a);
        for(auto field:p.structure(t.name).members())visit(field->type);
      }
    };visit(type);
    key=generic?"":sourceErrorTypeKey(p,type);
  }
  bool exceptionPrototype()const{return supportsSourceExceptions(p);}
  bool allowsEffect(const std::string &effect)const{return f->effects.contains(effect)||(exceptionPrototype()&&effect=="throw"&&exceptionHandlers);}
  static bool effectParameter(const std::string &effect){return effect.size()>1&&effect[0]=='?';}
  void prototypeEffects(const Function &fn)const{
    if(p.sourceLanguage==SourceLanguage::ManagedReferencesPrototype)for(const auto &effect:fn.effects)if(effect!="io"&&effect!="state"&&effect!="throw"&&effect!="fs"&&effect!="ffi"&&!effectParameter(effect))
      throw Error("E_CELL_STAGE","private reference evaluation supports sequential pure/io/state/throw/fs/ffi functions",fn.span);
    if(p.sourceLanguage==SourceLanguage::SourceExceptions025Prototype)for(const auto &effect:fn.effects)if(effect!="io"&&effect!="throw"&&!(p.taskPrototype&&(effect=="task"||effect=="fs"||effect=="ffi")))
      throw Error("E_EXCEPTION_STAGE","private source exception prototype supports pure/io/throw; task/fs/ffi require its dedicated task parser",fn.span);
  }
  struct CaptureScope {size_t boundary;std::map<std::string,Binding> bindings;};
  std::vector<CaptureScope*> captures;bool watching=false;Function *watchBoundary=nullptr;
  bool hasLocal(const std::string &name)const{for(auto it=scopes.rbegin();it!=scopes.rend();++it)if(it->contains(name))return true;return false;}
  bool localFunction(const std::string &name)const{for(auto it=scopes.rbegin();it!=scopes.rend();++it)if(it->contains(name))return it->at(name).type.kind==Type::Function;return false;}
  LocalUsage usage;
  bool pureValue(const E &value)const{
    if(value->kind==Expr::Propagate)return false; // a standalone call()? handles failure
    if(value->kind==Expr::Invoke)return value->args.front()->type.effects.empty();
    if(value->kind!=Expr::Call)return true;
    if(f->dependencies.contains(value->text))return p.function(value->text).effects.empty();
    static const std::set<std::string> pure={"push","set","slice","len","contains","str","is_ok","unwrap",
      "error_code","error_message","encode_json","utf8_bytes","encode_base64","as_f64","as_i64","bytes","parallel_map"};
    return pure.contains(value->text)||p.hasStructure(value->text)||p.variant(value->text);
  }
  Binding lookup(const std::string &name,Span span) {
    for(size_t index=scopes.size();index>0;--index)if(scopes[index-1].contains(name)){auto value=scopes[index-1].at(name);resourceRealm(value.type,f->realm,span);for(auto capture:captures)if(index-1<capture->boundary){value.mutableValue=false;capture->bindings[name]=value;}return value;}
    throw Error("E_NAME","unknown local '"+name+"'",span);
  }
  void same(Type actual,Type expected,Span span) {
    if(actual!=expected)throw Error("E_TYPE","expected "+typeName(expected)+", found "+typeName(actual),span);
  }
  void define(const std::string &name,Binding b,Span span) {
    if(scopes.back().contains(name))throw Error("E_DUPLICATE","duplicate local '"+name+"'",span);
    scopes.back()[name]=b;
  }
  void validType(Type &t,Span span,bool result=false) {
    t=resolveType(p,t,span);
    if(t==Type::Unit&&!result)throw Error("E_TYPE","unit is only valid as a function result",span);
    if(t.kind==Type::Constructor)throw Error("E_GENERIC_ARITY","type constructor must be fully applied before use as a value",span);
    if(t!=Type::Unit&&argumentKind(p,t,span)!=0)throw Error("E_GENERIC_KIND","value signature requires a fully applied type",span);
    if(f)resourceRealm(t,f->realm,span);
  }
  void resourceRealm(const Type &type,const std::string &realm,Span span){
    if(realm!="server"&&containsExternalResource(p,type))throw Error("E_REALM","external resource values require a server function, including aggregate and capture types",span);
    if(realm!="server"&&containsFile(p,type))throw Error("E_REALM","file values require a server function, including aggregate and capture types",span);
  }
  std::map<std::string,std::set<std::string>> *effectUnify=nullptr;bool effectWitness=false;
  void unify(Type formal,Type actual,std::map<std::string,Type> &bound,Span span){
    if(!bound.empty())formal=substituteType(formal,bound);
    if(formal.kind==Type::Projection){auto resolved=resolveType(p,substituteType(formal,bound),span);if(resolved==actual)return;if(resolved.kind==Type::Projection)throw Error("E_GENERIC_INFER","associated projections do not infer their Self type",span);unify(resolved,actual,bound,span);return;}
    if(formal.kind==Type::Parameter&&!formal.arguments.empty()){
      if(actual.fixed())throw Error("E_GENERIC_INFER","a fixed array does not have the variable-length list constructor",span);
      auto shape=constructorPattern(p,actual);Type head;std::vector<Type> args;
      if(shape.kind==Type::List||shape.kind==Type::Result||shape.kind==Type::Task||shape.kind==Type::Channel||shape.kind==Type::Cell){head=Type::constructor(shape.kind==Type::List?"list":shape.kind==Type::Result?"result":shape.kind==Type::Task?"task":shape.kind==Type::Channel?"channel":"$cell",1);args={*shape.element};}
      else if(shape.kind==Type::Record&&!shape.arguments.empty()){head=Type::constructor(shape.name,shape.arguments.size());args=shape.arguments;}
      else if(shape.kind==Type::Parameter&&!shape.arguments.empty()){head=shape;head.arguments.clear();args=shape.arguments;}
      else throw Error("E_GENERIC_INFER","cannot infer an applied constructor from this type",span);
      const size_t formalCount=formal.arguments.size(),actualCount=args.size();
      if(actualCount<formalCount)throw Error("E_GENERIC_KIND","constructor application arities differ",span);
      if(actualCount>formalCount){
        if(head.kind!=Type::Constructor)throw Error("E_GENERIC_INFER","cannot infer a partial constructor from this applied parameter",span);
        std::vector<Type> slots=args;for(size_t i=actualCount-formalCount;i<actualCount;++i)slots[i]=Type::Unknown;
        auto partial=Type::constructor(head.name,formalCount);partial.arguments=std::move(slots);
        auto base=formal;base.arguments.clear();unify(base,partial,bound,span);
      }else{
        auto base=formal;base.arguments.clear();unify(base,head,bound,span);
      }
      for(size_t i=0;i<formalCount;++i)unify(formal.arguments[i],args[actualCount-formalCount+i],bound,span);return;
    }
    if(formal.kind==Type::Parameter){auto found=bound.find(formal.name);if(found==bound.end()){if(actual==Type::Unit)throw Error("E_TYPE","generic argument cannot be unit",span);if(argumentKind(p,actual,span)!=p.parameterKinds.at(formal.name))throw Error("E_GENERIC_KIND","inferred generic argument has the wrong kind",span);bound[formal.name]=actual;}else same(actual,found->second,span);return;}
    if(formal.kind==Type::Record&&!formal.arguments.empty()){
      if(actual.kind!=Type::Record)throw Error("E_TYPE","expected nominal generic type "+typeName(formal),span);
      const auto &instance=p.structure(actual.name);if(instance.templateName!=formal.name||instance.typeArguments.size()!=formal.arguments.size())throw Error("E_TYPE","generic nominal types differ: formal="+typeName(formal)+" actual="+typeName(actual)+" template="+instance.templateName,span);
      for(size_t i=0;i<formal.arguments.size();++i)unify(formal.arguments[i],instance.typeArguments[i],bound,span);return;
    }
    if(formal.kind==Type::List&&formal.name!=actual.name)throw Error("E_TYPE","array extents must match",span);
    if(formal.kind!=actual.kind)throw Error("E_TYPE","expected "+typeName(formal)+", found "+typeName(actual),span);
    if(formal.kind==Type::Function){
      if(formal.arguments.size()!=actual.arguments.size()||formal.realm!=actual.realm)throw Error("E_TYPE","callable signatures differ",span);
      if(effectUnify){
        std::set<std::string> concrete,extras=actual.effects;std::vector<std::string> variables;
        for(const auto &effect:formal.effects)if(effectParameter(effect))variables.push_back(effect);else concrete.insert(effect);
        for(const auto &effect:concrete)if(!extras.erase(effect))throw Error("E_EFFECT","callable is missing declared effect "+effect,span);
        if(variables.size()>1)throw Error("E_GENERIC_INFER","cannot infer more than one effect parameter from one callable",span);
        if(variables.size()==1){auto &boundEffects=(*effectUnify)[variables[0]];if(effectWitness){if(boundEffects!=extras)throw Error("E_EFFECT","callable effects do not match the explicit effect witness",span);}else boundEffects.insert(extras.begin(),extras.end());}
        else if(!extras.empty())throw Error("E_EFFECT","callable has undeclared effect "+*extras.begin(),span);
      }else if(formal.effects!=actual.effects)throw Error("E_TYPE","callable signatures differ",span);
      for(size_t i=0;i<formal.arguments.size();++i)unify(formal.arguments[i],actual.arguments[i],bound,span);unify(*formal.element,*actual.element,bound,span);return;}
    if(formal.element){unify(*formal.element,*actual.element,bound,span);return;}same(actual,formal,span);
  }
  std::vector<Type> infer(const std::vector<std::string> &parameters,const std::vector<Param> &formals,Type result,E call,Type expected,bool partial=false,std::map<std::string,std::set<std::string>> *effectArgs=nullptr,const std::vector<Type> *defaults=nullptr){
    if(formals.size()!=call->args.size())throw Error("E_ARITY","incorrect number of value arguments",call->span);
    struct EffectGuard{std::map<std::string,std::set<std::string>> *&slot;std::map<std::string,std::set<std::string>> *old;bool &witness;bool oldWitness;EffectGuard(std::map<std::string,std::set<std::string>> *&s,std::map<std::string,std::set<std::string>> *v,bool &w,bool witnessValue):slot(s),old(s),witness(w),oldWitness(w){slot=v;witness=witnessValue;}~EffectGuard(){slot=old;witness=oldWitness;}} guard(effectUnify,effectArgs,effectWitness,!call->effectArguments.empty());
    std::map<std::string,Type> bound;
    if(!call->typeArguments.empty()){
      bool partialDefaults=defaults&&std::any_of(defaults->begin(),defaults->end(),[](const Type &value){return value!=Type::Unknown;});
      if(call->typeArguments.size()>parameters.size()||(call->typeArguments.size()!=parameters.size()&&!(partial&&call->typeArguments.size()==1)&&!partialDefaults))throw Error("E_GENERIC_ARITY","incorrect number of generic arguments",call->span);
      for(size_t i=0;i<call->typeArguments.size();++i){auto argument=resolveType(p,call->typeArguments[i],call->span);if(argument==Type::Unit)throw Error("E_TYPE","generic argument cannot be unit",call->span);if(argumentKind(p,argument,call->span)!=p.parameterKinds.at(parameters[i]))throw Error("E_GENERIC_KIND","explicit generic argument has the wrong kind",call->span);
        auto slotCodes=p.parameterSlotCodes.find(parameters[i]);
        bool higher=slotCodes!=p.parameterSlotCodes.end()&&std::any_of(slotCodes->second.begin(),slotCodes->second.end(),[](unsigned value){return value!=0;});
        if(higher&&!parameters[i].ends_with("::Self")&&typeKindCode(argument,programKinds(p),call->span)!=p.parameterCodes.at(parameters[i]))throw Error("E_GENERIC_KIND","explicit generic argument has the wrong constructor kind",call->span);bound[parameters[i]]=argument;}
    }
    if(expected!=Type::Unknown){
      std::function<bool(const Type&)> projected=[&](const Type &type){if(type.kind==Type::Projection)return true;if(type.element&&projected(*type.element))return true;for(const auto &a:type.arguments)if(projected(a))return true;return false;};
      auto saved=bound;try{unify(result,expected,bound,call->span);}catch(const Error &error){if(!projected(result)||(error.code!="E_TYPE"&&error.code!="E_GENERIC_INFER"))throw;bound=std::move(saved);}
    }
    std::function<bool(const Type&)> missing=[&](const Type &type){if(type.kind==Type::Parameter&&std::find(parameters.begin(),parameters.end(),type.name)!=parameters.end()&&!bound.contains(type.name))return true;if(type.element&&missing(*type.element))return true;for(const auto &a:type.arguments)if(missing(a))return true;return false;};
    std::vector<bool> done(formals.size());size_t remaining=formals.size();
    while(remaining){bool progress=false;for(size_t i=0;i<formals.size();++i)if(!done[i]){
      auto hint=missing(formals[i].type)?Type():resolveType(p,substituteType(formals[i].type,bound),call->span);
      try{auto actual=expr(call->args[i],hint);unify(formals[i].type,actual,bound,call->args[i]->span);done[i]=true;--remaining;progress=true;}
      catch(const Error &error){if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;}
    }
      if(!progress)throw Error("E_GENERIC_INFER","cannot infer generic arguments; provide explicit types",call->span);}
    std::vector<Type> types;
    for(size_t index=0;index<parameters.size();++index){const auto &parameter=parameters[index];
      if(!bound.contains(parameter)){
        if(defaults&&index<defaults->size()&&(*defaults)[index]!=Type::Unknown){
          auto value=substituteType((*defaults)[index],bound);value=resolveType(p,value,call->span);
          if(value==Type::Unit)throw Error("E_TYPE","type default cannot be unit",call->span);
          bound[parameter]=value;
        }else throw Error("E_GENERIC_INFER","type parameter has no argument or expected-type constraint; provide explicit types",call->span);
      }
      types.push_back(bound.at(parameter));
    }
    return types;
  }
  bool matching(E e,Type expected,bool statements){
    if(e->statementMatch!=statements)throw Error("E_MATCH_TYPE","block arms are statements; expression arms produce a value",e->span);
    auto subject=expr(e->args[0]);if(subject==Type::Unit)throw Error("E_MATCH_TYPE","cannot match unit",e->span);
    bool all=true;Type result=expected;
    auto scope=[&](const std::shared_ptr<MatchArm> &arm){scopes.emplace_back();for(const auto &binding:arm->bindings)if(binding.name!="_")define(binding.name,{binding.type,false},binding.span);};
    for(auto arm:e->arms){arm->bindings.clear();checkPattern(p,arm->pattern,subject,arm->bindings);arm->variant=arm->pattern->text;arm->ordinal=arm->pattern->ordinal;scope(arm);
      if(arm->guard)same(expr(e->args[arm->guard],Type::Bool),Type::Bool,arm->span);
      if(statements)all=block(arm->body,false)&&all;
      else {try{auto actual=expr(e->args[arm->value],result);if(result==Type::Unknown)result=actual;else same(actual,result,arm->span);}catch(const Error &error){if(result!=Type::Unknown||(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER"))throw;}}
      scopes.pop_back();
    }
    if(!statements){if(result==Type::Unknown)throw Error("E_INFER","match result requires an expected or inferable arm type",e->span);for(auto arm:e->arms){scope(arm);same(expr(e->args[arm->value],result),result,arm->span);scopes.pop_back();}}
    checkMatchCoverage(p,e);e->type=statements?Type(Type::Unit):result;return all;
  }
  Type signature(const Function &fn){std::vector<Type> args;for(const auto &param:fn.params)args.push_back(param.type);return Type::function(std::move(args),fn.result,fn.realm,fn.effects);}
  void callableRealm(const Type &type,Span span){if(type.realm!="shared"&&type.realm!=f->realm)throw Error("E_REALM","callable realm "+type.realm+" is unavailable from "+f->realm,span);}
  void taskFileCall(const std::set<std::string> &effects,Span span,bool foreignLeaf=false){
    if(supportsTaskFileReads(p)&&f->effects.contains("task")&&
        effects.contains("fs")&&!effects.contains("task"))
      throw Error("E_EFFECT","a filesystem helper called from a task must explicitly declare both task and fs",span);
    if(supportsTaskForeignCalls(p)&&f->effects.contains("task")&&effects.contains("ffi")&&!effects.contains("task")&&!foreignLeaf)
      throw Error("E_EFFECT","a source ffi helper called from a task must explicitly declare both task and ffi",span);
  }
  Type reference(E e,Type expected){
    const Function *target=nullptr;
    try{target=&p.function(e->text,e->span);}
    catch(Error &error){
      if(error.code=="E_NAME"&&e->kind==Expr::Name&&e->text.find("::")==std::string::npos){
        std::vector<std::string> candidates;
        for(const auto &scope:scopes)for(const auto &[name,binding]:scope){ (void)binding;candidates.push_back(name); }
        for(const auto &function:p.functions)if(!function.localName.empty())candidates.push_back(function.localName);
        for(const auto &name:builtinNames(p.taskPrototype,supportsExternalResources(p)))candidates.push_back(name);
        auto suggestion=closestName(e->text,candidates);
        if(!suggestion.empty()&&e->span.begin<=e->span.end)
          error.fixes.push_back(Fix{e->span.begin,e->span.end,suggestion,"unique closest visible identifier"});
      }
      throw;
    }
    if(!target->typeParameters.empty()){
      const auto &raw=p.functionTemplates.at(target->name);std::map<std::string,Type> bound;std::map<std::string,std::set<std::string>> effectArguments;std::set<std::string> effectVariables;for(const auto &effect:raw.effects)if(effectParameter(effect))effectVariables.insert(effect);for(const auto &parameter:raw.params)collectEffectParameters(parameter.type,effectVariables);collectEffectParameters(raw.result,effectVariables);
      if(!e->effectArguments.empty()){if(effectVariables.size()!=1)throw Error("E_EFFECT","explicit effect witness requires exactly one effect parameter",e->span);effectArguments[*effectVariables.begin()]=e->effectArguments;}
      if(!effectVariables.empty()&&effectArguments.empty()&&expected.kind!=Type::Function)throw Error("E_GENERIC_INFER","effect-polymorphic function value requires a function-type context or explicit effects",e->span);
      if(!e->typeArguments.empty()){if(e->typeArguments.size()>raw.typeParameters.size()||(e->typeArguments.size()!=raw.typeParameters.size()&&!(raw.traitSignature&&e->typeArguments.size()==1)))throw Error("E_GENERIC_ARITY","incorrect number of function-reference type arguments",e->span);for(size_t i=0;i<e->typeArguments.size();++i){auto type=resolveType(p,e->typeArguments[i],e->span);if(type==Type::Unit)throw Error("E_TYPE","generic argument cannot be unit",e->span);if(argumentKind(p,type,e->span)!=p.parameterKinds.at(raw.typeParameters[i]))throw Error("E_GENERIC_KIND","reference argument has the wrong constructor kind",e->span);bound[raw.typeParameters[i]]=type;}}
      if(expected.kind==Type::Function){
        auto *oldEffects=effectUnify;bool oldWitness=effectWitness;effectUnify=&effectArguments;effectWitness=!e->effectArguments.empty();
        try{unify(signature(raw),expected,bound,e->span);}catch(...){effectUnify=oldEffects;effectWitness=oldWitness;throw;}
        effectUnify=oldEffects;effectWitness=oldWitness;
      }
      for(const auto &effect:effectVariables)if(!effectArguments.contains(effect))throw Error("E_GENERIC_INFER","cannot infer effect parameter "+effect+" from the function-type context",e->span);
      std::vector<Type> arguments;for(size_t index=0;index<raw.typeParameters.size();++index){const auto &parameter=raw.typeParameters[index];if(!bound.contains(parameter)){if(index<raw.typeDefaults.size()&&raw.typeDefaults[index]!=Type::Unknown){auto value=substituteType(raw.typeDefaults[index],bound);value=resolveType(p,value,e->span);if(value==Type::Unit)throw Error("E_TYPE","type default cannot be unit",e->span);bound[parameter]=value;}else throw Error("E_GENERIC_INFER","generic function value requires explicit types or a function-type context",e->span);}arguments.push_back(bound.at(parameter));}
      target=&instantiateFunction(p,*target,arguments,e->span,effectArguments);if(raw.traitSignature){e->traitContract=raw.name;e->traitArguments=arguments;e->implementation=containsParameter(arguments[0])?"":selectedImplementation(p,arguments[0],raw.traitOwner,e->span);e->typeArguments=target->typeArguments;}else e->typeArguments=arguments;
    }else if(!e->typeArguments.empty()&&target->templateName.empty())throw Error("E_GENERIC_ARITY","function is not generic",e->span);
    if(target->test)throw Error("E_TEST","test functions cannot be function values",e->span);
    auto type=signature(*target);validType(type,e->span);callableRealm(type,e->span);f->dependencies.insert(target->name);e->text=target->name;e->kind=Expr::FunctionRef;return e->type=type;
  }
  Type lambda(E e){
    if(e->lambda->checked){f->dependencies.insert(e->text);return e->type;}
    if(std::count_if(p.functions.begin(),p.functions.end(),[](const auto &fn){return fn.closure;})>=4096)throw Error("E_FUNCTION_LIMIT","closure instance limit exceeded",e->span);
    auto &fn=*e->lambda;auto outer=f;auto signatureType=signature(fn);validType(signatureType,e->span);resourceRealm(signatureType,fn.realm,e->span);callableRealm(signatureType,e->span);
    fn.result=*signatureType.element;for(size_t i=0;i<fn.params.size();++i)fn.params[i].type=signatureType.arguments[i];
    fn.owner=outer->owner;fn.unit=outer->unit;fn.localName=outer->localName+"::$lambda_"+std::to_string(e->number);fn.name=outer->name+"::"+(watching?"$watch_lambda_":"$lambda_")+std::to_string(e->number);fn.closureOwner=outer->name;fn.closure=true;
    if(fn.name.size()>4096)throw Error("E_FUNCTION_LIMIT","closure target name exceeds 4096 bytes",e->span);
    prototypeEffects(fn);auto previousHandlers=exceptionHandlers,previousCatches=exceptionCatches;auto previousTyped=std::move(typedHandlers);typedHandlers.clear();exceptionHandlers=exceptionCatches=0;
    auto boundary=scopes.size();CaptureScope capture{boundary,{}};scopes.emplace_back();captures.push_back(&capture);f=&fn;fn.dependencies.clear();
    try{
      for(const auto &param:fn.params)define(param.name,{param.type,false},param.span);
      if(!block(fn.body,false)&&fn.result!=Type::Unit)throw Error("E_RETURN","not all closure paths return a value",fn.span);
    }catch(...){captures.pop_back();scopes.resize(boundary);f=outer;exceptionHandlers=previousHandlers;exceptionCatches=previousCatches;typedHandlers=std::move(previousTyped);throw;}
    captures.pop_back();scopes.resize(boundary);f=outer;exceptionHandlers=previousHandlers;exceptionCatches=previousCatches;typedHandlers=std::move(previousTyped);fn.captures.clear();e->args.clear();
    for(const auto &[name,value]:capture.bindings){fn.captures.push_back({name,value.type,e->span});auto argument=std::make_shared<Expr>();argument->kind=Expr::Name;argument->span=e->span;argument->text=name;argument->type=value.type;if(value.origin)usage.readFrom[argument.get()]=value.origin;e->args.push_back(std::move(argument));}
    if(fn.captures.size()>1024)throw Error("E_FUNCTION_LIMIT","closure exceeds 1024 captures",e->span);
    if(std::count_if(p.functions.begin(),p.functions.end(),[](const auto &fn){return fn.closure;})>=4096)throw Error("E_FUNCTION_LIMIT","closure instance limit exceeded",e->span);
    fn.checked=true;e->text=fn.name;e->type=signatureType;p.functions.push_back(fn);f->dependencies.insert(fn.name);return e->type;
  }
  Type taskCallback(E callback,const std::vector<Type> &parameters,Type expected){
    Type hint;
    if(callback->kind==Expr::Name&&callback->typeArguments.empty()&&
        !hasLocal(callback->localName.empty()?callback->text:callback->localName)){
      const auto &target=p.function(callback->text,callback->span);
      if(!target.typeParameters.empty()&&target.params.size()==parameters.size()){
        std::map<std::string,Type> bound;
        for(size_t i=0;i<parameters.size();++i)unify(target.params[i].type,parameters[i],bound,callback->span);
        if(expected!=Type::Unknown)unify(target.result,expected,bound,callback->span);
        if(std::all_of(target.typeParameters.begin(),target.typeParameters.end(),[&](const auto &name){return bound.contains(name);}))
          hint=substituteType(signature(target),bound);
      }
    }
    auto type=expr(callback,hint);
    if(type.kind!=Type::Function||type.arguments.size()!=parameters.size())
      throw Error("E_TASK_TYPE","task callback has an incorrect function signature",callback->span);
    for(size_t i=0;i<parameters.size();++i)same(type.arguments[i],parameters[i],callback->span);
    callableRealm(type,callback->span);
    // Source errors travel through the future/drain channel. Spawning a child
    // does not deliver them; wait/with_tasks checks the caller's throw context.
    auto hostEffects=type.effects;if(supportsSourceExceptionTasks(p))hostEffects.erase("throw");
    // Source030 task callbacks require the caller to declare state explicitly.
    if(supportsManagedReferences(p)&&hostEffects.erase("state")&&!allowsEffect("state"))
      throw Error("E_EFFECT","a stateful task callback requires its caller's declared state effect",callback->span);
    const bool fileCallback=supportsTaskFileReads(p)&&type.realm=="server"&&
      hostEffects==std::set<std::string>{"fs","task"};
    const bool foreignCallback=supportsTaskForeignCalls(p)&&type.realm=="server"&&hostEffects.contains("task")&&hostEffects.contains("ffi")&&
      std::all_of(hostEffects.begin(),hostEffects.end(),[](const auto &effect){return effect=="task"||effect=="ffi"||effect=="fs";});
    const bool storageCallback=supportsTaskStorage(p)&&type.realm=="server"&&hostEffects.contains("task")&&hostEffects.contains("db")&&
      std::all_of(hostEffects.begin(),hostEffects.end(),[](const auto &effect){return effect=="task"||effect=="db"||effect=="fs"||effect=="ffi";});
    if(storageCallback){
      if(f->realm!="server"||!std::includes(f->effects.begin(),f->effects.end(),hostEffects.begin(),hostEffects.end()))
        throw Error("E_EFFECT","a task/db callback requires the server caller's complete declared effects",callback->span);
    }else if(foreignCallback){
      if(f->realm!="server"||!std::includes(f->effects.begin(),f->effects.end(),hostEffects.begin(),hostEffects.end()))
        throw Error("E_EFFECT","a task/ffi callback requires the server caller's complete declared effects",callback->span);
    }else if(fileCallback){
      if(f->realm!="server"||!f->effects.contains("fs")||!f->effects.contains("task"))
        throw Error("E_EFFECT","a task/fs callback requires a server caller declaring task and fs",callback->span);
    }else for(const auto &effect:type.effects)if(effect!="task"&&!(supportsManagedReferences(p)&&effect=="state")&&!(supportsSourceExceptionTasks(p)&&effect=="throw"))
      throw Error("E_EFFECT",supportsTaskFileReads(p)?
        "task callbacks must be pure, task-only, or server task/fs with caller authorization":
        "task callbacks may declare only the task effect",callback->span);
    auto unsupportedResource=[&](const Type &value){return !supportsTaskFileStreams(p)&&(supportsTaskForeignCalls(p)?containsFile(p,value):containsNonTaskResource(p,value));};
    if(unsupportedResource(type))throw Error("E_TASK_TYPE","task callback signatures cannot carry file resources",callback->span);
    if(callback->kind==Expr::Lambda||callback->kind==Expr::FunctionRef){
      const auto &target=p.function(callback->text,callback->span);
      for(const auto &capture:target.captures)if(unsupportedResource(capture.type))
        throw Error("E_TASK_TYPE","task callbacks cannot capture file resources",callback->span);
    }
    return *type.element;
  }
  Type taskCall(E e,Type expected){
    if(!f->effects.contains("task"))throw Error("E_EFFECT",e->text+" requires declared effect task",e->span);
    auto arity=[&](size_t count){if(e->args.size()!=count)throw Error("E_ARITY",e->text+" expects "+std::to_string(count)+" arguments",e->span);};
    if(supportsSourceExceptionTasks(p)&&(e->text=="with_tasks"||e->text=="task_wait")&&!allowsEffect("throw"))
      throw Error("E_EFFECT",e->text+" may deliver a task source exception and requires throw or a lexical try",e->span);
    if(e->text=="with_tasks"){
      arity(2);same(expr(e->args[0],Type::I64),Type::I64,e->args[0]->span);
      return taskCallback(e->args[1],{Type::TaskScope},expected);
    }
    if(e->text=="task_spawn"){
      arity(2);same(expr(e->args[0],Type::TaskScope),Type::TaskScope,e->args[0]->span);
      return Type::task(taskCallback(e->args[1],{},expected.kind==Type::Task?*expected.element:Type()));
    }
    if(e->text=="current_task_scope"){arity(0);return Type::TaskScope;}
    if(e->text=="task_yield"){arity(0);return Type::Unit;}
    if(e->text=="channel_new"){
      arity(2);same(expr(e->args[0],Type::TaskScope),Type::TaskScope,e->args[0]->span);
      same(expr(e->args[1],Type::I64),Type::I64,e->args[1]->span);
      if(e->typeArguments.size()>1)throw Error("E_GENERIC_ARITY","channel_new accepts one payload type",e->span);
      auto item=e->typeArguments.empty()?(expected.kind==Type::Channel?*expected.element:Type()):e->typeArguments[0];
      if(item==Type::Unknown)throw Error("E_INFER","channel_new needs a payload type or channel<T> context",e->span);
      validType(item,e->span);
      if(!supportsTaskFileStreams(p)&&(supportsTaskForeignCalls(p)?containsFile(p,item):containsNonTaskResource(p,item)))throw Error("E_TASK_TYPE","channel payloads cannot carry file resources",e->span);
      return Type::channel(std::move(item));
    }
    arity(e->text=="task_send"?2:1);
    auto value=expr(e->args[0]);
    if(e->text=="task_wait"||e->text=="task_cancel"){
      if(value.kind!=Type::Task)throw Error("E_TASK_TYPE",e->text+" requires task<T>",e->args[0]->span);
      return e->text=="task_cancel"?Type(Type::Bool):*value.element;
    }
    if(value.kind!=Type::Channel)throw Error("E_TASK_TYPE",e->text+" requires channel<T>",e->args[0]->span);
    if(e->text=="task_send"){
      same(expr(e->args[1],*value.element),*value.element,e->args[1]->span);return Type::Bool;
    }
    if(e->text=="task_recv")return Type::result(*value.element);
    return Type::Bool;
  }
  Type listConstructor(E e,Type expected){
    if(!isContractsLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","bulk list construction requires language0.28",e->span);
    if(!e->typeArguments.empty())throw Error("E_GENERIC_ARITY","list constructor infers types from its callbacks and context",e->span);
    if(e->args.size()<2||e->args.size()>4)throw Error("E_ARITY","list constructor requires 2, 3 or 4 arguments",e->span);
    auto callback=[&](size_t index,const std::vector<Type> &parameters,Type output){
      auto value=e->args[index];Type hint;
      if(value->kind==Expr::Name&&value->typeArguments.empty()&&!hasLocal(value->localName.empty()?value->text:value->localName)){
        const auto &target=p.function(value->text,value->span);
        if(!target.typeParameters.empty()&&target.params.size()==1){
          std::map<std::string,Type> bound;
          if(!parameters.empty())unify(target.params[0].type,parameters[0],bound,value->span);
          if(output!=Type::Unknown)unify(target.result,output,bound,value->span);
          if(std::all_of(target.typeParameters.begin(),target.typeParameters.end(),[&](const auto &name){return bound.contains(name);}))hint=substituteType(signature(target),bound);
        }
      }
      auto type=expr(value,hint);
      if(type.kind!=Type::Function||type.arguments.size()!=1)throw Error("E_TYPE","list constructor callback must take exactly one argument",value->span);
      if(!parameters.empty())same(type.arguments[0],parameters[0],value->span);
      if(output!=Type::Unknown)same(*type.element,output,value->span);
      callableRealm(type,value->span);
      for(const auto &effect:type.effects)if(!allowsEffect(effect))throw Error("E_EFFECT","list callback requires declared effect "+effect,value->span);
      taskFileCall(type.effects,value->span);return type;
    };
    const auto wanted=expected.kind==Type::List?*expected.element:Type();
    Type first,element,result;std::vector<Type> arguments(e->args.size());
    std::set<std::string> effects;
    auto save=[&](size_t index,Type type){effects.insert(type.effects.begin(),type.effects.end());arguments[index]=type;return type;};
    if(e->args.size()==4){
      same(expr(e->args[0],Type::I64),Type::I64,e->args[0]->span);arguments[0]=Type::I64;
      Type state;
      try{state=expr(e->args[1]);}catch(const Error &error){
        if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
        auto next=callback(2,{},{});state=expr(e->args[1],next.arguments[0]);
      }
      if(state==Type::Unit)throw Error("E_TYPE","list constructor state cannot be unit",e->args[1]->span);
      arguments[1]=state;save(2,callback(2,{state},state));result=*save(3,callback(3,{state},wanted)).element;
    }else{
      try{first=expr(e->args[0]);}catch(const Error &error){
        if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
        auto type=callback(1,{},e->args.size()==3?Type(Type::Bool):wanted);
        first=expr(e->args[0],Type::list(type.arguments[0]));
      }
      if(first!=Type::I64&&first.kind!=Type::List)throw Error("E_TYPE","list constructor needs an i64 count or an immutable list",e->args[0]->span);
      if(e->args.size()==3&&first.kind!=Type::List)throw Error("E_TYPE","filtered list construction needs a list input",e->args[0]->span);
      arguments[0]=first;element=first==Type::I64?Type(Type::I64):*first.element;
      if(e->args.size()==3){save(1,callback(1,{element},Type::Bool));result=*save(2,callback(2,{element},wanted)).element;}
      else result=*save(1,callback(1,{element},wanted)).element;
    }
    if(result==Type::Unit)throw Error("E_TYPE","list constructor output cannot be unit",e->span);
    auto list=Type::list(result);validType(list,e->span);
    auto closure=listBuildLambda(arguments,list,f->realm,effects,e->span,--listBuilderOrdinals[f->name]);
    auto args=std::move(e->args);e->kind=Expr::Invoke;e->text.clear();e->args={std::move(closure)};
    e->args.insert(e->args.end(),args.begin(),args.end());return expr(e,expected);
  }
  Type textConstructor(E e,Type expected){
    if(!isContractsLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","text construction requires language0.28",e->span);
    if(!e->typeArguments.empty())throw Error("E_GENERIC_ARITY","str constructor infers types from its callbacks and input",e->span);
    if(e->args.size()<2||e->args.size()>4)throw Error("E_ARITY","str constructor requires 2, 3 or 4 arguments",e->span);
    auto callback=[&](size_t index,const std::vector<Type> &parameters,Type output){
      auto value=e->args[index];Type hint;
      if(value->kind==Expr::Name&&value->typeArguments.empty()&&!hasLocal(value->localName.empty()?value->text:value->localName)){
        const auto &target=p.function(value->text,value->span);
        if(!target.typeParameters.empty()&&target.params.size()==1){
          std::map<std::string,Type> bound;
          if(!parameters.empty())unify(target.params[0].type,parameters[0],bound,value->span);
          if(output!=Type::Unknown)unify(target.result,output,bound,value->span);
          if(std::all_of(target.typeParameters.begin(),target.typeParameters.end(),[&](const auto &name){return bound.contains(name);}))hint=substituteType(signature(target),bound);
        }
      }
      auto type=expr(value,hint);
      if(type.kind!=Type::Function||type.arguments.size()!=1)throw Error("E_TYPE","str constructor callback must take exactly one argument",value->span);
      if(!parameters.empty())same(type.arguments[0],parameters[0],value->span);
      if(output!=Type::Unknown)same(*type.element,output,value->span);
      callableRealm(type,value->span);
      for(const auto &effect:type.effects)if(!allowsEffect(effect))throw Error("E_EFFECT","str callback requires declared effect "+effect,value->span);
      taskFileCall(type.effects,value->span);return type;
    };
    std::vector<Type> arguments(e->args.size());
    std::set<std::string> effects;
    auto save=[&](size_t index,Type type){effects.insert(type.effects.begin(),type.effects.end());arguments[index]=type;return type;};
    if(e->args.size()==4){
      same(expr(e->args[0],Type::I64),Type::I64,e->args[0]->span);arguments[0]=Type::I64;
      Type state;
      try{state=expr(e->args[1]);}catch(const Error &error){
        if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
        auto next=callback(2,{},Type::Unknown);state=expr(e->args[1],next.arguments[0]);
      }
      if(state==Type::Unit)throw Error("E_TYPE","str constructor state cannot be unit",e->args[1]->span);
      arguments[1]=state;save(2,callback(2,{state},state));save(3,callback(3,{state},Type::Str));
    }else{
      Type first;
      try{first=expr(e->args[0]);}catch(const Error &error){
        if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
        auto type=callback(1,{},e->args.size()==3?Type(Type::Bool):Type(Type::Str));
        first=expr(e->args[0],Type::list(type.arguments[0]));
      }
      if(first!=Type::I64&&first.kind!=Type::List)throw Error("E_TYPE","str constructor needs an i64 count or an immutable list",e->args[0]->span);
      if(e->args.size()==3&&first.kind!=Type::List)throw Error("E_TYPE","filtered text construction needs a list input",e->args[0]->span);
      arguments[0]=first;auto element=first==Type::I64?Type(Type::I64):*first.element;
      if(e->args.size()==3){save(1,callback(1,{element},Type::Bool));save(2,callback(2,{element},Type::Str));}
      else save(1,callback(1,{element},Type::Str));
    }
    auto closure=textBuildLambda(arguments,f->realm,effects,e->span,--listBuilderOrdinals[f->name]);
    auto args=std::move(e->args);e->kind=Expr::Invoke;e->text.clear();e->args={std::move(closure)};
    e->args.insert(e->args.end(),args.begin(),args.end());return expr(e,expected);
  }
  Type bytesConstructor(E e,Type expected){
    if(!isContractsLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","byte construction requires language0.28",e->span);
    if(!e->typeArguments.empty())throw Error("E_GENERIC_ARITY","bytes constructor infers types from its callbacks and input",e->span);
    if(e->args.size()<2||e->args.size()>4)throw Error("E_ARITY","bytes constructor requires 2, 3 or 4 arguments",e->span);
    auto callback=[&](size_t index,const std::vector<Type> &parameters,Type output){
      auto value=e->args[index];Type hint;
      if(value->kind==Expr::Name&&value->typeArguments.empty()&&!hasLocal(value->localName.empty()?value->text:value->localName)){
        const auto &target=p.function(value->text,value->span);
        if(!target.typeParameters.empty()&&target.params.size()==1){
          std::map<std::string,Type> bound;
          if(!parameters.empty())unify(target.params[0].type,parameters[0],bound,value->span);
          if(output!=Type::Unknown)unify(target.result,output,bound,value->span);
          if(std::all_of(target.typeParameters.begin(),target.typeParameters.end(),[&](const auto &name){return bound.contains(name);}))hint=substituteType(signature(target),bound);
        }
      }
      auto type=expr(value,hint);
      if(type.kind!=Type::Function||type.arguments.size()!=1)throw Error("E_TYPE","bytes constructor callback must take exactly one argument",value->span);
      if(!parameters.empty())same(type.arguments[0],parameters[0],value->span);
      if(output!=Type::Unknown)same(*type.element,output,value->span);
      callableRealm(type,value->span);
      for(const auto &effect:type.effects)if(!allowsEffect(effect))throw Error("E_EFFECT","bytes callback requires declared effect "+effect,value->span);
      taskFileCall(type.effects,value->span);return type;
    };
    std::vector<Type> arguments(e->args.size());
    std::set<std::string> effects;
    auto save=[&](size_t index,Type type){effects.insert(type.effects.begin(),type.effects.end());arguments[index]=type;return type;};
    if(e->args.size()==4){
      same(expr(e->args[0],Type::I64),Type::I64,e->args[0]->span);arguments[0]=Type::I64;
      Type state;
      try{state=expr(e->args[1]);}catch(const Error &error){
        if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
        auto next=callback(2,{},Type::Unknown);state=expr(e->args[1],next.arguments[0]);
      }
      if(state==Type::Unit)throw Error("E_TYPE","bytes constructor state cannot be unit",e->args[1]->span);
      arguments[1]=state;save(2,callback(2,{state},state));save(3,callback(3,{state},Type::I64));
    }else{
      Type first;
      try{first=expr(e->args[0]);}catch(const Error &error){
        if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
        auto type=callback(1,{},e->args.size()==3?Type(Type::Bool):Type(Type::I64));
        first=expr(e->args[0],Type::list(type.arguments[0]));
      }
      if(first!=Type::I64&&first.kind!=Type::List)throw Error("E_TYPE","bytes constructor needs an i64 count or an immutable list",e->args[0]->span);
      if(e->args.size()==3&&first.kind!=Type::List)throw Error("E_TYPE","filtered byte construction needs a list input",e->args[0]->span);
      arguments[0]=first;auto element=first==Type::I64?Type(Type::I64):*first.element;
      if(e->args.size()==3){save(1,callback(1,{element},Type::Bool));save(2,callback(2,{element},Type::I64));}
      else save(1,callback(1,{element},Type::I64));
    }
    auto closure=bytesBuildLambda(arguments,f->realm,effects,e->span,--listBuilderOrdinals[f->name]);
    auto args=std::move(e->args);e->kind=Expr::Invoke;e->text.clear();e->args={std::move(closure)};
    e->args.insert(e->args.end(),args.begin(),args.end());return expr(e,expected);
  }
  // Type-check operands in source order. The pure constructor is the only
  // operation moved into a helper. In particular, ? and effects in a field
  // initializer still execute in the caller, even for reordered fields.
  void recordExpression(const E &e,Type expected){
    const bool update=e->text=="$with";
    if(update)usage.recordUpdates.insert(e.get());
    const size_t offset=update?1:0;
    std::string name=e->text;
    if(update){
      auto base=expr(e->args.front(),expected);
      if(base.kind!=Type::Record)throw Error("E_TYPE","with requires a structure",e->span);
      name=base.name;
    }
    if(!p.hasStructure(name)||(!update&&localFunction(e->localName.empty()?name:e->localName)))
      throw Error("E_CONSTRUCTOR","named fields require a structure constructor",e->span);
    const auto &decl=p.structure(name);
    if(decl.enumeration||decl.opaqueResource)
      throw Error("E_CONSTRUCTOR","named fields require a non-opaque structure",e->span);
    if(!e->effectArguments.empty())throw Error("E_EFFECT","structure constructors take no effect arguments",e->span);
    std::map<std::string,size_t> indices;
    for(size_t i=0;i<decl.fields.size();++i)indices.emplace(decl.fields[i].name,i);
    std::vector<size_t> positions;
    std::vector<Param> formals;
    for(const auto &label:e->fieldNames){
      auto it=indices.find(label);
      if(it==indices.end()){
        auto span=e->fieldOrigins.at(positions.size());
        Error error("E_FIELD","unknown field '"+label+"' on "+name,span);
        std::vector<std::string> choices;
        for(const auto &[field,_]:indices)
          if(std::find(e->fieldNames.begin(),e->fieldNames.end(),field)==e->fieldNames.end())choices.push_back(field);
        auto suggestion=closestName(label,choices);
        if(!suggestion.empty())error.fixes.push_back(Fix{span.begin,span.end,suggestion,"unique closest field"});
        throw error;
      }
      positions.push_back(it->second);
      formals.push_back(decl.fields[it->second]);
      indices.erase(it);
    }
    if(!update&&!indices.empty())throw Error("E_FIELD","missing field '"+indices.begin()->first+"' on "+name,e->span);
    if(!decl.typeParameters.empty()){
      const auto &raw=p.structureTemplates.at(name);
      auto result=Type::record(name);
      for(const auto &parameter:raw.typeParameters){Type t(Type::Parameter);t.name=parameter;result.arguments.push_back(t);}
      result.arguments=infer(raw.typeParameters,formals,result,e,expected,false,nullptr,&raw.typeDefaults);
      name=resolveType(p,result,e->span).name;
    }else if(!e->typeArguments.empty())throw Error("E_GENERIC_ARITY","structure is not generic",e->span);
    const auto &record=p.structure(name);
    for(size_t i=0;i<positions.size();++i){
      auto &arg=e->args[i+offset];
      auto type=record.fields[positions[i]].type;
      same(expr(arg,type),type,arg->span);
    }
    auto result=Type::record(name);
    if(!update&&std::is_sorted(positions.begin(),positions.end())){
      e->fieldNames.clear();e->number=0;e->text=name;e->type=result;e->typeArguments=record.typeArguments;
      return;
    }
    auto helper=std::make_shared<Expr>();helper->kind=Expr::Lambda;
    helper->span=e->span;helper->number=e->number;
    helper->lambda=std::make_shared<Function>();
    auto &fn=*helper->lambda;fn.result=result;fn.realm=f->realm;fn.span=e->span;
    auto ctor=std::make_shared<Expr>();ctor->kind=Expr::Call;
    ctor->text=name;ctor->span=e->span;ctor->args.resize(record.fields.size());
    auto argument=[&](size_t i){
      auto value=std::make_shared<Expr>();value->kind=Expr::Name;
      value->span=e->span;value->text="nex_field_"+std::to_string(i);return value;
    };
    if(update)fn.params.push_back({argument(0)->text,result,e->span});
    for(size_t i=0;i<positions.size();++i){
      auto value=argument(i+offset);auto field=positions[i];
      fn.params.push_back({value->text,record.fields[field].type,e->span});
      ctor->args[field]=value;
    }
    for(const auto &[label,field]:indices){
      auto value=std::make_shared<Expr>();value->kind=Expr::Field;
      value->text=label;value->span=e->span;value->args={argument(0)};
      ctor->args[field]=value;
    }
    auto ret=std::make_shared<Stmt>();ret->kind=Stmt::Return;ret->expr=ctor;ret->span=e->span;
    fn.body={ret};
    lambda(helper);
    e->kind=Expr::Invoke;e->args.insert(e->args.begin(),helper);
    e->fieldNames.clear();e->text.clear();e->localName.clear();e->typeArguments.clear();e->number=0;e->type=result;
  }
  Type expr(E e,Type expected={}) {
    if(e->contractPure){
      auto outer=f;auto context=*f;context.effects.clear();context.dependencies.clear();context.result=Type::Bool;
      auto handlers=exceptionHandlers,catches=exceptionCatches;auto typed=std::move(typedHandlers);
      exceptionHandlers=exceptionCatches=0;typedHandlers.clear();f=&context;e->contractPure=false;
      try{
        auto result=expr(e,expected);outer->dependencies.insert(context.dependencies.begin(),context.dependencies.end());
        f=outer;exceptionHandlers=handlers;exceptionCatches=catches;typedHandlers=std::move(typed);e->contractPure=true;return result;
      }catch(...){f=outer;exceptionHandlers=handlers;exceptionCatches=catches;typedHandlers=std::move(typed);e->contractPure=true;throw;}
    }
    switch(e->kind) {
    case Expr::FunctionRef:reference(e,expected);break;
    case Expr::Lambda:lambda(e);break;
    case Expr::Invoke:{
      auto type=expr(e->args[0]);if(type.kind!=Type::Function)throw Error("E_TYPE","called expression is not a function",e->span);
      if(e->args.size()!=type.arguments.size()+1)throw Error("E_ARITY","incorrect number of callable arguments",e->span);
      for(size_t i=0;i<type.arguments.size();++i)same(expr(e->args[i+1],type.arguments[i]),type.arguments[i],e->args[i+1]->span);
      callableRealm(type,e->span);for(const auto &effect:type.effects)if(!allowsEffect(effect))throw Error("E_EFFECT","indirect call requires declared effect "+effect,e->span);taskFileCall(type.effects,e->span);e->type=*type.element;break;
    }
    case Expr::Match:matching(e,expected,false);break;
    case Expr::Integer:
      if(expected.narrow()&&expected.kind==Type::I64){
        if((expected.name=="u8"&&(e->number<0||e->number>255))||
           (expected.name=="i32"&&(e->number<INT32_MIN||e->number>INT32_MAX)))
          throw Error("E_RANGE","literal is outside "+expected.name,e->span);
        e->type=expected;break;
      }
      e->type=(expected.kind==Type::Parameter||expected.kind==Type::Projection)&&satisfiesConstraint(p,expected,"integer")?expected:Type(Type::I64);break;
    case Expr::Floating:
      if(expected.narrow()&&expected.kind==Type::F64){
        if(!(std::abs(nexrt::floatValue(e->number))<0x1.ffffffp+127))
          throw Error("E_RANGE","literal is outside f32",e->span);
        e->type=expected;
      }else e->type=Type::F64;
      break;
    case Expr::Boolean:e->type=Type::Bool;break;
    case Expr::String:e->type=Type::Str;break;
    case Expr::List: {
      Type element=expected.kind==Type::List?*expected.element:Type();
      for(auto a:e->args){auto actual=expr(a,element);if(element==Type::Unknown)element=actual;else same(actual,element,a->span);}
      if(element==Type::Unknown)throw Error("E_INFER","empty list requires a list element type from context",e->span);
      validType(element,e->span);
      if(expected.fixed() && expected.extent()!=int64_t(e->args.size()))
        throw Error("E_SHAPE","expected "+expected.name+" array elements, found "+std::to_string(e->args.size()),e->span);
      e->type=expected.fixed()?expected:Type::list(element);break;
    }
    case Expr::Field: {
      auto base=expr(e->args[0]);if(base.kind!=Type::Record)throw Error("E_TYPE","field selection requires a structure",e->span);
      const auto &s=p.structure(base.name);bool found=false;
      for(size_t i=0;i<s.fields.size();++i)if(s.fields[i].name==e->text){e->number=int64_t(i);e->type=s.fields[i].type;found=true;break;}
      if(!found){
        Error error("E_FIELD","unknown field '"+e->text+"' on "+base.name,e->span);
        std::vector<std::string> candidates;for(const auto &field:s.fields)candidates.push_back(field.name);
        auto suggestion=closestName(e->text,candidates);
        const std::string *text=&p.source;if(p.units.contains(e->span.file))text=&p.units.at(e->span.file).source;
        size_t begin=e->span.begin+1,end=begin+e->text.size();
        if(!suggestion.empty()&&e->span.begin<text->size()&&(*text)[e->span.begin]=='.'&&end<=text->size())
          error.fixes.push_back(Fix{begin,end,suggestion,"unique closest field"});
        throw error;
      }break;
    }
    case Expr::Index: {
      auto base=expr(e->args[0]);same(expr(e->args[1],Type::I64),Type::I64,e->span);
      if(base.kind!=Type::List&&base!=Type::Str&&base!=Type::Bytes)throw Error("E_TYPE","indexing requires a list, string or bytes",e->span);
      e->type=base==Type::Str?Type(Type::Str):base==Type::Bytes?Type(Type::I64):*base.element;break;
    }
    case Expr::Name:{auto local=e->localName.empty()?e->text:e->localName;if(hasLocal(local)){e->text=local;auto localBinding=lookup(local,e->span);e->type=localBinding.type;if(localBinding.origin)usage.readFrom[e.get()]=localBinding.origin;}else reference(e,expected);break;}
    case Expr::Propagate: {
      if(watching&&f==watchBoundary)throw Error("E_DEBUG_RETURN","result propagation needs an executing function; use a pure helper or inspect the result",e->span);
      if(f->result.kind!=Type::Result)throw Error("E_RESULT_RETURN","postfix ? requires the current function to return result<T>",e->span);
      auto operand=expr(e->args[0],expected==Type::Unknown?Type():Type::result(expected));
      if(operand.kind!=Type::Result)throw Error("E_TYPE","postfix ? requires a result<T> operand",e->span);
      e->type=*operand.element;break;
    }
    case Expr::Unary: {
      if(expected.narrow()&&expected.name=="u8"&&e->text=="-"&&
         e->args[0]->kind==Expr::Integer&&e->args[0]->number>0)
        throw Error("E_RANGE","literal is outside u8",e->span);
      if(expected.narrow()&&expected.name=="i32"&&e->text=="-"&&
         e->args[0]->kind==Expr::Integer&&e->args[0]->number==2147483648LL){
        e->kind=Expr::Integer;e->number=INT32_MIN;e->args.clear();e->text.clear();e->type=expected;break;
      }
      auto operand=expr(e->args[0],e->text=="!"?Type(Type::Bool):satisfiesConstraint(p,expected,"number")?expected:Type());
      if(e->text=="!")same(operand,Type::Bool,e->span);else if(!satisfiesConstraint(p,operand,"number"))throw Error("E_TYPE","unary - requires number constraint, i64 or f64",e->span);
      e->type=operand;break;
    }
    case Expr::Binary: {
      const auto &op=e->text;
      bool equality=op=="=="||op=="!=";Type hint;
      if(equality)hint=Type::Unknown;else if(op=="&&"||op=="||")hint=Type::Bool;
      else if(op=="+")hint=satisfiesConstraint(p,expected,"add")?expected:Type();
      else if(satisfiesConstraint(p,expected,"number")&&op!="<"&&op!="<="&&op!=">"&&op!=">=")hint=expected;
      Type a,b;bool rightTyped=false;
      try{a=expr(e->args[0],hint);}catch(const Error &error){if(op=="&&"||op=="||"||(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER"))throw;b=expr(e->args[1]);rightTyped=true;a=expr(e->args[0],b);}
      if(!rightTyped)b=expr(e->args[1],a);
      if(b.narrow()&&a.kind==b.kind&&!a.narrow()&&
         (e->args[0]->kind==Expr::Integer||e->args[0]->kind==Expr::Floating))
        a=expr(e->args[0],b);
      if(a==Type::I64&&(b.kind==Type::Parameter||b.kind==Type::Projection)&&satisfiesConstraint(p,b,"integer"))a=expr(e->args[0],b);
      same(b,a,e->span);
      if(op=="&&"||op=="||"){same(a,Type::Bool,e->span);e->type=Type::Bool;}
      else if(op=="=="||op=="!="){if(a==Type::Unit)throw Error("E_TYPE","cannot compare unit",e->span);e->type=Type::Bool;}
      else {bool ordering=op=="<"||op=="<="||op==">"||op==">=";auto bound=ordering?"ordered":op=="+"?"add":"number";
        if(!satisfiesConstraint(p,a,bound))throw Error("E_TYPE","operator '"+op+"' requires '"+bound+"' for "+typeName(a),e->span);e->type=ordering?Type(Type::Bool):a;}
      break;
    }
    case Expr::Call: {
      auto local=e->localName.empty()?e->text:e->localName;
      if(!e->fieldNames.empty()){recordExpression(e,expected);break;}
      const bool builderBuiltin=(!e->sourceRange.valid&&e->text=="len")||
        ((f->compilerListBuilder||f->compilerTextBuilder||f->compilerBytesBuilder)&&(e->text=="len"||e->text=="assert"));
      if(!builderBuiltin&&localFunction(local)){
        if(!e->typeArguments.empty())throw Error("E_GENERIC_ARITY","function values do not accept type arguments at invocation",e->span);
        auto callee=std::make_shared<Expr>();callee->kind=Expr::Name;callee->text=local;callee->span=e->span;e->args.insert(e->args.begin(),std::move(callee));e->kind=Expr::Invoke;e->text.clear();return expr(e,expected);
      }
      if(!e->typeArguments.empty()&&builtinNames(p.taskPrototype,supportsExternalResources(p)).contains(e->text)&&!(p.taskPrototype&&e->text=="channel_new"))throw Error("E_GENERIC_ARITY","this builtin does not accept explicit type arguments",e->span);
      auto arity=[&](size_t count){if(e->args.size()!=count)throw Error("E_ARITY",e->text+" expects "+std::to_string(count)+" arguments",e->span);};
      if(supportsManagedReferences(p)){
        const auto target=e->text.starts_with("$cast_")?e->text.substr(6):e->text;
        if(target=="i32"||target=="u8"||target=="f32"||target=="i64"||target=="f64"){
          arity(1);
          if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","scalar conversion takes no type arguments",e->span);
          auto type=Type::scalar(target);
          auto input=expr(e->args[0]);
          if(input.kind!=type.kind)throw Error("E_TYPE","conversion between integer and float requires as_f64 or as_i64",e->span);
          e->text="$cast_"+target;e->type=type;break;
        }
      }
      if(f->unit=="@std/time.nex" && f->owner=="std::time" &&
          (e->text=="read_utc_millis" || e->text=="read_monotonic_nanos" ||
           e->text=="$read_utc_millis" || e->text=="$read_monotonic_nanos")){
        arity(0);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","clock operation takes no generic arguments",e->span);
        if(!allowsEffect("io"))throw Error("E_EFFECT","reading a clock requires declared effect io",e->span);
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        e->type=Type::I64;
        break;
      }
      const bool random=e->text=="os_random_bytes"||e->text=="$os_random_bytes";
      const bool process=e->text=="run_process"||e->text=="$run_process";
      if((random&&f->unit=="@std/random.nex"&&f->owner=="std::random")||
         (process&&f->unit=="@std/process.nex"&&f->owner=="std::process")){
        arity(random?1:4);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","system operation takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","system operation requires a server function",e->span);
        if(!allowsEffect("io"))throw Error("E_EFFECT","system operation requires declared effect io",e->span);
        const std::array inputs{Type(Type::Str),Type::list(Type::Str),Type(Type::I64),Type(Type::I64)};
        for(size_t i=0;i<e->args.size();++i){
          const Type expected=random?Type(Type::I64):inputs[i];
          same(expr(e->args[i],expected),expected,e->args[i]->span);
        }
        e->type=Type::result(random?Type(Type::Bytes):Type::list(Type::Bytes));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto collection=collectionIntrinsicIndex(e->text);
      if(collection>=0&&f->unit=="@std/mutable.nex"&&f->owner=="std::mutable"){
        const bool key=collection==5||collection==6||(collection>=9&&collection<=11);
        const bool value=collection==1||collection==2||collection==6||collection==10;
        arity(1+key+value);
        if(!supportsManagedReferences(p)||!allowsEffect("state"))throw Error("E_EFFECT","mutable containers require state",e->span);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","collection operation takes no type arguments",e->span);
        auto receiver=expr(e->args[0]);
        if(receiver.kind!=Type::Cell||receiver.element->kind!=Type::List||receiver.element->fixed())
          throw Error("E_TYPE","collection operation requires a typed cell",e->span);
        const Type item=*receiver.element->element;
        if(key)same(expr(e->args[1],Type::I64),Type::I64,e->span);
        if(value)same(expr(e->args.back(),item),item,e->span);
        Type out=Type::Bool;
        if(collection==0)out=Type::I64;
        if(collection==3||collection==4||collection==5||collection==9)out=item;
        if(collection==7||collection==12)out=Type::list(item);
        e->type=Type::result(out);
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto storage=storageIntrinsicIndex(e->text);
      if(storage>=0 && ((f->unit=="@std/storage.nex" && f->owner=="std::storage") ||
           (f->unit=="@std/arena.nex" && f->owner=="std::arena" &&
            storage>=int64_t(nexrt::storage::Op::arena_epoch)))){
        const auto &op=nexrt::storage::signatures[storage];
        arity(1+op.operands.size());
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","storage takes no generic arguments",e->span);
        if(!supportsManagedReferences(p))throw Error("E_LANGUAGE_VERSION","owned storage requires language 0.30",e->span);
        if(!allowsEffect("state"))throw Error("E_EFFECT","storage requires declared effect state",e->span);
        for(size_t i=0;i<e->args.size();++i){
          auto type=i?denseType(op.operands[i-1]):Type::cell(Type::I64);
          same(expr(e->args[i],type),type,e->args[i]->span);
        }
        e->type=Type::result(denseType(op.result));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto buffer=bufferIntrinsicIndex(e->text);
      if(buffer>=0&&f->unit==bufferIntrinsics[buffer].unit&&f->owner==bufferIntrinsics[buffer].module){
        arity(bufferIntrinsics[buffer].operands.size());
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","buffer operation takes no generic arguments",e->span);
        if(!supportsManagedReferences(p))throw Error("E_LANGUAGE_VERSION","mutable buffers require language 0.30",e->span);
        if(!allowsEffect("state"))throw Error("E_EFFECT","buffer operation requires declared effect state",e->span);
        const auto cell=Type::cell(Type::I64);
        same(expr(e->args[0],cell),cell,e->args[0]->span);
        for(size_t i=1;i<e->args.size();++i)same(expr(e->args[i],Type::I64),Type::I64,e->args[i]->span);
        e->type=Type::result(buffer==1?Type(Type::I64):buffer==3?Type(Type::Bytes):Type(Type::Bool));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto asyncSql=sqlAsyncIntrinsicIndex(e->text);
      if(asyncSql>=0&&f->unit=="@std/sql.nex"&&f->owner=="std::sql"){
        const auto &operation=sqlAsyncIntrinsics[asyncSql];
        arity(operation.operands.size());
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","SQL takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","SQL requires a server function",e->span);
        if(!supportsTaskStorage(p))throw Error("E_LANGUAGE_VERSION","async SQL requires language 0.30",e->span);
        if(!allowsEffect("db")||!allowsEffect("task"))throw Error("E_EFFECT","async SQL requires declared task and db effects",e->span);
        for(size_t i=0;i<operation.operands.size();++i){
          const auto type=sqlAsyncType(operation.operands[i]);
          same(expr(e->args[i],type),type,e->args[i]->span);
        }
        e->type=Type::result(sqlAsyncType(operation.result));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto sql=sqlIntrinsicIndex(e->text);
      if(sql>=0&&f->unit==sqlIntrinsics[sql].unit&&f->owner==sqlIntrinsics[sql].module){
        arity(2);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","SQL takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","SQL requires a server function",e->span);
        if(!allowsEffect("db"))throw Error("E_EFFECT","SQL requires declared effect db",e->span);
        const bool migration=sql%3==2, query=sql%3==1;
        const auto statement=migration?Type(Type::I64):Type(Type::Str);
        const auto input=Type::list(migration?Type(Type::Str):Type::record("std::sql::Value"));
        same(expr(e->args[0],statement),statement,e->args[0]->span);
        same(expr(e->args[1],input),input,e->args[1]->span);
        e->type=Type::result(migration?Type(Type::Bool):query?Type::list(Type::list(Type::record("std::sql::Column"))):Type(Type::I64));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto dense=denseIntrinsicIndex(e->text);
      if(dense>=0 && f->unit=="@std/"+std::string(nexrt::dense::signatures[dense].library)+".nex"
          && f->owner=="std::"+std::string(nexrt::dense::signatures[dense].library)){
        const auto &op=nexrt::dense::signatures[dense];
        arity(op.operands.size());
        if(!e->typeArguments.empty() || !e->effectArguments.empty())
          throw Error("E_GENERIC_ARITY","dense operation takes no generic arguments",e->span);
        for(size_t i=0;i<e->args.size();++i){
          auto input=denseType(op.operands[i]);
          same(expr(e->args[i],input),input,e->args[i]->span);
        }
        e->type=Type::result(denseType(op.result));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto utility=utilityIntrinsicIndex(e->text);
      if(utility>=0&&f->unit==utilityIntrinsics[utility].unit&&f->owner==utilityIntrinsics[utility].module){
        const auto &intrinsic=utilityIntrinsics[utility];
        arity(intrinsic.operands.size());
        if(!e->typeArguments.empty()||!e->effectArguments.empty())
          throw Error("E_GENERIC_ARITY","SDK operation takes no generic arguments",e->span);
        if(utility<firstFloatUtility||utility==httpOperationUtility){
          if(f->realm!="server")throw Error("E_REALM","SDK operation requires a server function",e->span);
          const std::string effect=fileUtility(utility)?"fs":"io";
          if(!allowsEffect(effect))throw Error("E_EFFECT","SDK operation requires declared effect "+effect,e->span);
        }
        const std::map<char,Type> inputs{{'i',Type::I64},{'b',Type::Bytes},{'s',Type::Str},{'f',Type::F64}};
        for(size_t i=0;i<e->args.size();++i){
          const auto &type=inputs.at(intrinsic.operands[i]);
          same(expr(e->args[i],type),type,e->args[i]->span);
        }
        const std::array outputs{Type::list(Type::Str),Type(Type::Bytes),Type(Type::I64),Type(Type::I64),
          Type(Type::Bool),Type(Type::Bool),Type(Type::Bool),Type(Type::Bool),Type(Type::Str)};
        e->type=Type::result(utility==httpOperationUtility?Type(Type::I64):
                             utility<firstFloatUtility?outputs[utility]:Type(Type::F64));
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      if(f->unit=="@std/json.nex"&&f->owner=="std::json"){
        const auto op=e->text.starts_with('$')?e->text.substr(1):e->text;
        if(op=="format_external_json"){
          arity(2);
          if(f->realm!="server")throw Error("E_REALM","native JSON requires a server function",e->span);
          auto input=expr(e->args[0]);
          if(input!=Type::Str&&input!=Type::Bytes)throw Error("E_TYPE","expected text or bytes",e->span);
          same(expr(e->args[1]),Type::record("std::json::Format"),e->span);
          e->text="$"+op;e->type=Type::result(Type::Str);break;
        }
        if(op=="read_external_json"||op=="write_external_json"||op=="select_external_json"){
          if(f->realm!="server"||f->result.kind!=Type::Result)throw Error("E_REALM","native JSON requires a server result",e->span);
          const auto target=*f->result.element;
          if(op=="write_external_json"){
            arity(1);
            if(!satisfiesConstraint(p,expr(e->args[0]),"wire"))throw Error("E_GENERIC_BOUND","expected a wire type",e->span);
            same(target,Type::Str,e->span);
          }else{
            if(op=="select_external_json")arity(3);
            else if(e->args.empty()||e->args.size()>3)throw Error("E_ARITY","invalid JSON arguments",e->span);
            if(!satisfiesConstraint(p,target,"wire"))throw Error("E_GENERIC_BOUND","expected a wire type",e->span);
            auto input=expr(e->args[0]);
            if(input!=Type::Str&&input!=Type::Bytes)throw Error("E_TYPE","expected text or bytes",e->span);
            if(e->args.size()>1)same(expr(e->args[1]),Type::Str,e->span);
            if(e->args.size()>2)same(expr(e->args[2]),op=="select_external_json"?Type(Type::I64):target,e->span);
          }
          e->text="$"+op;e->type=f->result;break;
        }
      }
      const auto data=dataIntrinsicIndex(e->text);
      if(data>=0&&f->unit==dataIntrinsics[data].unit&&f->owner==dataIntrinsics[data].module){
        const auto &intrinsic=dataIntrinsics[data];
        arity(intrinsic.operands.size());
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","data operation takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","native data operation requires a server function",e->span);
        const std::map<char,Type> inputs{{'s',Type::Str},{'t',Type::Str},{'b',Type::Bytes},{'a',Type::list(Type::Bytes)},{'i',Type::I64}};
        for(size_t i=0;i<e->args.size();++i) {
          const auto &expected=inputs.at(intrinsic.operands[i]);
          same(expr(e->args[i],expected),expected,e->args[i]->span);
        }
        const std::array outputs{Type(Type::Bytes),Type::list(Type::Bytes),Type(Type::Bytes),Type(Type::Bytes),Type::list(Type::Str),Type(Type::Str)};
        e->type=Type::result(outputs[data]);
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      const auto icu=icuIntrinsicIndex(e->text);
      if(icu>=0&&f->unit==icuIntrinsics[icu].unit&&f->owner==icuIntrinsics[icu].module){
        const auto &intrinsic=icuIntrinsics[icu];
        arity(intrinsic.operands.size());
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","ICU operation takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","native ICU operation requires a server function",e->span);
        for(size_t i=0;i<e->args.size();++i){
          const Type expected=intrinsic.operands[i]=='s'?Type::Str:Type::I64;
          same(expr(e->args[i],expected),expected,e->args[i]->span);
        }
        const std::array output{Type(Type::Str),Type(Type::I64),Type::list(Type::I64),Type(Type::Bool),Type(Type::I64)};
        e->type=Type::result(output[icu]);
        if(!e->text.starts_with('$'))e->text="$"+e->text;
        break;
      }
      if(f->unit=="@std/http_files.nex" && f->owner=="std::http_files" && (e->text=="http_public_query"||e->text=="$http_public_query")){
        arity(2);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())
          throw Error("E_GENERIC_ARITY","HTTP catalog query takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","HTTP catalog query requires a server function",e->span);
        if(!allowsEffect("db"))throw Error("E_EFFECT","HTTP catalog query requires declared effect db",e->span);
        same(expr(e->args[0],Type::I64),Type::I64,e->args[0]->span);
        same(expr(e->args[1],Type::Str),Type::Str,e->args[1]->span);
        e->text="$http_public_query";
        e->type=Type::result(Type::list(Type::record("std::http_files::PublicObject")));
        break;
      }
      if(taskFsHelper(p,*f)&&f->effects.contains("task")&&
         (e->text=="fs_publish_bytes"||e->text=="$fs_publish_bytes")){
        arity(2);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())
          throw Error("E_GENERIC_ARITY","file publication takes no generic arguments",e->span);
        same(expr(e->args[0],Type::Str),Type::Str,e->span);
        same(expr(e->args[1],Type::Bytes),Type::Bytes,e->span);
        e->text="$fs_publish_bytes";e->type=Type::result(Type::Bool);break;
      }
      const bool mapping=f->unit=="@std/mapped.nex"&&f->owner=="std::mapped"&&
                         (e->text=="map_readonly"||e->text=="$map_readonly");
      if(mapping || (f->unit=="@std/fs.nex" && f->owner=="std::fs" && (e->text=="scan_files"||e->text=="$scan_files"))){
        arity(3);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","filesystem scan takes no generic arguments",e->span);
        if(f->realm!="server")throw Error("E_REALM","filesystem scan requires a server function",e->span);
        if(!allowsEffect("fs"))throw Error("E_EFFECT","filesystem scan requires declared effect fs",e->span);
        same(expr(e->args[0],Type::Str),Type::Str,e->args[0]->span);
        for(size_t i=1;i<3;++i)same(expr(e->args[i],Type::I64),Type::I64,e->args[i]->span);
        e->text=mapping?"$map_readonly":"$scan_files";
        e->type=Type::result(mapping?Type(Type::Bytes):Type::list(Type::Str));
        break;
      }
      if(supportsManagedReferences(p)&&managedReferenceBuiltins().contains(e->text)){
        if(e->text=="cell")throw Error("E_CELL_TYPE","cell is a type constructor; create an identity with cell_new",e->span);
        if(!e->typeArguments.empty()||!e->effectArguments.empty())throw Error("E_GENERIC_ARITY","cell operation does not accept these generic arguments",e->span);
        if(!allowsEffect("state"))throw Error("E_EFFECT",e->text+" requires declared effect state",e->span);
        if(e->text=="cell_collect"){arity(0);e->type=Type::Unit;break;}
        if(e->text=="cell_new"){
          arity(1);auto item=e->annotation;
          if(item==Type::Unknown&&expected.kind==Type::Cell)item=*expected.element;
          if(item!=Type::Unknown)validType(item,e->span);
          auto actual=expr(e->args[0],item);if(item!=Type::Unknown)same(actual,item,e->span);else item=actual;
          e->type=Type::cell(item);validType(e->type,e->span);break;
        }
        arity(e->text=="cell_write"?2:1);auto receiver=expr(e->args[0]);
        if(receiver.kind!=Type::Cell)throw Error("E_CELL_TYPE",e->text+" requires cell<T>",e->args[0]->span);
        if(e->text=="cell_write"){same(expr(e->args[1],*receiver.element),*receiver.element,e->args[1]->span);e->type=Type::Unit;}
        else e->type=*receiver.element;
        break;
      }
      if(p.taskPrototype&&taskBuiltins().contains(e->text)){e->type=taskCall(e,expected);break;}
      if(supportsExternalResources(p)&&externalResourceBuiltins().contains(e->text)){
        arity(1);auto type=expr(e->args[0]);
        if(!isExternalResource(p,type))throw Error("E_RESOURCE_TYPE",e->text+" requires an opaque resource owner",e->args[0]->span);
        if(f->realm!="server")throw Error("E_REALM",e->text+" requires a server function",e->span);
        if(!f->effects.contains("ffi"))throw Error("E_EFFECT",e->text+" requires declared effect ffi",e->span);
        e->type=Type::Bool;break;
      }
      if(e->text=="list"){
        if(expected.fixed()&&(e->args.size()!=2||e->args[0]->kind!=Expr::Integer||e->args[0]->number!=expected.extent()))
          throw Error("E_SHAPE","fixed array generator requires the declared literal length",e->span);
        auto generated=listConstructor(e,expected);
        if(expected.fixed()){
          same(*generated.element,*expected.element,e->span);
          e->type=expected;
        }else e->type=generated;
        break;
      }
      if(e->text=="str"&&(e->args.size()==2||e->args.size()==3||e->args.size()==4)){e->type=textConstructor(e,expected);break;}
      if(e->text=="bytes"&&(e->args.size()==2||e->args.size()==3||e->args.size()==4)){e->type=bytesConstructor(e,expected);break;}
      if(e->text=="$list_start"||e->text=="$list_append"||e->text=="$list_finish"){
        if(!f->compilerListBuilder&&!f->compilerTextBuilder&&!f->compilerBytesBuilder)throw Error("E_INTERNAL","list builder primitive outside compiler-owned closure",e->span);
        if(e->text=="$list_start"){arity(0);e->type=e->annotation;validType(e->type,e->span);break;}
        arity(e->text=="$list_append"?2:1);auto input=expr(e->args[0]);
        if(input.kind!=Type::List)throw Error("E_INTERNAL","list builder primitive requires its private list",e->span);
        if(e->text=="$list_append")same(expr(e->args[1],*input.element),*input.element,e->span);
        e->type=e->text=="$list_append"?Type(Type::Unit):input;break;
      }
      if(e->text=="$text_join"){
        if(!f->compilerTextBuilder)throw Error("E_INTERNAL","text builder primitive outside compiler-owned closure",e->span);
        arity(1);auto input=expr(e->args[0]);
        if(input.kind!=Type::List||*input.element!=Type::Str)throw Error("E_INTERNAL","text builder primitive requires its private list<str>",e->span);
        e->type=Type::Str;break;
      }
      if(e->text=="$bytes_finish"){
        if(!f->compilerBytesBuilder)throw Error("E_INTERNAL","bytes builder primitive outside compiler-owned closure",e->span);
        arity(1);auto input=expr(e->args[0]);
        if(input.kind!=Type::List||*input.element!=Type::I64)throw Error("E_INTERNAL","bytes builder primitive requires its private list<i64>",e->span);
        e->type=Type::Bytes;break;
      }
      if(e->text=="parallel_map"){
        if(p.sourceLanguage==SourceLanguage::ManagedReferencesPrototype)throw Error("E_CELL_STAGE","private reference evaluation has no parallel execution context",e->span);
        arity(3);Type items,callback;bool callbackTyped=false;
        auto checkCallback=[&](Type value){
          if(value.kind!=Type::Function||value.arguments.size()!=1||*value.element==Type::Unit)
            throw Error("E_PARALLEL_TYPE","parallel_map needs a one-argument value-returning callback",e->args[1]->span);
          callableRealm(value,e->args[1]->span);
          if(!value.effects.empty())throw Error("E_EFFECT","parallel_map callback must have no declared effects",e->args[1]->span);
          if(containsNonTaskResource(p,value)||containsTaskAuthority(p,value))throw Error("E_PARALLEL_TYPE","parallel_map callback signature cannot contain file or task resources",e->args[1]->span);
        };
        try{items=expr(e->args[0]);}catch(const Error &error){
          if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;
          callback=expr(e->args[1]);callbackTyped=true;checkCallback(callback);
          items=expr(e->args[0],Type::list(callback.arguments[0]));
        }
        if(items.kind!=Type::List)throw Error("E_TYPE","parallel_map input must be a list",e->args[0]->span);
        if(containsNonTaskResource(p,items)||containsTaskAuthority(p,items))throw Error("E_PARALLEL_TYPE","parallel_map input cannot contain file or task resources",e->args[0]->span);
        if(!callbackTyped){
          Type hint;
          if(e->args[1]->kind==Expr::Name&&!hasLocal(e->args[1]->localName.empty()?e->args[1]->text:e->args[1]->localName)&&e->args[1]->typeArguments.empty()){
            const auto &target=p.function(e->args[1]->text,e->args[1]->span);
            if(!target.typeParameters.empty()&&target.params.size()==1){
              std::map<std::string,Type> bound;unify(target.params[0].type,*items.element,bound,e->args[1]->span);
              if(expected.kind==Type::List)unify(target.result,*expected.element,bound,e->args[1]->span);
              if(std::all_of(target.typeParameters.begin(),target.typeParameters.end(),[&](const auto&name){return bound.contains(name);}))hint=substituteType(signature(target),bound);
            }
          }
          callback=expr(e->args[1],hint);checkCallback(callback);
        }
        if(p.taskPrototype&&(e->args[1]->kind==Expr::Lambda||e->args[1]->kind==Expr::FunctionRef)){
          const auto &target=p.function(e->args[1]->text,e->args[1]->span);
          for(const auto &capture:target.captures)if(containsTaskAuthority(p,capture.type)||containsExternalResource(p,capture.type))
            throw Error("E_PARALLEL_TYPE","parallel_map callbacks cannot capture task, channel or external resource authority",e->args[1]->span);
        }
        same(*items.element,callback.arguments[0],e->args[0]->span);
        same(expr(e->args[2],Type::I64),Type::I64,e->args[2]->span);
        e->type=Type::list(*callback.element);break;
      }
      if(e->text=="as_f64"||e->text=="as_i64"){
        arity(1);auto input=e->text=="as_f64"?Type(Type::I64):Type(Type::F64);
        same(expr(e->args[0],input),input,e->span);e->type=e->text=="as_f64"?Type(Type::F64):Type::result(Type::I64);break;
      }
      if(e->text=="bytes"||e->text=="utf8_bytes"||e->text=="decode_utf8"||e->text=="encode_base64"||e->text=="decode_base64"){
        arity(1);auto input=e->text=="bytes"?Type::list(Type::I64):e->text=="decode_utf8"||e->text=="encode_base64"?Type(Type::Bytes):Type(Type::Str);
        same(expr(e->args[0],input),input,e->span);
        e->type=e->text=="bytes"||e->text=="decode_base64"?Type::result(Type::Bytes):e->text=="decode_utf8"?Type::result(Type::Str):e->text=="utf8_bytes"?Type(Type::Bytes):Type(Type::Str);break;
      }
      if(streamFileBuiltins().contains(e->text)){
        bool open=e->text.starts_with("file_open_");
        bool pair=e->text=="file_read"||e->text=="file_write"||e->text=="file_seek";
        arity(pair?2:1);
        auto first=open?Type(Type::Str):Type(Type::File);same(expr(e->args[0],first),first,e->args[0]->span);
        if(pair){auto second=e->text=="file_write"?Type(Type::Bytes):Type(Type::I64);same(expr(e->args[1],second),second,e->args[1]->span);}
        if(f->realm!="server")throw Error("E_REALM",e->text+" requires a server function",e->span);
        if(!f->effects.contains("fs"))throw Error("E_EFFECT",e->text+" requires declared effect fs",e->span);
        e->type=open?Type::result(Type::File):e->text=="file_read"?Type::result(Type::Bytes):e->text=="file_close"||e->text=="file_is_open"?Type(Type::Bool):e->text=="file_flush"?Type::result(Type::Bool):Type::result(Type::I64);break;
      }
      if(e->text=="read_env"||e->text=="store_get"||e->text=="store_put"||e->text=="store_remove"||e->text=="store_keys"||e->text=="file_read_text"||e->text=="file_write_text"||e->text=="file_read_bytes"||e->text=="file_write_bytes"){
        arity(e->text=="store_put"||e->text=="file_write_text"||e->text=="file_write_bytes"?2:1);
        for(size_t i=0;i<e->args.size();++i){auto type=i==1&&e->text=="file_write_bytes"?Type(Type::Bytes):Type(Type::Str);same(expr(e->args[i],type),type,e->args[i]->span);}
        if(f->realm!="server")throw Error("E_REALM",e->text+" requires a server function",e->span);
        std::string effect=e->text=="read_env"?"io":e->text.starts_with("file_")?"fs":"db";if(!f->effects.contains(effect))throw Error("E_EFFECT",e->text+" requires declared effect "+effect,e->span);
        e->type=Type::result(e->text=="store_keys"?Type::list(Type::Str):e->text=="store_put"||e->text=="store_remove"||e->text=="file_write_text"||e->text=="file_write_bytes"?Type(Type::Bool):e->text=="file_read_bytes"?Type(Type::Bytes):Type(Type::Str));break;
      }
      if(e->text=="ok"){
        arity(1);auto item=expr(e->args[0],expected.kind==Type::Result?*expected.element:Type());validType(item,e->span);e->type=Type::result(item);break;
      }
      if(e->text=="err"){
        arity(2);for(auto a:e->args)same(expr(a,Type::Str),Type::Str,a->span);
        auto item=e->annotation!=Type::Unknown?e->annotation:expected.kind==Type::Result?*expected.element:Type();
        if(item==Type::Unknown)throw Error("E_INFER","err requires result<T> context or err<T>(code, message)",e->span);
        validType(item,e->span);e->type=Type::result(item);break;
      }
      if(e->text=="is_ok"||e->text=="unwrap"||e->text=="error_code"||e->text=="error_message"){
        arity(1);auto hint=e->text=="unwrap"&&expected!=Type::Unknown?Type::result(expected):Type();auto item=expr(e->args[0],hint);if(item.kind!=Type::Result)throw Error("E_TYPE",e->text+" requires result<T>",e->span);
        e->type=e->text=="is_ok"?Type(Type::Bool):e->text=="unwrap"?*item.element:Type(Type::Str);break;
      }
      if(e->text=="encode_json"){
        arity(1);auto type=expr(e->args[0]);validType(type,e->span);if(!satisfiesConstraint(p,type,"wire"))throw Error("E_GENERIC_BOUND","encode_json requires a wire type or a wire generic constraint",e->span);e->type=Type::Str;break;
      }
      if(e->text=="decode_json"){
        arity(1);same(expr(e->args[0],Type::Str),Type::Str,e->span);
        if(e->annotation==Type::Unknown)throw Error("E_INFER","decode_json requires an explicit type: decode_json<T>(text)",e->span);
        validType(e->annotation,e->span);if(!satisfiesConstraint(p,e->annotation,"wire"))throw Error("E_GENERIC_BOUND","decode_json requires a wire type or a wire generic constraint",e->span);e->type=Type::result(e->annotation);break;
      }
      if(const Structure *owner=nullptr;auto variant=p.variant(e->text,&owner)){
        if(!owner->typeParameters.empty()){
          const auto &raw=p.structureTemplates.at(owner->name);const Variant *source=nullptr;for(const auto &v:raw.variants)if(v.name==variant->name)source=&v;
          auto result=Type::record(raw.name);for(const auto &parameter:raw.typeParameters){Type t(Type::Parameter);t.name=parameter;result.arguments.push_back(t);}
          auto arguments=infer(raw.typeParameters,source->fields,result,e,expected,false,nullptr,&raw.typeDefaults);auto instance=Type::record(raw.name);instance.arguments=arguments;instance=resolveType(p,instance,e->span);
          e->text=instance.name+"::"+source->name;e->typeArguments=arguments;variant=p.variant(e->text,&owner);
        }else if(!e->typeArguments.empty()&&owner->templateName.empty())throw Error("E_GENERIC_ARITY","enum is not generic",e->span);
        arity(variant->fields.size());for(size_t i=0;i<e->args.size();++i)same(expr(e->args[i],variant->fields[i].type),variant->fields[i].type,e->args[i]->span);
        e->number=variant->ordinal;e->type=Type::record(owner->name);break;
      }
      if(p.hasStructure(e->text)) {
        const auto &declaration=p.structure(e->text);
        if(declaration.opaqueResource)throw Error("E_RESOURCE_CONSTRUCTOR","opaque resources have no source constructor; use a granted external factory",e->span);
        if(!declaration.typeParameters.empty()){
          const auto &raw=p.structureTemplates.at(declaration.name);auto result=Type::record(raw.name);for(const auto &parameter:raw.typeParameters){Type t(Type::Parameter);t.name=parameter;result.arguments.push_back(t);}
          auto arguments=infer(raw.typeParameters,raw.fields,result,e,expected,false,nullptr,&raw.typeDefaults);auto instance=Type::record(raw.name);instance.arguments=arguments;instance=resolveType(p,instance,e->span);e->text=instance.name;e->typeArguments=arguments;
        }else if(!e->typeArguments.empty()&&declaration.templateName.empty())throw Error("E_GENERIC_ARITY","structure is not generic",e->span);
        const auto &s=p.structure(e->text);if(s.enumeration)throw Error("E_CONSTRUCTOR","construct an enum through its named variant",e->span);arity(s.fields.size());
        for(size_t i=0;i<e->args.size();++i)same(expr(e->args[i],s.fields[i].type),s.fields[i].type,e->args[i]->span);
        e->type=Type::record(s.name);break;
      }
      if(e->text=="len"||e->text=="str") {
        arity(1);auto t=expr(e->args[0]);
        if(e->text=="len"&&t!=Type::Str&&t!=Type::Bytes&&t.kind!=Type::List)throw Error("E_TYPE","len requires str, bytes or list",e->span);
        if(t==Type::Unit)throw Error("E_TYPE","cannot format unit",e->span);
        e->type=e->text=="len"?Type::I64:Type::Str;break;
      }
      if(e->text=="push"||e->text=="set") {
        arity(e->text=="push"?2:3);auto item=e->args.back();
        Type list,itemType;bool listTyped=false;
        try{list=expr(e->args[0],expected.kind==Type::List||expected==Type::Bytes?expected:Type());listTyped=true;}catch(const Error &error){if(error.code!="E_INFER"&&error.code!="E_GENERIC_INFER")throw;}
        if(listTyped&&list==Type::Bytes){same(expr(item,Type::I64),Type::I64,e->span);if(e->text=="set")same(expr(e->args[1],Type::I64),Type::I64,e->span);e->type=list;break;}
        if(listTyped&&list.fixed()&&e->text=="push")throw Error("E_SHAPE","cannot grow a fixed array",e->span);
        if(listTyped&&list.kind!=Type::List)throw Error("E_TYPE",e->text+" requires a list",e->span);
        itemType=expr(item,listTyped?*list.element:expected.kind==Type::List?*expected.element:Type());
        if(!listTyped)list=expr(e->args[0],Type::list(itemType));
        if(list.kind!=Type::List)throw Error("E_TYPE",e->text+" requires a list",e->span);
        same(itemType,*list.element,e->span);if(e->text=="set")same(expr(e->args[1],Type::I64),Type::I64,e->span);e->type=list;break;
      }
      if(e->text=="slice"||e->text=="contains") {
        arity(e->text=="slice"?3:2);auto base=expr(e->args[0],e->text=="slice"&&expected==Type::Bytes?Type(Type::Bytes):Type(Type::Str));
        if(base!=Type::Str&&(e->text!="slice"||base!=Type::Bytes))throw Error("E_TYPE",e->text+" requires "+(e->text=="slice"?"str or bytes":"str"),e->span);
        for(size_t i=1;i<e->args.size();++i)same(expr(e->args[i],e->text=="slice"?Type::I64:Type::Str),e->text=="slice"?Type::I64:Type::Str,e->span);
        e->type=e->text=="slice"?base:Type(Type::Bool);break;
      }
      if(e->text=="print"||e->text=="assert") {
        if(e->args.size()!=1)throw Error("E_ARITY",e->text+" expects one argument",e->span);
        auto t=expr(e->args[0],e->text=="assert"?Type(Type::Bool):Type());
        if(e->text=="assert")same(t,Type::Bool,e->span);
        else {if(t==Type::Unit)throw Error("E_TYPE","cannot print unit",e->span);
          if(!f->effects.contains("io"))throw Error("E_EFFECT","print requires declared effect io",e->span);}
        e->type=Type::Unit;break;
      }
      const Function *target=&p.function(e->text,e->span);
      if(!target->typeParameters.empty()){
        const auto &raw=p.functionTemplates.at(target->name);std::map<std::string,std::set<std::string>> effectArguments;std::set<std::string> effectVariables;for(const auto &effect:raw.effects)if(effectParameter(effect))effectVariables.insert(effect);for(const auto &parameter:raw.params)collectEffectParameters(parameter.type,effectVariables);collectEffectParameters(raw.result,effectVariables);if(!e->effectArguments.empty()){if(effectVariables.size()!=1)throw Error("E_EFFECT","explicit effect witness requires exactly one effect parameter",e->span);effectArguments[*effectVariables.begin()]=e->effectArguments;}auto arguments=infer(raw.typeParameters,raw.params,raw.result,e,expected,raw.traitSignature,&effectArguments,&raw.typeDefaults);for(const auto &effect:effectVariables)if(!effectArguments.contains(effect))throw Error("E_GENERIC_INFER","cannot infer effect parameter "+effect+"; pass an effectful callable or witness",e->span);target=&instantiateFunction(p,*target,arguments,e->span,effectArguments);e->text=target->name;if(raw.traitSignature){e->traitContract=raw.name;e->traitArguments=arguments;e->implementation=containsParameter(arguments[0])?"":selectedImplementation(p,arguments[0],raw.traitOwner,e->span);e->typeArguments=target->typeArguments;}else e->typeArguments=arguments;
      }else if(!e->typeArguments.empty()&&target->templateName.empty())throw Error("E_GENERIC_ARITY","function is not generic",e->span);
      const auto &callee=*target;
      if(callee.test)throw Error("E_TEST","test functions cannot be called",e->span);
      if(callee.params.size()!=e->args.size())throw Error("E_ARITY","incorrect number of arguments to '"+e->text+"'",e->span);
      for(size_t j=0;j<e->args.size();++j)same(expr(e->args[j],callee.params[j].type),callee.params[j].type,e->args[j]->span);
      for(const auto &effect:callee.effects)if(!allowsEffect(effect))throw Error("E_EFFECT","call requires declared effect "+effect,e->span);
      if(!taskFsHelper(p,callee))taskFileCall(callee.effects,e->span,callee.foreign.has_value());
      if(supportsTaskForeignCalls(p)&&f->effects.contains("task")&&callee.foreign&&
          (containsFile(p,callee.result)||std::any_of(callee.params.begin(),callee.params.end(),[&](const auto &parameter){return containsFile(p,parameter.type);})))
        throw Error("E_TASK_TYPE","task foreign calls cannot transport file authority",e->span);
      if(callee.realm!="shared" && callee.realm!=f->realm)throw Error("E_REALM","direct call from "+f->realm+" to "+callee.realm+" is forbidden",e->span);
      f->dependencies.insert(callee.name);e->type=callee.result;break;
    }
    }
    resourceRealm(e->type,f->realm,e->span);return e->type;
  }
  bool block(const std::vector<S> &body,bool newScope=true) {
    if(newScope)scopes.emplace_back(); bool returns=false;
    for(const auto &s:body) {
      if(returns)throw Error("E_UNREACHABLE",exceptionPrototype()?"statement after unconditional control exit":"statement after unconditional return",s->span);
      switch(s->kind) {
      case Stmt::Let:case Stmt::Var:
        if(s->type==Type::Unknown){
          s->type=expr(s->expr);
          validType(s->type,s->span);
        }else{
          validType(s->type,s->span);
          same(expr(s->expr,s->type),s->type,s->span);
        }
        define(s->name,{s->type,s->kind==Stmt::Var,s.get()},s->span);break;
      case Stmt::Assign: {
        auto b=lookup(s->name,s->span);if(!b.mutableValue)throw Error("E_MUTABILITY","cannot assign immutable '"+s->name+"'",s->span);
        same(expr(s->expr,b.type),b.type,s->span);s->type=b.type;
        usage.writtenTo[s.get()]=b.origin;
        break;
      }
      case Stmt::Expression:{
        auto type=expr(s->expr);
        if(!s->explicitDiscard&&type!=Type::Unit&&(type.kind==Type::Result||pureValue(s->expr)))
          usage.unusedExpression(*s,f->result.kind==Type::Result);
        break;
      }
      case Stmt::Return:same(s->expr?expr(s->expr,f->result):Type::Unit,f->result,s->span);returns=true;break;
      case Stmt::If: {
        same(expr(s->expr,Type::Bool),Type::Bool,s->span);bool a=block(s->body),b=block(s->alternative);returns=a&&b;break;
      }
      case Stmt::Match:returns=matching(s->expr,{},true);s->type=s->expr->args[0]->type;break;
      case Stmt::While:same(expr(s->expr,Type::Bool),Type::Bool,s->span);block(s->body);break;
      case Stmt::Finally:{
        if(p.sourceLanguage!=SourceLanguage::ExceptionHandlers026&&!isTypedSourceErrorLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","finally requires language0.26",s->span);
        bool protectedReturns=block(s->body),finalizerReturns=block(s->alternative);
        s->type=Type::Unit;returns=protectedReturns||finalizerReturns;break;
      }
      case Stmt::Try:{
        if(!exceptionPrototype())throw Error("E_LANGUAGE_VERSION","source exception syntax requires its explicit prototype parser",s->span);
        if(s->expr&&p.sourceLanguage!=SourceLanguage::ExceptionHandlers026)throw Error("E_LANGUAGE_VERSION","source handler filters require language0.26",s->span);
        if(!totalSourceHandler(s)&&!allowsEffect("throw"))throw Error("E_EFFECT","a filtered catch may let the original source error escape; declare throw or use an enclosing handler",s->expr->span);
        ++exceptionHandlers;bool a=block(s->body);--exceptionHandlers;
        scopes.emplace_back();define(s->name,{Type::Str,false},s->span);define(s->catchMessage,{Type::Str,false},s->span);
        ++exceptionCatches;if(s->expr)same(expr(s->expr,Type::Bool),Type::Bool,s->expr->span);
        bool b=block(s->alternative,false);--exceptionCatches;scopes.pop_back();
        s->type=Type::Str;returns=a&&b;break;
      }
      case Stmt::TypedTry:{
        if(!isTypedSourceErrorLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","typed handlers require language0.27",s->span);
        if(s->alternative.empty())throw Error("E_INTERNAL","typed try has no clauses",s->span);
        auto previous=typedHandlers.size();auto previousUniversal=exceptionHandlers;
        for(auto clause:s->alternative){
          if(clause->kind!=Stmt::CatchClause)throw Error("E_INTERNAL","invalid typed handler clause",clause->span);
          if(clause->type!=Type::Unknown){typedPayload(clause->type,clause->span,clause->errorTypeKey);if(totalSourceHandler(clause))typedHandlers.push_back(clause->type);}
          else if(totalSourceHandler(clause))++exceptionHandlers;
        }
        bool a;
        try{a=block(s->body);}catch(...){typedHandlers.resize(previous);exceptionHandlers=previousUniversal;throw;}
        typedHandlers.resize(previous);exceptionHandlers=previousUniversal;
        bool handlersReturn=true;
        for(auto clause:s->alternative){
          scopes.emplace_back();define(clause->name,{clause->type==Type::Unknown?Type(Type::Str):clause->type,false},clause->span);
          if(clause->type==Type::Unknown)define(clause->catchMessage,{Type::Str,false},clause->span);
          ++exceptionCatches;if(clause->expr)same(expr(clause->expr,Type::Bool),Type::Bool,clause->expr->span);
          bool b=block(clause->body,false);--exceptionCatches;scopes.pop_back();handlersReturn&=b;
        }
        s->type=Type::Unit;returns=a&&handlersReturn;break;
      }
      case Stmt::TypedThrow:{
        if(!isTypedSourceErrorLanguage(p.sourceLanguage))throw Error("E_LANGUAGE_VERSION","typed throw requires language0.27",s->span);
        s->type=expr(s->expr);typedPayload(s->type,s->span,s->errorTypeKey);
        if(!allowsEffect("throw")&&std::find(typedHandlers.begin(),typedHandlers.end(),s->type)==typedHandlers.end())
          throw Error("E_EFFECT","uncaught typed throw requires effect throw or a total matching handler",s->span);
        returns=true;break;
      }
      case Stmt::CatchClause:throw Error("E_INTERNAL","handler clause outside its protected statement",s->span);
      case Stmt::Throw:{
        if(!exceptionPrototype())throw Error("E_LANGUAGE_VERSION","source exception syntax requires its explicit prototype parser",s->span);
        if(!s->expr&&!exceptionCatches)throw Error("E_RETHROW","bare throw requires a lexical catch in the current function",s->span);
        if(!allowsEffect("throw"))throw Error("E_EFFECT","uncaught source throw requires declared effect throw",s->span);
        if(s->expr)same(expr(s->expr,Type::list(Type::Str)),Type::list(Type::Str),s->span);
        s->type=Type::Unit;returns=true;break;
      }
      }
    }
    if(newScope)scopes.pop_back();return returns;
  }
  void functionBody(Function &fn){
    if(fn.checked)return;prototypeEffects(fn);auto previous=f;auto previousScopes=std::move(scopes);auto previousHandlers=exceptionHandlers,previousCatches=exceptionCatches;auto previousTyped=std::move(typedHandlers);typedHandlers.clear();exceptionHandlers=exceptionCatches=0;f=&fn;f->dependencies.clear();scopes.clear();scopes.emplace_back();
    try{
      for(auto &parameter:fn.params){validType(parameter.type,parameter.span);define(parameter.name,{parameter.type,false},parameter.span);}
      validType(fn.result,fn.span,true);
      if(fn.traitSignature){}
      else if(fn.foreign)(void)foreignSignature(p,fn);
      else if(!block(fn.body,false)&&fn.result!=Type::Unit)throw Error("E_RETURN","not all paths return a value in '"+fn.name+"'",fn.span);
      fn.checked=true;
    }catch(...){f=previous;scopes=std::move(previousScopes);exceptionHandlers=previousHandlers;exceptionCatches=previousCatches;typedHandlers=std::move(previousTyped);throw;}
    f=previous;scopes=std::move(previousScopes);exceptionHandlers=previousHandlers;exceptionCatches=previousCatches;typedHandlers=std::move(previousTyped);
  }
public:
  explicit Checker(Program &p):p(p){}
  Type watch(const std::string &function,E expression,const std::map<std::string,Type> &locals){
    auto selected=function;
    prepareGenerics(p);
    auto context=p.function(selected);context.effects.clear();context.dependencies.clear();f=&context;scopes.emplace_back();watching=true;watchBoundary=&context;
    for(const auto &[name,value]:locals){auto type=value;validType(type,expression->span);define(name,{type,false},expression->span);}
    auto result=expr(expression);for(size_t i=0;i<p.functions.size();++i)functionBody(p.functions[i]);return result;
  }
  void run() {
    prepareTraits(p);prepareGenerics(p);
    std::set<std::string> names;
    auto builtins=builtinNames(p.taskPrototype,supportsExternalResources(p));
    if(supportsManagedReferences(p))builtins.insert(managedReferenceBuiltins().begin(),managedReferenceBuiltins().end());
    for(size_t index=0;index<p.structures.size();++index){auto &s=p.structures[index];
      if(s.opaqueResource&&(!supportsExternalResources(p)||s.enumeration||!s.fields.empty()||!s.variants.empty()))throw Error("E_RESOURCE_DECLARATION","invalid opaque resource declaration or source version",s.span);
      if(builtins.contains(s.localName.empty()?s.name:s.localName)||!names.insert(s.name).second)throw Error("E_DUPLICATE","duplicate or reserved structure '"+s.name+"'",s.span);
      auto fields=[&](auto &members){std::set<std::string> seen;for(auto &field:members){if(!seen.insert(field.name).second)throw Error("E_DUPLICATE","duplicate field '"+field.name+"'",field.span);validType(field.type,field.span);}};
      fields(s.fields);if(s.enumeration&&s.variants.empty())throw Error("E_ENUM","an enum requires at least one variant",s.span);
      std::set<std::string> tags;for(auto &variant:s.variants){if(!tags.insert(variant.name).second||!names.insert(s.name+"::"+variant.name).second)throw Error("E_DUPLICATE","duplicate enum variant",variant.span);fields(variant.fields);}
    }
    for(auto &fn:p.functions) {
      if(builtins.contains(fn.localName.empty()?fn.name:fn.localName)||!names.insert(fn.name).second)throw Error("E_DUPLICATE","duplicate or reserved function '"+fn.name+"'",fn.span);
      if(fn.foreign){
        if(fn.realm!="server")throw Error("E_REALM","external functions require server realm",fn.span);
        if(!fn.effects.contains("ffi"))throw Error("E_EFFECT","external functions require declared effect ffi",fn.span);
        if(fn.test||!fn.typeParameters.empty()||fn.closure)throw Error("E_FFI_DECLARATION","external declarations must be concrete named non-test functions",fn.span);
        auto identifier=[](const std::string &v){auto letter=[](char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};return !v.empty()&&v.size()<=128&&letter(v.front())&&std::all_of(v.begin(),v.end(),[&](char c){return letter(c)||(c>='0'&&c<='9');});};
        const auto &binding=*fn.foreign;if(!identifier(binding.library)||!identifier(binding.symbol)||binding.manifest.size()!=64||binding.manifest.find_first_not_of("0123456789abcdef")!=std::string::npos)throw Error("E_FFI_BINDING","external binding requires logical ASCII library/export names and a lowercase SHA-256 manifest pin",fn.span);
      }
      if(fn.foreign&&(fn.effects.contains("task")||containsTaskAuthority(p,fn.result)||std::any_of(fn.params.begin(),fn.params.end(),[&](const auto &param){return containsTaskAuthority(p,param.type);})))throw Error("E_TASK_TYPE","foreign declarations cannot carry task authority or suspend",fn.span);
      validType(fn.result,fn.span,true);
      for(auto &parameter:fn.params)validType(parameter.type,parameter.span);
      for(const auto &effect:fn.effects)if(!effectParameter(effect)&&!supportsEffect(p,effect))throw Error("E_EFFECT","unsupported effect '"+effect+"'",fn.span);
      if(std::any_of(fn.effects.begin(),fn.effects.end(),effectParameter)&&fn.typeParameters.empty())throw Error("E_EFFECT","an inferred effect parameter requires a generic function",fn.span);
      if(fn.effects.contains("ffi")&&fn.realm!="server")throw Error("E_REALM","ffi effect requires a server function",fn.span);
      if(fn.effects.contains("db")&&fn.realm!="server")throw Error("E_REALM","db effect requires a server function",fn.span);
      if(fn.effects.contains("fs")&&fn.realm!="server")throw Error("E_REALM","fs effect requires a server function",fn.span);
      if(fn.test && (!fn.params.empty()||fn.result!=Type::Unit||!fn.typeParameters.empty()))throw Error("E_TEST","test must take no generic/value parameters and return unit",fn.span);
    }
    checkImplementations(p);
    for(size_t i=0;i<p.functions.size();++i)functionBody(p.functions[i]);
    usage.run(p);
    std::set<std::string> publicSeen;
    std::function<void(const Type&,Span)> publicType=[&](const Type &t,Span span){
      if(t.element)publicType(*t.element,span);for(const auto &argument:t.arguments)publicType(argument,span);
      if(t.kind==Type::Projection&&!traitDefinition(p,t.name.substr(0,t.name.rfind("::")),span).exported)throw Error("E_VISIBILITY","public signature exposes a private trait",span);
      if(t.kind==Type::Constructor&&p.hasStructure(t.name)&&!p.structure(t.name).exported)throw Error("E_VISIBILITY","public signature exposes a private constructor",span);
      if(t.kind==Type::Record){const auto &s=p.structure(t.name);if(!s.exported)throw Error("E_VISIBILITY","public API exposes private type '"+t.name+"'",span);if(publicSeen.insert(s.name).second){for(const auto &argument:s.typeArguments)publicType(argument,span);for(auto field:s.members())publicType(field->type,field->span);}}
    };
    auto publicBounds=[&](const TypeBounds &bounds,Span span){for(const auto &values:bounds)for(const auto &bound:values)if(std::any_of(p.traits.begin(),p.traits.end(),[&](const auto &trait){return trait.name==bound&&!trait.exported;}))throw Error("E_VISIBILITY","public declaration exposes private trait bound",span);};
    for(const auto &s:p.structures)if(s.exported&&s.templateName.empty())publicBounds(s.typeBounds,s.span);
    for(const auto &fn:p.functions)if(fn.exported&&fn.templateName.empty())publicBounds(fn.typeBounds,fn.span);
    for(const auto &trait:p.traits)if(trait.exported){for(const auto &[name,bounds]:trait.associated)publicBounds(TypeBounds{bounds},trait.span);for(const auto &method:trait.methods){publicType(method.result,method.span);for(const auto &param:method.params)publicType(param.type,param.span);publicBounds(method.typeBounds,method.span);}}
    for(const auto &value:p.implementations){const auto &trait=traitDefinition(p,value.trait);bool exposed=trait.exported;if((value.self.kind==Type::Record||value.self.kind==Type::Constructor)&&p.hasStructure(value.self.name))exposed=exposed&&p.structure(value.self.name).exported;if(exposed)for(const auto &[name,type]:value.associated)publicType(resolveType(p,type,value.span),value.span);}
    for(const auto &s:p.structures)if(s.exported&&s.templateName.empty())for(auto field:s.members())publicType(field->type,field->span);
    for(const auto &fn:p.functions)if(fn.exported&&fn.templateName.empty()){publicType(fn.result,fn.span);for(const auto &param:fn.params)publicType(param.type,param.span);}
    std::set<std::string> operations,routes;
    auto apiWire=[&](const Type &type,Span span){
      auto schema=wireSchema(p,type);auto object=schema.getAsObject();auto records=object->getObject("records");size_t nodes=0;
      auto enums=object->getObject("enums");if(json(schema,false).size()>262144||records->size()+enums->size()>1024)throw Error("E_API_LIMIT","endpoint wire schema exceeds size/record limits",span);
      std::function<void(const llvm::json::Value&,unsigned)> descriptor=[&](const auto &value,unsigned depth){if(++nodes>10000||depth>64)throw Error("E_API_LIMIT","endpoint wire schema exceeds descriptor limits",span);if(auto object=value.getAsObject()){if(auto item=object->get("list"))descriptor(*item,depth+1);if(auto item=object->get("result"))descriptor(*item,depth+1);}};
      for(const auto &[name,fields]:*records){auto array=fields.getAsArray();if(array->size()>1024)throw Error("E_API_LIMIT","endpoint record exceeds field limit",span);for(const auto &field:*array)descriptor(*field.getAsObject()->get("type"),0);}
      for(const auto &[name,cases]:*enums){auto variants=cases.getAsArray();if(variants->size()>1024)throw Error("E_API_LIMIT","endpoint enum exceeds variant limit",span);for(const auto &variant:*variants){auto fields=variant.getAsObject()->getArray("fields");if(fields->size()>1024)throw Error("E_API_LIMIT","endpoint enum payload exceeds field limit",span);for(const auto &field:*fields)descriptor(*field.getAsObject()->get("type"),0);}}
      descriptor(*object->get("root"),0);
    };
    for(const auto &endpoint:p.endpoints){
      auto local=endpoint.localName.empty()?endpoint.name:endpoint.localName;
      if(!operations.insert(local).second||!names.insert(endpoint.name).second)throw Error("E_API_NAME","endpoint operation names must be unique across the API and distinct from local definitions",endpoint.span);
      if(endpoint.method!="GET"&&endpoint.method!="POST"&&endpoint.method!="PUT"&&endpoint.method!="PATCH"&&endpoint.method!="DELETE")throw Error("E_API_METHOD","endpoint method must be GET, POST, PUT, PATCH or DELETE",endpoint.span);
      auto path=endpoint.path;
      if(!path.starts_with("/api/")||path.size()<=5||path.size()>256||path.find("//")!=std::string::npos||path.find("/../")!=std::string::npos||path.ends_with("/..")||path.find("/./")!=std::string::npos||path.ends_with("/.")||!std::all_of(path.begin(),path.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='_'||c=='-'||c=='.';}))throw Error("E_API_PATH","endpoint requires a normalized literal /api/ path of at most 256 ASCII bytes",endpoint.span);
      if(!routes.insert(endpoint.method+" "+path).second)throw Error("E_API_ROUTE","duplicate endpoint method/path",endpoint.span);
      if(endpoint.successStatus<200||endpoint.successStatus>=300||endpoint.successStatus==204||endpoint.successStatus==205)throw Error("E_API_STATUS","endpoint success status must permit a JSON body (2xx except 204/205)",endpoint.span);
      const auto &handler=p.function(endpoint.target,endpoint.span);
      if(handler.realm!="server"||handler.test||!handler.typeParameters.empty()||handler.params.empty()||handler.params.size()>2||handler.params[0].type!=Type::record("std::api::Context")||handler.result.kind!=Type::Result)throw Error("E_API_SIGNATURE","endpoint handler must be a concrete server fn(Context[, Input]) -> result<Output>",endpoint.span);
      if(endpoint.method=="GET"&&handler.params.size()!=1)throw Error("E_API_SIGNATURE","GET endpoints have context only; query/body input is not implicit",endpoint.span);
      const auto &context=p.structure("std::api::Context");
      if(context.fields.size()!=2||context.fields[0].name!="user"||context.fields[0].type!=Type::Str||context.fields[1].name!="request_id"||context.fields[1].type!=Type::Str)throw Error("E_API_SIGNATURE","incompatible std::api::Context",endpoint.span);
      publicType(handler.result,endpoint.span);
      if(handler.params.size()==2){publicType(handler.params[1].type,endpoint.span);apiWire(handler.params[1].type,endpoint.span);}
      apiWire(handler.result,endpoint.span);
    }
  }
};
llvm::json::Array blockJSON(const std::vector<S> &body);
llvm::json::Value exprJSON(E e) {
  if(!e)return nullptr;
  llvm::json::Array args;for(auto a:e->args)args.push_back(exprJSON(a));
  llvm::json::Object result{{"kind",int64_t(e->kind)},{"operator",e->text},{"value",e->number},{"type",typeName(e->type)},{"args",std::move(args)}};
  if(!e->traitContract.empty()){result["trait_contract"]=e->traitContract;result["implementation"]=e->implementation;llvm::json::Array types;for(const auto &type:e->traitArguments)types.push_back(typeName(type));result["trait_arguments"]=std::move(types);}
  if(e->contractPure)result["contract_pure"]=true;
  if(e->kind==Expr::Lambda)result["lambda"]=canonical(*e->lambda);
  if(e->kind==Expr::Match){llvm::json::Array arms;for(auto arm:e->arms)arms.push_back(llvm::json::Object{{"pattern",canonicalPattern(arm->pattern)},{"guard",int64_t(arm->guard)},{"value",int64_t(arm->value)},{"body",blockJSON(arm->body)}});result["arms"]=std::move(arms);result["statement"]=e->statementMatch;}return result;
}
llvm::json::Array blockJSON(const std::vector<S> &body) {
  llvm::json::Array out;
  for(auto s:body){llvm::json::Object item{{"kind",int64_t(s->kind)},{"name",s->name},{"type",typeName(s->type)},{"expression",exprJSON(s->expr)},{"body",blockJSON(s->body)},{"else",blockJSON(s->alternative)}};
    if(s->kind==Stmt::Try||s->kind==Stmt::CatchClause)item["catch_message"]=s->catchMessage;
    if(s->kind==Stmt::TypedThrow||s->kind==Stmt::CatchClause)item["payload_type_key"]=s->errorTypeKey;
    out.push_back(std::move(item));}
  return out;
}
}
namespace {
void sourceUTF8(const std::string &source,const std::string &path,const std::string &kind,const std::string &sourceLanguage=languageVersion){
  try{nexrt::unicodeOffsets(source,false);}catch(const nexrt::DataError &error){
    Span span;span.begin=span.end=error.offset;span.file=path;
    for(size_t i=0;i<error.offset;++i){if(source[i]=='\n'){++span.line;span.column=1;}else ++span.column;}
    Error diagnostic(error.code,error.message,span);attachFrontendDiagnostic(diagnostic,{{path,source}},path,kind,"parse",true,sourceLanguage);throw diagnostic;
  }
}
}
Program parseVersioned(std::string source,std::string path,SourceLanguage language,bool editorNames,bool editorDetails){
  switch(language){
  case SourceLanguage::Language018:break;
  case SourceLanguage::Tasks019:case SourceLanguage::TaskFiles020:case SourceLanguage::OwnedResources021:case SourceLanguage::TaskForeign022:case SourceLanguage::TaskWrites023:case SourceLanguage::TaskStreams024:case SourceLanguage::SourceExceptions025:case SourceLanguage::ExceptionHandlers026:case SourceLanguage::TypedErrors027:case SourceLanguage::Contracts028:case SourceLanguage::Contracts029:case SourceLanguage::References030:break;
  default:throw Error("E_LANGUAGE_VERSION","unknown source language selected for parsing");
  }
  sourceUTF8(source,path,"unit",programLanguage(language));
  auto p=Parser(std::move(source),std::move(path),0,"unit",editorNames,editorDetails,language!=SourceLanguage::Language018,language==SourceLanguage::OwnedResources021||language==SourceLanguage::TaskForeign022||language==SourceLanguage::TaskWrites023||language==SourceLanguage::TaskStreams024||isPublicSourceExceptionLanguage(language),isPublicSourceExceptionLanguage(language),language==SourceLanguage::ExceptionHandlers026||isTypedSourceErrorLanguage(language),isTypedSourceErrorLanguage(language),isContractsLanguage(language),language==SourceLanguage::Contracts029||language==SourceLanguage::References030,programLanguage(language),language==SourceLanguage::References030).run();
  p.sourceLanguage=language;return p;
}
Program parseSourceExceptionsPrototype(std::string source,std::string path){
  sourceUTF8(source,path,"unit");return Parser(std::move(source),std::move(path),0,"unit",false,false,false,false,true).run();
}
Program parseSourceExceptionTasksPrototype(std::string source,std::string path){
  sourceUTF8(source,path,"unit");return Parser(std::move(source),std::move(path),0,"unit",false,false,true,false,true).run();
}
Program parse(std::string source,std::string path,bool editorNames,bool editorDetails){return parseVersioned(std::move(source),std::move(path),currentSourceLanguage,editorNames,editorDetails);}
Program detail::parseManagedReferenceUnit(std::string source,std::string path){
  const auto language=SourceLanguage::ManagedReferencesPrototype;sourceUTF8(source,path,"unit",programLanguage(language));
  auto p=Parser(std::move(source),std::move(path),0,"unit",false,false,false,false,true,true,true,true,true,programLanguage(language),true).run();
  p.sourceLanguage=language;
  if(!p.endpoints.empty())throw Error("E_CELL_STAGE","private reference candidate has no endpoint execution contract");
  return p;
}
Program parseManagedReferencesPrototype(std::string source,std::string path){
  auto p=detail::parseManagedReferenceUnit(std::move(source),std::move(path));
  if(!p.imports.empty())throw Error("E_CELL_STAGE","single-unit private reference parsing rejects imports; use the private bundle loader");
  bindManagedReferencePrototypeTypes(p);
  return p;
}
SourceFormatHints sourceFormatHints(const std::string &source,const std::string &file,SourceLanguage language){
  sourceUTF8(source,file,"unit");SourceFormatHints hints;
  Program version;version.sourceLanguage=language;
  Parser parser(source,file,0,"unit",false,false,true,true,true,true,true,true,
    language==SourceLanguage::Contracts029||language==SourceLanguage::References030,programLanguage(version),language==SourceLanguage::References030);
  parser.formatting(hints);(void)parser.run();return hints;
}
Program parseLegacy018(std::string source,std::string path,bool names,bool details){sourceUTF8(source,path,"unit");return Parser(std::move(source),std::move(path),0,"unit",names,details,false).run();}
Program parseTaskPrototype(std::string source,std::string path,bool names,bool details){sourceUTF8(source,path,"unit");return Parser(std::move(source),std::move(path),0,"unit",names,details,true).run();}
std::vector<SourceToken> sourceTokens(const std::string &source,const std::string &file){
  sourceUTF8(source,file,"unit");Lexer lexer(source,file);std::vector<SourceToken> result;
  for(;;){auto token=lexer.next();if(token.kind==Token::End)break;
    if(result.size()>=1000000)throw Error("E_ANALYSIS_LIMIT","editor source exceeds one million tokens");
    result.push_back({std::move(token.text),std::move(token.span),token.kind==Token::Id});}
  return result;
}
void check(Program &p){
  try{Checker(p).run();if(isPublicTaskLanguage(p)&&std::any_of(p.functions.begin(),p.functions.end(),[](const auto &fn){return fn.effects.contains("task");}))(void)analyzeTaskLifetimes(p);}catch(Error &error){
    std::map<std::string,std::string> sources;
    for(const auto &[key,unit]:p.units)sources[key]=unit.source;
    if(sources.empty())sources[p.path]=p.source;
    attachFrontendDiagnostic(error,sources,p.units.empty()?p.path:p.entryUnit,p.units.empty()?"unit":"project","check",true,programLanguage(p));throw;
  }
}
Type checkExpression(Program &p,const std::string &function,E expression,const std::map<std::string,Type> &locals){return Checker(p).watch(function,expression,locals);}
Type parseTypeVersioned(std::string source,SourceLanguage language){sourceUTF8(source,"<debug-type>","type",programLanguage(language));return Parser(std::move(source),"<debug-type>",0,"type",false,false,true,false,isPublicSourceExceptionLanguage(language),language==SourceLanguage::ExceptionHandlers026||isTypedSourceErrorLanguage(language),isTypedSourceErrorLanguage(language),isContractsLanguage(language),language==SourceLanguage::Contracts029||language==SourceLanguage::References030,programLanguage(language),language==SourceLanguage::References030).typeOnly();}
Type parseType(std::string source){return parseTypeVersioned(std::move(source),currentSourceLanguage);}
E parseExpressionVersioned(std::string source,std::string path,unsigned maxTokens,SourceLanguage language){sourceUTF8(source,path,"expression",programLanguage(language));return Parser(std::move(source),std::move(path),maxTokens,"expression",false,false,true,false,isPublicSourceExceptionLanguage(language),language==SourceLanguage::ExceptionHandlers026||isTypedSourceErrorLanguage(language),isTypedSourceErrorLanguage(language),isContractsLanguage(language),language==SourceLanguage::Contracts029||language==SourceLanguage::References030,programLanguage(language),language==SourceLanguage::References030).expressionOnly();}
E parseExpression(std::string source,std::string path,unsigned maxTokens){return parseExpressionVersioned(std::move(source),std::move(path),maxTokens,currentSourceLanguage);}
E parseSourceExceptionWatchPrototype(std::string source,std::string path,unsigned maxTokens){sourceUTF8(source,path,"expression");return Parser(std::move(source),std::move(path),maxTokens,"expression",false,false,true,false,true).expressionOnly();}
S parseStatement(std::string source,std::string path,unsigned maxTokens){sourceUTF8(source,path,"statement");return Parser(std::move(source),std::move(path),maxTokens,"statement",false,false,true,false,true,true,true,true,true,languageVersion,true).statementOnly();}
P parsePattern(std::string source,std::string path,unsigned maxTokens){sourceUTF8(source,path,"pattern");return Parser(std::move(source),std::move(path),maxTokens,"pattern",false,false,true,false,true,true,true,true,true,languageVersion,true).patternOnly();}
llvm::json::Array canonicalKinds(const std::vector<std::string> &names,const std::vector<unsigned> &kinds){llvm::json::Array result;for(size_t i=0;i<names.size();++i)result.push_back(int64_t(i<kinds.size()?kinds[i]:0));return result;}
llvm::json::Value canonical(const Function &f) {
  llvm::json::Array params,effects;
  for(const auto &p:f.params)params.push_back(llvm::json::Object{{"name",p.name},{"type",typeName(p.type)}});
  for(const auto &e:f.effects)effects.push_back(e);
  llvm::json::Array generic,arguments;for(const auto &parameter:f.typeParameters)generic.push_back(parameter);for(const auto &argument:f.typeArguments)arguments.push_back(typeName(argument));
  llvm::json::Object result{{"format","nex.function/13"},{"name",f.name},{"owner",f.owner},{"public",f.exported},{"realm",f.realm},{"parameters",std::move(params)},{"result",typeName(f.result)},{"effects",std::move(effects)},{"test",f.test},{"type_parameters",std::move(generic)},{"type_bounds",canonicalBounds(f.typeParameters,f.typeBounds)},{"template",f.templateName},{"type_arguments",std::move(arguments)},{"body",blockJSON(f.body)}};
  if(std::any_of(f.typeDefaults.begin(),f.typeDefaults.end(),[](const Type &value){return value!=Type::Unknown;})){llvm::json::Array defaults;for(const auto &value:f.typeDefaults)defaults.push_back(value==Type::Unknown?"":typeName(value));result["type_defaults"]=std::move(defaults);}
  if(!f.sourceContractOrigin.empty()||f.sourceRequires||f.sourceEnsures){
    result["format"]="nex.function/14";
    result["source_contract"]=llvm::json::Object{{"origin",f.sourceContractOrigin},{"requires",f.sourceRequires},{"ensures",f.sourceEnsures}};
  }
  result["type_parameter_kinds"]=canonicalKinds(f.typeParameters,f.typeArities);if(f.traitSignature)result["trait_owner"]=f.traitOwner;
  if(f.foreign)result["foreign"]=llvm::json::Object{{"library",f.foreign->library},{"export",f.foreign->symbol},{"manifest_sha256",f.foreign->manifest}};
  if(f.closure){llvm::json::Array captures;for(const auto &capture:f.captures)captures.push_back(llvm::json::Object{{"name",capture.name},{"type",typeName(capture.type)}});result["closure_owner"]=f.closureOwner;result["captures"]=std::move(captures);}return result;
}
llvm::json::Value canonical(const Structure &s) {
  llvm::json::Array generic,arguments;for(const auto &parameter:s.typeParameters)generic.push_back(parameter);for(const auto &argument:s.typeArguments)arguments.push_back(typeName(argument));
  llvm::json::Object result{{"format",s.opaqueResource?"nex.resource/1":s.enumeration?"nex.enum/4":"nex.structure/5"},{"name",s.name},{"owner",s.owner},{"public",s.exported},{"type_parameters",std::move(generic)},{"type_bounds",canonicalBounds(s.typeParameters,s.typeBounds)},{"template",s.templateName},{"type_arguments",std::move(arguments)}};
  if(std::any_of(s.typeDefaults.begin(),s.typeDefaults.end(),[](const Type &value){return value!=Type::Unknown;})){llvm::json::Array defaults;for(const auto &value:s.typeDefaults)defaults.push_back(value==Type::Unknown?"":typeName(value));result["type_defaults"]=std::move(defaults);}
  result["type_parameter_kinds"]=canonicalKinds(s.typeParameters,s.typeArities);
  if(s.enumeration){llvm::json::Array variants;for(const auto &variant:s.variants){llvm::json::Array fields;for(const auto &field:variant.fields)fields.push_back(llvm::json::Object{{"name",field.name},{"type",typeName(field.type)}});variants.push_back(llvm::json::Object{{"name",variant.name},{"fields",std::move(fields)}});}result["variants"]=std::move(variants);}
  else{llvm::json::Array fields;for(const auto &f:s.fields)fields.push_back(llvm::json::Object{{"name",f.name},{"type",typeName(f.type)}});result["fields"]=std::move(fields);}return result;
}
llvm::json::Value canonical(const Endpoint &endpoint){
  return llvm::json::Object{{"format","nex.endpoint/1"},{"name",endpoint.name},{"method",endpoint.method},{"path",endpoint.path},{"success_status",endpoint.successStatus},{"handler",endpoint.target}};
}
llvm::json::Value canonical(const Trait &value){
  llvm::json::Object items,methods;for(const auto &[name,bounds]:value.associated){llvm::json::Array values;for(const auto &bound:bounds)values.push_back(bound);items[name]=std::move(values);}for(const auto &method:value.methods)methods[method.name]=canonical(method);
  return llvm::json::Object{{"format","nex.trait/1"},{"name",value.name},{"owner",value.owner},{"public",value.exported},{"self_kind",int64_t(value.selfArity)},{"associated_types",std::move(items)},{"methods",std::move(methods)}};
}
llvm::json::Value canonical(const Implementation &value){
  llvm::json::Object aliases,methods;for(const auto &[name,type]:value.associated)aliases[name]=typeName(type);for(const auto &[name,method]:value.methods){llvm::json::Array types;for(const auto &type:method.typeArguments)types.push_back(typeName(type));methods[name]=llvm::json::Object{{"target",method.target},{"type_arguments",std::move(types)}};}
  llvm::json::Array parameters;for(const auto &name:value.typeParameters)parameters.push_back(name);
  return llvm::json::Object{{"format","nex.implementation/1"},{"name",value.name},{"owner",value.owner},{"public",value.exported},{"trait",value.trait},{"self",typeName(value.self)},{"type_parameters",std::move(parameters)},{"type_parameter_kinds",canonicalKinds(value.typeParameters,value.typeArities)},{"type_bounds",canonicalBounds(value.typeParameters,value.typeBounds)},{"associated_types",std::move(aliases)},{"methods",std::move(methods)}};
}
std::string revision(const Program &p) {
  rejectUnarchivedTasks(p,"revision storage");
  std::map<std::string,std::string> ordered;
  for(const auto &f:p.functions)if(f.templateName.empty()&&!f.closure&&!f.traitSignature)ordered[f.name]=json(canonical(f),false);
  llvm::json::Object functions;for(const auto &[name,text]:ordered)functions[name]=text;
  llvm::json::Object structures;for(const auto &s:p.structures)if(s.templateName.empty())structures[s.name]=canonical(s);
  llvm::json::Object modules;
  for(const auto &[key,unit]:p.units){std::set<std::string> targets;for(const auto &import:unit.imports)targets.insert(p.units.at(import.target).module);llvm::json::Array deps;for(const auto &target:targets)deps.push_back(target);modules[unit.module]=std::move(deps);}
  llvm::json::Object endpoints;for(const auto &endpoint:p.endpoints)endpoints[endpoint.name]=canonical(endpoint);
  llvm::json::Object traits,implementations;for(const auto &value:p.traits)traits[value.name]=canonical(value);for(const auto &value:p.implementations)implementations[value.name]=canonical(value);
  return hash(json(llvm::json::Object{{"format",p.sourceLanguage==SourceLanguage::References030?"nex.program/18":p.sourceLanguage==SourceLanguage::Contracts029?"nex.program/17":p.sourceLanguage==SourceLanguage::Contracts028?"nex.program/16":p.sourceLanguage==SourceLanguage::TypedErrors027?"nex.program/15":"nex.program/14"},{"language",programLanguage(p)},{"module",p.module},{"functions",std::move(functions)},{"structures",std::move(structures)},{"modules",std::move(modules)},{"endpoints",std::move(endpoints)},{"traits",std::move(traits)},{"implementations",std::move(implementations)}},false));
}
llvm::json::Value describe() {
  auto result=llvm::json::Object{
    {"schema","nex.language/1"},{"version",languageVersion},{"development_language_version",developmentLanguageVersion},
    {"project_languages",llvm::json::Array{languageVersion}},
    {"archived_project_languages",llvm::json::Array{"0.28","0.29"}},
    {"language_versions",llvm::json::Array{"0.18","0.19","0.20","0.21","0.22","0.23","0.24","0.25","0.26","0.27","0.28","0.29","0.30"}},
    {"standard_library",standardLibraryCapability()},
    {"managed_references",managedReferencesCapability()},
    {"ieee_numeric_kernel",llvm::json::Object{{"introduced_toolchain","0.267.0"},
      {"status","internal_runtime_kernel"},{"public_source_enabled",false},
      {"guide","docs/ieee-numeric.md"},{"header","runtime/nex_ieee.h"},
      {"test","tests/ieee_numeric.py"},{"formats",llvm::json::Array{"binary32","binary64"}},
      {"rounding","nearest ties-to-even, gradual underflow, one rounding per operation"},
      {"NaN","raw bit admission preserves payload; arithmetic/conversion results use canonical quiet NaN"},
      {"signed_zero",true},{"infinities",true},{"Java_integral_casts",true},
      {"caller_environment","saved and restored; ordinary finite f64 unchanged"},
      {"pending",llvm::json::Array{"source types and checked operations","reference/native/TypeScript integration",
        "wire/debugger/ABI contracts","versioned migration","SDK/platform qualification"}}}},
    {"source_formatting",sourceFormattingCapability()},
    {"api_documentation",llvm::json::Object{
      {"schema","nex.documentation/1"},{"command","nex doc"},{"guide","docs/nexdoc.md"},
      {"comment_prefix","///"},{"formats",llvm::json::Array{"markdown","json"}},
      {"subjects",llvm::json::Array{"project","stdlib"}},
      {"tags",llvm::json::Array{"param","returns","error","example","see","deprecated"}},
      {"public_only",true},{"reads_archived_revisions",true},{"changes_semantic_revision",false}}},
    {"cli_interface",cliCapability()},
    {"list_construction",listBuildCapability()},
    {"text_construction",textBuildCapability()},
    {"bytes_construction",bytesBuildCapability()},
    {"diagnostic_fixes",llvm::json::Object{{"schema","nex.fix/1"},{"command","nex fix [FILE] [--all] [--apply] [--json]"},{"guide","docs/fixes.md"},{"codes",llvm::json::Array{"E_NAME","E_FIELD","E_UNUSED_RESULT","E_UNUSED_VALUE"}},{"unique_only",true},{"batch_limit",16},{"preview_checked",true},{"compiler_recheck",true},{"rollback_on_rejection",true},{"source_edit_only",true},{"pending",llvm::json::Array{"effect/type/arity fixes","editor application protocol"}}}},
    {"effect_parameters",llvm::json::Object{{"schema","nex.effect-parameters/1"},{"syntax","fn f<T,U>(..., cb: fn(T)->U !{?E}) -> U !{?E}"},{"introduced_toolchain","0.180.0"},{"inference","effect set of every callable argument"},{"caller_requirement","the caller must declare the inferred effect set"},{"scope","direct calls, function-type contexts and returned function types"},{"returned_function_types",true},{"returned_function_toolchain","0.184.0"},{"function_values",true},{"function_value_toolchain","0.181.0"},{"explicit_effect_witnesses",true},{"witness_syntax","f<T,U>!{io}(...)"},{"witness_toolchain","0.182.0"},{"explicit_effect_witnesses",true},{"higher_rank",false},{"pending",llvm::json::Array{"higher-rank effects","language-version migration"}}}},
    {"bench",llvm::json::Object{{"schema","nex.bench/1"},{"command","nex bench [FILE] --kind runtime --repetitions N --warmup N --baseline FILE --json"},{"guide","docs/bench.md"},{"modes",llvm::json::Array{"runtime"}},{"default_profile","release"},{"default_repetitions",int64_t(5)},{"default_warmup",int64_t(1)},{"maximum_repetitions",int64_t(1000)},{"maximum_warmup",int64_t(1000)},{"measurement","process wall time including native executable start, captured stdout/stderr and process exit"},{"baseline","earlier nex.bench/1 median_seconds; reports delta_seconds and ratio"},{"does_not_replace","profiling, cold/warm/edit build timing, platform or SDK acceptance"},{"pending",llvm::json::Array{"cold/warm/edit build modes","cross-host normalization and statistical significance","GPU/device timing"}}}},
    {"gpu_codegen",llvm::json::Object{{"status","development_checked_scalar_Metal_source"},{"introduced_toolchain","0.165.0"},{"command","nex emit --kind metal --entry NAME --input-layout rows|columns -o FILE --json"},{"guide","docs/gpu-codegen.md"},{"guide_kind","gpu"},{"schema","nex.metal-emission/1"},{"schema_file","llm/metal-emission.schema.json"},{"source_support",true},{"language",languageVersion},{"language_migration_required",false},{"backend","Metal Shading Language"},{"input","checked compiler AST; no second source parser"},{"reachable_functions_only",true},{"source_types",llvm::json::Array{"i64","bool","unit"}},{"root_parameter_types",llvm::json::Array{"i64","bool"}},{"realm","shared"},{"effects",llvm::json::Array{}},{"input_layouts",llvm::json::Array{"rows","columns"}},{"maximum_root_arguments",int64_t(8)},{"maximum_reachable_functions",int64_t(128)},{"maximum_call_depth",int64_t(128)},{"maximum_source_bytes",int64_t(16777216)},{"maximum_dispatch_lanes",int64_t(32768)},{"maximum_lane_steps",int64_t(65536)},{"maximum_total_lane_steps",int64_t(16777216)},{"kernel","nex_generated_map"},{"checked_i64",true},{"left_to_right_evaluation",true},{"short_circuiting",true},{"source_contracts",true},{"function_source_map",true},{"driver_required_for_emission",false},{"device_execution",false},{"GPU_debugging",false},{"GPU_profiling",false},{"owned_provider",llvm::json::Object{{"status","experimental_operator_preparation"},{"preparation","tools/owned-metal-codegen/prepare.py"},{"verification","tools/owned-metal-codegen/verify.py"},{"numerical_verification","tools/owned-metal-codegen/numerics.py"},{"fatal_verification","tools/owned-metal-codegen/traps.py"},{"fault_verification","tools/owned-metal-codegen/faults.py"},{"log_verification","tools/owned-metal-codegen/logs.py"},{"transport_verification","tools/owned-metal-codegen/transport_faults.py"},{"native_build_hosts",llvm::json::Array{"macOS"}},{"source_check_cross_platform",true},{"source_check_option","--check-sdk"},{"input_layout","columns"},{"requires_explicit_foreign_catalogue",true},{"source_task_bridge",true},{"installed_hardware_acceptance",false}}},{"dispatch_boundary","trusted bounded host with explicit device and buffer authority"},{"diagnostic_codes",llvm::json::Array{"E_GPU_TYPE","E_GPU_REALM","E_GPU_RECURSION","E_GPU_LIMIT","E_GPU_UNSUPPORTED"}},{"pending",llvm::json::Array{"matching full compiler regression and installed SDK qualification","GPU operation debugging and physical profiling","additional types, control flow and backends","unknown vendor completion recovery"}},{"cuda",llvm::json::Object{{"status","development_checked_scalar_CUDA_source"},{"introduced_toolchain","0.165.0"},{"command","nex emit --kind cuda --entry NAME --input-layout rows|columns -o FILE --json"},{"guide","docs/gpu-codegen.md"},{"guide_kind","gpu"},{"schema","nex.cuda-emission/1"},{"schema_file","llm/cuda-emission.schema.json"},{"source_support",true},{"language",languageVersion},{"language_migration_required",false},{"backend","CUDA C++20"},{"input","checked compiler AST; no second source parser"},{"reachable_functions_only",true},{"source_types",llvm::json::Array{"i64","f64","bool","unit","str","fixed record","fixed enum","result<T>","bounded list<T>","bounded bytes"}},{"root_parameter_types",llvm::json::Array{"i64","f64","bool","bounded str","fixed record","fixed enum","result<T>","bounded list<T>","bounded bytes"}},{"realm","shared"},{"effects",llvm::json::Array{}},{"input_layouts",llvm::json::Array{"rows","columns"}},{"maximum_root_arguments",int64_t(8)},{"maximum_reachable_functions",int64_t(128)},{"maximum_call_depth",int64_t(128)},{"maximum_source_bytes",int64_t(16777216)},{"maximum_dispatch_lanes",int64_t(32768)},{"maximum_lane_steps",int64_t(65536)},{"maximum_total_lane_steps",int64_t(16777216)},{"kernel","nex_generated_cuda_map"},{"word_bytes",int64_t(8)},{"checked_i64",true},{"finite_f64",true},{"rounding","nearest_ties_even"},{"positive_zero_normalized",true},{"nonfinite_status",int64_t(7)},{"scalar_match_with_guards",true},{"left_to_right_evaluation",true},{"short_circuiting",true},{"source_contracts",true},{"function_source_map",true},{"driver_required_for_emission",false},{"device_execution",false},{"GPU_debugging",false},{"GPU_profiling",false},{"dispatch_boundary","trusted bounded host with explicit device and buffer authority"},{"diagnostic_codes",llvm::json::Array{"E_GPU_TYPE","E_GPU_REALM","E_GPU_RECURSION","E_GPU_LIMIT","E_GPU_UNSUPPORTED"}},{"pending",llvm::json::Array{"matching full compiler and portable SDK qualification","current owned CUDA provider NVIDIA execution and lifecycle acceptance","physical f64 and current generated-provider Compute Sanitizer acceptance","GPU operation debugging and physical profiling","remaining GPU pure operations and general GPU/NPU compilation"}},{"owned_provider",llvm::json::Object{{"status","experimental_operator_preparation"},{"preparation","tools/owned-cuda-codegen/prepare.py"},{"verification","tools/owned-cuda-codegen/verify.py"},{"memcheck","tools/owned-cuda-codegen/memcheck.py"},{"native_build_hosts",llvm::json::Array{"Windows","Linux"}},{"source_check_cross_platform",true},{"source_check_option","--source-only"},{"public_emitter_default",true},{"input_layout","columns"},{"requires_explicit_foreign_catalogue",true},{"source_task_bridge",true},{"checked_exports",int64_t(11)},{"f64_transport",true},{"installed_hardware_acceptance",false},{"fixed_value_columns",true},{"maximum_column_bytes_per_FFI_call",int64_t(262144)},{"large_columns","split before FFI; original call budgets preserved"}}},{"schemas",llvm::json::Array{"nex.cuda-emission/1","nex.cuda-emission/2","nex.cuda-emission/3","nex.cuda-emission/4","nex.cuda-emission/5"}},{"schema_selection","version1 scalar; version2 fixed values/text IDs; version3 bounded lists; version4 bounded bytes; version5 explicit UTF8 text"},{"dynamic_text",llvm::json::Object{{"schema","nex.cuda-values/4"},{"emission_schema","nex.cuda-emission/5"},{"capacity_option","--text-capacity"},{"minimum_capacity",int64_t(1)},{"maximum_capacity",int64_t(32760)},{"explicit_enable",true},{"maximum_words",int64_t(4096)},{"strict_UTF8",true},{"NUL_allowed",true},{"Unicode_scalar_indices",true},{"length_units","UTF-8 octets in wire; Unicode scalars in source"},{"octets_per_word",int64_t(8)},{"result_failure_status",int64_t(15)},{"index_status",int64_t(16)},{"slice_status",int64_t(17)},{"capacity_status",int64_t(18)},{"diagnostic_buffer","two canonical text values per lane; zero unless Result unwrap fails"},{"diagnostic_batch_bytes",int64_t(262144)},{"formatting",llvm::json::Object{{"finite_f64","shortest scientific, nearest ties to even"},{"algorithm","Dragonbox1.1.3 binary64 specialization"},{"cache_bytes",int64_t(9904)},{"float_digits_max",int64_t(17)},{"aggregate_order","source declaration order; active enum/Result payload only"},{"nested_strings","JSON quotes and lowercase control escapes"},{"bytes","quoted canonical base64"},{"dynamic_allocation",false},{"capacity_status",int64_t(18)}}},{"immutable",true},{"operations",llvm::json::Array{"literal","index","slice","len","concatenate","equal","match","utf8_bytes","decode_utf8","encode_base64","decode_base64","str(i64)","str(bool)","dynamic Result code/message","str(f64)","str(str)","str(bytes)","str(list<T>)","str(record)","str(enum)","str(result<T>)"}},{"source_result_relay",llvm::json::Object{{"transport","per-dispatch managed enum"},{"source_unwrap_after_cleanup",true},{"C_host_trap_text_envelope_used",false},{"session_global_error_slot",false},{"rendering","ordinary source diagnostic bounds and formatting"}}},{"fatal_host_relay",llvm::json::Object{{"scope","host/device faults only"},{"maximum_message_bytes",int64_t(2048)},{"NUL_allowed",false}}},{"pending",llvm::json::Array{"matching physical GPU and immutable SDK qualification"}}}},{"bounded_bytes",llvm::json::Object{{"schema","nex.cuda-values/3"},{"emission_schema","nex.cuda-emission/4"},{"capacity_option","--byte-capacity"},{"default_capacity",int64_t(256)},{"maximum_capacity",int64_t(32760)},{"maximum_words",int64_t(4096)},{"maximum_words_without_containers",int64_t(64)},{"length_offset",int64_t(0)},{"elements_offset",int64_t(1)},{"octets_per_word",int64_t(8)},{"octet_order","least_significant_first"},{"immutable",true},{"index_status",int64_t(11)},{"slice_status",int64_t(12)},{"range_status",int64_t(13)},{"capacity_status",int64_t(14)},{"source_language_changed",false},{"operations",llvm::json::Array{"bytes(list<i64>)","len","index","slice","push","set","concatenate","equal","utf8_bytes(bounded text)","decode_base64(bounded text)"}},{"pending",llvm::json::Array{"dynamic text/codecs require --text-capacity","matching physical GPU and immutable SDK qualification"}}}},{"bounded_lists",llvm::json::Object{{"schema","nex.cuda-values/2"},{"emission_schema","nex.cuda-emission/3"},{"capacity_option","--list-capacity"},{"default_capacity",int64_t(32)},{"maximum_capacity",int64_t(1024)},{"maximum_words",int64_t(4096)},{"maximum_words_without_lists",int64_t(64)},{"length_offset",int64_t(0)},{"elements_offset",int64_t(1)},{"immutable",true},{"bounds_status",int64_t(9)},{"capacity_status",int64_t(10)},{"source_language_changed",false},{"operations",llvm::json::Array{"literal","index","len","push","set","concatenate","equal","exact match"}}}},{"fixed_values",llvm::json::Object{{"schema","nex.cuda-values/1"},{"word_bytes",int64_t(8)},{"maximum_words",int64_t(64)},{"maximum_depth",int64_t(32)},{"maximum_aggregate_types",int64_t(128)},{"inactive_words_zero",true},{"result_ok_tag",int64_t(1)},{"result_error_tag",int64_t(0)},{"result_propagation",true},{"float_to_i64_result",true},{"exact_Result_unwrap_diagnostic",true},{"maximum_text_entries",int64_t(1024)},{"maximum_text_bytes",int64_t(65536)},{"maximum_text_entry_bytes",int64_t(1023)},{"text_NUL_allowed",false},{"text_values","references to reachable bounded UTF-8 literals; no dynamic allocation"},{"ordinary_source_language_semantics_changed",false}}}}}}},
    {"opencl_codegen",llvm::json::Object{{"schema","nex.opencl-emission/1"},{"introduced_toolchain","0.185.0"},{"f64",true},{"backend","OpenCL C 1.2"},{"command","nex emit --kind opencl --entry NAME --input-layout rows|columns -o FILE --json"},{"guide","docs/gpu-codegen.md"},{"guide_kind","gpu"},{"schema_file","llm/opencl-emission.schema.json"},{"source_support",true},{"language",languageVersion},{"language_migration_required",false},{"input_layouts",llvm::json::Array{"rows","columns"}},{"source_types",llvm::json::Array{"i64","f64","bool","unit"}},{"root_parameter_types",llvm::json::Array{"i64","f64","bool"}},{"realm","shared"},{"effects",llvm::json::Array{}},{"kernel","nex_generated_map"},{"checked_i64",true},{"left_to_right_evaluation",true},{"short_circuiting",true},{"function_source_map",true},{"driver_required_for_emission",false},{"device_execution",false},{"diagnostic_codes",llvm::json::Array{"E_GPU_TYPE","E_GPU_REALM","E_GPU_RECURSION","E_GPU_LIMIT","E_GPU_UNSUPPORTED"}},{"pending",llvm::json::Array{"device dispatch and physical Mali/NPU acceptance","bounded lists/bytes/text","additional control flow"}}}},
    {"source_exceptions",llvm::json::Object{{"status","public026_handler_development"},{"source_language",languageVersion},{"frontend",true},{"reference",true},{"retained024_parser",true},{"explicit_history_preserving_migration",true},{"native_delivery_accepted",false},{"typescript_delivery_accepted",false},{"task_ABI6_delivery_accepted",false},{"providers_delivery_accepted",false},{"SDK_delivery_accepted",false},{"guide","docs/exceptions.md"},{"guide_kind","exception"},{"payload",llvm::json::Array{"str code","str message"}},{"checked_traps_caught",false},{"filters_finally_typed_payloads",false},{"handler_filters",true},{"finally",false},{"finally_development",llvm::json::Object{{"status","resumable_native_reference_typescript"},{"frontend",true},{"reference",true},{"typescript",true},{"native",true},{"tasks",true},{"finally_return_override",true},{"result_propagation_runs_finally",true},{"fatal_traps_run_finally",false},{"retained026_identities",true},{"test_source","tests/finally.py"},{"task_test_source","tests/task_finally.py"},{"pending_outcomes_survive_suspension",true},{"cancellation_runs_user_finalizers",false},{"maximum_native_finalizer_copies",4096},{"maximum_task_finalizer_copies",4096},{"wasm",false}}},{"typed_payloads",false},{"typed_payload_development",llvm::json::Object{{"status","source027_native_provider_development"},{"source_syntax",false},{"source_language_027_enabled",false},{"reference_packet",true},{"native_packet",true},{"source027_version_selected_frontend",true},{"source027_reference_handlers",true},{"source027_ordered_handlers",true},{"source027_archiving_enabled",true},{"source027_revision_format","nex.program/15"},{"source027_graph_migration",true},{"source027_migration_entry_points",llvm::json::Array{"preflightGraphMigration","applyGraphMigration"}},{"source027_migration_guide","docs/typed-error-migration.md"},{"source027_migration_test_source","tests/typed_error_migration.py"},{"source027_migration_namespace_guard",true},{"source027_graph_snapshot_delivery",true},{"source027_graph_snapshot_development",llvm::json::Object{{"status","explicit027_graph_snapshot_development"},{"graph_schema_unchanged",true},{"retained026_revisions",true},{"all16_tables_and_local_ids",true},{"WAL_snapshot",true},{"original_sources_required",false},{"external_artifacts_included",false},{"ordinary027_CLI",false},{"source_replay","explicit loadVersionedBundle and checked native ABI7"},{"test_source","tests/typed_graph_snapshots.py"},{"guide","docs/snapshots.md"},{"guide_kind","snapshot"},{"complete_SDK_platform_acceptance",false}}},{"source027_archive_scope","explicit checked C++ API; public CLI/default remain026"},{"source027_native_lowering",true},{"source027_native_project_delivery",true},{"source027_browser_delivery",llvm::json::Object{{"status","explicit_cpp_checked_browser_delivery_development"},{"public_CLI",false},{"checked_maps",true},{"typescript_map_schema","nex.typescript-map/2"},{"web_metadata_schema","nex.web/2"},{"schema_file","llm/typed-web-delivery.schema.json"},{"retained_development_map","nex.development-typescript/027-3"},{"synchronous_pure_UI",true},{"worker_modes",llvm::json::Array{"synchronous","structured-task"}},{"worker_payloads","checked data and closures stay inside worker; wire input/output remains authority-free"},{"uncaught_worker_errors","generic E_SOURCE_EXCEPTION without payload"},{"reachable_client_shared_only",true},{"capture_replay",true},{"relocated_static_web_package",true},{"capture_directory_roots","trusted producer normalizes terminal separators; untrusted capture paths remain strict"},{"Node_reference_native_agreement",true},{"browser_engines",llvm::json::Array{"chromium","firefox","webkit"}},{"test","tests/typed_web_delivery.py"},{"browser_test","tests/typed_web_browser.py"},{"retained026_fixture","tests/fixtures/web-026-sdk149-origin.json"},{"guide","docs/typed-web-delivery.md"},{"guide_kind","typed-web-delivery"},{"installed_SDK_accepted",false},{"platform_acceptance_complete",false},{"complete_delivery_accepted",false}}},
{"source027_native_delivery",llvm::json::Object{{"status","explicit_cpp_native_project_delivery_development"},
{"public_cli",false},
{"execution_abi","0x4e45585400000007"},
{"descriptor_bytes",88},
{"abi_offset",40},
{"provider_schema","nex.native-task-provider/14"},
{"profile_provider_schema","nex.native-task-provider/15"},
{"debug_provider_schema","nex.native-task-provider/16"},
{"application_schema","nex.native-task-application/5"},
{"static_plan_schema","nex.project-static-task-linkage/5"},
{"shared_plan_schema","nex.project-task-linkage/14"},
{"profile_plan_schema","nex.project-task-linkage/15"},
{"debug_plan_schema","nex.project-task-linkage/16"},
{"provider_schema_file","llm/native-typed-error-task-provider.schema.json"},
{"plan_schema_file","llm/project-typed-error-task-linkage.schema.json"},
{"calling_mode","task-code/7"},
{"source_required",true},
{"source_static_shared_mixed",true},
{"capture_replay",true},
{"profiling",true},
{"logical_debugging_accepted",false},
{"logical_debugging_development",llvm::json::Object{{"status","explicit_cpp_checked_native_views_development"},{"LLDB",true},{"NEX_DAP",true},{"source_static_shared_mixed",true},{"synchronous_DWARF",true},{"typed_and_legacy_catch_bindings",true},{"guard_and_suspended_catch_views",true},{"original_source_files_required",false},{"captured_checked_source_required",true},{"authority_watch","bounded_diagnostic_identity_or_opaque; no IO or inferior callbacks"},{"source_language_diagnostics",true},{"stale_view_rejection",true},{"test","tests/typed_error_debugging.py"},{"accepted_installed_SDK",false},{"complete_platform_acceptance",false}}},
{"file_callable_payload_ownership",true},
{"capability_parameters_or_returns",false},
{"runtime_protocol_test","tests/typed_task_protocol.cpp"},
{"provider_protocol_test","tests/typed_provider_records.cpp"},
{"project_test","tests/typed_error_projects.py"},
{"guide","docs/typed-error-providers.md"},
{"guide_kind","typed-error-provider"},
{"installed_SDK_accepted",false},
{"platform_acceptance_complete",false},
{"complete_delivery_accepted",false}}},{"source027_native_task_lowering",true},{"source027_task_AST",true},{"source027_task_TaskIR",true},{"source027_task_typescript",true},{"source027_task_descriptor_abi","0x4e45585400002702"},{"source027_task_authority_payloads",true},{"source027_retained_task_descriptor_abi","0x4e45585400002701"},{"source027_typescript_transfer_contracts",true},{"source027_typescript_map","nex.development-typescript/027-3"},{"source027_maximum_concrete_error_alternatives",64},{"source027_native_authority_test_source","tests/source_error_authority_kernel.cpp"},{"source027_typescript_authority_test_source","tests/source_error_authority_typescript.mjs"},{"source027_provenance_test_source","tests/typed_source_authority.py"},{"source027_authority_scope","explicit C++027 selection; native/reference resource and file owners, callable captures and task capabilities; browser excludes file/FFI/server authority"},{"source027_task_test_source","tests/typed_source_tasks.py"},{"source027_native_test_source","tests/typed_source_native.py"},{"source027_typescript_lowering",true},{"source027_typescript_public_revision",false},{"source027_typescript_payloads_enumerable",false},{"source027_typescript_test_source","tests/typed_source_typescript.py"},{"source027_authority_transport",true},{"source027_test_source","tests/typed_source.cpp"},{"native_managed_roundtrip",true},{"native_kind_checked_accessors",true},{"native_legacy_representation_retained",true},{"native_roundtrip_test_source","tests/source_error_native_packet.cpp"},{"complete_concrete_type_context",true},{"type_identity_format","nex.source-error-type/1"},{"authority_granted_by_payload",false},{"source_handler_delivery_enabled",false},{"header","runtime/nex_source_error.h"},{"type_identity_implementation","src/source_errors.cpp"},{"test_source","tests/source_error_payload.cpp"},{"scheduler_test_source","tests/source_exception_task_scheduler.cpp"},{"guide","docs/typed-exceptions-design.md"},{ "guide_kind","typed-exception"},{"genuine026_origin","tests/fixtures/language-0.26-typed-origin.json"}}},{"retained025_parser",true},{"handler_migration_fixture",llvm::json::Object{{"metadata","tests/fixtures/language-0.25-handler-origin.json"},{"sql","tests/fixtures/language-0.25-handler-origin.sql"},{"origin_language","0.25"},{"origin_recomputed",true},{"all16_tables_rows_schema_IDs_preserved",true}}},{"handler_example","examples/exception-filters/main.nex"},{"handler_sdk_helper","tools/sdk_source_handlers.py"},{"handler_test_source","tests/exception_handlers.py"},{"migration_plan_cli","nex migrate --kind plan --json"},{"reviewed_candidate_cli","nex migrate --candidate FILE --expected-revision HASH --json"},{"candidate_schema","llm/migration-candidate.schema.json"},{"source_providers",llvm::json::Object{{"record_schema","nex.native-task-provider/11"},{"profile_record_schema","nex.native-task-provider/12"},{"debug_record_schema","nex.native-task-provider/13"},{"static_plan_schema","nex.project-static-task-linkage/4"},{"shared_plan_schema","nex.project-task-linkage/11"},{"profile_plan_schema","nex.project-task-linkage/12"},{"debug_plan_schema","nex.project-task-linkage/13"},{"descriptor_abi","0x4e45585400000006"},{"requirements_mask",7967},{"descriptor_bytes",88},{"abi_offset",40},{"source_required",true},{"pure_helper_continuations",true},{"ordinary_CLI",true},{"capture_replay",true},{"file_owner_cleanup",true},{"complete_delivery_accepted",false},{"guide","docs/source-exception-providers.md"},{"guide_kind","exception-provider"}}}}},
    {"source_exception_prototype",llvm::json::Object{
      {"status","private_task_consumer_instances_experiment"},
      {"source_support",false},
      {"public_language","0.24"},
      {"prototype_identity","0.25-prototype"},
      {"private_parser","parseSourceExceptionsPrototype"},
      {"guide","docs/source-exceptions-prototype.md"},
      {"guide_kind","exception-prototype"},
      {"grammar","docs/source-exceptions-prototype.ebnf"},
      {"probe","nex_source_exception_probe"},
      {"pure_io_reference",true},
      {"explicit_throw_effect",true},
      {"payload",llvm::json::Array{"str code","str message"}},
      {"lexical_catch_and_rethrow",true},
      {"Result_question_mark_changed",false},
      {"checked_traps_catchable",false},
      {"native",false},
      {"private_native_emitter","emitSourceExceptionsPrototypeMLIR"},
      {"private_native_probe","nex_source_exception_native_probe"},
      {"private_native_sequential_experiment",true},
      {"typescript",false},
      {"private_typescript_emitter","emitSourceExceptionsPrototypeTypeScript"},
      {"private_typescript_sequential_experiment",true},
      {"private_typescript_runtime","web/nex-source-exception-runtime.ts"},
      {"tasks",false},
      {"private_task_parser","parseSourceExceptionTasksPrototype"},
      {"private_task_reference_experiment",true},
      {"private_task_native",true},
      {"private_task_native_emitter","emitSourceExceptionTasksPrototypeNative"},
      {"private_task_native_probe","nex_source_exception_task_native_emit_probe"},
      {"private_task_native_guide","docs/source-exception-native-tasks.md"},
      {"private_task_native_guide_kind","exception-native-tasks"},
      {"private_task_native_descriptor_abi","0x4e45585400002501"},
      {"private_task_native_physical_workers",true},
      {"private_task_native_complete_delivery",false},
      {"private_task_native_global_resource_fatal",true},
      {"private_task_native_implicit_scope_cleanup",true},
      {"private_task_native_profile",true},
      {"private_task_native_profile_emitter","emitSourceExceptionTasksPrototypeNativeProfile"},
      {"private_task_native_profile_guide","docs/source-exception-task-control-profile.md"},
      {"private_task_native_profile_guide_kind","exception-task-control-profile"},
      {"private_task_native_profile_conformance","source_exception_task_native_profile"},
      {"private_task_native_profile_cli",false},
      {"private_task_native_debug",true},
      {"private_task_native_debug_emitter","emitSourceExceptionTasksPrototypeNativeDebug"},
      {"private_task_native_debug_guide","docs/source-exception-task-debug.md"},
      {"private_task_native_debug_guide_kind","exception-task-debug"},
      {"private_task_native_debug_conformance","source_exception_task_native_debug"},
      {"private_task_native_debug_context_schema","nex.private-task-debug/1"},
      {"private_task_native_debug_loader","nex-load-private-task-debug"},
      {"private_task_native_debug_LLDB_guide","docs/source-exception-task-lldb.md"},
      {"private_task_native_debug_LLDB_guide_kind","exception-task-lldb"},
      {"private_task_native_debug_LLDB_conformance","source_exception_task_lldb"},
      {"private_task_native_debug_expressions",true},
      {"private_task_native_debug_inspector","inspect-private-task"},
      {"private_task_native_debug_expression_protocol","nex.private-task-debug-expression/1"},
      {"private_task_native_debug_frame_capture",true},
      {"private_task_native_debug_source_context","nex.private-task-source/2"},
      {"private_task_native_debug_watch_guide","docs/source-exception-task-watch.md"},
      {"private_task_native_debug_watch_guide_kind","exception-task-watch"},
      {"private_task_native_debug_watch_conformance","source_exception_task_watch"},
      {"private_task_native_debug_source_modules",true},
      {"private_task_native_host_bridges",true},
      {"private_task_native_host_descriptor_abi","0x4e45585400002502"},
      {"private_task_native_host_effects",llvm::json::Array{"task","fs","ffi","throw"}},
      {"private_task_native_host_guide","docs/source-exception-host.md"},
      {"private_task_native_host_guide_kind","exception-host"},
      {"private_task_native_host_conformance","source_exception_host"},
      {"private_task_native_host_http",true},
      {"private_task_native_host_binary_providers",true},
      {"private_task_native_host_typescript",false},
      {"private_task_native_module_planner","planSourceExceptionTaskModules"},
      {"private_task_native_module_emitter","emitSourceExceptionTaskModule"},
      {"private_task_native_module_validator","validateSourceExceptionTaskModule"},
      {"private_task_native_module_guide","docs/source-exception-modules.md"},
      {"private_task_native_module_guide_kind","exception-modules"},
      {"private_task_native_module_conformance","source_exception_modules"},
      {"private_task_native_module_architecture_schema","llm/private-task-architecture.schema.json"},
      {"private_task_native_module_record","nex.private-task-module/1"},
      {"private_task_native_module_static",true},
      {"private_task_native_module_shared_fixed",true},
      {"private_task_native_module_callbacks",true},
      {"private_task_native_module_owned_resources",true},
      {"private_task_native_module_task_authority",true},
      {"private_task_native_module_uniform_ABI","0x4e45585400002502"},
      {"private_task_native_module_public_build",false},
      {"private_task_native_module_HTTP",true},
      {"private_task_native_module_HTTP_architecture_schema","llm/private-task-architecture-v4.schema.json"},
      {"private_task_native_module_HTTP_record","nex.private-task-module/4"},
      {"private_task_native_module_HTTP_plan","nex.private-task-modules/4"},
      {"private_task_native_module_HTTP_guide","docs/source-exception-module-http.md"},
      {"private_task_native_module_HTTP_guide_kind","exception-module-http"},
      {"private_task_native_module_HTTP_conformance","source_exception_module_http"},
      {"private_task_native_module_profile",true},
      {"private_task_native_module_profile_architecture_schema","llm/private-task-architecture-v5.schema.json"},
      {"private_task_native_module_profile_record","nex.private-task-module/5"},
      {"private_task_native_module_profile_plan","nex.private-task-modules/5"},
      {"private_task_native_module_profile_catalog","nex.private-task-profile-catalog/1"},
      {"private_task_native_module_profile_raw","nex.profile-runtime/3"},
      {"private_task_native_module_profile_guide","docs/source-exception-module-profile.md"},
      {"private_task_native_module_profile_guide_kind","exception-module-profile"},
      {"private_task_native_module_profile_conformance","source_exception_module_profile"},
      {"private_task_native_module_HTTP_profile",true},
      {"private_task_native_module_HTTP_profile_conformance","source_exception_module_http_profile"},
      {"private_task_native_module_HTTP_profile_request_ID_correlation",false},
      {"private_task_native_module_profile_public_CLI",false},
      {"private_task_native_module_logical_debug",true},
      {"private_task_native_module_debug_context_builder","sourceExceptionTaskModuleDebugContext"},
      {"private_task_native_module_debug_architecture_schema","llm/private-task-architecture-v6.schema.json"},
      {"private_task_native_module_debug_record","nex.private-task-module/6"},
      {"private_task_native_module_debug_plan","nex.private-task-modules/6"},
      {"private_task_native_module_debug_catalog","nex.private-task-debug-catalog/1"},
      {"private_task_native_module_debug_context","nex.private-task-debug/2"},
      {"private_task_native_module_debug_frame","nex.private-task-debug-frame/2"},
      {"private_task_native_module_debug_guide","docs/source-exception-module-debug.md"},
      {"private_task_native_module_debug_guide_kind","exception-module-debug"},
      {"private_task_native_module_debug_conformance","source_exception_module_debug"},
      {"private_task_native_module_debug_public_CLI",false},
      {"private_task_native_module_HTTP_logical_debug",true},
      {"private_task_native_module_HTTP_debug_conformance","source_exception_module_http_debug"},
      {"private_task_native_module_HTTP_debug_request_ID","req.request_id"},
      {"private_task_native_module_HTTP_debug_terminal_marker","nex_task_debug_completion_marker"},
      {"private_task_native_module_mixed_frontiers",true},
      {"private_task_native_module_mixed_schema","llm/private-task-architecture-v2.schema.json"},
      {"private_task_native_module_mixed_record","nex.private-task-module/2"},
      {"private_task_native_module_image_plan","nex.private-task-modules/2"},
      {"private_task_native_module_frontier_guide","docs/source-exception-frontiers.md"},
      {"private_task_native_module_frontier_guide_kind","exception-frontiers"},
      {"private_task_native_module_frontier_conformance","source_exception_frontiers"},
      {"private_task_native_module_unique_physical_image",true},
      {"private_task_native_module_consumer_trait_specializations",true},
      {"private_task_native_instance_catalogue","describeSourceExceptionTaskInstances"},
      {"private_task_native_instance_catalogue_schema","nex.private-task-instances/1"},
      {"private_task_native_instance_catalogue_template_filter",true},
      {"private_task_native_instance_catalogue_default_limit",64},
      {"private_task_native_instance_catalogue_max_limit",256},
      {"private_task_native_instance_architecture_schema","llm/private-task-architecture-v3.schema.json"},
      {"private_task_native_instance_record","nex.private-task-module/3"},
      {"private_task_native_instance_plan","nex.private-task-modules/3"},
      {"private_task_native_instance_guide","docs/source-exception-instances.md"},
      {"private_task_native_instance_guide_kind","exception-instances"},
      {"private_task_native_instance_conformance","source_exception_instances"},
      {"private_task_native_instance_private_support",true},
      {"private_task_native_instance_trait_witnesses",true},
      {"private_task_native_instance_automatic_placement",false},
      {"private_task_native_http_emitter","emitSourceExceptionTasksPrototypeNativeHttp"},
      {"private_task_native_http_guide","docs/source-exception-http.md"},
      {"private_task_native_http_guide_kind","exception-http"},
      {"private_task_native_http_conformance","source_exception_http"},
      {"private_task_native_http_host_conformance","source_exception_http_request_host"},
      {"private_task_native_http_runtime","executeSourceExceptionTaskHttpRequest"},
      {"private_task_native_http_configured_runtime","executeConfiguredSourceExceptionTaskHttpRequest"},
      {"private_task_native_http_unhandled_status",500},
      {"private_task_native_http_unhandled_code","E_SOURCE_EXCEPTION"},
      {"private_task_native_http_profile",false},
      {"private_task_native_http_logical_debug",false},
      {"private_task_native_http_async_DB",false},
      {"private_task_native_http_public_build",false},

      {"private_task_native_debug_IDE",false},
      {"private_task_native_debug_capture_replay",false},
      {"private_task_native_debug_cli",false},
      {"private_task_native_debug_LLDB_DAP",true},
      {"private_task_native_debug_all_stop",true},

      {"private_task_guide","docs/source-exception-tasks-prototype.md"},
      {"private_task_guide_kind","exception-tasks-prototype"},
      {"private_task_probe","nex_source_exception_tasks_probe"},

      {"private_task_typescript",true},
      {"private_task_typescript_emitter","emitSourceExceptionTasksPrototypeTypeScript"},
      {"private_task_typescript_runner","task.runSourceExceptionPrototype"},
      {"private_task_lifetime_analysis",true},
      {"private_task_lifetime_guide","docs/source-exception-lifetimes.md"},
      {"private_task_lifetime_guide_kind","exception-lifetimes"},
      {"private_task_lifetime_probe","nex_source_exception_lifetime_probe"},
      {"private_task_lifetime_complete_region_inference",false},
      {"private_task_ir",true},
      {"private_task_ir_lowering","lowerTaskFunction"},
      {"private_task_ir_execution","evaluateSourceExceptionTaskIRPrototype"},
      {"private_task_ir_guide","docs/source-exception-task-ir.md"},
      {"private_task_ir_guide_kind","exception-task-ir"},
      {"private_task_ir_probe","nex_source_exception_task_ir_probe"},
      {"private_task_ir_shared_serial_coordinator",true},
      {"private_task_ir_compiled_native_execution",false},
      {"private_task_ir_physical_workers",false},
      {"task_error_effect_policy","task_wait and with_tasks require throw or a lexical try"},
      {"public_project_selection",false},
      {"migration_implemented",false},
      {"pending",llvm::json::Array{"native compiler/SDK/binary/debug/profile acceptance","native task/future/drain and worker/runtime integration; complete region inference","resource/FFI/binary/debug/profile integration and accepted boundaries","explicit history-preserving024-to025 migration and retained histories","current compiler/SDK/platform acceptance","typed exception payloads, filters/finally and general effect handlers"}}
    }},
    {"browser_bindings",llvm::json::Object{
      {"guide","docs/web.md#project-npm-packages-and-checked-browser-adapters"},
      {"manifest","web/npm.json"},{"schema","nex.web-npm/1"},{"lock","web/package-lock.json"},
      {"sources","web/bindings"},{"notices","web/npm-notices.txt"},{"realm","client"},
      {"checked","typed component exports, declared callback events and locked dependencies"},
      {"ui",llvm::json::Object{
        {"generator","nex ui starter|oidc|CONFIG.json --directory NEW"},{"schema","nex.ui/1"},
        {"guide","docs/sdk29.md"},{"oidc","native --oidc CONFIG.json, PKCE S256, RS256, discovery, JWKS, automatic refresh, session_store postgres via oidc-postgres.sql"},
        {"session_request","same-origin browser cookie with CSRF header"},
        {"outbox","IndexedDB, one outstanding change per object, foreground delivery"}}},
      {"example","examples/web-bindings/main.nex"}}},
    {"http_file_handlers",llvm::json::Object{
      {"import","std/http_files.nex"},{"guide","docs/http-file-handlers.md"},
      {"entry","native server"},{"structured_tasks",true},{"platforms",llvm::json::Array{"Linux","macOS"}},
      {"request_types",llvm::json::Array{"application/octet-stream","multipart/form-data","application/x-www-form-urlencoded"}},
      {"default_max_request_bytes",350485760},{"max_parts",96},{"max_files",32},{"max_multipart_fields",64},
      {"source_reads","owned staged file, read in byte chunks"},
      {"actions",llvm::json::Array{"respond","publish","publish_and_redirect","download","download_legacy","remove",
        "remove_and_redirect","sign_in","redirect","with_cookie","thumbnail","transcode",
        "subscribe","broadcast","send_text","send_bytes","enqueue","remove_many","remove_many_and_redirect",
        "public_catalog","publish_public","publish_public_and_redirect","download_public","play_media",
        "play_public_media","transcode_video","transcode_audio","set_public","respond_bytes","prepare_public_video","public_thumbnail"}},
      {"catalog","SQLite with SHA-256 and startup recovery"},
      {"public_catalog",llvm::json::Object{{"default","private"},{"page_limit",100},
        {"fields",llvm::json::Array{"id","name","size","content_type"}},
        {"functions",llvm::json::Array{"public_objects","public_by_id","public_by_name"}}}},
      {"batch_remove",llvm::json::Object{{"max_ids",100},{"atomic_catalog",true},{"recovery","startup"}}},
      {"browser_forms","scoped session cookies, exact Origin and CSRF token checks"},
      {"guest_forms",llvm::json::Object{{"upload_route","--http-files-guest-upload"},
        {"manage_route","--http-files-manage"},{"link_digest","--http-files-link-digest"},
        {"collection_route","--http-files-guest-collection"},
        {"management_scope","shared guest uploads"}}},
      {"media_jobs","optional configured FFmpeg, one supervised background worker"},
      {"public_video",llvm::json::Object{{"conversion_inputs",llvm::json::Array{"AVI","MKV"}},
        {"cache","per public source, survives restart"},{"retry_after_seconds",2}}},
      {"public_thumbnail",llvm::json::Object{{"direct",llvm::json::Array{"JPEG","GIF"}},
        {"conversion_inputs",llvm::json::Array{"AVI","MKV","MP4"}},{"type","image/jpeg"},
        {"cache","per public source, survives restart"},{"retry_after_seconds",2}}},
      {"public_media_probe",llvm::json::Array{"MP3","MP4"}},
      {"binary_response_max_bytes",1048576},
      {"media_profiles",llvm::json::Object{
        {"browser_video",llvm::json::Object{{"video","H.264"},{"audio","AAC if present"},{"pixel_format","yuv420p"},{"faststart",true},{"type","video/mp4"}}},
        {"browser_audio",llvm::json::Object{{"audio","AAC"},{"faststart",true},{"type","audio/mp4"}}}}},
      {"realtime",llvm::json::Object{{"guide","docs/web-realtime.md"},{"option","--http-realtime on"},
        {"transports",llvm::json::Array{"websocket","sse","long-poll"}},
        {"websocket_events",llvm::json::Array{"open","message","close"}},
        {"max_peers",128},{"max_message_bytes",32768},{"history",128},{"example","examples/web-bindings/server.nex"}}},
      {"durable_jobs",llvm::json::Object{{"option","--http-jobs on"},{"storage","SQLite"},
        {"delivery","at-least-once"},{"max_attempts",5}}},
      {"range","single byte range"},{"route_owner","application"},
      {"text_handler_layout_unchanged",true}}},
    {"http_response_streams",llvm::json::Object{{"platforms",llvm::json::Array{"macos-arm64","linux-arm64","linux-x86_64","windows-x86_64"}},
      {"status","development_pinned_task_FFI_HTTP_response_streams"},
      {"source_support",true},
      {"source_language","0.24"},
      {"new_source_syntax",false},
      {"source_ABI_changed",false},
      {"guide","docs/http-streams.md"},
      {"guide_kind","http-stream"},
      {"library","lib/http_stream.nex"},
      {"preparer","tools/http_stream_provider/prepare.py"},
      {"operator_schema","llm/http-targets.schema.json"},
      {"functional_verifier","tools/http_stream_provider/verify_functional.py"},
      {"realms",llvm::json::Array{"server"}},
      {"effects",llvm::json::Array{"task","ffi"}},
      {"download_effects",llvm::json::Array{"task","ffi","fs"}},
      {"native",true},
      {"reference_execution","checked AST task calls through the pinned native provider"},
      {"browser_execution",false},
      {"portable_request_validation",true},
      {"operations",llvm::json::Array{"open","get","read","close","download"}},
      {"body_is_genuine_opaque_resource",true},
      {"aliases_share_cursor",true},
      {"close_affects_aliases",true},
      {"reads_serialized_by_provider",true},
      {"concurrent_read_order","caller must sequence tasks when byte order matters"},
      {"short_reads_allowed",true},
      {"repeated_EOF_before_close",true},
      {"protocols",llvm::json::Array{"HTTP/1.1","HTTPS","HTTP/2"}},
      {"maximum_request_body_bytes",int64_t(524288)},
      {"maximum_response_total_bytes",int64_t(1073741824)},
      {"maximum_read_bytes",int64_t(65536)},
      {"maximum_adapter_pending_bytes",int64_t(16384)},
      {"backpressure","curl delivery pauses while the single pending slot is occupied; a later read resumes it"},
      {"background_progress_while_idle",false},
      {"shared_connection_pool",false},
      {"general_reactor",false},
      {"maximum_timeout_ms",int64_t(30000)},
      {"timeout_includes_gaps_between_reads",true},
      {"physical_transfer_retired_at",llvm::json::Array{"EOF","explicit close","read error","owning scope cleanup"}},
      {"logical_capacity_released_at",llvm::json::Array{"explicit close","read error","owning scope cleanup"}},
      {"retained_C_call_tokens",false},
      {"download_handles_partial_writes",true},
      {"download_flushes_and_closes",true},
      {"download_atomic_rename",false},
      {"download_error_can_leave_partial_file",true},
      {"dependency_and_OS_heap_in_staging_bound",false},
      {"original_parent_cancel_deadline_preserved",true},
      {"installed_SDK_accepted",false},
      {"pending",llvm::json::Array{"matching Windows current compiler/full IPv6 and complete SDK acceptance","matching current ordinary compiler regression, complete installed/moved SDK and platform delivery","persistent connection pools/reactor, streaming uploads and finer total memory quotas","network debug/profile integration and asynchronous database drivers","Windows/mobile and broader CPU/platform execution"}},
      {"delivery_functional_verifier","tools/http_stream_provider/verify_functional.py"},
      {"delivery_functional_options",llvm::json::Array{"--transport","https2","--case","download-file","--package"}},
      {"read_call_statistics",llvm::json::Object{{"prefix_counters_preserved",int64_t(10)},{"reads_started_index",int64_t(10)},{"reads_finished_index",int64_t(11)},{"current_readers_index",int64_t(12)},{"peak_readers_index",int64_t(13)},{"physical_provider_calls_including_cursor_waiters",true},{"source_CPU_overlap_claimed_for_AST",false}}}
    }},
    {"http_client_provider",llvm::json::Object{{"platforms",llvm::json::Array{"macos-arm64","linux-arm64","linux-x86_64","windows-x86_64"}},{"status","development_pinned_task_FFI_HTTP_client"},{"source_support",true},{"source_language","0.24"},{"new_source_syntax",false},{"source_ABI_changed",false},{"guide","docs/http-client.md"},{"guide_kind","http-client"},{"library","lib/http_client.nex"},{"preparer","tools/http_provider/prepare.py"},{"dependency_builder","tools/http_provider/build_dependency.py"},{"operator_schema","llm/http-targets.schema.json"},{"input_conformance","tools/http_provider/check_inputs.py"},{"conformance","tools/http_provider/verify.py"},{"delivery_conformance","tools/http_provider/verify_delivery.py"},{"sanitizer_runner","tools/http_provider/sanitizers/run.py"},{"realms",llvm::json::Array{"server"}},{"effects",llvm::json::Array{"task","ffi"}},{"native",true},{"reference_execution","checked AST task calls through the pinned native provider"},{"browser_execution",false},{"portable_request_validation",true},{"explicit_foreign_grant",true},{"operator_policy_compiled_and_pinned",true},{"protocols",llvm::json::Array{"HTTP/1.1","HTTP/2","HTTPS"}},{"HTTP_allowed_only_by_explicit_policy",true},{"TLS",llvm::json::Object{{"minimum_version","1.2"},{"verify_peer",true},{"verify_hostname",true},{"explicit_captured_CA_bundle",true},{"ambient_CA_fallback",false},{"client_certificates",false},{"explicit_OCSP_CRL_policy",false}}},{"dependencies",llvm::json::Object{{"curl","8.23.0"},{"nghttp2","1.70.0"},{"c-ares","1.34.9"},{"OpenSSL","selected SDK libraries with captured hashes"},{"curl_nghttp2_cares_static_PIC",true},{"ambient_TLS_keylog_disabled_by_recorded_patch",true},{"PGP_verified",false}}},{"maximum_resolvers",int64_t(4)},{"maximum_authorities",int64_t(16)},{"maximum_request_body_bytes",int64_t(524288)},{"maximum_reply_body_bytes",int64_t(524288)},{"default_reply_limit_bytes",int64_t(262144)},{"maximum_copied_request_reply_bytes",int64_t(1044480)},{"maximum_headers_per_direction",int64_t(64)},{"maximum_header_bytes_per_direction",int64_t(65536)},{"maximum_URL_bytes",int64_t(8192)},{"maximum_timeout_ms",int64_t(30000)},{"default_redirect_limit",int64_t(0)},{"maximum_redirects",int64_t(8)},{"cross_origin_redirects_require_operator_policy",true},{"HTTPS_downgrade_allowed",false},{"credentials_stripped_on_origin_change",true},{"system_DNS_fallback",false},{"ambient_proxy_credentials",false},{"automatic_content_decompression",false},{"cross_call_connection_pool",false},{"fresh_C_tokens_on_IO_worker",true},{"provider_instance_capacity",llvm::json::Object{{"default",int64_t(16)},{"minimum",int64_t(1)},{"maximum",int64_t(64)},{"held_through_result_construction",true},{"physical_retirement_required",true},{"machine_wide_quota",false}}},{"source_FFI_pool",llvm::json::Object{{"IO_workers",int64_t(2)},{"maximum_reserved_bytes",int64_t(8388608)},{"reserved_bytes_per_call",int64_t(4194304)}}},{"dependency_heap_in_NEX_reservation",false},{"own_timeout_error","E_HTTP_TIMEOUT"},{"capacity_error","E_HTTP_BUSY"},{"original_parent_cancel_deadline_preserved",true},{"native_provider_process_sandbox",false},{"public_URL_private_IP_filter",false},{"installed_SDK_accepted",false},{"pending",llvm::json::Array{"matching Windows current compiler/full IPv6 and complete SDK acceptance","matching0.135.7 compiler/full/installed/moved SDK acceptance","OpenSSL/compiler/generated-IR sanitizer instrumentation and fuzzing","untrusted-provider OS/process isolation and public-URL address-range profiles","persistent streams/backpressure, shared connection pools/reactor and finer total memory quotas","network debug/profile, automatic IDNA and asynchronous database drivers","Windows/mobile and broader CPU/platform execution"}}}},
    {"dns_provider",llvm::json::Object{{"status","development_pinned_task_FFI_DNS_provider"},{"source_support",true},{"source_language","0.24"},{"new_source_syntax",false},{"source_ABI_changed",false},{"guide","docs/dns-provider.md"},{"guide_kind","dns"},{"library","lib/dns.nex"},{"preparer","tools/dns_provider/prepare.py"},{"dependency_builder","tools/dns_provider/build_dependency.py"},{"conformance","tools/dns_provider/verify.py"},{"delivery_conformance","tools/dns_provider/verify_delivery.py"},{"operator_schema","llm/dns-targets.schema.json"},{"realms",llvm::json::Array{"server"}},{"effects",llvm::json::Array{"task","ffi"}},{"native",true},{"platforms",llvm::json::Array{"macos-arm64","linux-arm64","linux-x86_64","windows-x86_64"}},{"independent_reference",true},{"browser_execution",false},{"explicit_foreign_grant",true},{"operator_targets_compiled_and_pinned",true},{"fresh_C_tokens_on_IO_worker",true},{"live_tokens_forwarded_to_other_pool",false},{"dependency",llvm::json::Object{{"name","c-ares"},{"version","1.34.9"},{"archive_sha256","9364b70a12eb59a06830fb488d9357f90100dff0d98b23ea3593a183d43e6f2f"},{"static_PIC",true},{"explicit_download_or_offline_archive",true},{"PGP_verified",false}}},{"maximum_resolvers",int64_t(4)},{"maximum_authorities",int64_t(16)},{"maximum_answers",int64_t(64)},{"maximum_hostname_bytes_before_root_dot",int64_t(253)},{"maximum_timeout_ms",int64_t(30000)},{"answer_order","deduplicated canonical IP strings in lexical order"},{"resolver_transport","numeric IPv4/IPv6; UDP with TCP fallback"},{"system_search_hosts_fallback",false},{"returned_addresses_probed",false},{"cross_call_cache",false},{"dependency_heap_in_NEX_reservation",false},{"provider_instance_capacity",llvm::json::Object{{"default",int64_t(16)},{"minimum",int64_t(1)},{"maximum",int64_t(64)},{"held_through_result_construction",true},{"physical_retirement_required",true},{"machine_wide_quota",false}}},{"source_FFI_pool",llvm::json::Object{{"IO_workers",int64_t(2)},{"maximum_reserved_bytes",int64_t(8388608)},{"reserved_bytes_per_call",int64_t(4194304)}}},{"own_timeout_error","E_DNS_TIMEOUT"},{"capacity_error","E_DNS_BUSY"},{"original_parent_cancel_deadline_preserved",true},{"installed_SDK_accepted",false},{"pending",llvm::json::Array{"Windows native dependency/source/IPv6/full SDK acceptance","matching current compiler/full/sanitizer/installed/moved SDK/package/platform acceptance","DNS-to-TCP connection integration and TLS/HTTP clients","Unicode-to-IDNA conversion, DNSSEC/DoT/DoH","cache/reused-channel/reactor policy and finer copied-call reservations","network debug/profile integration and asynchronous database drivers"}}}},
    {"tcp_provider",llvm::json::Object{{"status","development_pinned_task_FFI_TCP_provider"},{"platforms",llvm::json::Array{"macos","linux","windows-x86_64"}},{"source_support",true},{"source_language","0.24"},{"new_source_syntax",false},{"source_ABI_changed",false},{"guide","docs/tcp-provider.md"},{"guide_kind","tcp"},{"library","lib/tcp.nex"},{"preparer","tools/tcp_provider/prepare.py"},{"conformance","tools/tcp_provider/verify.py"},{"delivery_conformance","tools/tcp_provider/verify_delivery.py"},{"operator_schema","llm/tcp-targets.schema.json"},{"realms",llvm::json::Array{"server"}},{"effects",llvm::json::Array{"task","ffi"}},{"native",true},{"independent_reference",true},{"browser_execution",false},{"explicit_foreign_grant",true},{"operator_targets_compiled_and_pinned",true},{"fresh_C_tokens_on_IO_worker",true},{"live_tokens_forwarded_to_other_pool",false},{"maximum_endpoints",int64_t(16)},{"maximum_body_bytes",int64_t(524288)},{"maximum_reply_bytes",int64_t(524288)},{"maximum_combined_body_reply_bytes",int64_t(1044480)},{"maximum_timeout_ms",int64_t(30000)},{"provider_instance_capacity",llvm::json::Object{{"default",int64_t(16)},{"minimum",int64_t(1)},{"maximum",int64_t(64)},{"physical_retirement_required",true},{"machine_wide_quota",false}}},{"source_FFI_pool",llvm::json::Object{{"IO_workers",int64_t(2)},{"maximum_reserved_bytes",int64_t(8388608)},{"reserved_bytes_per_call",int64_t(4194304)}}},{"own_timeout_error","E_NETWORK_TIMEOUT"},{"capacity_error","E_NETWORK_BUSY"},{"original_parent_cancel_deadline_preserved",true},{"installed_SDK_accepted",false},{"pending",llvm::json::Array{"matching full/sanitizer/installed/moved SDK/platform acceptance","Windows IPv4/IPv6 native and installed acceptance","DNS/TLS/HTTP and persistent streaming","reactor multiplexing and finer copied-call reservations","dedicated network debug/profile integration","asynchronous database drivers"}}}},
    {"task_network_transport",llvm::json::Object{{"status","private_trusted_host_TCP_kernel"},{"source_support",false},{"public_enabled",false},{"stable_host_abi",false},{"guide","docs/task-network-transport.md"},{"header","runtime/nex_task_network.h"},{"probe","nex_task_network_probe"},{"platforms",llvm::json::Array{"macOS","Linux","Windows"}},{"transport","nonblocking IPv4/IPv6 TCP; one request/write EOF/bounded reply through peer EOF"},{"authority","explicit operator endpoint allowlist and revocable ResourceAccess; no worker TLS or environment grants"},{"maximum_endpoints",int64_t(16)},{"maximum_input_bytes",int64_t(1048576)},{"maximum_reply_bytes",int64_t(1048576)},{"maximum_timeout_ms",int64_t(30000)},{"queue_time_in_deadline",true},{"parent_control_inherited",true},{"source_values_on_workers",false},{"socket_close_before_physical_publication",true},{"automatic_retry",false},{"pending",llvm::json::Array{"native network builtins remain unimplemented; pinned task/FFI provider indexed separately as tcp_provider","DNS/TLS/HTTP and connection reuse","persistent streaming, backpressure and protocol integration","network debug/profile and full SDK/platform acceptance","asynchronous database transport"}}}},
    {"task_foreign_prototype",llvm::json::Object{{"status","public022_source_ffi_owned_transfers"},{"source_support",true},{"public_enabled",true},{"private_source_language",languageVersion},{"public_source_language",languageVersion},{"guide","docs/task-foreign-prototype.md"},{"native",true},{"independent_reference",true},{"copied_typed_data",true},{"external_resource_transport",true},{"public022_migration_complete",true},{"installed_SDK_accepted",false},{"module_value_quotas_separate",true},{"private_task_local_resources",true},{"owned_completion_channel",true},{"generic_completion_contains_owners",false},{"private_cross_task_resource_transport",true},{"atomic_owner_transfer",true},{"resource_authority_on_demand",true},{"maximum_task_snapshot_owners",int64_t(4096)},{"maximum_ffi_snapshot_owners",int64_t(64)},{"binary_side_table",true},{"task_bytes_default",int64_t(1048576)},{"task_bytes_max",int64_t(67108864)},{"explicit_history_migration",true},{"guide_kind","task-foreign-source"},{"fixed_provider_FFI_exports",false}}},
    {"task_value_retirement",llvm::json::Object{{"status","private_native_scheduler"},{"source_syntax",false},{"source_resource_transport",true},{"stable_host_abi",false},{"guide","docs/task-value-retirement.md"},{"destruction","outside scheduler mutex"},{"cleanup_admission","intrusive queues and three retained root slots per admitted job; no allocation during retirement"},{"completion","task, logical scope and group publication wait their retired value roots"},{"channel_slot_reuse","after actual retired values and buffer storage destruction"},{"aliases","independently retained passive aliases and successful root results keep existing ownership"},{"retained_roots_per_job",int64_t(3)},{"suspending_api_cleanup","Suspending calls transfer their tagged roots to a Job-owned fence before unlock; source workers remain available"},{"api_cleanup","API guards retire only their own tagged roots; stack-owned fences survive batches taken by other workers"},{"scope_closure","deduplicated preallocated completion queue;256 nested scopes without recursive native closure"},{"source_task_FFI_bridge",true},{"actual_GPU_NPU_resources",false}}},
    {"resource_regions",llvm::json::Object{{"status","private_trusted_host_native_and_reference_schedulers"},{"dependency_graph",llvm::json::Object{{"status","development_typed_C_and_Cpp_host_API"},{"introduced_toolchain","0.131.0"},{"source_parent_creation",false},{"source_FFI_parent_construction",true},{"C_table_parent_creation",true},{"C_table_prefix","NEX_FFI_V1_RESOURCE_PARENTS_SIZE"},{"physical_parent_leases",true},{"original_parent_grants_rechecked",true},{"atomic_logical_dependency_promotion",true},{"metadata_retains_no_payload",true},{"maximum_direct_parents",int64_t(16)},{"maximum_objects_including_child",int64_t(4096)},{"maximum_dependency_depth",int64_t(256)},{"guide","docs/resource-regions.md"}}},{"source_support",false},{"source_task_bridge",true},{"frame_value_transport",true},{"native_scheduler",true},{"reference_scheduler",true},{"actual_GPU_NPU_resources",false},{"stable_host_abi",false},{"guide","docs/resource-regions.md"},{"header","runtime/nex_resource_region.h"},{"native_group_enable","TaskGroup::enableResourceRegions(optional genuine request parent) before spawning"},{"native_current_authority","task root or owned inner scope on workers; group root on coordinator"},{"physical_access","explicit coordinator-captured grant/request; no per-resume TLS lookup"},{"ancestry","same scheduler ancestry or genuine request ancestor; sibling groups and foreign requests rejected"},{"promotion","explicit trusted ancestor transfer, reserving destination ownership before cross-graph return; aliases retain physical identity"},{"close","logical revocation under scheduler lock where applicable; destructor request outside locks; native and independent reference task/scope publication after complete physical fence"},{"root_retirement","group finish closes remaining group-owned resources; explicitly returned request owners survive until request retirement"},{"maximum",llvm::json::Object{{"scope_nodes_including_root",int64_t(1025)},{"scope_depth",int64_t(256)},{"owners",int64_t(4096)},{"physical_joined_domains",int64_t(8)},{"task_nodes",int64_t(65536)},{"task_depth",int64_t(256)},{"request_group_links",int64_t(1024)},{"reference_task_nodes",int64_t(4096)}}},{"pending",llvm::json::Array{"actual device bindings and matching compiler/SDK/platform delivery"}},{"reference_enable","TaskReferenceExternalHost::resourceRegions and optional genuine resourceRequestParent before evaluation"},{"reference_current_authority","task root or owned inner scope via coordinator-only prepareInRegion/admitInRegion"},{"reference_cleanup","task/scope publication after complete physical settlement; root and unexpected unwind drain operations, frames and resources"},{"native_task_regions",true},{"native_request_parent",true},{"reference_task_regions",true},{"reference_request_parent",true},{"source_language",languageVersion}}},
    {"resource_executor",llvm::json::Object{{"status","private_trusted_host"},{"source_support",false},{"source_task_bridge",true},{"C_resource_executor_binding",false},{"actual_GPU_NPU_resources",false},{"stable_host_abi",false},{"guide","docs/resource-executor.md"},{"header","runtime/nex_resource_executor.h"},{"construction_and_cleanup","one owning thread"},{"cleanup_admission","pre-reserved bounded slot before factory; finalizer cannot be rejected after close"},{"quota_release","after destructor and code-pin release; admitted borrows retain complete physical owner"},{"operation_completion","run returns only after actual fence/IPC settlement; operation destructor precedes completion publication"},{"cancellation","queued work does not start; running work retains leases and reservations until physical settlement"},{"close","reject new admission; retain all previously reserved finalizers"},{"drain","current queue/running work only; idle owners remain live"},{"finish","close admission, wait all reserved resources/operations, join worker"},{"declared_capacity_only",true},{"maximum",llvm::json::Object{{"resources",int64_t(4096)},{"operations",int64_t(64)},{"reserved_bytes",int64_t(8388608)}}},{"pending",llvm::json::Array{"actual model/device session and buffer bindings","vendor-specific fences and failure settlement","matching full compiler, installed SDK and platform delivery"}}}},
    {"source_resources",llvm::json::Object{{"source_support",true},{"public_enabled",true},{"language",languageVersion},{"syntax","[pub] server resource Name<T...>;"},{"operations",llvm::json::Array{"resource_close(Resource) -> bool","resource_is_open(Resource) -> bool"}},{"server_only",true},{"effect","ffi"},{"opaque_declarations",true},{"generic_resources",true},{"source_constructor",false},{"reference",true},{"native",true},{"typescript",false},{"wire",false},{"source_task_bridge",true},{"async_completion",true},{"migration","explicit origin recheck; retained old rows/schema/IDs; reviewed graph repairs for builtin conflicts"},{"guide","docs/source-resources.md"},{"acceptance_pending",llvm::json::Array{"matching full compiler regression","installed SDK and supported native platforms"}},{"debugger",llvm::json::Object{{"LLDB_opaque_alias_view",true},{"DAP_opaque_alias_view",true},{"archived_source",true},{"ordinary_pure_watches",true},{"resource_watch_proxy_authority",false},{"runtime_arguments","DAP launch.args; raw LLDB CLI run-args exactly once"}}}}},
    {"scoped_discovery",llvm::json::Object{{"schema","nex.discovery/1"},{"schema_file","llm/discovery.schema.json"},
      {"index_command","nex describe --kind index --json"},{"field_command","nex describe --field PATH --json"},
      {"full_command","nex describe --json"},{"guide","docs/discovery.md"},{"bootstrap_prompt","llm/BOOTSTRAP.md"},
      {"field_bytes",256},{"path_components",8},{"graph_store_opened",false},{"source_read",false}}},
    {"model",llvm::json::Object{
      {"tensor_provider",llvm::json::Object{
        {"status","development"},{"source","tools/tensor/build.sh"},{"guide","docs/tensor.md"},
        {"api","tools/tensor/api.def"},{"boundary","owned server resources"},
        {"features",llvm::json::Array{"ort","cuda","torch","weights","opencv","ffmpeg","nvdec","nvjpeg","rknn","valkey","http"}},
        {"video",llvm::json::Object{{"guide","docs/video.md"},{"max_batch",256},{"timestamps","microseconds from stream start"},{"backends",llvm::json::Array{"cpu","nvdec","videotoolbox","qsv","rkmpp"}},{"async",true},{"cache","explicit idle LRU"},{"jpeg","MJPEG in memory"}}},
        {"model_commands",llvm::json::Array{"import","inspect","verify"}},
        {"offline_preparation","tools/nex_model.py"},{"weights","safetensors"},{"torch_inputs_outputs",int64_t(64)},
        {"engine_batch",true},{"dynamic_axes","symbolic axes and explicit output profiles"},{"supervisor","tools/tensor/supervise.cpp"},{"windows_source","tools/tensor/build.ps1"},{"implicit_cpu_fallback",false},
        {"cuda_device_buffers",true},{"dlpack","DLManagedTensor"},
        {"maximum_rank",int64_t(8)},{"default_elements",int64_t(16777216)},
        {"default_io_bytes",int64_t(134217728)},{"default_artifact_bytes",int64_t(536870912)},
        {"dtypes",llvm::json::Array{"u8","i8","i32","i64","f16","f32","f64"}}}},
      {"status","development_checked_model_library"},{"source_support",true},{"contract_version",int64_t(1)},{"language",languageVersion},{"language_migration_required",false},{"guide","docs/models.md"},{"import","std/model.nex"},{"tensor_dtypes",llvm::json::Array{"f32","u8","i8","i32"}},{"immutable_row_major_bytes",true},{"f32_encoding","finite IEEE754 binary32 little-endian bytes"},{"implicit_f64_narrowing",false},{"maximum_rank",int64_t(4)},{"maximum_elements_per_port",int64_t(262144)},{"maximum_ports_per_direction",int64_t(16)},{"maximum_combined_io_bytes",int64_t(786432)},{"precision_policies",llvm::json::Array{"match-cpu","vendor"}},{"exact_integer_f32_helper_range",llvm::json::Array{int64_t(-16777216),int64_t(16777216)}},{"tensor_native",true},{"tensor_reference",true},{"tensor_typescript",true},{"provider_context",true},{"provider_realm","server"},{"provider_effects",llvm::json::Array{"ffi"}},{"context_wire",false},{"context_host_grant",false},{"explicit_cpu_fallback",true},{"builtin_cpu_inference",false},{"builtin_gpu_inference",false},{"builtin_npu_inference",false},{"owned_model_handles",false},{"source_task_bridge",false},{"session_provider",llvm::json::Object{{"status","development"},{"tool","tools/models/prepare_session.py"},{"benchmark","tools/models/bench_session.py"},{"ordered_frames",llvm::json::Object{{"option","--batch"},{"function","infer_batch_bytes"},{"max_frames",int64_t(16)},{"max_total_bytes",int64_t(786432)},{"single_input_output",true}}},{"formats",llvm::json::Array{"onnx","rknn","torchscript","aotinductor"}},{"backends",llvm::json::Array{"onnx-cpu","onnx-cuda","onnx-zhouyi","rknn","torch-cpu","torch-cuda"}},{"lifetime","one serialized session per loaded native module"},{"precision","vendor"},{"implicit_cpu_fallback",false},{"device_buffers",false},{"boundary","typed FFI host bytes"},{"static_shapes",true},{"trusted_in_process",true}}},{"provider_preparation",llvm::json::Object{{"tool","tools/models/prepare.py"},{"status","experimental_pinned_ONNX_child"},{"native_targets",llvm::json::Array{"linux-arm64"}},{"runtime_C_API",int64_t(20)},{"maximum_model_bytes",int64_t(33554432)},{"device_initialized_during_preparation",false},{"candidate_NPU_provider","ZhouyiExecutionProvider"},{"runtime_digest_is_immutable_pin",false},{"driver_and_operator_dependencies_bundled",false}}},{"pending",llvm::json::Array{"matching full regression and installed SDK acceptance","matching compiler/provider platform delivery","dynamic/scalar shapes and device-resident model I/O","owned model/device resources and persistent/async worker lifetime"}}}},
    {"device",llvm::json::Object{{"status","development_owned_device_library"},{"guide","docs/device.md"},{"import","std/device.nex"},{"contract_version",int64_t(1)},{"source_support",true},{"language",languageVersion},{"language_migration_required",false},{"provider_realm","server"},{"provider_effects",llvm::json::Array{"task","ffi"}},{"opaque_session",true},{"opaque_buffer",true},{"immutable_tensor_metadata",true},{"hidden_physical_parent_retention",true},{"source_task_bridge",true},{"context_wire",false},{"explicit_cpu_fallback",true},{"builtin_gpu",false},{"builtin_npu",false},{"experimental_opencl_provider",true},{"experimental_metal_provider",true},{"metal_provider",llvm::json::Object{{"status","experimental_operator_preparation"},{"preparation","tools/owned-metal/prepare.py"},{"verification","tools/owned-metal/verify.py"},{"fault_verification","tools/owned-metal/faults.py"},{"log_verification","tools/owned-metal/logs.py"},{"native_build_hosts",llvm::json::Array{"macOS"}},{"source_check_cross_platform",true},{"operations",llvm::json::Array{"add_u8","affine_u8"}},{"physical_identity","MTLDevice.registryID"},{"successful_command_status","MTLCommandBufferStatusCompleted"},{"completed_handlers_required",int64_t(1)},{"external_system_framework","Metal"},{"driver_bundled",false},{"installed_hardware_acceptance",false}}},{"provider_preparation","tools/owned-opencl/prepare.py"},{"provider_delivery","experimental_operator_preparation"},{"opencl_success_reply_validation","serialized_decode_and_physical_drain_on_fault"},{"opencl_unique_allocation_ids",true},{"fault_verification","tools/owned-opencl/faults.py"},{"log_verification","tools/owned-opencl/logs.py"},{"opencl_diagnostics",llvm::json::Object{{"transport","drained_pipe"},{"capture","bounded_first_and_last"},{"maximum_saved_bytes",int64_t(65536)},{"process_file_size_limit",false}}},{"opencl_operations",llvm::json::Array{"add_u8","affine_u8"}},{"maximum_rank",int64_t(4)},{"maximum_elements",int64_t(262144)},{"maximum_tensor_bytes",int64_t(1048576)},{"opencl_maximum_upload_bytes",int64_t(1044480)},{"pending",llvm::json::Array{"matching full regression, installed SDK and platform acceptance","owned NPU/model adapters","device-loss recovery/reset","float tensors, additional operations and general kernels","concurrent queues and explicit fence values"}}}},
    {"compute",llvm::json::Object{{"status","development_checked_library_contract"},{"guide","docs/compute.md"},{"import","std/compute.nex"},{"contract_version",int64_t(1)},{"source_support",true},{"language",languageVersion},{"language_migration_required",false},{"tensor_dtypes",llvm::json::Array{"u8","i8","i32"}},{"operations",llvm::json::Array{"add_u8","affine_u8","matmul_i8_i32"}},{"immutable_row_major_bytes",true},{"maximum_rank",int64_t(4)},{"maximum_elements",int64_t(262144)},{"maximum_bytes",int64_t(1048576)},{"cpu_maximum_multiply_accumulates",int64_t(1048576)},{"cpu_backend","checked NEX source"},{"cpu_reference",true},{"cpu_native",true},{"cpu_typescript",true},{"provider_context",true},{"provider_realm","server"},{"provider_effects",llvm::json::Array{"ffi"}},{"context_wire",false},{"explicit_cpu_fallback",true},{"builtin_gpu",false},{"builtin_npu",false},{"source_task_bridge",false},{"owned_device_buffers",false},{"pending",llvm::json::Array{"matching full regression and installed SDK acceptance","real common-API OpenCL/RKNN/Zhouyi providers and device tests","float tensors and additional operations","general kernels/models","owned resources and persistent/async worker lifetime"}}}},
    {"source_concurrency",llvm::json::Object{{"status","development_ordered_cpu_mapping"},{"guide","docs/concurrency-design.md"},{"language",languageVersion},{"operation","parallel_map"},{"source_operations",true},{"internal_runtime_prototype",true},{"emitted_runtime_enabled",true},{"runtime_inclusion","reachable program or linked provider requirement"},{"stable_host_abi",false},{"development_compile_definition","NEX_STRUCTURED_WORKERS"},{"callback_effects",llvm::json::Array{}},{"callback_realm","shared or current caller realm"},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"native_execution","bounded per-coordinator CPU pool, work stealing, ordered group completion"},{"reference_execution","sequential semantic oracle"},{"typescript_execution","sequential synchronous evaluation"},{"browser_workers",false},{"maximum_workers",int64_t(16)},{"maximum_items",int64_t(65536)},{"maximum_value_graph_nodes",int64_t(262144)},{"callback_call_depth",int64_t(256)},{"standalone_group_steps",int64_t(1000000)},{"standalone_group_timeout_ms",int64_t(5000)},{"hosted_budget","inherit existing request control"},{"capture_guard","reject hidden file graphs before callbacks start"},{"source_async_await",false},{"pending",llvm::json::Array{"full_current_regression","installed_sdk","platform_editor_debug_profile_validation","integration of parallel_map/source tasks with the separate typed browser-worker adapter","task IO beyond whole-file reads/writes and task host adapters","other_cpu_targets","gpu","npu"}}}},
    {"task_file_streams_prototype",llvm::json::Object{{"atomic_mixed_resource_transfer",true},{"execution_ABI",6},{"explicit_physical_grants",true},{"file_cleanup",llvm::json::Object{{"legacy_host_default_inline_unchanged",true},{"logical_close","immediate shared revocation"},{"owning_executor",true},{"physical_release","queued after final admitted lease"},{"quota_and_region_fence_until_settled",true},{"reserved_before_open",true},{"source_open_requires_executor",true}}},{"guide","docs/task-file-streams.md"},{"image_requirements",llvm::json::Object{{"declarations_grant_OS_authority",false},{"owner_operations",llvm::json::Array{"file_seek","file_size","file_close","file_is_open"}},{"read_operations",llvm::json::Array{"file_read_text","file_read_bytes","file_open_read","file_read"}},{"retained_file_values_require_stream_image",true},{"scope","reachable checked native task instructions and retained file values"},{"standalone_metadata",llvm::json::Array{"task_file_reads","task_file_writes","task_file_streams"}},{"stream_image_flag_for_all_stream_operations",true},{"write_operations",llvm::json::Array{"file_write_text","file_write_bytes","file_open_write","file_open_append","file_write","file_flush"}}}},{"independent_AST_source_lowering",true},{"language",languageVersion},{"logical_file_owners",true},{"native_source_lowering",true},{"operations",llvm::json::Array{"file_open_read","file_open_write","file_open_append","file_read","file_write","file_seek","file_size","file_flush","file_close","file_is_open"}},{"pending",llvm::json::Array{"matching full regression, fresh sanitizers, installed SDK and platform acceptance","streaming network/DB and task HTTP provider/debug/profile delivery"}},{"physical_IO_observation",llvm::json::Object{{"POSIX_streams",true},{"arbitrary_syscall_interruption",false},{"before_and_after_actual_calls",true},{"callbacks_outside_cursor_mutex",true},{"event_fields",llvm::json::Array{"operation","phase","argument","result","error"}},{"exceptional_exit_completion",true},{"explicit_revocable_host_domain",true},{"guide","docs/task-stream-inflight.md"},{"independent_AST_source",true},{"matching_platform_acceptance",false},{"native_source",true},{"observer_grants_authority",false},{"physical_quota_until_retirement",true},{"post_IO_rollback",false},{"private_host_only",true},{"public_enabled",false},{"source_task_cancel_inflight",true},{"source_values_or_descriptors_in_events",false},{"stable_host_ABI",false},{"strict_one_shot_admission",true}}},{"private_source_support",true},{"project_integration",llvm::json::Object{{"capture_rechecks_checked_source",true},{"effectful_watch",false},{"file_identity_watch",true},{"file_watch_reconstructs_IO_authority",false},{"guide","docs/task-stream-project.md"},{"native_packages",true},{"native_provider_logical_debugger",true},{"native_task_profiles",true},{"plan_schema_file","llm/project-source-error-task-linkage.schema.json"},{"plan_schemas",llvm::json::Array{"nex.project-static-task-linkage/4","nex.project-task-linkage/11","nex.project-task-linkage/12","nex.project-task-linkage/13"}},{"project_plan",true},{"public_enabled",true},{"separate_read_write_stream_requirements",true},{"source_deleted_replay",true},{"source_selection","explicit compiler-owned SourceLanguage; never inferred from nex.json or capture JSON"},{"status","public025_source_project_integration_candidate"},{"ordinary_project_CLI_025_build",true}}},{"public_enabled",true},{"public_history_migration_complete",false},{"public_language",languageVersion},{"retained_execution_ABIs",llvm::json::Array{3,4,5}},{"retained_provider_masks",llvm::json::Array{31,799,3871}},{"source_providers",llvm::json::Object{{"CLI_plan_capture_package_debug_profile_delivery",true},{"C_FFI_file_transport",false},{"guide","docs/task-stream-providers.md"},{"private_enabled",true},{"profile_debug_metadata",true},{"public_enabled",true},{"requirements_mask",7967},{"root_application_schema","nex.native-task-application/4"},{"schema_file","llm/native-source-error-task-provider.schema.json"},{"schemas",llvm::json::Array{"nex.native-task-provider/11","nex.native-task-provider/12","nex.native-task-provider/13"}},{"shared_fixed",true},{"static",true},{"typed_file_exports",true},{"wire_file_transport",false},{"matching025_package_acceptance_pending",true}}},{"source_support",true},{"source_values_on_IO_workers",false},{"status","public025_source_file_streams_integration_candidate"},{"explicit024_migration_verified",true}}},
    {"task_file_streams",llvm::json::Object{{"atomic_mixed_resource_transfer",true},{"execution_ABI",6},{"explicit_physical_grants",true},{"file_cleanup",llvm::json::Object{{"legacy_host_default_inline_unchanged",true},{"logical_close","immediate shared revocation"},{"owning_executor",true},{"physical_release","queued after final admitted lease"},{"quota_and_region_fence_until_settled",true},{"reserved_before_open",true},{"source_open_requires_executor",true}}},{"guide","docs/task-file-streams.md"},{"image_requirements",llvm::json::Object{{"declarations_grant_OS_authority",false},{"owner_operations",llvm::json::Array{"file_seek","file_size","file_close","file_is_open"}},{"read_operations",llvm::json::Array{"file_read_text","file_read_bytes","file_open_read","file_read"}},{"retained_file_values_require_stream_image",true},{"scope","reachable checked native task instructions and retained file values"},{"standalone_metadata",llvm::json::Array{"task_file_reads","task_file_writes","task_file_streams"}},{"stream_image_flag_for_all_stream_operations",true},{"write_operations",llvm::json::Array{"file_write_text","file_write_bytes","file_open_write","file_open_append","file_write","file_flush"}}}},{"independent_AST_source_lowering",true},{"language",languageVersion},{"logical_file_owners",true},{"native_source_lowering",true},{"operations",llvm::json::Array{"file_open_read","file_open_write","file_open_append","file_read","file_write","file_seek","file_size","file_flush","file_close","file_is_open"}},{"pending",llvm::json::Array{"matching full regression, fresh sanitizers, installed SDK and platform acceptance","streaming network/DB and task HTTP provider/debug/profile delivery"}},{"physical_IO_observation",llvm::json::Object{{"POSIX_streams",true},{"arbitrary_syscall_interruption",false},{"before_and_after_actual_calls",true},{"callbacks_outside_cursor_mutex",true},{"event_fields",llvm::json::Array{"operation","phase","argument","result","error"}},{"exceptional_exit_completion",true},{"explicit_revocable_host_domain",true},{"guide","docs/task-stream-inflight.md"},{"independent_AST_source",true},{"matching_platform_acceptance",false},{"native_source",true},{"observer_grants_authority",false},{"physical_quota_until_retirement",true},{"post_IO_rollback",false},{"private_host_only",true},{"public_enabled",false},{"source_task_cancel_inflight",true},{"source_values_or_descriptors_in_events",false},{"stable_host_ABI",false},{"strict_one_shot_admission",true}}},{"private_source_support",true},{"project_integration",llvm::json::Object{{"capture_rechecks_checked_source",true},{"effectful_watch",false},{"file_identity_watch",true},{"file_watch_reconstructs_IO_authority",false},{"guide","docs/task-stream-project.md"},{"native_packages",true},{"native_provider_logical_debugger",true},{"native_task_profiles",true},{"plan_schema_file","llm/project-source-error-task-linkage.schema.json"},{"plan_schemas",llvm::json::Array{"nex.project-static-task-linkage/4","nex.project-task-linkage/11","nex.project-task-linkage/12","nex.project-task-linkage/13"}},{"project_plan",true},{"public_enabled",true},{"separate_read_write_stream_requirements",true},{"source_deleted_replay",true},{"source_selection","explicit compiler-owned SourceLanguage; never inferred from nex.json or capture JSON"},{"status","public025_source_project_integration_candidate"},{"ordinary_project_CLI_025_build",true}}},{"public_enabled",true},{"public_history_migration_complete",false},{"public_language",languageVersion},{"retained_execution_ABIs",llvm::json::Array{3,4,5}},{"retained_provider_masks",llvm::json::Array{31,799,3871}},{"source_providers",llvm::json::Object{{"CLI_plan_capture_package_debug_profile_delivery",true},{"C_FFI_file_transport",false},{"guide","docs/task-stream-providers.md"},{"private_enabled",true},{"profile_debug_metadata",true},{"public_enabled",true},{"requirements_mask",7967},{"root_application_schema","nex.native-task-application/4"},{"schema_file","llm/native-source-error-task-provider.schema.json"},{"schemas",llvm::json::Array{"nex.native-task-provider/11","nex.native-task-provider/12","nex.native-task-provider/13"}},{"shared_fixed",true},{"static",true},{"typed_file_exports",true},{"wire_file_transport",false},{"matching025_package_acceptance_pending",true}}},{"source_support",true},{"source_values_on_IO_workers",false},{"status","public025_source_file_streams_integration_candidate"},{"explicit024_migration_verified",true}}},
    {"task_file_streams_host",llvm::json::Object{{"actions",llvm::json::Array{"open_read","open_write","open_append","read","write","seek","size","flush"}},{"cross_task_ordering_guaranteed",false},{"explicit_captured_grants",true},{"guide","docs/task-file-stream-host.md"},{"header","runtime/nex_task_file_stream.h"},{"io_workers",2},{"language",languageVersion},{"maximum_chunk_bytes",1048576},{"maximum_pending",64},{"pending",llvm::json::Array{"matching current installed SDK and native platform acceptance","streaming network/DB and task HTTP provider/debug/profile delivery"}},{"physical_drain",true},{"platforms",llvm::json::Array{"macOS","Linux"}},{"post_IO_rollback",false},{"public_enabled",true},{"raw_file_id_transport",false},{"reserved_transport_bytes",8388608},{"retained_history_changed",false},{"shared_cursor_serialization",true},{"snapshot_write_inputs",true},{"source_semantics_changed",false},{"source_support",true},{"stable_host_abi",false},{"status","experimental_trusted_host_streams"},{"total_process_RAM_bound",false},{"typed_one_shot_open",true},{"worker_ambient_authority",false}}},
    {"task_file_writes_prototype",llvm::json::Object{{"descriptor_bytes",88},{"execution_ABI",6},{"explicit_write_grant",true},{"function_effects",llvm::json::Array{"task","fs"}},{"guide","docs/task-file-writes-prototype.md"},{"language",languageVersion},{"migration_guide","docs/task-write-migration.md"},{"native",true},{"operations",llvm::json::Array{"file_write_text(str,str) -> result<bool>","file_write_bytes(str,bytes) -> result<bool>"}},{"pending",llvm::json::Array{"complete025 regression and sanitizer/SDK/platform acceptance","matching025 package acceptance","async networking/DB and task HTTP provider/debug/profile delivery"}},{"physical_drain",true},{"postcommit_rollback",false},{"private_history_migration_verified",true},{"private_provider_mask",799},{"private_provider_schemas",llvm::json::Array{"nex.native-task-provider/5","nex.native-task-provider/6","nex.native-task-provider/7"}},{"private_source_support",true},{"private_static_shared_providers",true},{"provider_guide","docs/task-write-providers.md"},{"provider_mask",7967},{"provider_schema_file","llm/native-source-error-task-provider.schema.json"},{"provider_schemas",llvm::json::Array{"nex.native-task-provider/11","nex.native-task-provider/12","nex.native-task-provider/13"}},{"public_enabled",true},{"public_language",languageVersion},{"public_migration_complete",false},{"realm","server"},{"reference",true},{"retained_provider_ABI",3},{"retained_provider_mask",31},{"snapshot_inputs",true},{"source_support",true},{"static_shared_providers",true},{"status","development_public_whole_file_writes"},{"typescript_server_files",false},{"write_requirement_metadata",true},{"retained_execution_ABIs",llvm::json::Array{3,4,5}},{"retained_provider_masks",llvm::json::Array{31,799,3871}},{"explicit024_migration_verified",true}}},
    {"task_file_writes",llvm::json::Object{{"descriptor_bytes",88},{"execution_ABI",6},{"explicit_write_grant",true},{"function_effects",llvm::json::Array{"task","fs"}},{"guide","docs/task-file-writes-prototype.md"},{"language",languageVersion},{"migration_guide","docs/task-write-migration.md"},{"native",true},{"operations",llvm::json::Array{"file_write_text(str,str) -> result<bool>","file_write_bytes(str,bytes) -> result<bool>"}},{"pending",llvm::json::Array{"complete025 regression and sanitizer/SDK/platform acceptance","matching025 package acceptance","async networking/DB and task HTTP provider/debug/profile delivery"}},{"physical_drain",true},{"postcommit_rollback",false},{"private_history_migration_verified",true},{"private_provider_mask",799},{"private_provider_schemas",llvm::json::Array{"nex.native-task-provider/5","nex.native-task-provider/6","nex.native-task-provider/7"}},{"private_source_support",true},{"private_static_shared_providers",true},{"provider_guide","docs/task-write-providers.md"},{"provider_mask",7967},{"provider_schema_file","llm/native-source-error-task-provider.schema.json"},{"provider_schemas",llvm::json::Array{"nex.native-task-provider/11","nex.native-task-provider/12","nex.native-task-provider/13"}},{"public_enabled",true},{"public_language",languageVersion},{"public_migration_complete",false},{"realm","server"},{"reference",true},{"retained_provider_ABI",3},{"retained_provider_mask",31},{"snapshot_inputs",true},{"source_support",true},{"static_shared_providers",true},{"status","development_public_whole_file_writes"},{"typescript_server_files",false},{"write_requirement_metadata",true},{"retained_execution_ABIs",llvm::json::Array{3,4,5}},{"retained_provider_masks",llvm::json::Array{31,799,3871}},{"explicit024_migration_verified",true}}},
    {"task_file_writes_host",llvm::json::Object{{"status","private_trusted_host_whole_file_writes"},{"guide","docs/task-file-writes-host.md"},{"header","runtime/nex_task_file_write.h"},{"source_support",true},{"reference_source_support",true},{"language",languageVersion},{"stable_host_abi",false},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"authority","explicit coordinator-captured revocable FileWriteGrant; read-only capability cannot be upgraded"},{"input_snapshot","exact visible bytes; no source Values or mutable backing storage on worker"},{"maximum_file_bytes",int64_t(1048576)},{"maximum_path_bytes",int64_t(4096)},{"reservation","owned input bytes plus retained path bytes"},{"atomic_replacement",true},{"commit","temporary write, fsync, final control/authority check, rename"},{"crash_durable_directory",false},{"postcommit_cancellation","result may be suppressed after complete publication; no rollback"},{"physical_drain",true},{"pending",llvm::json::Array{"matching full regression, installed SDK and platform acceptance","async networking/DB and task HTTP provider/debug/profile delivery"}}}},
    {"task_file_reads",llvm::json::Object{{"acceptance_pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance"}},{"authority","root coordinator captures explicit revocable FileReadGrant; task/fs does not choose an OS root"},{"binary_providers",true},{"fatal_errors","traps, cancellation, revoked authority and execution limits abort/drain; first fatal retained"},{"fs_only_helpers_in_task","E_EFFECT; explicitly declare task and fs"},{"function_effects",llvm::json::Array{"task","fs"}},{"guide","docs/task-file-reads.md"},{"http_task_handlers",true},{"io_workers",2},{"language",languageVersion},{"maximum_file_bytes",1048576},{"maximum_path_bytes",4096},{"maximum_pending",64},{"maximum_whole_file_reservations",7},{"migration","explicit019-to020 checked recheck; original rows/IDs/schema retained"},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"operations",llvm::json::Array{"file_read_text(str) -> result<str>","file_read_bytes(str) -> result<bytes>"}},{"ordinary_errors","typed result at attempted read, including absent capability and invalid UTF-8"},{"physical_drain",true},{"provider_linkage",llvm::json::Array{"static","shared-fixed"}},{"provider_source_required",true},{"realm","server"},{"reference",true},{"reserved_transport_bytes",8388608},{"source_admission","owning scheduler after physical settlement and authority/control checks"},{"source_support",true},{"status","development_public_whole_file_reads"},{"streams",true},{"task_debug",true},{"task_debug_profile",true},{"task_profile",true},{"total_process_ram_bound",false},{"typescript",false},{"wasm",false},{"windows",false},{"writes",true}}},
    {"task_providers",llvm::json::Object{{"status","public025_source_provider_integration_candidate"},{"public_enabled",true},{"language",languageVersion},{"guide","docs/task-providers.md"},{"record_schema","nex.native-task-provider/11"},{"record_schema_file","llm/native-source-error-task-provider.schema.json"},{"plan_schema","nex.project-static-task-linkage/4"},{"plan_schema_file","llm/project-source-error-task-linkage.schema.json"},{"execution_task_abi",6},{"descriptor_bytes",88},{"abi_offset",40},{"source_required",true},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"static_linkage",true},{"supported_actions",llvm::json::Array{"build","run","test","build-test","package"}},{"checked_task_io",true},{"provider_file_reads",true},{"reviewed_capture_replay",true},{"runtime_ownership","one root application executor, request control and file grant; code-only provider archives"},{"authority_transport",false},{"callable_transport",false},{"imported_function_values",false},{"dynamic_linkage",false},{"profiling",false},{"logical_debugging",false},{"http_task_handlers",false},{"foreign",false},{"binary_only",false},{"unload",false},{"acceptance_pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance"}},{"provider_file_writes",true},{"provider_file_streams",true},{"file_owner_transport",true},{"source_errors",true},{"pure_helper_continuations",true},{"retained_execution_task_abis",llvm::json::Array{3,4,5}},{"requirements_mask",7967}}},
    {"task_shared_providers",llvm::json::Object{{"status","public025_source_provider_integration_candidate"},{"public_enabled",true},{"language",languageVersion},{"guide","docs/task-shared-providers.md"},{"record_schema","nex.native-task-provider/11"},{"record_schema_file","llm/native-source-error-task-provider.schema.json"},{"plan_schema","nex.project-task-linkage/11"},{"plan_schema_file","llm/project-source-error-task-linkage.schema.json"},{"completion_schema","nex.native-completion/5"},{"retained_build_schema","nex.retained-native-task-build/2"},{"execution_task_abi",6},{"descriptor_bytes",88},{"abi_offset",40},{"source_required",true},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"linkage","fixed OS startup load closure"},{"mixed_static_shared",true},{"ownership","checked definitions owned once per application load closure; independent roots have independent ledgers"},{"runtime_ownership","one common runtime and one root executor, request control, file grant and limits"},{"application_entry","declared task entry in final executable; no application code DSO"},{"checked_task_io",true},{"provider_file_reads",true},{"reviewed_capture_replay",true},{"supported_actions",llvm::json::Array{"build","run","test","build-test","package"}},{"authority_transport",false},{"callable_transport",false},{"imported_function_values",false},{"profiling",false},{"logical_debugging",false},{"http_task_handlers",false},{"foreign",false},{"binary_only",false},{"runtime_load_unload",false},{"acceptance_pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance"}},{"provider_file_writes",true},{"provider_file_streams",true},{"file_owner_transport",true},{"source_errors",true},{"pure_helper_continuations",true},{"retained_execution_task_abis",llvm::json::Array{3,4,5}},{"requirements_mask",7967}}},
    {"task_provider_debugging",llvm::json::Object{{"status","public025_source_provider_integration_candidate"},{"public_enabled",true},{"source_support",true},{"language",languageVersion},{"guide","docs/task-provider-debugging.md"},{"source_required",true},{"configuration","debug"},{"execution_task_abi",6},{"descriptor_bytes",88},{"registry_abi",1},{"registry_bytes",32},{"catalog_abi",2},{"catalog_bytes",200},{"maximum_total_registries_including_root",128},{"record_schema","nex.native-task-provider/13"},{"catalog_schema","nex.task-debug-catalog/1"},{"source_union_schema","nex.task-debug-source-union/1"},{"completion_schema","nex.native-completion/7"},{"manifest_schema","nex.debug/3"},{"view_schema","nex.task-debug-view/2"},{"frame_schema","nex.debug-frame/4"},{"supported_actions",llvm::json::Array{"plan","build","debug","package"}},{"ordinary_pure_helper_logical_frames",true},{"combined_debug_profile",false},{"runtime_load_unload",false},{"authority_transport",false},{"callable_transport",false},{"foreign",false},{"binary_only",false},{"http_task_handlers",false},{"reference",false},{"typescript",false},{"windows",false},{"wasm",false},{"language_migration_required",false},{"acceptance_pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance"}},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"linkage_modes",llvm::json::Array{"static","shared-fixed"}},{"record_schema_file","llm/native-source-error-task-provider.schema.json"},{"plan_schema","nex.project-task-linkage/13"},{"plan_schema_file","llm/project-source-error-task-linkage.schema.json"},{"provider_file_writes",true},{"provider_file_streams",true},{"file_owner_transport",true},{"source_errors",true},{"pure_helper_continuations",true},{"retained_execution_task_abis",llvm::json::Array{3,4,5}},{"requirements_mask",7967}}},
    {"task_provider_profiling",llvm::json::Object{{"status","public025_source_provider_integration_candidate"},{"public_enabled",true},{"source_support",true},{"language",languageVersion},{"guide","docs/task-provider-profiling.md"},{"configuration","profile"},{"source_required",true},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"static_linkage",true},{"fixed_shared_linkage",true},{"execution_task_abi",6},{"descriptor_bytes",88},{"registry_abi",1},{"registry_bytes",32},{"record_schema","nex.native-task-provider/12"},{"catalog_schema","nex.task-profile-catalog/1"},{"completion_schema","nex.native-completion/6"},{"plan_schema","nex.project-task-linkage/12"},{"retained_build_schema","nex.retained-native-task-build/3"},{"runtime_schema","nex.profile-runtime/3"},{"report_schema","nex.profile/3"},{"session_schema","nex.profile-session/3"},{"build_schema","nex.profile-build/2"},{"supported_actions",llvm::json::Array{"build","run","profile","package"}},{"collector_ownership","one collector and one checked registry batch per running application physical load closure"},{"source_attribution","checked component source catalogs, including unused concrete provider definitions"},{"source_calls","one logical activation across suspension and image boundaries"},{"root_limits_and_grants","preserved root execution policy; catalogs do not grant authority"},{"reviewed_capture_replay",true},{"logical_debugging",false},{"combined_debug_profile",false},{"runtime_load_unload",false},{"authority_transport",false},{"callable_transport",false},{"foreign",false},{"binary_only",false},{"http_task_handlers",false},{"tracy",false},{"reference",false},{"typescript",false},{"windows",false},{"wasm",false},{"acceptance_pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance"}},{"profile_configuration_test_builds",true},{"measured_test_sessions",false},{"record_schema_file","llm/native-source-error-task-provider.schema.json"},{"plan_schema_file","llm/project-source-error-task-linkage.schema.json"},{"provider_file_writes",true},{"provider_file_streams",true},{"file_owner_transport",true},{"source_errors",true},{"pure_helper_continuations",true},{"retained_execution_task_abis",llvm::json::Array{3,4,5}},{"requirements_mask",7967}}},
    {"task_profiling",llvm::json::Object{{"acceptance_pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance"}},{"async_debugger",false},{"binary_providers",false},{"cli_language",languageVersion},{"clocks",llvm::json::Array{"thread CPU in active source segments","active monotonic elapsed","logical lifetime wall"}},{"completeness",llvm::json::Array{"aggregates","timeline","memory","cpu","elapsed","lifetime"}},{"event_only_truncation_preserves_aggregates",true},{"execution_task_abi",6},{"guide","docs/profiling.md"},{"http_task_handlers",false},{"limits",llvm::json::Object{{"active_invocations",65536},{"events",1000000},{"guards_per_thread",4096},{"live_allocations",1000000},{"report_bytes",67108864},{"sites",16384},{"tasks",4096}}},{"memory_scope","managed shallow handles and Data objects; not total heap/RAM"},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"reference",false},{"report_schema","nex.profile/2"},{"reviewed_capture_replay",true},{"runtime_schema","nex.profile-runtime/2"},{"scheduler_metrics",llvm::json::Array{"ready","future","send","receive","scope","external","drain","executor CPU/elapsed"}},{"session_schema","nex.profile-session/2"},{"source_calls","one logical activation; not one scheduler resume"},{"source_only_project",true},{"source_support",true},{"status","development_native_source_tasks"},{"task_file_reads",true},{"tracy",false},{"typescript",false},{"wasm",false},{"windows",false}}},
    {"task_debugging",llvm::json::Object{{"catalog_abi",1},{"combined_debug_profile",false},{"dap_requests",llvm::json::Array{"threads","stackTrace","scopes","variables","evaluate","next","stepIn","stepOut","continue"}},{"deadline_advances_while_stopped",true},{"execution_task_abi",6},{"frame_schema","nex.debug-frame/3"},{"guide","docs/task-debugging.md"},{"inferior_function_evaluation",false},{"language",languageVersion},{"limits",llvm::json::Object{{"bindings",65536},{"codes",16384},{"host_manifest_bytes",8388608},{"live_frames",65536},{"locals",256},{"metadata_bytes",67108864},{"metadata_text_bytes",16777216},{"points",262144},{"stack_depth",256},{"tasks",4096},{"visible_indices",1048576}}},{"lldb_commands",llvm::json::Array{"nex-tasks","nex-task-select TASK_ID","nex-task-stack [TASK_ID]","nex-task-values [TASK_ID [FRAME_INDEX]]","nex-task-break function QUALIFIED_NAME","nex-task-break line FILE LINE","nex-task-next [TASK_ID]","nex-task-in [TASK_ID]","nex-task-out [TASK_ID]"}},{"logical_step",true},{"manifest_schema","nex.debug/2"},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit"}},{"nex_dap",true},{"pending",llvm::json::Array{"matching delivery regression and installed SDK acceptance","supported native platform acceptance","native helper logical-stack merge","target name before first activation","HTTP task handler debugging","browser/TypeScript/reference and other platforms","combined task debug/profile"}},{"process_model","LLDB all-stop; read-only borrowed safe-point/accepted-park inspection"},{"project_cli","nex project --kind debug --component NAME --adapter nex-dap --json"},{"provider_debugging_contract","task_provider_debugging; separate catalog ABI2/debug3, not source-only ABI1"},{"public_launch",true},{"queued_target_name",false},{"raw_dap",false},{"schema_files",llvm::json::Object{{"expression","llm/task-debug-expression.schema.json"},{"frame","llm/task-debug-frame.schema.json"},{"view","llm/task-debug-view.schema.json"}}},{"source_cli","nex debug FILE --kind nex-dap --json"},{"source_only_project",true},{"source_support",true},{"source_value_retention",false},{"status","development_native_source_tasks"},{"view_schema","nex.task-debug-view/1"}}},
    {"task_profile_collector",llvm::json::Object{{"status","development_integrated_native_tasks"},{"guide","docs/profiling.md"},{"header","runtime/nex_task_profile.h"},{"probe","nex_task_profile_collector_probe"},{"source_support",true},{"runtime_integration",true},{"public_profile_enabled",true},{"execution_task_abi_changed",true},{"measurement_scope","native compiled source tasks; public CLI language024; see task_profiling scope"}}},
    {"task_external_completion",llvm::json::Object{{"status","experimental_private_trusted_host_kernel"},{"guide","docs/task-external.md"},{"source_support",false},{"public_source_async_io",true},{"source_syntax_changed",false},{"canonical_formats_changed",false},{"stable_host_abi",false},{"transport","owned bounded host bytes/results; no source Value, Handle or frame transported to I/O workers"},{"tickets","driver and logical owner; slot generation; single acceptance"},{"cancellation","request cancellation; retain physical lease and quota until operation settlement; drain before owner completion"},{"admission","owning scheduler only; validate concrete host schema and authority before source publication"},{"memory_bound","declared retained transport payload; not total host/process memory"},{"maximum",llvm::json::Object{{"pending",int64_t(64)},{"reserved_bytes",int64_t(8388608)},{"result_payload_bytes",int64_t(1048576)},{"io_workers_native_reference",int64_t(2)}}},{"native",llvm::json::Object{{"header","runtime/nex_task_external.h"},{"group_header","runtime/nex_tasks.h"},{"entry_points",llvm::json::Array{"TaskExternalPool","TaskGroup::submitExternal","TaskGroup::awaitExternal"}},{"io_execution","separate bounded joined host worker pool"}}},{"reference",llvm::json::Object{{"header","include/nex/task_reference_external.h"},{"entry_point","evaluateTaskReference"},{"host","TaskReferenceExternalHost"},{"coordinator","independent serial checked AST scheduler"},{"hook","private checked task_yield interception; source response remains unit"},{"source_io_lowering",true}}},{"typescript",llvm::json::Object{{"runtime","web/nex-task-runtime.ts"},{"host_api",llvm::json::Array{"hostPending","hostAwait"}},{"executor_workers",int64_t(1)},{"settlement","trusted HostOperation.settled Promise means physical quiescence"},{"admission","trusted schema decoder; checked capability-free copied immutable NEX graph"}}},{"file_read_lease",llvm::json::Object{{"header","runtime/nex_files.h"},{"capture","captureFileReadLease"},{"adapter_header","runtime/nex_task_file_read.h"},{"adapter","PreparedTaskFileRead"},{"grant","coordinator-captured revocation-aware lexical/request lease; no worker TLS discovery"},{"source_lowering",true},{"windows",true},{"grant_type","FileReadGrant"},{"capture_grant","captureFileReadGrant"},{"grant_per_path_ambient_lookup",false},{"unavailable_grant_deferred",true},{"retained_path_storage","exact owned bytes up to4096"}}},{"pending",llvm::json::Array{"streaming file IO","source db/network task lowering","browser filesystem and task network/UI/worker adapters","combined task debug/profile, Tracy and binary-provider ABI","full current regression, installed SDK and platform acceptance"}},{"public_source_guide","docs/task-file-reads.md"},{"public_source_subset",llvm::json::Array{"file_read_text","file_read_bytes","file_write_text","file_write_bytes"}}}},
    {"task_execution_limits",llvm::json::Object{{"status","development_explicit_task_limits"},{"source_syntax_changed",false},{"guide","docs/task-limits.md"},{"native_header","runtime/nex_task_limits.h"},{"defaults",llvm::json::Object{{"steps",int64_t(1000000)},{"timeout_ms",int64_t(5000)},{"workers",int64_t(16)}}},{"maximum",llvm::json::Object{{"steps",int64_t(9007199254740991)},{"timeout_ms",int64_t(3600000)},{"workers",int64_t(16)}}},{"cli_options",llvm::json::Array{"--task-steps","--task-timeout-ms","--task-workers"}},{"launcher_options",llvm::json::Array{"--nex-task-steps","--nex-task-timeout-ms","--nex-task-workers"}},{"launcher_can_only_lower",true},{"ambient_environment",false},{"project_field","configurations.NAME.task_limits"},{"acceptance_field","checks[].task_limits (nonproject build/run/test/profile)"},{"reference_executor_workers",int64_t(1)},{"typescript_executor_workers",int64_t(1)},{"identical_step_thresholds",false},{"deadline","one cooperative monotonic root deadline; children cannot renew it"},{"process_supervision","separate outer timeout; forced termination does not prove joined cleanup"}}},
    {"task_storage",llvm::json::Object{{"status","development_owner_thread_blocking_storage"},{"source_language","0.30"},{"source_support",true},{"operations",llvm::json::Array{"store_get","store_put","store_remove","store_keys"}},{"effect","db"},{"realm","server"},{"execution","blocking atom on invocation owner thread; native task ABI8 even without cells"},{"callbacks","server task/db with complete caller effects; optional fs/ffi/state/throw under existing rules"},{"HTTP","borrow the existing request StorageScope and transaction; commit/rollback stays at the HTTP boundary"},{"CLI","existing explicit NEX_DATABASE/NEX_STORAGE_OWNER configuration; individual operation transactions"},{"async_database",false},{"cross_thread_database_transfer",false},{"browser_database",false},{"retained_source_languages_unchanged",true},{"complete_SDK_qualified",false},{"guide","docs/task-storage.md"},{"conformance",llvm::json::Array{"task_storage","workboard_application"}}}},
    {"http_storage_transactions",llvm::json::Object{{"transaction_start","first storage operation"},{"unused_scope","no SQL transaction"},{"mutating_methods_begin","BEGIN IMMEDIATE"},{"read_methods_begin","BEGIN"},{"busy_timeout_ms",int64_t(1000)},{"automatic_handler_retry",false},{"async_database",false},{"legacy_CXX_constructor","immediate"},{"guide","docs/server.md"},{"conformance","store_transactions_native"}}},
    {"structured_tasks_runtime",llvm::json::Object{{"callback_effects",llvm::json::Array{"pure","task","server task/fs with caller task/fs","server task/ffi with optional fs and complete caller effects","source030 server task/db with complete caller effects on the owner thread"}},{"channel_rendezvous",true},{"default_task_slots",4096},{"development_definitions",llvm::json::Array{"NEX_STRUCTURED_WORKERS","NEX_ASYNC_TASKS"}},{"effect","task"},{"guide","docs/tasks-runtime-design.md"},{"header","runtime/nex_tasks.h"},{"http_request_host_prototype",llvm::json::Object{{"async_database",false},{"async_network",false},{"caller_request_required",true},{"compiled_NEX_probe","task_http_request_compiled"},{"configured_entry_point","executeConfiguredTaskHttpRequest"},{"entry_point","executeTaskHttpRequest"},{"execution_task_abi",6},{"explicit_IO_host_context",true},{"header","runtime/nex_task_application.h"},{"implicit_file_or_foreign_grants",false},{"inherits_step_budget_deadline_cancellation",true},{"joined_completion",true},{"owned_request_snapshot",true},{"public_server_probe","task_http_server"},{"public_source_target",true},{"retained_execution_task_abis",llvm::json::Array{3,4,5}},{"source_errors",true},{"status","trusted_CXX_runtime_with_public_native_HTTP_adapter"},{"synthetic_probe","task_http_request_host"}}},{"http_server",llvm::json::Object{{"async_database",false},{"async_network",false},{"compiled_limits","immutable ceilings; --nex-task-* may only lower; HTTP --budget/--timeout-ms are capped"},{"filesystem","operator-configured grants captured in the existing request; whole-file and owned streams"},{"installed_SDK_accepted",false},{"logical_task_debugging",false},{"minimum_language","0.24"},{"platforms",llvm::json::Array{"macOS","Linux"}},{"probe","task_http_server"},{"profiles",llvm::json::Array{"debug","release"}},{"public_enabled",true},{"operation_registry","--api-operations 1..workers-1; std/http server io; request-owned, cooperative, owner scoped"},{"request_control","one inherited parent budget/deadline/cancellation; joined completion"},{"target","server"},{"task_profiling",false},{"task_provider_images",false},{"file_grants",llvm::json::Object{{"root_option","--files-root"},{"write_option","--files-write"},{"write_values",llvm::json::Array{"0","1"}},{"writable_default",false},{"absolute_root_required",true},{"root_pinned_before_workers",true},{"per_request_lexical_scope",true},{"synchronous_handlers",true},{"task_handlers",true},{"explicit_scope_precedes_ambient",true},{"retained_task_environment_bridge",true},{"no_adapter_rejected",true},{"probe","source_exceptions_public_HTTP"},{"verified_platforms",llvm::json::Array{"macOS ARM64"}},{"complete_delivery_accepted",false}}}}},{"language",languageVersion},{"maximum_channels",1024},{"maximum_task_slots",65536},{"maximum_total_channel_slots",65536},{"maximum_workers",16},{"migration_guide","docs/task-migration.md"},{"native_application","compiled continuations in standalone or checked fixed-load images; one bounded joined TaskGroup"},{"native_platforms",llvm::json::Array{"macOS 64-bit","Linux 64-bit","Windows GNU/UCRT 64-bit (cross-target)"}},{"windows_cpu_tasks",llvm::json::Object{{"source_support",true},{"targets",llvm::json::Array{"x86_64-w64-windows-gnu","aarch64-w64-windows-gnu"}},{"applications",true},{"source_errors",true},{"file_or_foreign_tasks",true},{"file_tasks",true},{"foreign_tasks",true},{"source_provider_images",false},{"debugging",false},{"profiling",true},{"actual_Windows_OS_execution_verified",true},{"verified_windows_architectures",llvm::json::Array{"x86_64"}},{"guide","docs/windows.md"}}},{"nested_task_depth",256},{"ordinary_applications_enabled",true},{"pending",llvm::json::Array{"complete static region/lifetime inference","async db/network","non-native task debugging/profiling","runtime provider load/unload","full current installed SDK and platform delivery","NEX UI adapter task integration","task limit SDK/platform acceptance"}},{"private_ast_scheduler",llvm::json::Object{{"control","independent checked AST scheduler; no TaskIR or native TaskGroup dispatch"},{"cooperative",true},{"entry_point","evaluateTaskReference"},{"host_effects","pure/io atoms, server task/fs whole-file and stream IO, task/ffi typed calls and genuine file/resource owner transport; server030 blocking owner-thread db; network rejected"},{"maximum_channel_slots",65536},{"maximum_channels",1024},{"maximum_pending_actions_per_task",262144},{"maximum_scopes",1024},{"maximum_tasks",4096},{"owned_capability_family","reference; immutable family and weak scheduler identity"},{"physical_cpu_overlap",false},{"probe","nex_task_reference_probe"},{"public_build_enabled",true},{"root_task_depth",1},{"scheduler_integrated",true},{"scope_future_channel_requests",10},{"scope_graph_validation",true},{"stalled_channels","E_TASK_DEADLOCK"}}},{"private_ast_steps",llvm::json::Object{{"control","checked AST actions; no TaskIR lowering or execution"},{"entry_point","TaskAstMachine"},{"host_effects","pure/io atoms, server task/fs whole-file and stream IO, task/ffi typed calls and genuine file/resource owner transport; server030 blocking owner-thread db; network rejected"},{"maximum_call_depth",256},{"maximum_pending_actions",262144},{"owned_values",true},{"probe","nex_task_ast_probe"},{"public_build_enabled",false},{"scheduler_integrated",true},{"transport","TaskTransition"}}},{"private_lifetime_analysis",llvm::json::Object{{"abstract_loop_iterations",2},{"aggregate_projections",true},{"ancestor_borrowing",true},{"budget_exhaustion","deferred runtime obligation"},{"default_analysis_steps",262144},{"entry_point","analyzeTaskLifetimes"},{"fully_static",false},{"guide","docs/task-lifetimes.md"},{"interprocedural_captures",true},{"known_owner_diagnostics",true},{"mandatory_runtime_guards",true},{"maximum_active_functions",128},{"maximum_analysis_steps",1048576},{"maximum_join_depth",32},{"ordinary_check_invokes_pass",true},{"probe","nex_task_lifetime_probe"},{"public_source_tasks",true},{"report_schema","nex.private-task-lifetime/1"}}},{"private_native_steps",llvm::json::Object{{"authority_graph_validation",true},{"combined_call_depth",256},{"debug",true},{"debug_profile",false},{"entry_point","emitTaskNativeStep"},{"frame_values","owned snapshots; resume-local Handle leases"},{"logical_scope_worker_caps",true},{"probe","nex_task_native_emit_probe"},{"profile",true},{"public_build_enabled",true},{"region_type_system_complete",false},{"root_task_depth",1},{"scheduler_request","task_yield"},{"scheduler_requests",llvm::json::Array{"task_yield","with_tasks","task_spawn","task_wait","channel_new","task_send","task_recv","task_close","task_cancel","current_task_scope","file_read_text","file_read_bytes","file_write_text","file_write_bytes","checked direct extern call","file_open_read","file_open_write","file_open_append","file_read","file_write","file_seek","file_size","file_flush","file_close","file_is_open"}},{"task_calls",true},{"task_closure_descriptors",true},{"task_scope_channels",true}}},{"private_typescript_tasks",llvm::json::Object{{"checkpoint_interval",64},{"debug_profile",false},{"entry_point","emitTaskTypeScript"},{"event_loop","MessageChannel turns; statement/loop compiler checkpoints"},{"execution","checked source generators and independent cooperative queue"},{"host_effects","shared/client pure and io atoms; server/file/foreign rejected"},{"internal_checkpoint_request","$poll"},{"maximum_call_depth",256},{"maximum_channel_slots",65536},{"maximum_channels",1024},{"maximum_scopes",1024},{"maximum_task_nesting",256},{"maximum_tasks",4096},{"nex_ui_adapter_tasks",false},{"owned_values","immutable snapshots; private weak owner brands; canonical opaque identities"},{"physical_cpu_overlap",false},{"probe","nex_task_typescript_emit_probe"},{"public_build_enabled",true},{"pure_helpers_resumable",true},{"result_propagation","current generated source function boundary"},{"root_task_depth",1},{"runtime","web/nex-task-runtime.ts"},{"scope_graph_validation",true},{"source_map","nex.typescript-map/1 for public019..024; nex.private-typescript-task-map/1 for private018"},{"source_requests",10}}},{"probe","nex_task_scheduler_probe"},{"request_control","shared atomic budget/deadline/cancellation; coordinator-only host callback"},{"runtime_inclusion","reachable task effect"},{"scheduler","bounded ready ring; parked coroutine waits do not block OS workers"},{"source_only_project",true},{"source_support",true},{"standalone_group_steps",1000000},{"standalone_group_timeout_ms",5000},{"status","development_source_task_file_reads020"},{"task_input_output","owned immutable Value snapshots; scoped task authority checked by owner ancestry; no raw Handle across suspension"},{"types",llvm::json::Array{"task_scope","task<T>","channel<T>"}}}},
    {"browser_workers",llvm::json::Object{{"status","development_browser_task_jobs"},{"structured_tasks",true},{"compute_effects","subset of task,throw"},{"task_execution","one independent cooperative scheduler per dedicated Worker"},{"task_limits",llvm::json::Object{{"steps",1000000},{"timeout_ms",5000},{"workers",16}}},{"task_authority_transport",false},{"task_io",false},{"main_thread_tasks",false},{"source_support",true},{"guide","docs/browser-workers.md"},{"library","std/worker.nex"},{"compute_entry","worker_compute"},{"commands_entry","worker_commands"},{"execution","dedicated module Worker per running job"},{"maximum_running",2},{"maximum_pending",32},{"maximum_batch",64},{"maximum_timeout_ms",60000},{"wire_bytes",1048576},{"input_output","checked wire values; no functions or files"},{"deadline","queue and worker startup included; host timer termination"},{"delivery","at most once per accepted job; no delivery after close"},{"source_async_await",false},{"parallel_map_workers",false},{"pending",llvm::json::Array{"production_browser_validation","full_current_regression","installed_sdk","platform_editor_validation","task IO beyond whole-file reads/writes and task host adapters"}}}},
    {"wasm_features",llvm::json::Object{{"explicit027_scalar_cpp_development",true},{"source027_test_source","tests/typed_scalar_wasm.py"},{"source_exception_lowering",false},{"source_support",true},{"status","scalar_checked_i64_f64_Node_validated"},{"checked_i64",true},{"checked_arithmetic","real i64 add/sub/mul/neg/div/mod in runtime/wasm_runtime.c"},
      {"command","nex build FILE --target wasm --entry NAME --profile debug|release --json"},{"guide","docs/wasm.md"},
      {"target","wasm32-unknown-unknown"},{"abi",1},{"types",llvm::json::Array{"i64","f64","bool","unit"}},
      {"realms",llvm::json::Array{"shared","client"}},{"effects",llvm::json::Array{}},
      {"javascript_i64","BigInt"},{"host_imports",false},{"wrapper","(await createNexWasm(bytes)).call(argumentArray, {budget})"},
      {"limits",llvm::json::Object{{"functions",128},{"operations",8192},{"function_operations",512},{"parameters",32},{"call_depth",64},{"maximum_budget",10000000},{"memory_bytes",16777216},{"module_bytes",8388608}}},
      {"pending",llvm::json::Array{"full_current_regression","native_reference_typescript_wasm_matrix","actual_browsers","installed_and_portable_sdk","comparable_performance","general_wasm_applications","wasi","heap_values"}}}},
    {"result_propagation",llvm::json::Object{{"operator","?"},{"guide","docs/error-propagation.md"},
      {"operand","result<T>"},{"enclosing_return","result<U>"},{"success","payload"},{"failure","return unchanged code/message from current function"},
      {"evaluations",1},{"nested_expressions",true},{"lambda_boundary","nearest function"},{"native_owned_function_cleanup",true},
      {"native_owner_depth",4096},{"watch_top_level",false},{"pure_watch_helpers",true},{"scalar_verification",false},
      {"checked_traps_caught",false},{"source_try_catch_throw",true},{"explicit_016_migration",true},
      {"integration_pending",llvm::json::Array{"complete_source_and_sdk_regression","platform_execution","installed_editor","migration_and_preservation_gates"}}}},
    {"types",llvm::json::Array{"i64","f64","i32","u8","f32","bool","unit","str","bytes","file","list<T>","Array<T,N>","result<T>","nominal structures","nominal enums","user generic types","function values","task_scope","task<T>","channel<T>","cell<T>"}},
    {"effects",llvm::json::Array(effectNames)},
    {"source_syntax",llvm::json::Object{
      {"language",languageVersion},{"guide","docs/language.md"},{"grammar","docs/grammar.ebnf"},
      {"local_type_inference",llvm::json::Array{"let","var"}},
      {"named_struct_fields","Type(field: value, ...)"},{"immutable_update","base with { field: value, ... }"},
      {"evaluation","source order, once"},{"iteration","for item in list_or_str_or_bytes { ... }"},
      {"unused_results",llvm::json::Object{{"manifest","strict_results"},{"init_default",true},
        {"result_usage","each reachable path before overwrite or exit"},{"value_usage","at least one reachable read per local definition"},{"undeclared_policy","check warnings"},{"strict_check","nex check --strict --json"},
        {"discard","discard: expression;"},{"codes",llvm::json::Array{"E_UNUSED_RESULT","E_UNUSED_VALUE"}}}},
      {"assertion_values","nex test --show-values --json"},
      {"boundary_tests",llvm::json::Object{{"command","nex contract --kind boundaries --symbol NAME [--directory NEW] --json"},
        {"inputs",llvm::json::Array{"i64","bool","str","list<T>","struct"}},
        {"max_string_scalars",boundaryMaxString},{"max_list_length",boundaryMaxList},
        {"max_depth",boundaryMaxDepth},{"max_value_nodes",boundaryMaxNodes},{"max_cases",boundaryMaxCases},
        {"max_case_bytes",boundaryMaxCaseBytes},
        {"parameter_limit",8},{"pure_source_contracts",true},{"body_branches",true},{"counterexamples",true},{"branch_probes",32},{"obligation_probes",64},{"loop_unroll",4},{"proof",false}}}
    }},
    {"file_features",llvm::json::Array{"strict_utf8_text","explicit_directory_capability","read_only_default","atomic_text_replacement","immutable_binary_files","atomic_binary_replacement","bounded_bytes_and_paths","host_owned_descriptors","cooperative_operation_polling","no_implicit_http_capability"}},
    {"file_limits",llvm::json::Object{{"text_bytes",1048576},{"binary_bytes",1048576},{"path_bytes",4096},{"path_components",128}}},
    {"file_platforms",llvm::json::Array{"macos","linux","windows"}},
    {"file_environment",llvm::json::Object{{"root","NEX_FILES_ROOT"},{"write","NEX_FILES_WRITE=1"},{"http_inherits_environment",false}}},
    {"file_guide","docs/files.md"},
    {"resource_guide","docs/resources.md"},
    {"foreign_borrowed_bytes",llvm::json::Object{{"function","borrow_bytes"},{"C_table_prefix","NEX_FFI_V1_BORROWED_BYTES_SIZE"},{"lifetime","calling thread until callback returns"},{"read_only",true},{"maximum_distinct_values",64},{"pinned_prefix","NEX_FFI_V1_PINNED_BYTES_SIZE"},{"retained_view","pin_bytes"},{"publish_view","resource_bytes"}}},
    {"foreign_trap_reporting",llvm::json::Object{
      {"status","development"},{"introduced_toolchain","0.164.0"},{"source_support",true},
      {"header","runtime/nex_ffi.h"},{"guide","docs/ffi-design.md"},{"C_table_prefix","NEX_FFI_V1_TRAP_SIZE"},
      {"function","raise_trap"},{"abi_version",1},{"code_pattern","E_[A-Z0-9_]+"},
      {"code_bytes_min",3},{"code_bytes_max",128},{"message_bytes_max",2048},{"strict_UTF8",true},{"NUL_allowed",false},
      {"copies_packet",true},{"sticky",true},{"valid_status","NEX_FFI_HOST_TRAP"},
      {"original_host_control_precedence",true},{"physical_settlement_required",true},
      {"source_throw",false},{"language_migration_required",false},{"task_ABI",7},
      {"pending",llvm::json::Array{"matching full compiler regression","installed SDK and supported native platforms"}}}},
    {"foreign_boundary",llvm::json::Object{
      {"source_support",true},{"status","experimental_source_ffi"},{"abi_version",1},
      {"header","runtime/nex_ffi.h"},{"host_header","runtime/nex_ffi_host.h"},{"guide","docs/ffi-design.md"},
      {"signature_schema","nex.foreign-signature/1"},{"signature_command","nex ffi FILE --symbol NAME --json"},
      {"owned_external_host",llvm::json::Object{{"source_support",true},{"status","development_typed_C_loader_resources"},{"guide","docs/external-resources-design.md"},{"header","runtime/nex_ffi_resources.h"},{"value_kind",15},{"C_resource_construction",true},{"C_parent_construction",true},{"result_reachable_construction_only",true},{"actual_module_callback_ownership",true},{"per_image_borrow_origin",true},{"call_thread_borrow_lifetime",true},{"lexical_and_request_revocation",true},{"physical_capacity_retained",true},{"source_resource_types",true},{"source_task_bridge",true},{"device_executor",false},{"actual_GPU_NPU_resources",false}}},
      {"invocation_context",llvm::json::Object{{"source_support",true},{"host_schema","nex.foreign-host/1"},{"binding_schema","nex.foreign-binding/1"},{"header","runtime/nex_foreign.h"},{"native_header","runtime/nex_foreign_abi.h"},{"features",llvm::json::Array{"explicit_regular_file_catalogue","relative_operator_paths","no_ambient_grants","lexical_thread_contexts","snapshotted_call_storage","bounded_binding_cache","request_rebinding","native_managed_value_bridge","sticky_native_source_traps","terminal_module_cleanup"}},{"limits",llvm::json::Object{{"configuration_bytes",1048576},{"binding_bytes",1048576},{"cached_bindings",4096},{"cached_binding_utf8_bytes",67108864},{"scope_depth",64},{"arguments",4096}}}}},
      {"module_loading",llvm::json::Object{{"source_support",true},{"executable_members",true},{"executable_members_field","executables"},{"schema","nex.foreign-bundle/1"},{"abi_version",1},{"header","runtime/nex_ffi_module.h"},{"host_header","runtime/nex_ffi_loader.h"},{"platforms",llvm::json::Array{"macos-arm64","macos-x86_64","linux-arm64","linux-x86_64","windows-x86_64"}},{"features",llvm::json::Array{"explicit_host_export_grants","manifest_and_signature_pins","preload_member_hashes","private_snapshot","typed_calls","resource_scope_revocation","physical_image_leases","cooperative_cancellation","content_addressed_image_cache"}},{"limits",llvm::json::Object{{"manifest_bytes",1048576},{"files",128},{"member_bytes",67108864},{"bundle_bytes",268435456},{"exports",1024},{"host_grants",128}}}}},
      {"features",llvm::json::Array{"source_external_declarations","server_ffi_effect","pinned_source_bindings","interpreter_native_calls","browser_server_exclusion","call_scoped_tokens","copied_utf8_and_bytes","immutable_aggregate_inspection","owned_value_forwarding","sticky_host_traps","explicit_fatal_traps","cooperative_polling","thread_checked_contexts","typed_input_validation","typed_return_validation","nominal_builders","borrowed_callable_authority","unit_results","legacy_c_table_prefix"}},
      {"default_limits",llvm::json::Object{{"references",4096},{"copied_bytes",1048576},{"operations",65536}}},
      {"pending",llvm::json::Array{"current_platform_validation","callbacks_into_nex","stable_abi_validation"}}}},
    {"resource_features",llvm::json::Array{"server_file_type","identity_aliases","owned_aggregate_and_capture_values","explicit_close","scope_revocation","bounded_streaming_io","opaque_pure_debug_identity","no_wire_or_browser_authority"}},
    {"host_resource_runtime",llvm::json::Object{
      {"source_support",true},{"status","development_source_files"},{"design","docs/resources-design.md"},
      {"features",llvm::json::Array{"typed_alias_owners","physical_operation_leases","ancestor_revocation","physical_quotas","streaming_regular_files","managed_file_values","profiled_owned_payloads","nested_json_resource_rejection","native_streaming_boundary","joined_request_capabilities"}},
      {"limits",llvm::json::Object{{"default_domain_resources",64},{"maximum_domain_resources",4096},{"domain_depth",8},{"file_call_bytes",1048576}}},
      {"pending",llvm::json::Array{"general_resource_types","stable_ffi_abi","async_tasks","full_platform_sdk_validation"}}}},
    {"realms",llvm::json::Array{"shared","client","server"}},
    {"diagnostic_catalogue",diagnosticCatalogueCapability()},
    {"llm_entry",llmEntryCapability()},
    {"llm_cost",llvm::json::Object{{"status","offline_recorded_trial_accounting"},{"command","nex cost LEDGER.json [--output NEW.json] [--json]"},{"guide","experiments/quality/llm_cost.md"},{"ledger_schema","nex.llm-cost-ledger/1"},{"summary_schema","nex.llm-cost-summary/1"},{"acceptance_schema","nex.llm-acceptance/1"},{"languages",llvm::json::Array{"nex","cpp","python"}},{"python_minimum","3.10"},{"network_requests",false},{"model_calls",false},{"acceptance_commands_executed",false},{"graph_store_opened",false},{"output_overwrite",false},{"missing_usage_estimated",false},{"synthetic_data_is_experiment",false},{"provider_usage_authenticated",false},{"exit_codes",llvm::json::Object{{"complete",0},{"incomplete",1},{"invalid",2}}}}},
    {"features_scope",llvm::json::Object{{"status","legacy_partial_summary"},{"complete",false},{"capability_authority","nex describe --kind index --json"},{"recommended_fields",llvm::json::Array{"llm_entry","source_syntax","effects","diagnostic_catalogue","standard_library","api_documentation","source_formatting","cli_interface","list_construction","text_construction","bytes_construction","types","numeric_features","generic_features","effect_parameters","trait_features","source_exceptions","source_contracts","source_concurrency","project_build","gpu_codegen","opencl_codegen"}},{"legacy_entries_preserved",true}}},
    {"language_pack_contract",llvm::json::Object{{"schema","nex.language-pack-contract/1"},{"authority","selected compiled descriptor"},{"shared_fields",llvm::json::Array{"api_documentation","archived_project_languages","browser_bindings","browser_workers","builtins","bytes_construction","cli_interface","compute","device","diagnostic_catalogue","dns_provider","effect_parameters","effects","features_scope","foreign_borrowed_bytes","foreign_trap_reporting","generic_features","gpu_codegen","http_client_provider","http_file_handlers","http_response_streams","http_storage_transactions","ieee_numeric_kernel","language_pack_contract","list_construction","llm_cost","llm_entry","managed_references","model","native_application_lifetime","native_core","native_debug_image_binding","native_debug_pages","native_debug_session","native_entry_abi","native_runtime_search","native_standalone","native_tool_arguments","opencl_codegen","patch_entities","project_capture_layout","project_languages","resource_executor","resource_regions","result_propagation","runtime_contracts","runtime_diagnostic_messages","scoped_discovery","source_concurrency","source_contracts","source_contracts_development","source_exception_prototype","source_exceptions","source_formatting","source_resources","source_syntax","standard_library","structured_tasks_runtime","task_debugging","task_execution_limits","task_external_completion","task_file_reads","task_file_streams","task_file_streams_host","task_file_streams_prototype","task_file_writes","task_file_writes_host","task_file_writes_prototype","task_foreign_prototype","task_network_transport","task_profile_collector","task_profiling","task_provider_debugging","task_provider_profiling","task_providers","task_shared_providers","task_storage","task_value_retirement","tcp_provider","text_construction","types","wasm_features"}},{"excluded_shared_fields",llvm::json::Array{"schema"}},{"language_alias",llvm::json::Object{{"manifest","language_version"},{"descriptor","version"}}},{"comparison","exact JSON values and types; every declared shared field required"},{"validator","tools/llm/language_pack.py"},{"command","python3 tools/llm/language_pack.py --compiler NEX --resources RESOURCES --check"}}},
    {"features",llvm::json::Array{"functions","recursion","let","var","assignment","if","while","short_circuit","checked_i64","tests","unicode_strings","immutable_lists","structures","algebraic_enums","exhaustive_match","automatic_reference_counting","modules","imports","public_exports","source_bundles","dependency_locks","typescript_backend","web_ui","web_state_update_view","web_request_commands","web_request_cancellation","client_reachability","recoverable_results","typed_json","native_libraries","request_scopes","sqlite_storage","native_http","native_https","principal_storage","cooperative_request_cancellation"}},
    {"builtins",llvm::json::Array{"cell_new<T>(T) -> cell<T> !{state}","cell_read(cell<T>) -> T !{state}","cell_write(cell<T>, T) -> unit !{state}","cell_collect() -> unit !{state}","resource_close(resource) -> bool !{ffi} [server]","resource_is_open(resource) -> bool !{ffi} [server]","list(count,make) | list(values,transform) | list(values,predicate,transform) | list(count,initial,next,emit)","with_tasks(i64, fn(task_scope)->T !{task}) -> T !{task} [callback pure, task, or authorized server task/fs]","task_spawn(task_scope, fn()->T !{task}) -> task<T> !{task} [callback pure, task, or authorized server task/fs]","task_wait(task<T>) -> T !{task}","task_yield() -> unit !{task}","current_task_scope() -> task_scope !{task}","channel_new<T>(task_scope, i64) -> channel<T> !{task}","task_send(channel<T>, T) -> bool !{task}","task_recv(channel<T>) -> result<T> !{task}","task_close(channel<T>) -> bool !{task}","task_cancel(task<T>) -> bool !{task}","parallel_map(list<T>, fn(T)->U, i64) -> list<U> [available-realm pure callback]","as_f64(i64) -> f64","as_i64(f64) -> result<i64>","print(T) -> unit !{io}","assert(bool) -> unit","len(str|bytes|list<T>) -> i64","str(count,make) | str(values,transform) | str(values,predicate,transform) | str(count,initial,next,emit)","str(T) -> str","push(list<T>, T) -> list<T>","push(bytes, i64) -> bytes","set(list<T>, i64, T) -> list<T>","set(bytes, i64, i64) -> bytes","slice(str, i64, i64) -> str","slice(bytes, i64, i64) -> bytes","contains(str, str) -> bool","ok(T) -> result<T>","err<T>(str, str) -> result<T>","is_ok(result<T>) -> bool","unwrap(result<T>) -> T","error_code(result<T>) -> str","error_message(result<T>) -> str","encode_json(T) -> str","decode_json<T>(str) -> result<T>","read_env(str) -> result<str> !{io} [server]","store_get(str) -> result<str> !{db} [server]","store_put(str, str) -> result<bool> !{db} [server]","store_remove(str) -> result<bool> !{db} [server]","store_keys(str) -> result<list<str>> !{db} [server]","file_read_text(str) -> result<str> !{fs} [server]","file_write_text(str, str) -> result<bool> !{fs} [server]","bytes(count,make) | bytes(values,transform) | bytes(values,predicate,transform) | bytes(count,initial,next,emit)","bytes(list<i64>) -> result<bytes>","utf8_bytes(str) -> bytes","decode_utf8(bytes) -> result<str>","encode_base64(bytes) -> str","decode_base64(str) -> result<bytes>","file_read_bytes(str) -> result<bytes> !{fs} [server]","file_write_bytes(str, bytes) -> result<bool> !{fs} [server]","file_open_read(str) -> result<file> !{fs} [server]","file_open_write(str) -> result<file> !{fs} [server]","file_open_append(str) -> result<file> !{fs} [server]","file_read(file, i64) -> result<bytes> !{fs} [server]","file_write(file, bytes) -> result<i64> !{fs} [server]","file_seek(file, i64) -> result<i64> !{fs} [server]","file_size(file) -> result<i64> !{fs} [server]","file_flush(file) -> result<bool> !{fs} [server]","file_close(file) -> bool !{fs} [server]","file_is_open(file) -> bool !{fs} [server]"}},
    {"binary_features",llvm::json::Array{"immutable_contiguous_octets","retained_slice_owners","copied_mutable_host_boundaries","checked_byte_updates","strict_utf8_codecs","canonical_padded_base64","typed_json_base64","binary_files","generic_add_and_wire","bounded_binary_watches"}},
    {"binary_limits",llvm::json::Object{{"octet_min",0},{"octet_max",255},{"standalone_json_raw_bytes",786429},{"partial_watch_slice_octets",255}}},
    {"binary_guide","docs/bytes.md"},
    {"binary_integration_pending",llvm::json::Array{"full_source_regression_and_migration_validation","full_platform_and_installed_sdk_validation"}},
    {"numeric_features",llvm::json::Array{"finite_binary64","decimal_exponent_literals","checked_f64","explicit_numeric_conversions","numeric_wire_numbers","generic_number_bound","checked_i32","checked_u8","finite_binary32","fixed_array_literals"}},
    {"numeric_limits",llvm::json::Object{{"literal_bytes",4096}}},
    {"numeric_integration_pending",llvm::json::Array{"full_platform_and_installed_sdk_validation"}},
    {"match_guide","docs/matching.md"},
    {"match_features",llvm::json::Array{"typed_nested_patterns","match_expressions","ordered_guards","result_patterns","record_patterns","exact_list_patterns","literal_patterns","wildcards","checked_coverage","checked_unreachable_arms","lazy_watch_patterns"}},
    {"match_limits",llvm::json::Object{{"arms",4096},{"pattern_nodes",10000},{"pattern_depth",64},{"pattern_payload",1024},{"coverage_states",100000},{"coverage_depth",128}}},
    {"generic_features",llvm::json::Array{"parametric_body_checking","generic_functions","generic_structures","generic_enums","expected_type_inference","argument_type_inference","checked_monomorphization","derived_instance_context","source_template_patches","builtin_type_constraints","constraint_implication","constrained_numeric_literals","user_traits","coherent_implementations","associated_types","constructor_parameters","partial_type_lambdas","whole_type_lambda_inference","higher_order_kind_signatures","generic_trait_methods","static_trait_dispatch","type_defaults","function_type_defaults"}},
    {"generic_constraints",llvm::json::Object{{"add",llvm::json::Array{"i64","f64","str","bytes","list<T>"}},{"ordered",llvm::json::Array{"i64","f64"}},{"integer",llvm::json::Array{"i64"}},{"number",llvm::json::Array{"i64","f64"}},{"wire","recursive scalar/list/result/nominal payloads without function values or file types, including phantom file arguments"},{"implications",llvm::json::Object{{"integer",llvm::json::Array{"number","add","ordered","wire"}},{"number",llvm::json::Array{"add","ordered","wire"}},{"ordered",llvm::json::Array{"wire"}}}}}},
    {"function_value_features",llvm::json::Array{"typed_named_references","generic_reference_inference","higher_order_calls","snapshot_closures","transitive_captures","identity_equality","native_indirect_calls","typescript_closures","owned_capture_cleanup","lazy_callable_watches"}},
    {"function_value_limits",llvm::json::Object{{"parameters",1024},{"captures",1024},{"closure_nesting",64},{"closure_instances",4096},{"signature_bytes",4096},{"target_name_bytes",4096}}},
    {"function_value_guide","docs/functions.md"},
    {"generic_limits",llvm::json::Object{{"parameters",64},{"instances_per_kind",4096},{"type_expansion_depth",64},{"source_type_depth",128},{"instance_name_bytes",4096}}},
    {"api_features",llvm::json::Array{"endpoint_declarations","api_generation","openapi_3_1","typed_request_validation","generated_client_helpers","generated_server_dispatch","associated_model_projection","constructor_model_parameters","client_trait_library_projection","filtered_server_trait_members"}},
    {"editor_features",llvm::json::Array{"installed_vscode_extension_sources","fresh_compiler_debug_session","byte_checked_original_source_mapping","frozen_source_fallback","workspace_trust_gate","vscode_stdio_language_client","unsaved_source_diagnostics","checked_hover_definition_symbols","versioned_document_updates","checked_symbol_references","project_architecture_debug_launch","pinned_project_launch_plans","dirty_project_buffer_gate"}},
    {"editor_extension_manifest","editor/vscode/package.json"},
    {"editor_project_debug",llvm::json::Object{{"command","nex.debugProject"},{"extension_version","0.7.0"},{"minimum_server_toolchain","0.85.0"},{"kinds",llvm::json::Array{"executable","server"}},{"foreign_launch_field","foreign"},{"launch_field","project"},{"fields",llvm::json::Array{"manifest","component","configuration"}},{"native_executable_only",false},{"plan_checks","before and after native debug preparation"},{"declared_binary_dependencies",true},{"unsaved_compiled_sources_rejected",true},{"guide","docs/editor.md"}}},
    {"editor_analysis",llvm::json::Object{{"command","nex analyze FILE [--overlay FILE] --json"},{"schema","nex.analysis/1"},{"guide","docs/lsp.md"},{"overlay_schema","llm/editor-overlay.schema.json"},{"analysis_schema","llm/editor-analysis.schema.json"},{"references_command","nex analyze FILE --references [--overlay FILE] --json"},{"references_schema","llm/editor-references.schema.json"},{"references_format","nex.analysis/2"},{"identifiers_command","nex analyze FILE --details [--overlay FILE] --json"},{"identifiers_schema","llm/editor-identifiers.schema.json"},{"identifiers_format","nex.analysis/3"},{"identifiers_limits",llvm::json::Object{{"entries",200000},{"identifier_json_bytes",8388608},{"detail_utf8_bytes",16384}}},{"references_coverage",llvm::json::Array{"function_calls_and_values","lexical_declarations_reads_writes","nominal_constructor_calls_patterns","struct_fields","type_annotations_and_arguments","lexical_type_parameters","trait_contracts_and_implementation_bindings","enum_variant_declarations","import_aliases"}},{"references_limits",llvm::json::Object{{"locations",10000},{"result_bytes",8388608}}},{"references_pending",llvm::json::Array{"closed_unreachable_files","cross_workspace_buffers"}},{"graph_writes",false},{"source_writes",false},{"execution",false}}},
    {"language_server",llvm::json::Object{{"command","nex lsp"},{"protocol","LSP 3.17"},{"transport","stdio"},{"position_encoding","utf-16"},{"sync","full"},{"adapter","editor/lsp/server.py"},{"editor_client","editor/vscode/language.js"},{"vscode_extension_version","0.6.0"},{"methods",llvm::json::Array{"diagnostics","hover","definition","documentSymbol","references"}},{"status","development_validation_pending"}}},
    {"editor_integration_pending",llvm::json::Array{"current_compiler_sdk_acceptance","wider_ide_platform_matrix","lsp_wider_editor_matrix","lsp_completion_references_rename","studio","marketplace_publication"}},
    {"debug_features",llvm::json::Array{"dwarf_parameters","dwarf_locals","lexical_scopes","bounded_value_previews","read_only_frame_json","lldb_dap_launch","checked_pure_expressions","exact_typed_frame_capture","isolated_expression_interpreter","nex_dap_watches","paged_computed_values","demand_driven_aggregate_reads","paged_native_indexed_roots","bounded_backend_variables_requests","constant_time_indexed_child_lookup","frame_module_identity_guard","core_recorded_mapping_image_guard"}},
    {"native_debug_session",llvm::json::Object{{"schema","nex.debug-session/1"},{"schema_file","llm/debug-session.schema.json"},{"guide","docs/server-debugging.md"},{"application_kinds",llvm::json::Array{"executable","http_server"}},{"host_only",true},{"request_deadlines_preserved",true},{"argument_limits",llvm::json::Object{{"arguments",128},{"member_bytes",4096},{"total_bytes",65536}}}}},
    {"native_debug_image_binding",llvm::json::Object{{"selected_frame","executable_or_captured_owned_native_image"},{"function_names_are_not_image_identity",true},{"owned_image_hash","sha256"},{"owned_image_uuid",true},{"requires_matching_manifest",true},{"linux_core_requires_recorded_mapping",true},{"ambiguous_same_path_image_rejected",true},{"content_addressed_build_directory",true},{"recorded_mapping_sources",llvm::json::Array{"minidump_memory_region","elf_nt_file"}}}},
    {"native_core",llvm::json::Object{{"schema","nex.core-report/1"},{"guide","docs/core-debugging.md"},{"reader","debug/core_report.py"},{"formats",llvm::json::Array{"elf64","macho64","minidump64"}},{"readonly",true},{"requires_retained_build",true},{"requires_matching_compiler",true},{"portable_capsule",true},{"owned_images",true},{"capsule",llvm::json::Object{{"schema","nex.core-capsule/1"},{"schema_document","llm/core-capsule.schema.json"},{"helper","tools/core_capsule.py"},{"matching_host_only",true},{"original_paths_required",false},{"source_foreign_declarations",false},{"non_system_dependencies",false},{"captured_first_party_images",true},{"file_limit",int64_t(4096)},{"total_bytes_limit",int64_t(35433480192)},{"copy_timeout_seconds",int64_t(900)}}},{"operation_precision","explicit_source_candidates"},{"limits",llvm::json::Object{{"core_bytes",int64_t(32)*1024*1024*1024},{"threads",64},{"frames",64},{"timeout_seconds_default",60},{"timeout_seconds_maximum",300}}}}},
    {"native_debug_pages",llvm::json::Object{{"root_types",llvm::json::Array{"list<T>","bytes"}},{"page_items",1000},{"maximum_index",2147483647},{"maximum_indexed_children",2147483647},{"page_schema","llm/dap-native-page.schema.json"},{"metadata_field","body.nex.native_page"},{"requires_matching_nex_dap_bridge",true},{"native_preview_not_exact_wire_value",true}}},
    {"debug_guide","docs/debugging.md"},
    {"graph_features",llvm::json::Array{"persistent_operation_ids","typed_operation_tree","lexical_binding_edges","paged_operation_context","deterministic_operation_sites","history_preserving_operation_index","persistent_module_ids","persistent_type_ids","paged_declaration_context","transitive_dependency_context","snapshot_scoped_identity_reconciliation","atomic_identity_pages","history_preserving_declaration_backfill"}},
    {"diagnostic_features",llvm::json::Array{"native_operation_sites","native_application_identity","manifest_checked_trap_mapping","archived_native_log_mapping","bounded_native_trap_records","request_operator_diagnostics"}},
    {"runtime_diagnostic_messages",llvm::json::Object{{"source_and_frontend_length_aware",true},{"embedded_NUL_preserved",true},{"frontend_hash_includes_complete_message",true},{"native_record_message_input_bytes",4096},{"native_record_code_input_bytes",128},{"native_record_UTF8_safe",true},{"native_record_truncation_flags",true},{"legacy_C_string_entries_preserved",true},{"legacy_Trap_and_LocatedTrap_layouts_preserved",true},{"task_error_mailbox_message_bytes",4096},{"foreign_raise_trap_contract_unchanged",true},{"guide","docs/native-diagnostics.md"}}},
    {"native_diagnostic_guide","docs/native-diagnostics.md"},{"native_diagnostic_schema","llm/native-diagnostics.schema.json"},
    {"native_application_lifetime",llvm::json::Object{{"normal_and_checked_failure_cleanup",true},{"checked_failure_exit",70},{"request_capabilities_added",false},{"request_budgets_added",false},{"embedding_request_scope","explicit"},{"forced_termination_cleanup",false},{"guide","docs/incremental.md"}}},
    {"native_diagnostic_limits",llvm::json::Object{{"record_bytes",65536},{"records",32},{"source_descriptor_bytes",16384},{"message_input_bytes",4096},{"code_input_bytes",128},{"log_bytes",4194304},{"manifest_bytes",67108864},{"json_depth",64}}},
    {"operation_guide","docs/operations.md"},{"operation_schema","llm/operations.schema.json"},{"operation_identity_policy","nex.operation-identity/1"},{"graph_database_schema",4},
    {"history_features",llvm::json::Array{"atomic_head_transition_journal","exact_archived_source_hashes","declared_change_labels","paged_changes","optimistic_archived_restore","history_preserving_schema4"}},
    {"history_limits",llvm::json::Object{{"page_records",1000},{"maximum_offset",10000000},{"note_bytes",1024},{"actor_bytes",128},{"record_bytes",16384}}},
    {"history_guide","docs/history.md"},{"history_schema","llm/history.schema.json"},
    {"snapshot_features",llvm::json::Array{"consistent_sqlite_backup","committed_wal_capture","preserved_graph_rows_and_ids","no_source_schema_migration","new_directory_recovery","source_deleted_replay","sha256_database_manifest","cooperative_deadline"}},
    {"snapshot_limits",llvm::json::Object{{"manifest_bytes",65536},{"json_depth",16},{"tables",64},{"timeout_seconds_default",60},{"timeout_seconds_minimum",1},{"timeout_seconds_maximum",3600}}},
    {"snapshot_external_artifacts_included",false},{"snapshot_guide","docs/snapshots.md"},{"snapshot_schema","llm/graph-snapshot.schema.json"},
    {"project_features",llvm::json::Array{"declared_source_language_guard","root_version_preflight_before_store","reachable_library_language_guard","declared_project_schema_guard","legacy_omitted_metadata","archived_manifest_independence"}},
    {"project_manifest_schema","llm/project.schema.json"},{"compatibility_guide","docs/compatibility.md"},
    {"project_build",llvm::json::Object{{"foreign_projection_schema","llm/project-foreign-projection.schema.json"},{"foreign_package_option","--foreign HOST.json"},{"manifest_schema","nex.project-build/1"},{"manifest_file","nex.build.json"},{"schema_file","llm/project-build.schema.json"},{"guide","docs/project-build.md"},{"plan_command","nex project --kind plan --json"},{"build_command","nex project --kind build --json"},{"package_command","nex project --kind package --directory NEW_DIRECTORY --json"},{"test_build_command","nex project --kind build-test --component NAME --symbol TEST --json"},{"project_task_guide","docs/project-tasks.md"},{ "task_workload_guide","docs/task-workloads.md"},{"task_workload_state_schema","llm/task-workload-state.schema.json"},{"project_capture_schema","llm/project-capture.schema.json"},{"run_command","nex project --kind run --component NAME --json"},{"test_command","nex project --kind test --json"},{"debug_command","nex project --kind debug --component NAME --adapter nex-dap --json"},{"profile_command","nex project --kind profile --component NAME --configuration PROFILE_CONFIG --json"},{"server_workload",llvm::json::Object{{"schema","nex.server-workload/1"},{"schema_file","llm/server-workload.schema.json"},{"result_schema","llm/server-workload-result.schema.json"},{"guide","docs/server-workload.md"},{"runner","tools/server_workload.py"},{"profile_command","nex project --kind profile --component NAME --configuration PROFILE_CONFIG --workload FILE --json"},{"definition_bytes",1048576},{"maximum_requests",4096},{"maximum_concurrency",64},{"loopback_only",true},{"task_capture_replay",true}}},{"action_schema_file","llm/project-action.schema.json"},{"package_schema","nex.project-package/1"},{"package_schema_file","llm/project-package.schema.json"},{"artifact_kinds",llvm::json::Array{"source","executable","static_library","shared_library","server","web"}},{"dependency_linkage",llvm::json::Array{"source","static","dynamic"}},{"features",llvm::json::Array{"disjoint_component_roots","checked_direct_import_edges","acyclic_component_dependencies","named_build_configurations","readonly_checked_plan","captured_source_closures","native_and_web_artifacts","checked_static_archive_consumption","multiple_concrete_library_exports","single_application_runtime","macos_linux_shared_images","captured_owned_image_closure","shared_image_lldb_frames","shared_image_core_capsules","project_application_packages","project_foreign_pin_projection","per_application_foreign_grants","project_foreign_package_tasks","project_web_distribution_packages","project_binary_execution","project_owned_tests","project_test_build_only","project_architecture_tasks","project_architecture_replay","project_native_debug_descriptors","project_server_debug_descriptors","editor_http_server_launches","project_native_profiles","project_server_workload_profiles","captured_project_diagnostics","explicit_consumer_template_instantiations","no_graph_head_synchronization"}},{"limits",llvm::json::Object{{"manifest_bytes",262144},{"components",128},{"configurations",32},{"selected_source_bytes",67108864},{"plan_bytes",8388608},{"tests",256},{"test_response_bytes",32768}}},{"pending",llvm::json::Array{"windows_dll_output","packaged_debug_provenance","server_workload_debug","project_task_editor_commands","fully_static_executables","resolved_artifact_dependency_report","source_concurrency","gpu_npu_adapters"}}}},
    {"string_debug_features",llvm::json::Array{"unicode_scalar_shape","bounded_text_range_captures","whole_string_compatibility","binding_and_callable_alias_range_consistency","readonly_utf8_streaming_provider","per_stop_checkpoint_cache"}},
    {"string_debug_limits",llvm::json::Object{{"range_scalars",4096},{"range_bytes",16384},{"provider_chunk_bytes",65536},{"provider_scan_bytes",32*1048576},{"observed_text_scalars",100000}}},
    {"string_debug_capture_kind","text_range"},{"string_debug_guide","docs/string-debug.md"},{"string_debug_schema","llm/text-range.schema.json"},
    {"graph_query_features",llvm::json::Array{"literal_symbol_search","literal_source_search","bounded_declaration_preview","archived_input_selection","paged_dependency_radius","reverse_static_references","explicit_depth_boundary","independent_node_edge_pages","revision_source_namespace_query_identity","brief_function_context"}},
    {"graph_query_entities",llvm::json::Array{"module","type","function","endpoint"}},
    {"graph_query_limits",llvm::json::Object{{"query_bytes",1024},{"symbol_bytes",8192},{"label_bytes",8192},{"id_bytes",128},{"preview_bytes",2048},{"page_rows",1000},{"offset",10000000},{"depth",8},{"collection_budget_bytes",65536},{"response_bytes",262144}}},
    {"graph_query_guide","docs/queries.md"},{"graph_query_schema","llm/graph-query.schema.json"},
    {"frontend_diagnostic_features",llvm::json::Array{"captured_source_inputs","parser_binder_checker_context","explicit_partial_source_closure","bounded_utf8_or_base64_preview","content_diagnostic_identity","uncommitted_candidate_context","watch_frame_bound_context","preserved_runtime_operation_metadata"}},
    {"frontend_diagnostic_limits",llvm::json::Object{{"preview_bytes",4096},{"label_bytes",1024}}},
    {"frontend_diagnostic_guide","docs/frontend-diagnostics.md"},{"frontend_diagnostic_schema","llm/frontend-diagnostics.schema.json"},
    {"graph_identity_policy","nex.graph-identity/1"},{"graph_identity_schema",1},{"graph_guide","docs/graph.md"},{"graph_schema","llm/graph-identity.schema.json"},
    {"patch_entities",llvm::json::Array{"function","endpoint","type","operation","trait","impl"}},
    {"patch_features",llvm::json::Array{"expected_head","whole_bundle_recheck","atomic_multi_module","explicit_definition_kind","source_type_templates","source_trait_implementations","persistent_declaration_ids","local_operation_replacements","exact_source_guard","single_syntax_fragment","overlap_rejection","isolated_comment_boundaries"}},
    {"operation_source_kinds",llvm::json::Array{"expression","statement","pattern"}},
    {"patch_limits",llvm::json::Object{{"file_bytes",4194304},{"json_depth",64},{"replacements",1000},{"fragment_tokens",100000},{"source_preview_bytes",4096}}},
    {"parser_limits",llvm::json::Object{{"syntax_recursion",256},{"expression_chain",256},{"expression_tree_depth",256}}},
    {"graph_identity_limits",llvm::json::Object{{"declaration_nodes",100000},{"dependency_edges",2000000},{"page_nodes",1000},{"manifest_bytes",4194304},{"context_source_bytes",4096},{"context_definition_bytes",8192},{"context_references",100},{"symbol_bytes",8192},{"operation_path_bytes",8192},{"id_bytes",128}}},
    {"expression_guide","docs/expressions.md"},{"debug_frame_schema","llm/debug-frame.schema.json"},
    {"partial_debug_frame_schema","llm/debug-frame-v2.schema.json"},{"debug_frame_protocols",llvm::json::Array{"nex.debug-frame/1","nex.debug-frame/2"}},
    {"debug_wire_schema","llm/debug-wire.schema.json"},{"debug_value_protocol","nex.debug-wire/1"},{"debug_runtime_view","nex.runtime-view/3"},{"debug_expression_protocol","nex.debug-expression/3"},
    {"native_entry_abi",llvm::json::Object{{"schema","nex.native-entry-abi/1"},{"schema_document","llm/native-entry-abi.schema.json"},{"guide","docs/native-entry-abi.md"},{"command","nex build --library --entry NAME --json"},{"guide_kind","native-entry-abi"},{"result_field","native_entry_abi"},{"metadata_field","native_entry_abi"},{"signatures_from_verified_llvm",true},{"source_error_output_explicit",true},{"selected_roots_only",true},{"task_entries_require_executor",true},{"matching_runtime_required",true},{"stable_public_abi",false}}},
    {"native_tool_arguments",llvm::json::Object{{"guide","docs/incremental.md"},{"response_file_dialect","GNU"},{"encoding","UTF-8"},{"application_argv_unchanged",true},{"private_directory_mode","0700"},{"private_file_mode","0600"},{"successful_files_removed",true},{"failed_files_retained_in_diagnostic",true},{"hosts",llvm::json::Array{"macos","linux"}},{"windows_host_validation","pending"}}},
    {"build_features",llvm::json::Array{"gnu_native_tool_response_files","native_checked_i64_ssa","cold_integer_failure_calls","cold_native_assertions","native_module_compilation","native_function_compilation","function_source_invalidation","frozen_debug_source_maps","interface_type_invalidation","verified_native_object_cache","compilation_dependency_index","explicit_native_toolchains","target_abi_probe","architecture_isolated_caches","macos_cross_compilation","linux_native","explicit_linker_selection","streamed_artifact_copy","relative_host_sdk","explicit_archive_debug_tools","ios_explicit_sdk_archives","windows_explicit_gnu_ucrt_core"}},
    {"windows_core_target",llvm::json::Object{{"architectures",llvm::json::Array{"x86_64","aarch64"}},{"environment","gnu"},
      {"runtime","ucrt-static"},{"artifacts",llvm::json::Array{"executable","static_library"}},{"profiles",llvm::json::Array{"debug","release","profile"}},
      {"explicit_toolchain",true},{"explicit_component_notices",true},{"host_execution",true},{"application_packaging",false},
      {"database",true},{"explicit_target_sqlite",true},{"files",true},{"environment_access",true},
      {"environment_encoding","strict_utf8_utf16"},{"source_foreign_loading",true},{"verified_foreign_architectures",llvm::json::Array{"x86_64"}},{"profiling",true},{"guide","docs/windows.md"}}},
    {"ios_archive_target",llvm::json::Object{{"host","macos"},{"artifact","static_library"},{"device_architectures",llvm::json::Array{"arm64"}},
      {"simulator_architectures",llvm::json::Array{"arm64","x86_64"}},{"profiles",llvm::json::Array{"debug","release"}},
      {"explicit_toolchain",true},{"explicit_sysroot",true},{"versioned_target",true},{"host_execution",false},
      {"application_packaging",false},{"source_foreign_loading",false},{"guide","docs/ios.md"}}},
    {"mobile_project_generation",llvm::json::Object{{"tool","tools/mobile_project.py"},{"guide","docs/mobile.md"},
      {"platforms",llvm::json::Array{"ios","android","harmonyos","hyperos"}},{"ui","webview"},
      {"mobile_devices",llvm::json::Object{{"import","std/mobile.nex"},{"option","--mobile-features"},
        {"schema","nex.mobile-features/1"},{"xiaomi","Android-compatible HyperOS"},{"permissions","explicit opt-in"},
        {"gpu",llvm::json::Array{"OpenGL ES 3.0","OpenGL ES 3.1","Metal","WebGL2"}}}},
      {"harmonyos",llvm::json::Object{{"api",12},{"runtime","ArkWeb"},{"local_only",true},
        {"hap_option","--build-hap"},{"run_option","--run-hap"},{"run_requires","explicit HDC target"}}},
      {"android_modules",llvm::json::Object{{"option","--android-modules"},{"schema","nex.android-modules/1"},
        {"delivery","at-least-once"},{"acknowledgement","explicit"},{"result_types",llvm::json::Array{"string","bool","i32"}}}},{"source_backend","typescript-react"},
      {"capacitor_version","8.5.3"},{"artifact","native_project"},{"ios_dependencies","checksum_pinned_local_xcframework"},
      {"api_origin_option","--api-origin"},{"api_transport","bounded_https_fetch_cors"},{"api_credentials","runtime_bearer"},
      {"offline_cache",true},{"automatic_signing",false},{"automatic_installation",false},{"native_archive_target",false}}},
    {"server_cors",llvm::json::Object{{"option","--cors-origin"},{"maximum_origins",16},{"wildcards",false},{"cookies",false},{"preflight_authentication",false},{"api_authentication","bearer"},{"guide","docs/mobile-api.md"}}},
    {"host_sdk_schema","llm/sdk-host.schema.json"},{"sdk_bundle_tool","tools/sdk_bundle.py"},{"sdk_bundle_platforms",llvm::json::Array{"macos","linux"}},
    {"application_package_command","nex package [file] --directory NEW [--target server] [--foreign HOST.json] [--notices FILE] [--dpkg-notices] --json"},
    {"application_package_platforms",llvm::json::Array{"macos","linux"}},
    {"application_package_schema","llm/application-package.schema.json"},
    {"application_package_guide","docs/packaging.md"},
    {"application_package_foreign",llvm::json::Object{{"source_support",true},{"project_support",true},
      {"projection_schema","llm/foreign-projection.schema.json"},
      {"preparation_schema","llm/foreign-package.schema.json"},
      {"features",llvm::json::Array{"explicit_operator_grant","reachable_library_exports","recursive_native_dependencies","complete_component_notices","relocated_manifest_pins","checked_source_projection","preserved_graph_history","preserved_module_image_identity","executable_relative_catalogue","captured_file_integrity"}},
      {"catalogue_capture_limits",llvm::json::Object{{"bytes",134217728},{"files",8190},{"notice_member_bytes",67108864}}},
      {"limits",llvm::json::Array{"matching_host_target","native_loader_dependencies_only","trusted_native_code","current_platform_validation_pending"}}}},
    {"application_package_limits",llvm::json::Array{"host_platform_assembly","external_platform_runtime","execution_verified_separately","no_web_assets_or_runtime_secrets","no_gui_installer_or_notarization"}},
    {"native_runtime_search",llvm::json::Object{{"status","development"},{"platform","ELF/Linux"},{"selected_libraries",llvm::json::Array{"sqlite","openssl_ssl","openssl_crypto"}},{"ordering","selected SONAME aliases precede overlapping selected directories"},{"conflicting_requirements","E_TARGET_LIBRARY"},{"missing_or_mismatched_selected_alias","E_TARGET_LIBRARY"},{"static_archive_directories",false},{"dynamic_inputs","direct ELF images"},{"language_migration_required",false},{"guide","docs/native-runtime-search.md"}}},
    {"native_standalone",llvm::json::Object{
      {"command","nex build --standalone"},{"profile","release"},{"targets",llvm::json::Array{"native","server"}},
      {"embedded_notices",true},{"external_providers",false},{"guide","docs/standalone.md"}}},
    {"native_toolchain_schema","llm/toolchain.schema.json"},{"native_target_policy","64-bit host ABI; macOS arm64/x86_64 cross-builds on macOS; run/test/debug/profile require host architecture; target libraries must be supplied for cross-storage/server builds"},
    {"build_guide","docs/incremental.md"},{"linux_guide","docs/linux.md"},{"toolchain_fingerprint","nex.toolchain-snapshot/2"},
    {"memcheck",llvm::json::Object{{"schema","nex.memcheck/1"},{"guide","docs/memcheck.md"},
      {"modes",llvm::json::Array{"source","binary","pid","report","gpu","npu"}},
      {"managed_scope","shallow handle and object allocations, grouped by allocation site"},
      {"attribution","profile build key, graph revision, function hash, source and node id when available"}}},
    {"profile_features",llvm::json::Array{"native_function_instrumentation","graph_attributed_wall_time","bounded_trace_events","managed_shallow_allocations","tracy_cpu_zones","tracy_named_memory_pools"}},
    {"profile_guide","docs/profiling.md"},
    {"verification_features",llvm::json::Array{"snapshot_bound_contracts","z3_checked_scalar_proofs","inductive_while_invariants","loop_termination_rankings","inlined_pure_calls","counterexample_models","replayable_smt_queries","explicit_unproven_status"}},
    {"verification_guide","docs/verification.md"},
    {"runtime_contracts",llvm::json::Object{{"status","development_checked_source_projection"},{"command","nex contract FILE --kind runtime --contracts FILE.json --directory NEW --json"},{"guide","docs/runtime-contracts.md"},{"contract_schema","nex.verification-contracts/1"},{"receipt_schema","nex.runtime-contract-candidate/1"},{"ordinary_source_revision",true},{"original_preserved",true},{"roots","ordinary concrete or generic source functions with checked value signatures and declared effects"},{"predicates","checked pure source expressions over parameters and the completed result"},{"failure_code","E_ASSERT"},{"normal_returns_after_finally",true},{"recursive_calls",true},{"loop_checks",true},{"proof_performed",false},{"language_migration_required",false},{"installed_sdk_accepted",false},{"pending",llvm::json::Array{"matching full regression and installed SDK acceptance","source contract syntax"}},{"session_schema","nex.runtime-contract-session/1"},{"body_lowering","ordinary_private_function"},{"projection_introduces_closures",false},{"loop_receipt_schema","nex.runtime-contract-candidate/2"},{"loop_session_schema","nex.runtime-contract-session/2"},{"loop_annotations","selected source while coordinates; nonempty invariants and i64 decreases"},{"loop_lowering","ordinary_private_pure_head_function"},{"unannotated_loops_instrumented",false},{"value_receipt_schema","nex.runtime-contract-candidate/3"},{"value_session_schema","nex.runtime-contract-session/3"},{"predicate_scope","pure_source_expressions"},{"root_effects_in_predicates",false},{"value_loop_bindings","i64/bool only"},{ "generic_roots",true},{"generic_root_scope","source_template_all_instantiations"},{"concrete_instance_roots",false},{"generic_receipt_schema","nex.runtime-contract-candidate/4"},{"generic_session_schema","nex.runtime-contract-session/4"}}},
    {"project_capture_layout",llvm::json::Object{{"platform","Windows"},{"new_workspace_layout","common-prefix relocation"},{"archived_capture_unchanged",true},{"existing_unmarked_layout",true},{"child_working_directory_limit","Windows process-creation MAX_PATH limit still applies"},{"guide","docs/project-tasks.md"}}},
    {"task_features",llvm::json::Array{"task_contracts","pinned_acceptance_intent","requirement_graph_linkage","multi_program_snapshots","acceptance_checks","checkpointed_receipts","task_input_replay","isolated_replay_graph","readonly_receipt_replay","process_group_cleanup","pinned_native_toolchains","foreign_build_acceptance","trusted_toolchain_replay","reviewed_foreign_catalogues","captured_foreign_inventory","trusted_foreign_replay","owned_foreign_temporary_files","project_architecture_tasks","project_architecture_replay","compact_windows_project_capture","project_configurations","direct_project_native_supervision","project_task_packages","project_foreign_package_tasks","pinned_package_notices","project_task_server_workloads","captured_workload_inputs","synthetic_workload_runtime_state","hardware_bound_request_budgets"}},
    {"task_guide","docs/tasks.md"},{"task_schema","llm/task.schema.json"},
    {"task_catalogue_command","nex foreign HOST.json --json"},{"task_foreign_field","foreign_hash"},
    {"trait_features",llvm::json::Array{"parametric_contracts","named_implementations","associated_value_types","constructor_kinds","generic_methods","ordinary_function_bindings","static_dispatch","method_references","overlap_rejection","orphan_ownership","finite_witnesses","source_declaration_patches","history_preserving_015_migration"}},
    {"trait_limits",llvm::json::Object{{"declarations",4096},{"implementations",4096},{"members_per_trait",1024},{"self_plus_method_parameters",64},{"constructor_arity",64},{"obligation_depth",64},{"obligation_steps",4096}}},
    {"trait_integration_pending",llvm::json::Array{"full_current_regression","installed_sdk","linux_matrix","extended_generic_watch_context","trait_projection_full_matrix","release_sanitizers"}},
    {"not_yet_supported",llvm::json::Array{"async","general_wasm_applications","gpu","effect_handlers","mutable_collections","cyclic_module_imports","remote_package_registry"}},
    {"specification","docs/language.md"},{"grammar","docs/grammar.ebnf"},{"llm_prompt","llm/SYSTEM_PROMPT.md"},{"web_guide","docs/web.md"},{"server_guide","docs/server.md"},{"api_guide","docs/api.md"},
    {"discovery_commands",llvm::json::Array{"nex guide --kind prompt --json","nex guide --kind language --json","nex guide --kind grammar --json","nex guide --kind protocol --json","nex guide --kind web --json","nex guide --kind server --json","nex guide --kind api --json","nex api FILE --json"}}};

  if(isTypedSourceErrorLanguage(currentSourceLanguage)){
    auto &errors=*result.getObject("source_exceptions");
    errors["status"]="public027_typed_source_development";
    errors["typed_payloads"]=true;errors["handler_filters"]=true;errors["finally"]=true;
    errors["filters_finally_typed_payloads"]=true;errors["public027_CLI_enabled"]=true;
    errors["payload"]=llvm::json::Array{"str code and str message","checked typed T with a concrete key and base kind"};
    errors["task_ABI7_delivery_accepted"]=false;
    auto &typed=*errors.getObject("typed_payload_development");
    typed["status"]="public027_typed_source_development";
    typed["source_syntax"]=true;typed["source_language_027_enabled"]=true;typed["source_handler_delivery_enabled"]=true;
    typed["source027_archive_scope"]="ordinary checked027 CLI and explicit retained-version APIs; migration is required for older graphs";
    typed["source027_authority_scope"]="native/reference owned file/resource and callable/task payloads follow checked lifetimes; browser excludes file/FFI/server authority";
    typed["source027_development_typescript_map"]="nex.development-typescript/027-3";
    typed["source027_typescript_map"]="nex.typescript-map/2";typed["source027_typescript_public_revision"]=true;
    typed["source027_development_task_descriptor_abi"]="0x4e45585400002702";
    typed["source027_task_descriptor_abi"]="0x4e45585400000007";
    auto &delivery=*typed.getObject("source027_native_delivery");delivery["public_cli"]=true;
    delivery["status"]="public027_native_project_delivery_development";
    (*typed.getObject("source027_browser_delivery"))["public_CLI"]=true;
    (*typed.getObject("source027_browser_delivery"))["status"]="public027_checked_browser_delivery_development";
    (*typed.getObject("source027_graph_snapshot_development"))["ordinary027_CLI"]=true;
    errors["retained_source_providers"]=llvm::json::Object(*errors.getObject("source_providers"));
    (*errors.getObject("retained_source_providers"))["source_languages"]=llvm::json::Array{"0.25","0.26"};
    auto &providers=*errors.getObject("source_providers");
    providers["record_schema"]="nex.native-task-provider/14";providers["profile_record_schema"]="nex.native-task-provider/15";providers["debug_record_schema"]="nex.native-task-provider/16";
    providers["static_plan_schema"]="nex.project-static-task-linkage/5";providers["shared_plan_schema"]="nex.project-task-linkage/14";providers["profile_plan_schema"]="nex.project-task-linkage/15";providers["debug_plan_schema"]="nex.project-task-linkage/16";
    providers["descriptor_abi"]="0x4e45585400000007";providers["guide"]="docs/typed-error-providers.md";providers["guide_kind"]="typed-error-provider";
    for(const auto *name:{"task_providers","task_shared_providers","task_provider_profiling","task_provider_debugging"}){
      auto &contract=*result.getObject(name);contract["status"]="public027_source_provider_integration_candidate";contract["execution_task_abi"]=7;
      contract["record_schema_file"]="llm/native-typed-error-task-provider.schema.json";contract["plan_schema_file"]="llm/project-typed-error-task-linkage.schema.json";
      auto schema=std::string(name)=="task_provider_profiling"?15:std::string(name)=="task_provider_debugging"?16:14;
      contract["record_schema"]="nex.native-task-provider/"+std::to_string(schema);
      contract["plan_schema"]=std::string(name)=="task_providers"?"nex.project-static-task-linkage/5":"nex.project-task-linkage/"+std::to_string(schema);
      contract["retained_execution_task_abis"]=llvm::json::Array{3,4,5,6};
    }
    auto &windowsTasks=*result.getObject("structured_tasks_runtime")->getObject("windows_cpu_tasks");
    windowsTasks["source_provider_images"]=true;windowsTasks["debugging"]=true;
    auto &fileTasks=*result.getObject("task_file_streams");
    fileTasks["scoped_metadata"]=llvm::json::Array{"stat","list_dir","walk","glob","mkdir","temp_file","rename","remove_file","remove_dir"};
    fileTasks["atomic_publish_bytes"]=int64_t(8*1024*1024);
    // Keep platform lists consistent with the enabled Windows runtime paths.
    // Physical execution receipts remain distinct from SDK delivery acceptance.
    for(const auto *name:{"source_concurrency","task_file_reads","task_profiling","task_debugging","task_providers","task_shared_providers","task_provider_profiling","task_provider_debugging","task_file_writes_host"})
      (*result.getObject(name))["native_platforms"]=llvm::json::Array{"macOS 64-bit","Linux 64-bit","Windows x86-64 GNU/UCRT"};
    (*result.getObject("task_file_streams_host"))["platforms"]=llvm::json::Array{"macOS","Linux","Windows x86-64 GNU/UCRT"};
    (*result.getObject("structured_tasks_runtime")->getObject("http_server"))["platforms"]=llvm::json::Array{"macOS","Linux","Windows x86-64 GNU/UCRT"};
    for(const auto *name:{"task_file_reads","task_profiling","task_provider_profiling","task_provider_debugging"})
      (*result.getObject(name))["windows"]=true;
    for(const auto *name:{"task_file_streams","task_file_streams_prototype"})(*result.getObject(name))["execution_ABI"]=7;
    for(const auto *name:{"task_profiling","task_debugging"})(*result.getObject(name))["execution_task_abi"]=7;
    auto &http=*result.getObject("structured_tasks_runtime")->getObject("http_request_host_prototype");http["execution_task_abi"]=7;http["retained_execution_task_abis"]=llvm::json::Array{3,4,5,6};
    auto &wasm=*result.getObject("wasm_features");wasm["source027_scalar_public"]=true;
    llvm::json::Object native(delivery),browser(*typed.getObject("source027_browser_delivery"));
    native["language"]=languageVersion;browser["language"]=languageVersion;
    native["status"]="public_typed_native_project_development";browser["status"]="public_typed_checked_browser_development";
    errors["current_delivery"]=llvm::json::Object{{"language",languageVersion},{"native",std::move(native)},{"browser",std::move(browser)},{"task_execution_ABI",7},{"checked_source_maps",true},{"graph_snapshots",true},{"ordinary_CLI",true},{"installed_SDK_accepted",false},{"platform_acceptance_complete",false}};
    if(isContractsLanguage(currentSourceLanguage)){
      errors["status"]="public_typed_source_errors";errors["public027_CLI_enabled"]=false;errors["public028_CLI_enabled"]=false;
      typed["status"]="retained027_typed_source_features";
      typed["source027_archive_scope"]="retained 0.27 APIs and explicit history-preserving migration to 0.30";
      (*typed.getObject("source027_native_delivery"))["public_cli"]=false;
      (*typed.getObject("source027_browser_delivery"))["public_CLI"]=false;
      (*typed.getObject("source027_graph_snapshot_development"))["ordinary027_CLI"]=false;
      errors["retained_typed_source_providers"]=llvm::json::Object(providers);
      (*errors.getObject("retained_typed_source_providers"))["source_languages"]=llvm::json::Array{"0.27"};
      (*errors.getObject("retained_typed_source_providers"))["ordinary_CLI"]=false;
      providers["source_languages"]=llvm::json::Array{languageVersion};
      wasm["source027_scalar_public"]=false;wasm["source028_scalar_public"]=false;
      auto &current=*errors.getObject("current_delivery");
      (*current.getObject("browser"))["development_map"]="nex.development-typescript/028-1";
      (*current.getObject("browser"))["test"]="tests/typed_web_delivery.py --source-language 0.28";
      (*current.getObject("native"))["project_test"]="tests/typed_error_projects.py --source-language 0.28";
    }
  }
  result["source_contracts_development"]=llvm::json::Object{{"status","explicit_cpp_028_candidate"},{"public_enabled",false},{"source_language",languageVersion},{"ordinary_language","0.27"},{"program_format","nex.program/16"},{"retained_027_format","nex.program/15"},{"named_source_functions",true},{"generic_templates",true},{"loop_invariants",true},{"loop_ranking",true},{"predicates","pure_source_expressions"},{"maximum_clauses",64},{"maximum_clause_utf8_bytes",4096},{"release_assertions",true},{"normal_finally_before_postconditions",true},{"source_errors_and_control_skip_postconditions",true},{"proof_support_extended",false},{"history_migration","explicit preflightGraphMigration/applyGraphMigration"},{"test","tests/source_contracts.py"},{"migration_test","tests/source_contract_migration.py"},{"guide","docs/source-contracts.md"},{"full_regression_accepted",false},{"installed_SDK_accepted",false},{"platform_acceptance_complete",false}};
  (*result.getObject("source_contracts_development"))["project_delivery"]=llvm::json::Object{{"status","explicit_cpp_project_delivery_candidate"},{"selection","ProjectBuildOptions::sourceLanguage=Contracts028"},{"language",languageVersion},{"typed_task_ABI",7},{"provider_schemas",llvm::json::Array{14,15,16}},{"native_cohort_language_bound",true},{"linkage",llvm::json::Array{"source","static","shared","mixed"}},{"test","tests/typed_error_projects.py --source-language 0.28"},{"ordinary_CLI_028",false},{"full_regression_accepted",false},{"installed_SDK_accepted",false}};
  if(isContractsLanguage(currentSourceLanguage)){
    auto &contracts=*result.getObject("source_contracts_development");
    contracts["status"]="public_source_contracts";contracts["public_enabled"]=true;
    contracts["source_language"]=languageVersion;contracts["ordinary_language"]=languageVersion;contracts["program_format"]="nex.program/18";contracts["guide_kind"]="source-contract";
    contracts["history_migration"]="nex migrate with guarded retained origin and optional reviewed candidate";
    contracts["migration_guide"]="docs/source-contract-migration.md";
    contracts["detached_runtime_projection"]=true;contracts["projection_test"]="tests/source_contract_projection.py";
    contracts["ordinary_CLI_test"]="tests/source_contract_cli.py";
    contracts["declaration_and_operation_edits"]=true;contracts["operation_source_owner"]=true;
    auto &delivery=*contracts.getObject("project_delivery");delivery["language"]=languageVersion;delivery["status"]="public_project_delivery";
    delivery["selection"]="ordinary CLI and ProjectBuildOptions";delivery["ordinary_CLI_028"]=false;
    result["source_contracts"]=llvm::json::Object(contracts);
  }
  return result;
}
}
