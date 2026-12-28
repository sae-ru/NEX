#include "nex/sdk_intrinsics.h"
#include "nex/task_machine.h"
#include "nex/frontend_diagnostics.h"
#include "nex/task_frontend.h"
#include "nex/task_reference.h"
#include "nex/language.h"
#include "nex/managed_references.h"
#include "nex/watch_values.h"
#include <algorithm>
#include "nex/operations.h"
#include "nex_value.h"
#include "nex_source_error.h"
#include "nex_parallel_value.h"
#include "nex_json.h"
#include "nex_io.h"
#include "nex_files.h"
#include "nex_clocks.h"
#include "nex_sdk_console.h"
#include "nex_sdk_float.h"
#include "nex_dense.h"
#include "nex_sdk_sql.h"
#include "nex_sdk_icu.h"
#include "nex_sdk_data.h"
#include "nex_sdk_system.h"
#include "nex_host.h"
#include "nex_foreign.h"
#include "llvm/Support/Error.h"
#include <limits>
#include <functional>
#include <exception>

namespace nex {
namespace {
using V=nexrt::Value;
struct Returned { V value; };
class Interpreter {
  std::unique_ptr<nexrt::FileScope> files;
  E atomRoot;unsigned outerDepth=0;
  const TaskControlPoll *controlPoll=nullptr;
  const Program &p; uint64_t limit; Evaluation result;
  // Declared before source roots so it closes after frames/packets are released.
  std::unique_ptr<nexrt::CellHeap> cellHeap;
  nexrt::CellHeap *borrowedCells=nullptr;
  struct Scope {std::map<std::string,V> values;std::map<std::string,std::function<V()>> lazy;};
  std::vector<std::vector<Scope>> frames;
  std::vector<SourceException> caughtExceptions;
  struct PopScope {
    decltype(frames) &stack;bool active=true;
    ~PopScope(){if(active)stack.back().pop_back();}
  };
  struct PopCaught {
    std::vector<SourceException> &stack;
    ~PopCaught(){stack.pop_back();}
  };
  const std::map<std::string,Type> *watchTypes=nullptr;
  std::unique_ptr<WatchValues> watch;
  std::map<const void*,std::string> sites;
  V full(const V &value){return watch?watch->concrete(value):value;}
  void step(Span s){if(controlPoll&&*controlPoll)(*controlPoll)(s);if(++result.steps>limit)throw Error("E_LIMIT","interpreter step limit exceeded",s);}
  V &local(const std::string &name,Span span={}) {
    for(auto i=frames.back().rbegin();i!=frames.back().rend();++i){if(auto lazy=i->lazy.find(name);lazy!=i->lazy.end()){auto value=lazy->second();i->values[name]=std::move(value);i->lazy.erase(lazy);}if(i->values.contains(name))return i->values.at(name);}
    if(watchTypes&&frames.size()==1&&watchTypes->contains(name)){
      try{return frames.back().back().values.emplace(name,watch->local(name)).first->second;}catch(Error &error){error.span=span;throw;}
    }
    throw Error("E_INTERNAL","checked local is missing");
  }
  bool showValues=false;
  // Bound both traversal and rendering. Never expand resources, cell contents,
  // closure environments or an arbitrarily large nested aggregate.
  struct AssertionPreview {
    unsigned remaining=32;
    bool truncated=false;
    std::string text(const std::string &value){
      if(value.size()<=256)return value;
      size_t end=256;
      while(end&&(static_cast<unsigned char>(value[end])&0xc0)==0x80)--end;
      truncated=true;return value.substr(0,end);
    }
    llvm::json::Value render(const V &value,unsigned depth=0){
      if(!remaining||depth>=6){truncated=true;return nullptr;}
      --remaining;
      if(value.tag==V::Boolean)return bool(value.scalar);
      if(value.tag!=V::Object)return nexrt::printable(value);
      using D=nexrt::Data;
      const auto &data=*value.object;
      if(data.kind==D::String)return text(data.text);
      if(data.kind==D::Bytes){
        const auto &bytes=nexrt::byteBuffer(value.object);llvm::json::Array out;
        for(int64_t i=0;i<bytes.length()&&i<32;++i)out.push_back(int64_t(bytes.at(i)));
        truncated|=bytes.length()>32;return out;
      }
      if(data.kind==D::Success)return llvm::json::Object{{"ok",render(data.values[0],depth+1)}};
      if(data.kind==D::Failure)return llvm::json::Object{{"error",text(data.text)},{"message",render(data.values[0],depth+1)}};
      if(data.kind!=D::Enum&&data.kind!=D::Record&&data.kind!=D::List){truncated=true;return "<opaque>";}
      llvm::json::Array list;llvm::json::Object fields;
      for(size_t i=0;i<data.values.size();++i){
        if(!remaining){truncated=true;break;}
        auto item=render(data.values[i],depth+1);
        if(data.kind==D::List)list.push_back(std::move(item));
        else fields[text(data.names[i])]=std::move(item);
      }
      if(data.kind==D::List)return list;
      if(data.kind==D::Enum)return llvm::json::Object{{"case",text(data.text)},{"fields",std::move(fields)}};
      return fields;
    }
  };
  struct Comparison {
    V a,b;
    bool captured=false;
    Type::Kind type=Type::Unknown;
    int64_t left=0,right=0;
  };
  V expression(E e, Comparison *comparison=nullptr) {
    try{if(!atomRoot||e==atomRoot||e->kind!=Expr::Name||!e->text.starts_with("$task_slot_"))step(e->span);auto value=expr(e,comparison);
      if(e->type.narrow()&&(e->kind==Expr::Binary||e->kind==Expr::Unary||e->kind==Expr::Floating||
         (e->kind==Expr::Call&&e->text.starts_with("$cast_")))){
        if(e->type.kind==Type::F64)value=V::floating(nexrt::checkedSingle(full(value).floating()));
        else value=V(nexrt::checkedSmall(full(value).scalar,e->type.name=="u8"));
      }
      if(watch)watch->bounded(value);return value;}
    catch(const nexrt::DataError &err){Error error(err.code,err.message,e->span);if(sites.contains(e.get())){error.operationSite=sites.at(e.get());error.operationRevision=revision(p);error.operationSource=hash(json(sourceBundle(p),false));}throw error;}
    catch(Error &error){if(error.operationSite.empty()&&sites.contains(e.get())){error.operationSite=sites.at(e.get());error.operationRevision=revision(p);error.operationSource=hash(json(sourceBundle(p),false));}throw;}
  }
  bool pattern(P p,const std::function<V()> &read){
    step(p->span);
    if(p->kind==Pattern::Wildcard)return true;
    if(p->kind==Pattern::Binding){frames.back().back().lazy[p->text]=read;return true;}
    auto value=read();
    if(p->kind==Pattern::Integer||p->kind==Pattern::Boolean)return full(value).scalar==p->number;
    if(p->kind==Pattern::String)return full(value).object->text==p->text;
    if(p->kind==Pattern::List){if((watch?watch->length(value):nexrt::length(value.object))!=int64_t(p->args.size()))return false;}
    else if(p->type.kind==Type::Result){if((watch?watch->isSuccess(value):nexrt::isSuccess(value))!=bool(p->ordinal))return false;}
    else if(this->p.structure(p->type.name).enumeration){if((watch?watch->enumTag(value):value.object->ordinal)!=p->ordinal)return false;}
    for(size_t i=0;i<p->args.size();++i){auto child=[this,p,read,i]{auto value=read();
      if(p->kind==Pattern::List)return watch?watch->index(value,i):nexrt::get(value.object,i);
      if(p->type.kind==Type::Result){if(p->ordinal)return watch?watch->unwrap(value):nexrt::unwrap(value);return watch?watch->error(value,i==0):V(nexrt::string(i==0?value.object->text:value.object->values[0].object->text));}
      if(this->p.structure(p->type.name).enumeration)return watch?watch->enumField(value,p->ordinal,i):nexrt::get(value.object,i);
      return watch?watch->field(value,i):nexrt::get(value.object,i);
    };if(!pattern(p->args[i],child))return false;}return true;
  }
  V matching(E e){
    auto value=expression(e->args[0]);for(auto arm:e->arms){frames.back().emplace_back();PopScope scope{frames};
      if(pattern(arm->pattern,[value]{return value;})&&(!arm->guard||expression(e->args[arm->guard]).scalar)){
        V result;if(e->statementMatch)block(arm->body,false);else result=expression(e->args[arm->value]);return result;
      }
    }throw Error("E_MATCH","no checked match arm accepted the value",e->span);
  }
  V expr(E e, Comparison *comparison) {
    if(e->kind==Expr::FunctionRef||e->kind==Expr::Lambda){auto data=nexrt::Data::make(nexrt::Data::Closure);data->text=e->text;const auto &fn=p.function(e->text);if(fn.captures.size()!=e->args.size())throw Error("E_FUNCTION","closure captures differ from the checked target",e->span);for(size_t i=0;i<e->args.size();++i){data->values.push_back(expression(e->args[i]));data->names.push_back(fn.captures[i].name);}return V(std::move(data));}
    if(e->kind==Expr::Invoke){auto target=expression(e->args[0]);std::vector<V> args;for(size_t i=1;i<e->args.size();++i)args.push_back(expression(e->args[i]));if(watch)target=watch->callable(target);return call(p.function(target.object->text),args,&target);}
    if(e->kind==Expr::Propagate){auto value=expression(e->args[0]);
      if(!(watch?watch->isSuccess(value):nexrt::isSuccess(value)))throw Returned{value};
      return watch?watch->unwrap(value):nexrt::unwrap(value);
    }
    if(e->kind==Expr::Match)return matching(e);
    if(e->kind==Expr::Integer||e->kind==Expr::Boolean)return V(e->number,e->kind==Expr::Boolean);
    if(e->kind==Expr::Floating)return V::floating(nexrt::floatValue(e->number));
    if(e->kind==Expr::String)return V(nexrt::string(e->text));
    if(e->kind==Expr::Name)return local(e->text,e->span);
    if(e->kind==Expr::List){auto d=nexrt::Data::make(nexrt::Data::List);for(auto a:e->args)d->values.push_back(expression(a));return V(d);}
    if(e->kind==Expr::Field){auto base=expression(e->args[0]);return watch?watch->field(base,e->number):nexrt::get(base.object,e->number);}
    if(e->kind==Expr::Index){auto base=expression(e->args[0]);auto index=expression(e->args[1]);return watch?watch->index(base,index.scalar):nexrt::get(base.object,index.scalar);}
    if(e->kind==Expr::Call) {
      if(e->text=="assert"){
        const auto &condition=e->args.front();
        Comparison operands;
        if(expression(condition,&operands).scalar)return {};
        AssertionFailure error(e->span,condition->sourceRange);
        if(operands.type==Type::I64)
          error.comparison=llvm::json::Object{{"operator",condition->text},{"type","i64"},
              {"left",std::to_string(operands.left)},{"right",std::to_string(operands.right)}};
        else if(operands.type==Type::Bool)
          error.comparison=llvm::json::Object{{"operator",condition->text},{"type","bool"},
              {"left",bool(operands.left)},{"right",bool(operands.right)}};
        if(showValues){
          AssertionPreview left,right;
          llvm::json::Object values;
          if(operands.captured){
            const bool equality=condition->text=="==";
            values["operator"]=condition->text;
            values["type"]=left.text(typeName(condition->args[0]->type));
            values[equality?"actual":"left"]=left.render(operands.a);
            values[equality?"expected":"right"]=right.render(operands.b);
          }else{
            values["type"]="bool";values["operator"]="assert";
            values["actual"]=false;values["expected"]=true;
          }
          values["truncated"]=left.truncated||right.truncated;
          error.values=std::move(values);
        }
        throw error;
      }
      std::vector<V> args;for(auto a:e->args)args.push_back(expression(a));
      if(e->text.starts_with("$cast_"))return full(args[0]);
      if(auto *cells=cellHeap?cellHeap.get():borrowedCells){
        if(e->text=="cell_new")return cells->create(std::move(args[0]));
        if(e->text=="cell_read")return cells->read(args[0]);
        if(e->text=="cell_write"){cells->write(args[0],std::move(args[1]));return V();}
        if(e->text=="cell_collect"){cells->collect();return V();}
        if(const auto op=collectionIntrinsicIndex(e->text);op>=0&&e->text.starts_with('$')){
          const bool key=op==5||op==6||(op>=9&&op<=11);
          const bool value=op==1||op==2||op==6||op==10;
          return cells->collection(op,full(args[0]),key?full(args[1]).scalar:0,value?full(args.back()):V{});
        }
        if(const auto op=storageIntrinsicIndex(e->text);op>=0&&e->text.starts_with('$')){
          auto arg=[&](size_t i)->int64_t{return i<args.size()?full(args[i]).scalar:0;};
          return cells->storageOperation(op,full(args[0]),arg(1),arg(2),arg(3),arg(4));
        }
        if(const auto op=bufferIntrinsicIndex(e->text);op>=0&&e->text.starts_with('$'))
          return cells->byteStorage(op,full(args[0]),args.size()>1?full(args[1]).scalar:0,args.size()>2?full(args[2]).scalar:0);
      }
      if(auto variant=p.variant(e->text)){auto d=nexrt::Data::make(nexrt::Data::Enum);d->text=e->text;d->ordinal=variant->ordinal;d->values=std::move(args);for(const auto &field:variant->fields)d->names.push_back(field.name);return V(d);}
      if(p.hasStructure(e->text)){
        auto d=nexrt::Data::make(nexrt::Data::Record);d->text=e->text;d->values=std::move(args);
        for(const auto &field:p.structure(e->text).fields)d->names.push_back(field.name);return V(d);
      }
      if(e->text=="$list_start")return V(nexrt::Data::make(nexrt::Data::List));
      if(e->text=="$read_utc_millis")return V(nexrt::utcMilliseconds());
      if(e->text=="$read_monotonic_nanos")return V(nexrt::monotonicNanoseconds());
      if(e->text=="$list_append"){
        auto target=full(args[0]);target.object->values.push_back(args[1]);return V();
      }
      if(e->text=="$list_finish")return args[0];
      if(e->text=="$text_join"){
        auto list=full(args[0]);
        if(!list.object||list.object->kind!=nexrt::Data::List)throw Error("E_INTERNAL","text builder requires its private list",e->span);
        size_t total=0;
        for(const auto &value:list.object->values){
          if(value.tag!=nexrt::Value::Object||!value.object||value.object->kind!=nexrt::Data::String)throw Error("E_INTERNAL","text builder item is not a string",e->span);
          if(value.object->text.size()>std::numeric_limits<size_t>::max()-total)throw Error("E_LIMIT","text builder exceeds addressable bytes",e->span);
          total+=value.object->text.size();
        }
        std::string text;text.reserve(total);
        for(const auto &value:list.object->values)text+=value.object->text;
        return V(nexrt::string(std::move(text)));
      }
      if(e->text=="$bytes_finish"){
        auto list=full(args[0]);
        if(!list.object||list.object->kind!=nexrt::Data::List)throw Error("E_INTERNAL","bytes builder requires its private list",e->span);
        return V(nexrt::bytes(nexrt::ByteData::fromList(list.object->values)));
      }
      if(e->text=="parallel_map"){
        auto items=full(args[0]);auto callback=watch?watch->callable(args[1]):args[1];auto workers=full(args[2]).scalar;
        if(workers<1||workers>nexrt::parallelMaximumWorkers)throw Error("E_RANGE","parallel worker count must be in 1..16",e->span);
        if(items.object->values.size()>nexrt::parallelMaximumItems)throw Error("E_LIMIT","parallel input exceeds 65536 items",e->span);
        auto poll=[&]{step(e->span);};nexrt::validateParallelValue(items,poll);nexrt::validateParallelValue(callback,poll);
        auto output=nexrt::Data::make(nexrt::Data::List);output->values.resize(items.object->values.size());std::exception_ptr failure;
        for(size_t i=0;i<items.object->values.size();++i)try{
          poll();auto value=call(p.function(callback.object->text),{items.object->values[i]},&callback);
          nexrt::validateParallelValue(value,poll);output->values[i]=std::move(value);
        }catch(const Error &error){
          if(error.code=="E_LIMIT"||error.code=="E_TIMEOUT"||error.code=="E_CANCELLED"||error.code=="E_MEMORY")throw;
          if(!failure)failure=std::current_exception();
        }catch(const nexrt::DataError &error){
          if(error.code=="E_LIMIT"||error.code=="E_MEMORY")throw;
          if(!failure)failure=std::make_exception_ptr(Error(error.code,error.message,e->span));
        }
        if(failure)std::rethrow_exception(failure);return V(std::move(output));
      }
      if(e->text=="ok")return nexrt::success(args[0]);
      if(e->text=="bytes")return nexrt::bytesFromIntegers(full(args[0]));
      if(e->text=="utf8_bytes")return V(nexrt::bytes(nexrt::ByteData::utf8View(full(args[0]).object)));
      if(e->text=="decode_utf8")return nexrt::decodeUTF8(nexrt::byteBuffer(full(args[0]).object));
      if(e->text=="encode_base64")return V(nexrt::string(nexrt::byteBuffer(full(args[0]).object).base64()));
      if(e->text=="decode_base64")return nexrt::decodeBase64(full(args[0]).object->text);
      if(e->text=="as_f64")return V::floating(nexrt::integerToFloat(full(args[0]).scalar));
      if(e->text=="as_i64"){int64_t value=0;return nexrt::floatToInteger(full(args[0]).floating(),value)?nexrt::success(V(value)):nexrt::failure("E_RANGE","f64 value is outside i64 range");}
      if(e->text=="err"){auto code=full(args[0]);auto message=full(args[1]);return nexrt::failure(code.object->text,message.object->text);}
      if(e->text=="is_ok")return V(watch?watch->isSuccess(args[0]):nexrt::isSuccess(args[0]),true);
      if(e->text=="unwrap")return watch?watch->unwrap(args[0]):nexrt::unwrap(args[0]);
      if(e->text=="error_code")return watch?watch->error(args[0],true):V(nexrt::string(nexrt::isSuccess(args[0])?"":args[0].object->text));
      if(e->text=="error_message")return watch?watch->error(args[0],false):V(nexrt::string(nexrt::isSuccess(args[0])?"":args[0].object->values[0].object->text));
      if(e->text=="$format_external_json")return nexrt::externalJSON(4,full(args[0]),{},full(args[1]),{});
      if(e->text=="$read_external_json"||e->text=="$write_external_json"||e->text=="$select_external_json"){
        bool write=e->text=="$write_external_json",select=e->text=="$select_external_json";
        return nexrt::externalJSON(write?1:select?2:args.size()==3?3:0,write?V{}:full(args[0]),
          args.size()>=2?full(args[1]).object->text:std::string{},
          write?full(args[0]):args.size()==3?full(args[2]):V{},
          write||select?std::string{}:json(wireSchema(p,*e->type.element),false));
      }
      if(e->text=="encode_json")return V(nexrt::string(nexrt::encodeJSON(full(args[0]))));
      if(e->text=="decode_json")return nexrt::decodeJSON(full(args[0]).object->text,json(wireSchema(p,e->annotation),false));
      if(e->text=="read_env")return nexrt::readEnvironment(args[0].object->text);
      if(supportsExternalResources(p)&&externalResourceBuiltins().contains(e->text)){
        auto value=full(args[0]);auto resource=nexrt::externalResource(value.object);step(e->span);
        return V(e->text=="resource_close"?resource.close():resource.isOpen(),true);
      }
      if(streamFileBuiltins().contains(e->text)){
        auto poll=[&]{step(e->span);};
        if(e->text=="file_close"||e->text=="file_is_open"){
          auto file=nexrt::fileResource(full(args[0]).object);poll();
          return V(e->text=="file_close"?file.close():file.isOpen(),true);
        }
        try{
          if(e->text.starts_with("file_open_")){
            auto mode=e->text=="file_open_read"?nexrt::FileMode::Read:e->text=="file_open_write"?nexrt::FileMode::WriteTruncate:nexrt::FileMode::Append;
            return nexrt::success(V(nexrt::fileValue(nexrt::fileOpen(full(args[0]).object->text,mode,true,poll))));
          }
          auto file=nexrt::fileResource(full(args[0]).object);
          if(e->text=="file_read")return nexrt::success(V(nexrt::bytes(file.read(full(args[1]).scalar,poll))));
          if(e->text=="file_write")return nexrt::success(V(file.write(nexrt::byteBuffer(full(args[1]).object),poll)));
          if(e->text=="file_seek")return nexrt::success(V(file.seek(full(args[1]).scalar,poll)));
          if(e->text=="file_size")return nexrt::success(V(file.size(poll)));
          file.flush(poll);return nexrt::success(V(1,true));
        }catch(const nexrt::DataError &error){return nexrt::failure(error.code,error.message);}
      }
      if(e->text=="$os_random_bytes")return nexrt::sdkRandom(full(args[0]).scalar);
      if(e->text=="$run_process")return nexrt::sdkProcess(full(args[0]).object->text,full(args[1]),full(args[2]).scalar,full(args[3]).scalar,!nexrt::inRequestScope());
      if(const auto sql=sqlIntrinsicIndex(e->text);e->text.starts_with('$')&&sql>=0){
        const bool migration=sql%3==2;
        return nexrt::sdkSql(static_cast<nexrt::SqlOperation>(sql),migration?std::string{}:full(args[0]).object->text,
          full(args[1]),migration?full(args[0]).scalar:0,[&]{step(e->span);});
      }
      if(const auto op=denseIntrinsicIndex(e->text);e->text.starts_with('$')&&op>=0){
        std::array<int64_t,3> numbers{};
        V second;
        size_t next=0;
        for(size_t i=1;i<args.size();++i){
          auto value=full(args[i]);
          if(value.object)second=std::move(value);
          else numbers.at(next++)=value.scalar;
        }
        return nexrt::dense::execute(nexrt::dense::Op(op),full(args[0]),second,
            numbers[0],numbers[1],numbers[2],[&]{step(e->span);});
      }
      if(const auto utility=utilityIntrinsicIndex(e->text);e->text.starts_with('$')&&utility>=0){
        if(utility==httpOperationUtility)
          return nexrt::failure("E_HTTP_CONTEXT","HTTP operation registry is unavailable");
        if(utility>=firstFloatUtility)return nexrt::sdkFloat(utility-firstFloatUtility,full(args[0]).floating());
        if(fileUtility(utility))return nexrt::fileMutate(static_cast<nexrt::FileMutation>(utility-firstFileUtility),
            full(args[0]).object->text,args.size()==2?full(args[1]).object->text:std::string{},true,[&]{step(e->span);});
        auto data=utility>=2?full(args[0]):nexrt::Value{};
        return nexrt::sdk_console::call(utility,utility==1?full(args[0]).scalar:0,data,!nexrt::inRequestScope());
      }
      if(const auto data=dataIntrinsicIndex(e->text);e->text.starts_with('$')&&data>=0){
        std::string selector;
        int64_t limit=0;
        for(size_t i=1;i<args.size();++i){
          if(dataIntrinsics[data].operands[i]=='s')selector=full(args[i]).object->text;
          else limit=full(args[i]).scalar;
        }
        return nexrt::sdkData(static_cast<nexrt::SdkDataOperation>(data),full(args[0]),selector,limit);
      }
      if(const auto icu=icuIntrinsicIndex(e->text);e->text.starts_with('$')&&icu>=0){
        std::array<std::string,3> strings{};
        int64_t number=0;
        for(size_t i=0;i<args.size();++i){
          if(icuIntrinsics[icu].operands[i]=='s')strings[i]=full(args[i]).object->text;
          else number=full(args[i]).scalar;
        }
        return nexrt::sdk_icu::call(static_cast<nexrt::sdk_icu::Operation>(icu),strings[0],strings[1],strings[2],number);
      }
      if(e->text=="$http_public_query")return nexrt::httpPublicQuery(args[0].scalar,args[1].object->text);
      if(e->text=="$map_readonly")return nexrt::fileMapReadOnly(args[0].object->text,args[1].scalar,args[2].scalar,true,[&]{step(e->span);});
      if(e->text=="$scan_files")return nexrt::fileScan(args[0].object->text,args[1].scalar,args[2].scalar,true,[&]{step(e->span);});
      if(e->text=="file_read_text")return nexrt::fileReadText(args[0].object->text,true,[&]{step(e->span);});
      if(e->text=="file_write_text")return nexrt::fileWriteText(args[0].object->text,args[1].object->text,true,[&]{step(e->span);});
      if(e->text=="file_read_bytes")return nexrt::fileReadBytes(args[0].object->text,true,[&]{step(e->span);});
      if(e->text=="file_write_bytes")return nexrt::fileWriteBytes(args[0].object->text,nexrt::byteBuffer(args[1].object),true,[&]{step(e->span);});
      if(e->text=="store_get")return nexrt::storageGet(args[0].object->text);
      if(e->text=="store_put")return nexrt::storagePut(args[0].object->text,args[1].object->text);
      if(e->text=="store_remove")return nexrt::storageRemove(args[0].object->text);
      if(e->text=="store_keys")return nexrt::storageKeys(args[0].object->text);
      if(e->text=="print"){result.output+=nexrt::printable(full(args[0]))+"\n";return {};}
      if(e->text=="len")return V(watch?watch->length(args[0]):nexrt::length(args[0].object));
      if(e->text=="str")return V(nexrt::string(nexrt::printable(full(args[0]))));
      if(e->text=="slice")return watch?watch->slice(args[0],args[1].scalar,args[2].scalar):V(nexrt::slice(args[0].object,args[1].scalar,args[2].scalar));
      if(e->text=="contains"){auto haystack=full(args[0]);auto needle=full(args[1]);return V(haystack.object->text.find(needle.object->text)!=std::string::npos,true);}
      if(e->text=="push"||e->text=="set"){
        auto base=full(args[0]);
        if(base.object->kind==nexrt::Data::Bytes){const auto &buffer=nexrt::byteBuffer(base.object);return V(nexrt::bytes(e->text=="push"?buffer.append(full(args[1]).scalar):buffer.set(full(args[1]).scalar,full(args[2]).scalar)));}
        auto d=nexrt::Data::make(*base.object);
        if(e->text=="push")d->values.push_back(args[1]);
        else{nexrt::bounds(args[1].scalar,d->values.size());d->values[args[1].scalar]=args[2];}return V(d);
      }
      return call(p.function(e->text),args);
    }
    V left=expression(e->args[0]);int64_t a=left.scalar,out=0;
    auto overflow=[&](){throw Error("E_OVERFLOW","i64 arithmetic overflow",e->span);};
    if(e->kind==Expr::Unary) {
      if(e->text=="!")return V(!a,true);
      if(e->type==Type::F64)return V::floating(nexrt::negateFloat(full(left).floating()));
      if(__builtin_sub_overflow(int64_t(0),a,&out))overflow();return V(out);
    }
    if(e->text=="&&")return V(a&&expression(e->args[1]).scalar,true);
    if(e->text=="||")return V(a||expression(e->args[1]).scalar,true);
    V right=expression(e->args[1]);int64_t b=right.scalar;const auto &op=e->text;
    // Only the asserted expression receives the destination. Nested calls get
    // their own frame, and short-circuit operators have already returned.
    if(comparison&&showValues){
      comparison->captured=true;comparison->a=left;comparison->b=right;
    }
    if(comparison && (e->args[0]->type==Type::I64||e->args[0]->type==Type::Bool)){
      comparison->type=e->args[0]->type.kind;
      comparison->left=a;
      comparison->right=b;
    }
    if(op=="=="||op=="!="){auto same=watch?watch->equal(left,right):nexrt::equal(left,right);return V(op=="=="?same:!same,true);}
    if(e->args[0]->type==Type::F64){
      double a=full(left).floating(),b=full(right).floating();
      if(op=="<"||op=="<="||op==">"||op==">=")return V(nexrt::compareFloat(a,b,op=="<"?2:op=="<="?3:op==">"?4:5),true);
      return V::floating(nexrt::floatArithmetic(a,b,op.front()));
    }
    if(op=="+"&&left.object){
      left=full(left);right=full(right);
      if(left.object->kind==nexrt::Data::String)return V(nexrt::string(left.object->text+right.object->text));
      if(left.object->kind==nexrt::Data::Bytes)return V(nexrt::bytes(nexrt::byteBuffer(left.object).concat(nexrt::byteBuffer(right.object))));
      auto d=nexrt::Data::make(*left.object);d->values.insert(d->values.end(),right.object->values.begin(),right.object->values.end());return V(d);
    }
    if(op=="+"){if(__builtin_add_overflow(a,b,&out))overflow();return V(out);}
    if(op=="-"){if(__builtin_sub_overflow(a,b,&out))overflow();return V(out);}
    if(op=="*"){if(__builtin_mul_overflow(a,b,&out))overflow();return V(out);}
    if(op=="/"||op=="%") {
      if(b==0)throw Error("E_DIV_ZERO","division by zero",e->span);
      if(a==std::numeric_limits<int64_t>::min()&&b==-1){if(op=="/")overflow();return V(0);}
      return V(op=="/"?a/b:a%b);
    }
    if(op=="<")return V(a<b,true);if(op=="<=")return V(a<=b,true);if(op==">")return V(a>b,true);if(op==">=")return V(a>=b,true);
    throw Error("E_INTERNAL","unknown checked operator");
  }
  V typedBinding(const SourceException &error,const S &clause){
    return checkedSourceErrorValue(p,error,clause->type,clause->errorTypeKey,clause->span);
  }
  void block(const std::vector<S> &body,bool scoped=true) {
    if(scoped)frames.back().emplace_back();
    PopScope scope{frames,scoped};
    for(auto s:body) {
      try{step(s->span);
      switch(s->kind) {
      case Stmt::Let:case Stmt::Var:{auto v=expression(s->expr);frames.back().back().values[s->name]=std::move(v);break;}
      case Stmt::Assign:{auto v=expression(s->expr);local(s->name)=std::move(v);break;}
      case Stmt::Expression:expression(s->expr);break;
      case Stmt::Return:throw Returned{s->expr?expression(s->expr):V()};
      case Stmt::If:block(expression(s->expr).scalar?s->body:s->alternative);break;
      case Stmt::While:while(expression(s->expr).scalar){step(s->span);block(s->body);}break;
      case Stmt::Match:matching(s->expr);break;
      case Stmt::Finally:{
        std::exception_ptr pending;
        try{block(s->body);}
        catch(const Returned &){pending=std::current_exception();}
        catch(const SourceException &){pending=std::current_exception();}
        block(s->alternative);
        if(pending)std::rethrow_exception(pending);
        break;
      }
      case Stmt::Try:{
        try{block(s->body);}
        catch(const SourceException &error){
          frames.back().emplace_back();PopScope handler{frames};
          frames.back().back().values[s->name]=V(nexrt::string(error.code));
          frames.back().back().values[s->catchMessage]=V(nexrt::string(error.message));
          caughtExceptions.push_back(error);PopCaught caught{caughtExceptions};
          if(s->expr&&!expression(s->expr).scalar)throw;
          block(s->alternative,false);
        }
        break;
      }
      case Stmt::TypedTry:{
        try{block(s->body);}
        catch(const SourceException &error){
          bool handled=false;
          for(auto clause:s->alternative){
            bool typed=clause->type!=Type::Unknown;
            if(typed&&(!error.payload||!error.payload->matches(clause->errorTypeKey)))continue;
            frames.back().emplace_back();PopScope handler{frames};
            if(typed)frames.back().back().values[clause->name]=typedBinding(error,clause);
            else{
              frames.back().back().values[clause->name]=V(nexrt::string(error.code));
              frames.back().back().values[clause->catchMessage]=V(nexrt::string(error.message));
            }
            caughtExceptions.push_back(error);PopCaught caught{caughtExceptions};
            if(clause->expr&&!expression(clause->expr).scalar)continue;
            block(clause->body,false);handled=true;break;
          }
          if(!handled)throw;
        }
        break;
      }
      case Stmt::TypedThrow:{
        auto value=expression(s->expr);
        auto payload=std::make_shared<const nexrt::SourceErrorPayload>(s->errorTypeKey,std::move(value));
        throw SourceException(typeName(s->type),"typed source error",s->span,std::move(payload));
      }
      case Stmt::CatchClause:throw Error("E_INTERNAL","handler clause outside protected statement",s->span);
      case Stmt::Throw:{
        if(!s->expr){
          if(caughtExceptions.empty())throw Error("E_RETHROW","bare throw has no current lexical exception",s->span);
          throw caughtExceptions.back();
        }
        auto code=expression(s->expr->args[0]);auto message=expression(s->expr->args[1]);
        throw SourceException(full(code).object->text,full(message).object->text,s->span);
      }
      }
      }catch(Error &error){if(error.operationSite.empty()&&sites.contains(s.get())){error.operationSite=sites.at(s.get());error.operationRevision=revision(p);error.operationSource=hash(json(sourceBundle(p),false));}throw;}
    }
  }
  V call(const Function &f,const std::vector<V> &args,const V *environment=nullptr) {
    if(atomRoot&&(f.effects.contains("fs")||f.effects.contains("db")||f.effects.contains("ffi")))
      throw Error("E_TASK_UNIMPLEMENTED","task atoms cannot execute synchronous resource helpers",f.span);
    if(frames.size()+outerDepth>=256)throw Error("E_LIMIT","interpreter call depth limit exceeded",f.span);
    if(f.foreign){
      try{return nexrt::invokeScopedForeign(json(foreignBinding(p,f),false),args,[&]{step(f.span);});}
      catch(const nexrt::DataError &error){
        // The private native adapter attributes provider/contract failures to
        // this external declaration. Keep its reference diagnostic identical.
        if(cellHeap)throw Error(error.code,error.message,f.span);
        throw;
      }
    }
    frames.emplace_back(1);struct PopFrame {decltype(frames)&stack;~PopFrame(){stack.pop_back();}} pop{frames};
    for(size_t i=0;i<args.size();++i)frames.back().back().values[f.params[i].name]=args[i];
    if(f.closure){if(!environment||environment->object->values.size()!=f.captures.size())throw Error("E_FUNCTION","closure environment does not match checked target",f.span);for(size_t i=0;i<f.captures.size();++i){if(watch)frames.back().back().lazy[f.captures[i].name]=[this,value=*environment,i]{return watch->capture(value,i);};else frames.back().back().values[f.captures[i].name]=environment->object->values[i];}}
    V value;try{block(f.body,false);}catch(const Returned &r){value=r.value;}
    return value;
  }
public:
  Interpreter(const Program &p,uint64_t limit,bool atoms=false,const TaskControlPoll *control=nullptr,const nexrt::CellHeapLimits *cellLimits=nullptr,bool managedExecution=false,nexrt::CellHeap *borrowed=nullptr):files(supportsManagedReferences(p)&&nexrt::inFileScope()?nullptr:std::make_unique<nexrt::FileScope>()),controlPoll(control),p(p),limit(limit),cellHeap(!atoms&&(p.sourceLanguage==SourceLanguage::ManagedReferencesPrototype||managedExecution)?std::make_unique<nexrt::CellHeap>(cellLimits?*cellLimits:nexrt::CellHeapLimits{}):nullptr),borrowedCells(borrowed){if(borrowedCells&&p.sourceLanguage!=SourceLanguage::References030)throw Error("E_LANGUAGE_VERSION","borrowed task cells require source0.30");if(!atoms&&p.sourceLanguage!=SourceLanguage::SourceExceptions025Prototype&&p.sourceLanguage!=SourceLanguage::ManagedReferencesPrototype&&(!p.taskPrototype||isPublicTaskLanguage(p)))for(const auto &f:p.functions)for(const auto &o:operationTree(p,f))if(o.ast)sites[o.ast]=o.site;}
  TaskAtomResult atom(E expression,const std::map<std::string,V> &values,unsigned depth){
    atomRoot=expression;outerDepth=depth;frames.emplace_back(1);frames.back().back().values=values;
    try{auto value=this->expression(expression);return {std::move(value),result.steps,result.output};}
    catch(Error &error){error.output=result.output;throw;}
  }
  llvm::json::Value inspect(E expression,const std::map<std::string,Type> &types,const llvm::json::Object &values,const llvm::json::Array *captures,bool demand,const std::set<std::string> *compiledCallables){
    watchTypes=&types;watch=std::make_unique<WatchValues>(p,types,values,captures,compiledCallables);frames.emplace_back(1);V value;
    llvm::json::Value wire=nullptr;std::string display="unit";bool truncated=false;
    try{value=full(this->expression(expression));if(expression->type!=Type::Unit){wire=watch->wire(expression->type,value);if(json(wire,false).size()>1048576)throw Error("E_DEBUG_LIMIT","expression wire result exceeds 1 MiB");display=nexrt::representation(value);}}catch(const WatchDemand &needed){
      if(!demand)throw Error("E_DEBUG_UNAVAILABLE","stopped-frame read was not captured: "+json(needed.request,false));
      return llvm::json::Object{{"ok",true},{"type",typeName(expression->type)},{"request",needed.request},{"steps",int64_t(result.steps)}};
    }
    if(display.size()>4096){size_t end=4096;while(end&&(static_cast<unsigned char>(display[end])&0xc0)==0x80)--end;display.resize(end);display+="…";truncated=true;}
    return llvm::json::Object{{"ok",true},{"type",typeName(expression->type)},{"value",std::move(wire)},{"display",display},{"display_truncated",truncated},{"steps",int64_t(result.steps)},{"read_bindings",watch->readBindings()},{"read_paths",watch->readPaths()}};
  }
  Evaluation run(const std::string &entry,bool displayValues=false) {
    showValues=displayValues;
    const auto &f=p.function(entry);if(!f.typeParameters.empty()||std::any_of(f.typeArguments.begin(),f.typeArguments.end(),containsParameter))throw Error("E_GENERIC_ENTRY","entry must be concrete",f.span);if(!f.params.empty())throw Error("E_ENTRY","entry must take no arguments",f.span);
    try {
      auto value=call(f,{});
      if(f.result!=Type::Unit){auto parsed=llvm::json::parse(nexrt::representation(value));if(!parsed)throw Error("E_INTERNAL",llvm::toString(parsed.takeError()));result.value=std::move(*parsed);}
    }catch(Error &e){e.output=result.output;throw;}
    catch(SourceException &e){
      e.output=result.output;
      // This private evaluator has no host heap-ownership ABI. Keep uncaught
      // packets inside the execution context rather than exporting dead cells.
      if(cellHeap){Error error("E_SOURCE_EXCEPTION",e.code+": "+e.message,e.span);error.output=result.output;throw error;}
      throw;
    }
    return result;
  }
  ManagedReferenceEvaluation runManaged(const std::string &entry){
    const auto &function=p.function(entry);
    if(function.result!=Type::Unit&&!satisfiesConstraint(p,function.result,"wire"))throw Error("E_CELL_ENTRY","private evaluator result must be unit or an immutable wire value",function.span);
    auto evaluated=run(entry);auto before=cellHeap->stats();cellHeap->collect();auto after=cellHeap->stats();
    return {std::move(evaluated),before,after};
  }
};
}
ManagedReferenceEvaluation evaluateManagedReferencesPrototype(const Program &p,const std::string &entry,uint64_t limit,nexrt::CellHeapLimits limits){
  if(p.sourceLanguage!=SourceLanguage::ManagedReferencesPrototype)throw Error("E_LANGUAGE_VERSION","private reference evaluation requires its dedicated frontend");
  for(const auto &function:p.functions)if(!function.checked&&!function.traitSignature)throw Error("E_CELL_STATE","private reference evaluation requires a fully checked program",function.span);
  return Interpreter(p,limit,false,nullptr,&limits).runManaged(entry);
}
TaskAtomResult evaluateTaskAtom(const Program &p,E atom,const std::map<std::string,nexrt::Value> &values,uint64_t limit,unsigned depth,const TaskControlPoll *controlPoll,nexrt::CellHeap *borrowedCells){
  if(!p.taskPrototype)throw Error("E_TASK_STATE","continuation atom execution requires private checked source");
  if(atom&&atom->kind==Expr::Call&&taskFileBuiltin(atom->text))
    throw Error("E_TASK_UNIMPLEMENTED","file operations cannot enter synchronous task atom evaluation",atom->span);
  return Interpreter(p,limit,true,controlPoll,nullptr,false,borrowedCells).atom(std::move(atom),values,depth);
}
Evaluation evaluate(const Program &p,const std::string &entry,uint64_t stepLimit,const nexrt::TaskExecutionLimits *taskLimits,bool showValues){
  rejectUnloweredTasks(p,"reference execution");
  const auto &function=p.function(entry);
  validateManagedReferenceExecution(p,{entry});
  const bool managed=usesManagedReferences(p,{entry});
  if(managed&&function.result!=Type::Unit&&!satisfiesConstraint(p,function.result,"wire"))throw Error("E_CELL_ENTRY","reference execution result must be unit or an immutable wire value",function.span);
  if(taskLimits&&!nexrt::validTaskExecutionLimits(*taskLimits))throw Error("E_OPTION","invalid task execution limits",function.span);
  const bool taskExecution=isPublicTaskLanguage(p)&&usesTaskEffects(p,entry);
  if(taskLimits&&!taskExecution)
    throw Error("E_OPTION","task execution limits require a task-effect entry",function.span);
  if(taskExecution){
    if(!function.typeParameters.empty()||std::any_of(function.typeArguments.begin(),function.typeArguments.end(),containsParameter))throw Error("E_GENERIC_ENTRY","entry must be concrete",function.span);
    if(!function.params.empty())throw Error("E_ENTRY","entry must take no arguments",function.span);
    auto actual=evaluateTaskReference(p,entry,{},stepLimit,{},taskLimits);Evaluation result;
    result.output=std::move(actual.output);result.steps=actual.steps;
    if(function.result!=Type::Unit){auto parsed=llvm::json::parse(nexrt::representation(actual.value));if(!parsed)throw Error("E_INTERNAL",llvm::toString(parsed.takeError()));result.value=std::move(*parsed);}
    return result;
  }
  return Interpreter(p,stepLimit,false,nullptr,nullptr,managed).run(entry,showValues);
}
llvm::json::Value evaluateExpression(const Program &p,E expression,const std::map<std::string,Type> &types,const llvm::json::Object &values,uint64_t limit,const llvm::json::Array *captures,bool demand,const std::set<std::string> *compiledCallables){
  rejectUnloweredTasks(p,"reference inspection");
  try{return Interpreter(p,limit).inspect(expression,types,values,captures,demand,compiledCallables);}catch(const nexrt::DataError &error){throw Error(error.code,error.message,expression->span);}
}
llvm::json::Value evaluateSourceExceptionWatchPrototype(const Program &p,E expression,const std::map<std::string,Type> &types,const llvm::json::Object &values,uint64_t limit,const llvm::json::Array *captures,bool demand,const std::set<std::string> *compiledCallables){
  if(!sourceExceptionTasksPrototype(p))throw Error("E_LANGUAGE_VERSION","private watch requires the checked task/exception frontend");
  try{return Interpreter(p,limit).inspect(expression,types,values,captures,demand,compiledCallables);}catch(const nexrt::DataError &error){throw Error(error.code,error.message,expression->span);}
}
}
