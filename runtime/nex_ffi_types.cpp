#include "nex_ffi_types.h"
#include "nex_json.h"
#include "third_party/json.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace nexrt {
namespace {
using J=nlohmann::ordered_json;
[[noreturn]] void schemaError(const std::string &message){throw DataError("E_FFI_SIGNATURE",message);}
[[noreturn]] void valueError(const std::string &message){throw DataError("E_FFI_TYPE",message);}
void keys(const J &value,std::initializer_list<const char*> names){
  if(!value.is_object()||value.size()!=names.size())schemaError("foreign signature object fields differ");
  for(auto name:names)if(!value.contains(name))schemaError("missing foreign signature field");
}
uint64_t number(const J &value){
  if(!value.is_number_integer()||(!value.is_number_unsigned()&&value.get<int64_t>()<0))schemaError("foreign type index must be an unsigned integer");
  return value.get<uint64_t>();
}
std::string name(const J &value,bool identifier=false){
  if(!value.is_string())schemaError("foreign signature name must be text");auto text=value.get<std::string>();
  if(text.empty()||text.size()>4096||text.find('\0')!=std::string::npos)schemaError("invalid foreign signature name");
  unicodeOffsets(text,false);
  if(identifier){auto letter=[](unsigned char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(!letter(text.front())||!std::all_of(text.begin(),text.end(),[&](unsigned char c){return letter(c)||(c>='0'&&c<='9');}))schemaError("foreign field/case names must be source identifiers");
  }
  return text;
}
struct Field {std::string name;size_t type;};
struct Variant {std::string name;std::vector<Field> fields;};
struct Shape {uint32_t kind=0;std::string name,identity;size_t item=0;std::vector<Field> fields;std::vector<Variant> variants;};
const std::map<std::string,uint32_t> kinds={{"i64",NEX_FFI_I64},{"f64",NEX_FFI_F64},{"bool",NEX_FFI_BOOL},{"str",NEX_FFI_STRING},{"bytes",NEX_FFI_BYTES},{"list",NEX_FFI_LIST},{"record",NEX_FFI_RECORD},{"enum",NEX_FFI_ENUM},{"result",NEX_FFI_RESULT},{"function",NEX_FFI_FUNCTION},{"file",NEX_FFI_FILE},{"unit",NEX_FFI_UNIT},{"resource",NEX_FFI_EXTERNAL_RESOURCE}};
}
struct ForeignSignature::Layout {
  std::string description,canonical;
  std::vector<Shape> types;
  std::vector<size_t> parameters;
  size_t result=0;
  std::set<size_t> resultReachable;
};
ForeignSignature::ForeignSignature(const std::string &text){
  try{
    validateJSONText(text);auto doc=J::parse(text);keys(doc,{"schema","parameters","result","types"});
    if(doc.at("schema")!="nex.foreign-signature/1"||!doc.at("types").is_array()||doc.at("types").empty()||doc.at("types").size()>4096||!doc.at("parameters").is_array()||doc.at("parameters").size()>4096)schemaError("unsupported foreign signature shape/limits");
    auto out=std::make_shared<Layout>();size_t fields=0;
    auto index=[&](const J &value){auto n=number(value);if(n>=doc.at("types").size())schemaError("foreign type index is outside its table");return size_t(n);};
    auto members=[&](const J &value){
      if(!value.is_array()||value.size()>1024)schemaError("foreign fields exceed their limit");
      std::vector<Field> result;std::set<std::string> names;
      for(const auto &field:value){if(++fields>65536)schemaError("foreign signature exceeds field budget");keys(field,{"name","type"});auto key=name(field.at("name"),true);if(!names.insert(key).second)schemaError("duplicate foreign field");result.push_back({std::move(key),index(field.at("type"))});}
      return result;
    };
    std::set<std::string> unique;
    for(const auto &item:doc.at("types")){
      if(!item.is_object()||!item.contains("kind")||!item.at("kind").is_string())schemaError("missing foreign type kind");
      auto kind=item.at("kind").get<std::string>();if(!kinds.contains(kind))schemaError("unknown foreign type kind");Shape type;type.kind=kinds.at(kind);std::string identity=kind;
      if(kind=="list"||kind=="result"){keys(item,{"kind","item"});type.item=index(item.at("item"));identity+=':'+std::to_string(type.item);}
      else if(kind=="record"){keys(item,{"kind","name","fields"});type.name=name(item.at("name"));type.fields=members(item.at("fields"));identity="nominal:"+type.name;}
      else if(kind=="enum"){
        keys(item,{"kind","name","variants"});type.name=name(item.at("name"));identity="nominal:"+type.name;auto &cases=item.at("variants");
        if(!cases.is_array()||cases.empty()||cases.size()>4096)schemaError("invalid foreign enum cases");std::set<std::string> names;
        for(const auto &variant:cases){keys(variant,{"name","fields"});auto key=name(variant.at("name"),true);if(!names.insert(key).second)schemaError("duplicate foreign enum case");type.variants.push_back({std::move(key),members(variant.at("fields"))});}
      }else if(kind=="resource"){
        keys(item,{"kind","name","identity"});type.name=name(item.at("name"));type.identity=name(item.at("identity"));
        // Reuse the exact host registration metadata validator. Registration
        // identity itself is assigned by the loaded image, never by this text.
        ExternalResourceClass checked(type.name,type.identity);identity="nominal:"+type.name;
      }else if(kind=="function"){keys(item,{"kind","name"});type.name=name(item.at("name"));identity+=':'+type.name;}
      else keys(item,{"kind"});
      if(!unique.insert(identity).second)schemaError("duplicate foreign type identity");out->types.push_back(std::move(type));
    }
    for(const auto &value:doc.at("parameters"))out->parameters.push_back(index(value));out->result=index(doc.at("result"));
    auto nonunit=[&](size_t i){if(out->types[i].kind==NEX_FFI_UNIT)schemaError("unit is only a foreign function result");};
    for(auto i:out->parameters)nonunit(i);
    for(const auto &type:out->types){if(type.kind==NEX_FFI_LIST||type.kind==NEX_FFI_RESULT)nonunit(type.item);for(const auto &f:type.fields)nonunit(f.type);for(const auto &v:type.variants)for(const auto &f:v.fields)nonunit(f.type);}
    std::set<size_t> visited;std::vector<size_t> pending=out->parameters;pending.push_back(out->result);
    while(!pending.empty()){auto i=pending.back();pending.pop_back();if(!visited.insert(i).second)continue;const auto &t=out->types[i];if(t.kind==NEX_FFI_LIST||t.kind==NEX_FFI_RESULT)pending.push_back(t.item);for(const auto &f:t.fields)pending.push_back(f.type);for(const auto &v:t.variants)for(const auto &f:v.fields)pending.push_back(f.type);}
    if(visited.size()!=out->types.size())schemaError("foreign signature contains unreachable types");
    pending={out->result};
    while(!pending.empty()){auto i=pending.back();pending.pop_back();if(!out->resultReachable.insert(i).second)continue;const auto &t=out->types[i];if(t.kind==NEX_FFI_LIST||t.kind==NEX_FFI_RESULT)pending.push_back(t.item);for(const auto &f:t.fields)pending.push_back(f.type);for(const auto &v:t.variants)for(const auto &f:v.fields)pending.push_back(f.type);}
    for(size_t i=0;i<out->types.size();++i){std::set<size_t> chain;auto at=i;while(out->types[at].kind==NEX_FFI_LIST||out->types[at].kind==NEX_FFI_RESULT){if(!chain.insert(at).second)schemaError("recursive foreign containers need a nominal type");at=out->types[at].item;}}
    out->description=doc.dump();out->canonical=nlohmann::json(doc).dump();layout=std::move(out);
  }catch(const DataError &e){if(e.code=="E_FFI_SIGNATURE")throw;schemaError(e.message);}
  catch(const J::exception &){schemaError("invalid foreign signature JSON");}
}
const std::string &ForeignSignature::canonical()const{if(!layout)schemaError("foreign signature has no layout");return layout->canonical;}
bool ForeignSignature::hasResources()const{return layout&&std::any_of(layout->types.begin(),layout->types.end(),[](const auto &t){return t.kind==NEX_FFI_EXTERNAL_RESOURCE;});}
bool ForeignSignature::unaryResourceAction(std::string &name,std::string &identity)const{
  if(!layout||layout->parameters.size()!=1)return false;
  const auto &arg=layout->types.at(layout->parameters[0]);
  const auto &result=layout->types.at(layout->result);
  if(arg.kind!=NEX_FFI_EXTERNAL_RESOURCE||result.kind!=NEX_FFI_RESULT||
     layout->types.at(result.item).kind!=NEX_FFI_BOOL)return false;
  name=arg.name;
  identity=arg.identity;
  return true;
}
bool ForeignSignature::canCreateResources()const{
  if(!layout)return false;
  for(auto index:layout->resultReachable)
    if(layout->types[index].kind==NEX_FFI_EXTERNAL_RESOURCE)return true;
  return false;
}
namespace foreign_detail {
struct TypedContext::Impl {
  std::shared_ptr<const ForeignSignature::Layout> layout;
  std::map<const Data*,size_t> functions;
  bool bound=false;
  explicit Impl(const ForeignSignature &signature):layout(signature.layout){if(!layout)schemaError("foreign signature has no layout");}
  const Shape &shape(size_t index)const{if(index>=layout->types.size())valueError("unknown foreign type");return layout->types[index];}
  const std::vector<Field> &fields(size_t index,uint64_t variant)const{
    const auto &t=shape(index);if(t.kind==NEX_FFI_RECORD){if(variant)valueError("record has no such variant");return t.fields;}
    if(t.kind!=NEX_FFI_ENUM||variant>=t.variants.size())valueError("invalid foreign nominal variant");return t.variants[size_t(variant)].fields;
  }
  struct Validation {
    Impl &context;const std::function<void()> &poll;bool arguments;
    using Key=std::pair<const Data*,size_t>;
    // The first few visited nodes cover most typed result/list calls.
    // A slot stays stable across recursion, including overflow to the sets.
    struct Visit { Key key; bool finished=false; };
    std::array<Visit,8> local{};
    size_t used=0,nodes=0;
    std::set<Key> active,done;
    Validation(Impl &context,const std::function<void()> &poll,bool arguments):context(context),poll(poll),arguments(arguments){}
    void check(const Value &value,size_t type,unsigned depth=0){
      if(depth>128||++nodes>100000)throw DataError("E_FFI_LIMIT","foreign value validation exceeds its depth/node budget");
      if(poll&&(nodes==1||nodes%64==0))poll();const auto &t=context.shape(type);
      if(t.kind==NEX_FFI_I64){if(value.tag!=Value::Integer)valueError("foreign result requires i64");return;}
      if(t.kind==NEX_FFI_F64){if(value.tag!=Value::Floating)valueError("foreign result requires f64");(void)value.floating();return;}
      if(t.kind==NEX_FFI_BOOL){if(value.tag!=Value::Boolean||(value.scalar!=0&&value.scalar!=1))valueError("foreign result requires bool");return;}
      if(value.tag!=Value::Object||!value.object)valueError("foreign result requires an owned value");
      // Byte buffers and strings have no child edges to traverse.
      const auto &d=*value.object;
      if(t.kind==NEX_FFI_BYTES){if(d.kind!=Data::Bytes)valueError("foreign result requires bytes");(void)byteBuffer(value.object);return;}
      if(t.kind==NEX_FFI_STRING){if(d.kind!=Data::String)valueError("foreign result requires str");return;}
      const Key key{&d,type};
      for(size_t i=0;i<used;++i)if(local[i].key==key){
        if(!local[i].finished)valueError("cyclic foreign value graph");
        return;
      }
      Visit *slot=nullptr;
      if(used<local.size()){
        slot=&local[used++];
        slot->key=key;
      }else{
        if(done.contains(key))return;
        if(!active.insert(key).second)valueError("cyclic foreign value graph");
      }
      if(t.kind==NEX_FFI_FILE){if(d.kind!=Data::File||static_cast<const FileData&>(d).diagnosticIdentity||!static_cast<const FileData&>(d).resource.identity())valueError("foreign result requires a genuine file owner");}
      else if(t.kind==NEX_FFI_EXTERNAL_RESOURCE){
        if(d.kind!=Data::External)valueError("foreign result requires an external owner");
        const auto &r=externalResource(value.object);
        if(!r.identity()||r.typeName()!=t.name||r.typeHash()!=t.identity)valueError("foreign external resource identity differs");
      }
      else if(t.kind==NEX_FFI_FUNCTION){
        if(d.kind!=Data::Closure)valueError("foreign result requires a function value");
        if(arguments){auto [i,added]=context.functions.emplace(&d,type);if(!added&&i->second!=type)valueError("one callable has conflicting input types");}
        else{auto i=context.functions.find(&d);if(i==context.functions.end()||i->second!=type)valueError("foreign function value has a different signature or authority");}
      }else if(t.kind==NEX_FFI_LIST){if(d.kind!=Data::List)valueError("foreign result requires list");for(const auto &v:d.values)check(v,t.item,depth+1);}
      else if(t.kind==NEX_FFI_RESULT){
        if(d.kind==Data::Success){if(d.values.size()!=1)valueError("foreign success payload differs");check(d.values[0],t.item,depth+1);}
        else if(d.kind==Data::Failure){if(d.values.size()!=1||d.values[0].tag!=Value::Object||!d.values[0].object||d.values[0].object->kind!=Data::String)valueError("foreign failure payload differs");}
        else valueError("foreign result requires result");
      }else if(t.kind==NEX_FFI_RECORD||t.kind==NEX_FFI_ENUM){
        if(d.kind!=(t.kind==NEX_FFI_RECORD?Data::Record:Data::Enum))valueError("foreign nominal kind differs");uint64_t variant=0;std::string expected=t.name;
        if(t.kind==NEX_FFI_ENUM){if(d.ordinal<0||uint64_t(d.ordinal)>=t.variants.size())valueError("foreign enum discriminant differs");variant=uint64_t(d.ordinal);expected+="::"+t.variants[size_t(variant)].name;}
        const auto &fields=context.fields(type,variant);if(d.text!=expected||d.values.size()!=fields.size()||d.names.size()!=fields.size())valueError("foreign nominal identity/layout differs");
        for(size_t i=0;i<fields.size();++i){if(d.names[i]!=fields[i].name)valueError("foreign nominal field names differ");check(d.values[i],fields[i].type,depth+1);}
      }else valueError("unit cannot be a foreign value");
      if(slot)slot->finished=true;
      else{active.erase(key);done.insert(key);}
    }
  };
};
TypedContext::TypedContext(const ForeignSignature &signature):impl(std::make_unique<Impl>(signature)){}
TypedContext::~TypedContext()=default;
std::pair<const std::string&,const std::string&> TypedContext::resource(size_t type)const{const auto &t=impl->shape(type);if(t.kind!=NEX_FFI_EXTERNAL_RESOURCE)valueError("foreign type is not an external resource");return {t.name,t.identity};}
bool TypedContext::resourceConstructible(size_t type)const{return impl->shape(type).kind==NEX_FFI_EXTERNAL_RESOURCE&&impl->layout->resultReachable.contains(type);}
bool TypedContext::resourceDeclared(const std::string &name,const std::string &identity)const{return std::any_of(impl->layout->types.begin(),impl->layout->types.end(),[&](const auto &t){return t.kind==NEX_FFI_EXTERNAL_RESOURCE&&t.name==name&&t.identity==identity;});}
void TypedContext::arguments(std::span<const Value> values,const std::function<void()> &poll){
  if(values.size()!=impl->layout->parameters.size())valueError("foreign argument count differs");
  impl->functions.clear();impl->bound=false;Impl::Validation validation{*impl,poll,true};for(size_t i=0;i<values.size();++i)validation.check(values[i],impl->layout->parameters[i]);impl->bound=true;
}
void TypedContext::result(const Value &value,const std::function<void()> &poll){if(!impl->bound)valueError("unbound foreign signature");Impl::Validation validation{*impl,poll,false};validation.check(value,impl->layout->result);}
bool TypedContext::unitResult()const{return kind(resultType())==NEX_FFI_UNIT;}
size_t TypedContext::parameter(uint64_t index)const{if(index>=impl->layout->parameters.size())throw DataError("E_BOUNDS","foreign argument type index differs");return impl->layout->parameters[size_t(index)];}
size_t TypedContext::resultType()const{return impl->layout->result;}
uint32_t TypedContext::kind(size_t type)const{return impl->shape(type).kind;}
uint64_t TypedContext::variants(size_t type)const{auto &t=impl->shape(type);if(t.kind!=NEX_FFI_ENUM)valueError("foreign type is not an enum");return t.variants.size();}
uint64_t TypedContext::children(size_t type,uint64_t variant)const{auto &t=impl->shape(type);if(t.kind==NEX_FFI_LIST||t.kind==NEX_FFI_RESULT){if(variant)valueError("container has no such variant");return 1;}return impl->fields(type,variant).size();}
size_t TypedContext::child(size_t type,uint64_t variant,uint64_t index)const{auto &t=impl->shape(type);if(t.kind==NEX_FFI_LIST||t.kind==NEX_FFI_RESULT){if(variant||index)valueError("container item index differs");return t.item;}auto &fields=impl->fields(type,variant);if(index>=fields.size())valueError("foreign field type index differs");return fields[size_t(index)].type;}
uint64_t TypedContext::nominalBytes(size_t type,uint64_t variant)const{
  const auto &t=impl->shape(type);const auto &fields=impl->fields(type,variant);
  uint64_t bytes=t.name.size()+fields.size()*(sizeof(Value)+sizeof(std::string));
  if(t.kind==NEX_FFI_ENUM)bytes+=2+t.variants[size_t(variant)].name.size();
  for(const auto &field:fields)bytes+=field.name.size();return bytes;
}
Value TypedContext::nominal(size_t type,uint64_t variant,std::span<const Value> values,const std::function<void()> &poll){
  if(!impl->bound)valueError("unbound foreign signature");const auto &t=impl->shape(type);const auto &fields=impl->fields(type,variant);
  if(values.size()!=fields.size())valueError("foreign nominal constructor arity differs");Impl::Validation validation{*impl,poll,false};for(size_t i=0;i<values.size();++i)validation.check(values[i],fields[i].type);
  auto data=Data::make(t.kind==NEX_FFI_RECORD?Data::Record:Data::Enum);data->text=t.name;data->ordinal=int64_t(variant);
  if(t.kind==NEX_FFI_ENUM)data->text+="::"+t.variants[size_t(variant)].name;
  for(size_t i=0;i<values.size();++i){data->names.push_back(fields[i].name);data->values.push_back(values[i]);}return Value(std::move(data));
}
const std::string &TypedContext::description()const{return impl->layout->description;}
struct TaskCodec::Impl {
  ForeignSignature signature;
  std::string argumentsSchema,resultSchema;
  bool unit,owned;
  size_t binaryLimit;
  explicit Impl(const ForeignSignature &value,bool owned,size_t limit)
    :signature(value),unit(false),owned(owned),binaryLimit(limit){
    if(!value.layout)schemaError("foreign signature has no layout");
    unit=value.layout->types[value.layout->result].kind==NEX_FFI_UNIT;
    const auto &layout=*value.layout;
    if(std::none_of(layout.types.begin(),layout.types.end(),[](const auto &t){return t.kind==NEX_FFI_BYTES;}))
      binaryLimit=0;
    J records=J::object(),enums=J::object();
    std::function<J(size_t,size_t)> type=[&](size_t id,size_t depth)->J{
      if(depth>64)throw DataError("E_FFI_LIMIT","task foreign type nesting exceeds64");
      const auto &shape=layout.types.at(id);
      switch(shape.kind){
      case NEX_FFI_I64:return "i64";case NEX_FFI_F64:return "f64";
      case NEX_FFI_BOOL:return "bool";case NEX_FFI_STRING:return "str";case NEX_FFI_BYTES:return binaryLimit?"i64":"bytes";
      case NEX_FFI_EXTERNAL_RESOURCE:if(owned)return "i64";[[fallthrough]];
      case NEX_FFI_FUNCTION:case NEX_FFI_FILE:throw DataError("E_TASK_VALUE","task foreign snapshots cannot carry this authority");
      case NEX_FFI_LIST:return J{{"list",type(shape.item,depth+1)}};
      case NEX_FFI_RESULT:return J{{"result",type(shape.item,depth+1)}};
      case NEX_FFI_RECORD:return J{{"record",shape.name}};
      case NEX_FFI_ENUM:return J{{"enum",shape.name}};
      default:throw DataError("E_TASK_VALUE","task foreign snapshots cannot carry function, file or external authority");
      }
    };
    auto fields=[&](const auto &items){J result=J::array();for(const auto &field:items)result.push_back(J{{"name",field.name},{"type",type(field.type,0)}});return result;};
    for(const auto &shape:layout.types){
      if(shape.kind==NEX_FFI_UNIT)continue;
      if(shape.kind==NEX_FFI_RECORD)records[shape.name]=fields(shape.fields);
      else if(shape.kind==NEX_FFI_ENUM){J cases=J::array();for(const auto &variant:shape.variants)cases.push_back(J{{"name",variant.name},{"fields",fields(variant.fields)}});enums[shape.name]=std::move(cases);}
      else if(shape.kind==NEX_FFI_FILE||shape.kind==NEX_FFI_FUNCTION||(!owned&&shape.kind==NEX_FFI_EXTERNAL_RESOURCE))
        throw DataError("E_TASK_VALUE","task foreign snapshots cannot carry function, file or external authority");
    }
    // '$' is unavailable in checked nominal source names, so the internal
    // argument envelope cannot collide with a source declaration.
    J parameters=J::array();for(size_t i=0;i<layout.parameters.size();++i)parameters.push_back(J{{"name","a"+std::to_string(i)},{"type",type(layout.parameters[i],0)}});
    if(records.contains("$task_foreign_arguments")||enums.contains("$task_foreign_arguments"))
      throw DataError("E_FFI_SIGNATURE","task foreign signature uses a reserved transport identity");
    auto argumentRecords=records;argumentRecords["$task_foreign_arguments"]=std::move(parameters);
    argumentsSchema=J{{"schema","nex.wire/2"},{"root",J{{"record","$task_foreign_arguments"}}},{"records",argumentRecords},{"enums",enums}}.dump();
    if(!unit)resultSchema=J{{"schema","nex.wire/2"},{"root",type(layout.result,0)},{"records",records},{"enums",enums}}.dump();
    if(argumentsSchema.size()>byteLimit||resultSchema.size()>byteLimit-argumentsSchema.size())
      throw DataError("E_FFI_LIMIT","task foreign codec metadata exceeds1 MiB");
  }
  static std::vector<uint8_t> octets(const Value &value){
    auto text=encodeJSON(value);std::vector<uint8_t> bytes(text.begin(),text.end());
    if(bytes.capacity()>byteLimit)throw DataError("E_FFI_LIMIT","task foreign snapshot exceeds1 MiB");return bytes;
  }
  static Value decoded(std::span<const uint8_t> bytes,const std::string &schema){
    if(bytes.size()>byteLimit)throw DataError("E_FFI_LIMIT","task foreign snapshot exceeds1 MiB");
    auto value=decodeJSON(std::string(bytes.begin(),bytes.end()),schema);
    if(!isSuccess(value))throw DataError("E_FFI_TYPE","invalid typed task foreign snapshot");return unwrap(value);
  }
  void result(const Value &value,const std::function<void()> &poll)const{
    if(unit){if(value.tag!=Value::Integer||value.scalar)throw DataError("E_FFI_TYPE","task foreign unit result differs");return;}
    TypedContext::Impl context(signature);TypedContext::Impl::Validation validation{context,poll,false};
    validation.check(value,signature.layout->result);
  }
  // Values here are transient, local to the invoking scheduler/IO thread.
  // Only bytes and genuine owners survive the conversion. Checked layout,
  // rather than payload names or numeric identities, selects every recursion.
  Value convert(const Value &value,size_t type,TaskForeignSnapshot &snapshot,bool restore,
      const ResourceRegionAuthority &region,const std::function<void()> &poll,
      std::set<size_t> &used,size_t &nodes,size_t depth=0)const{
    if(depth>64||++nodes>100000)throw DataError("E_FFI_LIMIT","owned task snapshot exceeds its depth/node budget");
    if(poll&&(nodes==1||nodes%64==0))poll();
    const auto &shape=signature.layout->types.at(type);
    if(binaryLimit&&shape.kind==NEX_FFI_BYTES){
      // Only a private ordinal crosses the JSON envelope. The immutable backing
      // store remains owned by this call, even if the waiter is cancelled.
      if(restore){
        if(value.tag!=Value::Integer||value.scalar<0||uint64_t(value.scalar)>=snapshot.buffers.size())
          throw DataError("E_FFI_TYPE","invalid binary snapshot index");
        return Value(nexrt::bytes(snapshot.buffers[size_t(value.scalar)]));
      }
      const auto &buffer=byteBuffer(value.object);
      if(buffer.length()>binaryLimit-snapshot.byteCount)
        throw DataError("E_FFI_BYTES","task buffer budget exceeded");
      snapshot.byteCount+=buffer.length();
      snapshot.buffers.push_back(buffer);
      return Value(int64_t(snapshot.buffers.size()-1));
    }
    if(shape.kind==NEX_FFI_EXTERNAL_RESOURCE){
      if(!owned||!region)throw DataError("E_RESOURCE_SCOPE","owned task snapshot requires explicit logical authority");
      if(restore){
        if(value.tag!=Value::Integer||value.scalar<0||uint64_t(value.scalar)>=snapshot.owners.size())
          throw DataError("E_FFI_TYPE","owned task snapshot index is outside its genuine owner table");
        auto index=size_t(value.scalar);const auto &owner=snapshot.owners[index];
        if(owner.typeName()!=shape.name||owner.typeHash()!=shape.identity)
          throw DataError("E_FFI_TYPE","owned task snapshot class identity differs");
        owner.checkRegion(region);used.insert(index);return Value(externalValue(owner));
      }
      const auto &owner=externalResource(value.object);owner.checkRegion(region);
      size_t index=0;
      for(;index<snapshot.owners.size();++index)if(snapshot.owners[index].identity()==owner.identity())break;
      if(index==snapshot.owners.size()){
        if(index==ownerLimit)throw DataError("E_FFI_LIMIT","owned task snapshot exceeds64 external owners");
        snapshot.owners.push_back(owner);
      }
      return Value(int64_t(index));
    }
    if(shape.kind!=NEX_FFI_LIST&&shape.kind!=NEX_FFI_RECORD&&shape.kind!=NEX_FFI_ENUM&&shape.kind!=NEX_FFI_RESULT)return value;
    // Failure contains only the checked error code/string, never a success owner.
    if(shape.kind==NEX_FFI_RESULT&&value.object->kind==Data::Failure)return value;
    auto data=Data::make(*value.object);data->values.clear();
    for(size_t i=0;i<value.object->values.size();++i){
      size_t child=(shape.kind==NEX_FFI_LIST||shape.kind==NEX_FFI_RESULT)?shape.item:
        shape.kind==NEX_FFI_RECORD?shape.fields.at(i).type:shape.variants.at(size_t(value.object->ordinal)).fields.at(i).type;
      data->values.push_back(convert(value.object->values[i],child,snapshot,restore,region,poll,used,nodes,depth+1));
    }
    return Value(std::move(data));
  }
  void checkSnapshot(const TaskForeignSnapshot &snapshot)const{
    size_t length=0;
    for(const auto &buffer:snapshot.buffers){
      if(buffer.length()>binaryLimit-length)throw DataError("E_FFI_BYTES","task buffer budget exceeded");
      length+=buffer.length();
    }
    if(length!=snapshot.byteCount)throw DataError("E_FFI_TYPE","invalid binary snapshot length");
    if(snapshot.bytes.size()>byteLimit||snapshot.owners.size()>ownerLimit)
      throw DataError("E_FFI_LIMIT","owned task snapshot exceeds its bounded transport");
    std::set<uint64_t> identities;
    for(const auto &owner:snapshot.owners)if(!owner.identity()||!identities.insert(owner.identity()).second)
      throw DataError("E_FFI_TYPE","owned task snapshot table has absent or duplicate owners");
  }
};
TaskCodec::TaskCodec(const ForeignSignature &signature,bool owned,size_t limit):impl(std::make_shared<Impl>(signature,owned,limit)){}
bool TaskCodec::binary()const{return impl->binaryLimit!=0;}
bool TaskCodec::returnsResult()const{
  auto &layout=*impl->signature.layout;
  return layout.types[layout.result].kind==NEX_FFI_RESULT;
}
std::vector<uint8_t> TaskCodec::encodeArguments(std::span<const Value> values,const std::function<void()> &poll)const{
  TypedContext typed(impl->signature);typed.arguments(values,poll);
  auto envelope=Data::make(Data::Record);envelope->text="$task_foreign_arguments";
  for(size_t i=0;i<values.size();++i){envelope->names.push_back("a"+std::to_string(i));envelope->values.push_back(values[i]);}
  if(poll)poll();auto bytes=Impl::octets(Value(envelope));if(poll)poll();return bytes;
}
std::vector<Value> TaskCodec::decodeArguments(std::span<const uint8_t> bytes,const std::function<void()> &poll)const{
  if(poll)poll();auto value=Impl::decoded(bytes,impl->argumentsSchema);
  TypedContext typed(impl->signature);typed.arguments(value.object->values,poll);return std::move(value.object->values);
}
std::vector<uint8_t> TaskCodec::encodeResult(const Value &value,const std::function<void()> &poll)const{
  impl->result(value,poll);if(impl->unit)return {};auto bytes=Impl::octets(value);if(poll)poll();return bytes;
}
Value TaskCodec::decodeResult(std::span<const uint8_t> bytes,const std::function<void()> &poll)const{
  if(poll)poll();Value value;
  if(impl->unit){if(!bytes.empty())throw DataError("E_FFI_TYPE","task foreign unit response contains payload");}
  else value=Impl::decoded(bytes,impl->resultSchema);
  impl->result(value,poll);if(poll)poll();return value;
}
TaskForeignSnapshot TaskCodec::snapshotArguments(std::span<const Value> values,const ResourceRegionAuthority &region,const std::function<void()> &poll)const{
  TypedContext typed(impl->signature);typed.arguments(values,poll);TaskForeignSnapshot result;
  auto envelope=Data::make(Data::Record);envelope->text="$task_foreign_arguments";
  std::set<size_t> used;size_t nodes=0;
  for(size_t i=0;i<values.size();++i){envelope->names.push_back("a"+std::to_string(i));envelope->values.push_back(impl->convert(values[i],impl->signature.layout->parameters[i],result,false,region,poll,used,nodes));}
  result.bytes=Impl::octets(Value(envelope));impl->checkSnapshot(result);if(poll)poll();return result;
}
std::vector<Value> TaskCodec::restoreArguments(const TaskForeignSnapshot &snapshot,const ResourceRegionAuthority &region,const std::function<void()> &poll)const{
  impl->checkSnapshot(snapshot);if(poll)poll();auto envelope=Impl::decoded(snapshot.bytes,impl->argumentsSchema);
  TaskForeignSnapshot table;table.owners=snapshot.owners;table.buffers=snapshot.buffers;std::vector<Value> result;std::set<size_t> used;size_t nodes=0;
  for(size_t i=0;i<envelope.object->values.size();++i)result.push_back(impl->convert(envelope.object->values[i],impl->signature.layout->parameters.at(i),table,true,region,poll,used,nodes));
  if(used.size()!=snapshot.owners.size())throw DataError("E_FFI_TYPE","owned task arguments contain an unused owner");
  TypedContext typed(impl->signature);typed.arguments(result,poll);return result;
}
TaskForeignSnapshot TaskCodec::snapshotResult(const Value &value,const ResourceRegionAuthority &region,const std::function<void()> &poll)const{
  impl->result(value,poll);TaskForeignSnapshot result;if(impl->unit)return result;
  std::set<size_t> used;size_t nodes=0;auto copied=impl->convert(value,impl->signature.layout->result,result,false,region,poll,used,nodes);
  result.bytes=Impl::octets(copied);impl->checkSnapshot(result);if(poll)poll();return result;
}
Value TaskCodec::restoreResult(const TaskForeignSnapshot &snapshot,const ResourceRegionAuthority &region,const std::function<void()> &poll)const{
  impl->checkSnapshot(snapshot);if(poll)poll();Value result;
  if(impl->unit){if(!snapshot.bytes.empty()||!snapshot.owners.empty())throw DataError("E_FFI_TYPE","unit owned task completion contains a payload");return result;}
  auto copied=Impl::decoded(snapshot.bytes,impl->resultSchema);TaskForeignSnapshot table;table.owners=snapshot.owners;table.buffers=snapshot.buffers;std::set<size_t> used;size_t nodes=0;
  result=impl->convert(copied,impl->signature.layout->result,table,true,region,poll,used,nodes);
  if(used.size()!=snapshot.owners.size())throw DataError("E_FFI_TYPE","owned task result contains an unused owner");
  impl->result(result,poll);if(poll)poll();return result;
}
}
}
