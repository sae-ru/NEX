#include "nex_json.h"
#include "third_party/json.hpp"
#include <functional>
#include <set>

namespace nexrt {
namespace {
using JSON=nlohmann::ordered_json;
constexpr size_t maxBytes=1024*1024,maxDepth=64,maxItems=10000,maxNodes=100000;
void reject(const std::string &message){throw DataError("E_JSON",message);}
JSON parse(std::string_view text,bool details=false,bool external=false){
  if(external&&text.find('\0')!=text.npos)reject("invalid NUL in JSON input");
  if(text.size()>maxBytes)reject("JSON input exceeds byte limit");
  try{
  std::vector<std::set<std::string>> names;size_t events=0,nodes=0;
  auto callback=[&](int depth,JSON::parse_event_t event,JSON &value){
    if(size_t(depth)>maxDepth||++events>maxNodes*3)reject("JSON input exceeds depth/node limit");
    if(external && (event==JSON::parse_event_t::object_start||event==JSON::parse_event_t::array_start||
        event==JSON::parse_event_t::value) && ++nodes>maxNodes)reject("JSON input exceeds node limit");
    if(external && (event==JSON::parse_event_t::object_end||event==JSON::parse_event_t::array_end)
       && value.size()>maxItems)reject("JSON collection exceeds item limit");
    if(event==JSON::parse_event_t::object_start)names.emplace_back();
    if(event==JSON::parse_event_t::object_end)names.pop_back();
    if(event==JSON::parse_event_t::key&&!names.back().insert(value.get<std::string>()).second)reject("duplicate JSON object key");
    return true;
  };
  return JSON::parse(text,callback);
  }catch(const DataError &){if(details)throw;reject("invalid JSON text or wire schema");}
  catch(const JSON::exception &){reject("invalid JSON text or wire schema");}
  return nullptr;
}
std::string encode(const Value &value,size_t depth,size_t &nodes,bool external=false){
  if(depth>maxDepth||++nodes>maxNodes)reject("JSON value exceeds depth/node limit");
  if(value.tag==Value::Integer)return external?std::to_string(value.scalar):nexrt::quoted(std::to_string(value.scalar));
  if(value.tag==Value::Boolean)return value.scalar?"true":"false";
  if(value.tag==Value::Floating)return formatFloat(value.floating());
  const auto &d=*value.object;
  if(d.kind==Data::Closure)reject("function values cannot cross the JSON boundary");
  if(d.kind==Data::External)reject("external resources cannot cross the JSON boundary");
  if(d.kind==Data::File)reject("file resources cannot cross the JSON boundary");
  if(d.kind==Data::String)return nexrt::quoted(d.text);
  if(d.kind==Data::Bytes){
    const auto &buffer=byteBuffer(value.object);
    if(uint64_t(buffer.length())>((maxBytes-2)/4)*3)reject("JSON value exceeds byte limit");
    return nexrt::quoted(buffer.base64());
  }
  if(d.kind==Data::Success)return "{\"ok\":"+encode(d.values[0],depth+1,nodes,external)+"}";
  if(d.kind==Data::Failure)return "{\"error\":{\"code\":"+nexrt::quoted(d.text)+",\"message\":"+nexrt::quoted(d.values[0].object->text)+"}}";
  if(d.kind==Data::Enum){
    if(external&&d.text.starts_with("std::option::Option<"))
      return d.ordinal==0?"null":encode(d.values.at(0),depth+1,nodes,external);
    if(depth+1>maxDepth)reject("JSON enum wrapper exceeds depth limit");
    auto separator=d.text.rfind("::");if(separator==std::string::npos)reject("invalid enum runtime tag");
    if(d.values.size()>maxItems)reject("JSON enum exceeds item limit");std::string fields="{";
    for(size_t i=0;i<d.values.size();++i){if(i)fields+=",";fields+=nexrt::quoted(d.names.at(i))+":"+encode(d.values[i],depth+2,nodes,external);if(fields.size()>maxBytes)reject("JSON value exceeds byte limit");}
    return "{\"case\":"+nexrt::quoted(d.text.substr(separator+2))+",\"fields\":"+fields+"}}";
  }
  if(d.values.size()>maxItems)reject("JSON collection exceeds item limit");
  std::string out=d.kind==Data::List?"[":"{";
  for(size_t i=0;i<d.values.size();++i){if(i)out+=",";if(d.kind==Data::Record)out+=nexrt::quoted(d.names[i])+":";out+=encode(d.values[i],depth+1,nodes,external);if(out.size()>maxBytes)reject("JSON value exceeds byte limit");}
  return out+(d.kind==Data::List?"]":"}");
}
Value decode(const JSON &value,const JSON &type,const JSON &records,const JSON &enums,size_t depth,size_t &nodes,bool external=false){
  if(depth>maxDepth||++nodes>maxNodes)reject("JSON value exceeds depth/node limit");
  if(type=="i64"){
    if(external&&value.is_number_integer()){
      if(value.is_number_unsigned()&&value.get<uint64_t>()>uint64_t(INT64_MAX))reject("JSON integer is outside i64 range");
      return Value(value.get<int64_t>());
    }
    if(!value.is_string())reject("i64 requires a canonical decimal JSON string");
    const auto &text=value.get_ref<const std::string&>();size_t first=text.starts_with('-')?1:0;
    if(first==text.size()||(text[first]=='0'&&(first||text.size()!=1))||!std::all_of(text.begin()+first,text.end(),[](char c){return c>='0'&&c<='9';}))reject("i64 requires a canonical decimal JSON string");
    int64_t integer=0;auto parsed=std::from_chars(text.data(),text.data()+text.size(),integer);
    if(parsed.ec!=std::errc()||parsed.ptr!=text.data()+text.size())reject("JSON integer is outside i64 range");return Value(integer);
  }
  if(type=="bool"){if(!value.is_boolean())reject("expected JSON boolean");return Value(value.get<bool>(),true);}
  if(type=="f64"){
    if(!value.is_number())reject("f64 requires a finite JSON number");
    auto floating=value.get<double>();if(!std::isfinite(floating))reject("f64 requires a finite JSON number");
    return Value::floating(floating);
  }
  if(type=="str"){if(!value.is_string())reject("expected JSON string");return Value(string(value.get<std::string>()));}
  if(type=="bytes"){
    if(!value.is_string())reject("bytes require a canonical base64 JSON string");
    try{return Value(bytes(ByteBuffer::fromBase64(value.get_ref<const std::string&>())));}
    catch(const DataError &){reject("bytes require a canonical base64 JSON string");}
  }
  if(type.contains("list")){
    if(!value.is_array()||value.size()>maxItems)reject("expected JSON array within item limit");
    auto data=Data::make(Data::List);for(const auto &item:value)data->values.push_back(decode(item,type.at("list"),records,enums,depth+1,nodes,external));return Value(data);
  }
  if(type.contains("result")){
    if(!value.is_object()||value.size()!=1)reject("expected tagged JSON result");
    if(value.contains("ok"))return success(decode(value.at("ok"),type.at("result"),records,enums,depth+1,nodes,external));
    if(!value.contains("error"))reject("expected ok or error result");const auto &error=value.at("error");
    if(!error.is_object()||error.size()!=2||!error.contains("code")||!error.contains("message")||!error.at("code").is_string()||!error.at("message").is_string())reject("invalid JSON error");
    return failure(error.at("code").get<std::string>(),error.at("message").get<std::string>());
  }
  if(type.contains("enum")){
    auto name=type.at("enum").get<std::string>();const auto &cases=enums.at(name);
    if(external&&name.starts_with("std::option::Option<")){
      auto data=Data::make(Data::Enum);
      data->ordinal=value.is_null()?0:1;
      data->text=name+(value.is_null()?"::None":"::Some");
      if(!value.is_null()){
        const auto &field=cases.at(1).at("fields").at(0);
        data->names.push_back("value");
        data->values.push_back(decode(value,field.at("type"),records,enums,depth+1,nodes,external));
      }
      return Value(data);
    }
    if(!value.is_object()||value.size()!=2||!value.contains("case")||!value.contains("fields")||!value.at("case").is_string()||!value.at("fields").is_object())reject("expected tagged JSON enum");
    const auto &tag=value.at("case");for(size_t ordinal=0;ordinal<cases.size();++ordinal){const auto &variant=cases[ordinal];if(tag!=variant.at("name"))continue;const auto &fields=variant.at("fields"),&payload=value.at("fields");
      if(payload.size()!=fields.size()||payload.size()>maxItems)reject("JSON enum has missing or unknown fields");
      auto data=Data::make(Data::Enum);data->text=name+"::"+tag.get<std::string>();data->ordinal=ordinal;
      for(const auto &field:fields){auto key=field.at("name").get<std::string>();if(!payload.contains(key))reject("JSON enum has missing or unknown fields");data->names.push_back(key);data->values.push_back(decode(payload.at(key),field.at("type"),records,enums,depth+2,nodes,external));}return Value(data);
    }
    reject("unknown JSON enum variant");
  }
  if(type.contains("record")){
    auto name=type.at("record").get<std::string>();const auto &fields=records.at(name);
    if(!value.is_object()||(!external&&value.size()!=fields.size()))reject("JSON record has missing or unknown fields");
    auto data=Data::make(Data::Record);data->text=name;
    for(const auto &field:fields){
      auto key=field.at("name").get<std::string>();
      const auto &child=field.at("type");
      const auto found=value.find(key);
      if(found==value.end()&&!(external&&child.contains("enum")&&
          child.at("enum").get<std::string>().starts_with("std::option::Option<")))
        reject(external?"missing required field: "+key:"JSON record has missing or unknown fields");
      const JSON absent=nullptr;
      data->names.push_back(key);
      data->values.push_back(decode(found==value.end()?absent:*found,child,records,enums,depth+1,nodes,external));
    }
    return Value(data);
  }
  reject("unsupported wire type");return {};
}
}
// A separate entry point keeps external projections out of the NEX wire protocol.
Value externalJSON(int64_t op,const Value &input,const std::string &pointer,const Value &arg,const std::string &schema){
  try{
    FloatEnvironment environment;
    size_t nodes=0;
    if(op==1){
      auto output=encode(arg,0,nodes,true);
      if(output.size()>maxBytes)reject("JSON value exceeds byte limit");
      return success(Value(string(output)));
    }
    std::string_view text=input.object->text;
    if(input.object->kind==Data::Bytes){
      auto bytes=byteBuffer(input.object).view();
      if(bytes.empty())reject("empty JSON input");
      text={reinterpret_cast<const char *>(bytes.data()),bytes.size()};
    }
    auto document=parse(text,true,true);
    if(pointer.size()>maxBytes||std::count(pointer.begin(),pointer.end(),'/')>int(maxDepth))
      reject("JSON pointer exceeds limit");
    const auto *current=&document;
    // Decode all RFC 6901 escapes before resolving any missing component.
    JSON::json_pointer path(pointer);
    std::vector<std::string> tokens;
    while(!path.empty()){
      tokens.push_back(path.back());
      path.pop_back();
    }
    for(auto i=tokens.rbegin();i!=tokens.rend();++i){
      const auto &token=*i;
      if(current->is_object()){
        auto found=current->find(token);
        if(found!=current->end()){current=&*found;continue;}
      }else if(current->is_array()){
        size_t index=0;
        auto end=token.data()+token.size();
        auto number=std::from_chars(token.data(),end,index);
        if(number.ec!=std::errc{}||number.ptr!=end||(token.size()>1&&token.front()=='0'))
          reject("expected canonical array index");
        if(index<current->size()){current=&current->at(index);continue;}
      }else reject("JSON pointer encountered a scalar");
      if(op==3)return success(arg);
      return failure("E_JSON_MISSING","missing JSON key or index");
    }
    if(op==3&&current->is_null())return success(arg);
    if(op==2){
      if(arg.scalar==1)return success(Value(string(current->type_name())));
      if(arg.scalar==2){
        if(!current->is_object())reject("keys requires an object");
        auto keys=Data::make(Data::List);
        for(auto i=current->begin();i!=current->end();++i)keys->values.emplace_back(string(i.key()));
        return success(Value(keys));
      }
      auto selected=current->dump();
      if(selected.size()>maxBytes)reject("selected value exceeds byte limit");
      return success(Value(string(selected)));
    }
    auto contract=JSON::parse(schema);
    return success(decode(*current,contract.at("root"),contract.at("records"),contract.at("enums"),0,nodes,true));
  }catch(const DataError &error){return failure(error.code,error.message);}
  catch(const JSON::exception &){return failure("E_JSON","invalid JSON document or pointer");}
}
void validateJSONText(const std::string &text){(void)parse(text,true);}
std::string encodeJSON(const Value &value){size_t nodes=0;auto text=encode(value,0,nodes);if(text.size()>maxBytes)reject("JSON value exceeds byte limit");return text;}
Value decodeJSON(const std::string &text,const std::string &schema){
  try{
    FloatEnvironment environment;
    auto contract=JSON::parse(schema);auto value=parse(text);size_t nodes=0;
    if(contract.at("schema")!="nex.wire/1"&&contract.at("schema")!="nex.wire/2")reject("unsupported wire schema");
    auto enums=contract.at("schema")=="nex.wire/2"?contract.at("enums"):JSON::object();return success(decode(value,contract.at("root"),contract.at("records"),enums,0,nodes));
  }catch(const DataError &error){return failure(error.code,error.message);}
  catch(const JSON::exception &){return failure("E_JSON","invalid JSON text or wire schema");}
}
}
