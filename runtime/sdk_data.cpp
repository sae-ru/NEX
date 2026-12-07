#include "nex_sdk_data.h"
#include "nex_host.h"
#include "nex_sdk_library.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "third_party/json.hpp"
#include <array>
#include <cmath>
#include <exception>
#include <sstream>
#include <functional>
#include <memory>
#include <set>

namespace nexrt {
namespace {
constexpr size_t maxArchive=32*1024*1024;
constexpr size_t maxText=1024*1024;

const SdkLibrary &archiveLibrary() {
#if defined(_WIN32)
  static const SdkLibrary lib{"archive.dll","libarchive-13.dll","libarchive.dll"};
#elif defined(__APPLE__)
  static const SdkLibrary lib{"/usr/lib/libarchive.2.dylib"};
#else
  static const SdkLibrary lib{"libarchive.so.13","libarchive.so"};
#endif
  return lib;
}

constexpr int archiveOk=0,archiveEof=1;
constexpr unsigned regularFile=0100000,directoryFile=0040000;
using Archive=std::unique_ptr<void,int (*)(void *)>;
using Entry=std::unique_ptr<void,void (*)(void *)>;

void archiveCheck(int status,const char *operation) {
  if(status!=archiveOk)throw DataError("E_ARCHIVE",operation);
}

size_t archiveLimit(int64_t requested) {
  if(requested<1||requested>int64_t(maxArchive))
    throw DataError("E_ARCHIVE_LIMIT","archive output limit must be 1..33554432 bytes");
  return size_t(requested);
}

void checkName(std::string_view path) {
  if(path.empty()||path.size()>1024||(path.find_first_of("\\:")!=std::string_view::npos||path.find('\0')!=std::string_view::npos))
    throw DataError("E_ARCHIVE_PATH","archive entry needs a bounded relative UTF-8 path");
  for(size_t start=0;start<=path.size();) {
    auto end=path.find('/',start);
    auto name=path.substr(start,end==std::string_view::npos?end:end-start);
    if(name.empty()||name=="."||name=="..")
      throw DataError("E_ARCHIVE_PATH","invalid archive path component");
    if(end==std::string_view::npos)break;
    start=end+1;
  }
  unicodeOffsets(std::string(path),false);
}

Value blob(std::span<const uint8_t> data){return Value(bytes(ByteBuffer::copy(data)));}

Value writeArchive(const Value &value,const std::string &format,size_t limit) {
  const bool gzip=format=="gzip";
  if(!gzip&&format!="tar"&&format!="zip")throw DataError("E_ARCHIVE","expected tar, zip or gzip");
  const auto &lib=archiveLibrary();
  Archive handle(lib.load<void *(*)()>("archive_write_new")(),lib.load<int (*)(void *)>("archive_write_free"));
  if(!handle)throw DataError("E_ARCHIVE","cannot create archive writer");
  auto setup=lib.load<int (*)(void *)>(gzip?"archive_write_set_format_raw":
    format=="zip"?"archive_write_set_format_zip":"archive_write_set_format_pax_restricted");
  archiveCheck(setup(handle.get()),"cannot configure writer format");
  if(gzip)archiveCheck(lib.load<int (*)(void *)>("archive_write_add_filter_gzip")(handle.get()),"gzip encoder unavailable");
  auto block=lib.load<int (*)(void *,int)>("archive_write_set_bytes_per_block");
  archiveCheck(block(handle.get(),0),"cannot configure output buffering");
  std::vector<uint8_t> result(limit);
  size_t written=0;
  auto open=lib.load<int (*)(void *,void *,size_t,size_t *)>("archive_write_open_memory");
  archiveCheck(open(handle.get(),result.data(),result.size(),&written),"cannot open output buffer");
  auto newEntry=lib.load<void *(*)()>("archive_entry_new");
  auto freeEntry=lib.load<void (*)(void *)>("archive_entry_free");
  auto name=lib.load<void (*)(void *,const char *)>("archive_entry_set_pathname_utf8");
  auto mode=lib.load<void (*)(void *,unsigned)>("archive_entry_set_filetype");
  auto permissions=lib.load<void (*)(void *,unsigned)>("archive_entry_set_perm");
  auto size=lib.load<void (*)(void *,int64_t)>("archive_entry_set_size");
  auto header=lib.load<int (*)(void *,void *)>("archive_write_header");
  auto write=lib.load<std::ptrdiff_t (*)(void *,const void *,size_t)>("archive_write_data");
  auto finish=lib.load<int (*)(void *)>("archive_write_finish_entry");
  std::set<std::string> names;
  size_t total=0;
  auto add=[&](const std::string &path,const ByteBuffer &data) {
    checkName(path);
    if(!names.insert(path).second)throw DataError("E_ARCHIVE_PATH","duplicate archive entry");
    const auto payload=data.view();
    if(payload.size()>maxArchive-total)throw DataError("E_ARCHIVE_LIMIT","archive input exceeds 32 MiB");
    total+=payload.size();
    Entry entry(newEntry(),freeEntry);
    if(!entry)throw DataError("E_ARCHIVE","cannot create archive entry");
    name(entry.get(),path.c_str());
    mode(entry.get(),regularFile);
    permissions(entry.get(),0644);
    size(entry.get(),payload.size());
    archiveCheck(header(handle.get(),entry.get()),"cannot write header within output limit");
    size_t offset=0;
    while(offset<payload.size()) {
      auto count=write(handle.get(),payload.data()+offset,payload.size()-offset);
      if(count<=0||size_t(count)>payload.size()-offset)throw DataError("E_ARCHIVE","cannot write entry within output limit");
      offset+=size_t(count);
    }
    archiveCheck(finish(handle.get()),"cannot finish entry within output limit");
  };
  if(gzip)add("data",byteBuffer(value.object));
  else {
    const auto &items=value.object->values;
    if(items.size()>2048||items.size()%2!=0)throw DataError("E_ARCHIVE_LIMIT","expected at most 1024 archive entries");
    for(size_t i=0;i<items.size();i+=2) {
      auto path=byteBuffer(items[i].object).view();
      if(path.empty())throw DataError("E_ARCHIVE_PATH","empty archive entry name");
      add(std::string(reinterpret_cast<const char *>(path.data()),path.size()),byteBuffer(items[i+1].object));
    }
  }
  archiveCheck(lib.load<int (*)(void *)>("archive_write_close")(handle.get()),"cannot finalize archive within output limit");
  return blob(std::span(result).first(written));
}

Value readArchive(const ByteBuffer &input,const std::string &format,size_t limit) {
  const bool gzip=format=="gzip";
  if(!gzip&&format!="tar"&&format!="zip")throw DataError("E_ARCHIVE","expected tar, zip or gzip");
  const auto payload=input.view();
  if(payload.size()>maxArchive)throw DataError("E_ARCHIVE_LIMIT","archive input exceeds 32 MiB");
  if(gzip&&(payload.size()<2||payload[0]!=31||payload[1]!=139))throw DataError("E_ARCHIVE","expected gzip data");
  const auto &lib=archiveLibrary();
  Archive handle(lib.load<void *(*)()>("archive_read_new")(),lib.load<int (*)(void *)>("archive_read_free"));
  if(!handle)throw DataError("E_ARCHIVE","cannot create archive reader");
  auto setup=lib.load<int (*)(void *)>(gzip?"archive_read_support_format_raw":
    format=="tar"?"archive_read_support_format_tar":"archive_read_support_format_zip");
  archiveCheck(setup(handle.get()),"cannot configure archive format");
  if(gzip) {
    archiveCheck(lib.load<int (*)(void *)>("archive_read_support_filter_gzip")(handle.get()),"gzip decoder unavailable");
    archiveCheck(lib.load<int (*)(void *)>("archive_read_support_format_empty")(handle.get()),"empty gzip decoder unavailable");
  }
  auto open=lib.load<int (*)(void *,const void *,size_t)>("archive_read_open_memory");
  archiveCheck(open(handle.get(),payload.data(),payload.size()),"cannot open archive");
  auto next=lib.load<int (*)(void *,void **)>("archive_read_next_header");
  auto read=lib.load<std::ptrdiff_t (*)(void *,void *,size_t)>("archive_read_data");
  auto kind=lib.load<unsigned (*)(void *)>("archive_entry_filetype");
  auto name=lib.load<const char *(*)(void *)>("archive_entry_pathname_utf8");
  auto link=lib.load<const char *(*)(void *)>("archive_entry_hardlink");
  auto items=Data::make(Data::List);
  std::set<std::string> seen;
  size_t total=0,entries=0;
  Value plain=blob({});
  for(;;) {
    void *entry=nullptr;
    const auto status=next(handle.get(),&entry);
    if(status==archiveEof)break;
    archiveCheck(status,"invalid archive header");
    if(++entries>1024)throw DataError("E_ARCHIVE_LIMIT","archive has too many entries");
    std::string path;
    if(!gzip) {
      if(kind(entry)==directoryFile)continue;
      if(kind(entry)!=regularFile||link(entry))throw DataError("E_ARCHIVE","only ordinary archived files are supported");
      const char *entryName=name(entry);
      if(!entryName)throw DataError("E_ARCHIVE_PATH","archive entry has no UTF-8 path");
      path=entryName;
      checkName(path);
      if(!seen.insert(path).second)throw DataError("E_ARCHIVE_PATH","duplicate archive entry");
    }
    std::vector<uint8_t> data;
    std::array<uint8_t,32768> chunk{};
    for(;;) {
      const auto count=read(handle.get(),chunk.data(),chunk.size());
      if(count<0)throw DataError("E_ARCHIVE","invalid compressed data");
      if(count==0)break;
      if(size_t(count)>limit-total)throw DataError("E_ARCHIVE_LIMIT","expanded archive exceeds requested limit");
      total+=size_t(count);
      data.insert(data.end(),chunk.begin(),chunk.begin()+count);
    }
    if(gzip)plain=blob(data);
    else {
      items->values.push_back(blob(std::span(reinterpret_cast<const uint8_t *>(path.data()),path.size())));
      items->values.push_back(blob(data));
    }
  }
  return gzip?plain:Value(std::move(items));
}

const SdkLibrary &xmlLibrary() {
#if defined(_WIN32)
  static const SdkLibrary lib{"libexpat.dll","libexpat-1.dll"};
#elif defined(__APPLE__)
  static const SdkLibrary lib{"/usr/lib/libexpat.1.dylib"};
#else
  static const SdkLibrary lib{"libexpat.so.1"};
#endif
  return lib;
}

struct XmlReader {
  void *parser;
  int (*stop)(void *,unsigned char);
  decltype(Data::make(Data::List)) events=Data::make(Data::List);
  std::exception_ptr error;
  std::string text;
  size_t depth=0;
  size_t limit;

  void emit(const std::string &type,const std::string &first,const std::string &second) {
    if(events->values.size()/3>=limit)throw DataError("E_XML_LIMIT","XML has too many events");
    events->values.emplace_back(string(type));
    events->values.emplace_back(string(first));
    events->values.emplace_back(string(second));
  }
  void flush() {
    if(text.empty())return;
    emit("text",text,"");
    text.clear();
  }

  template<class F> static void dispatch(void *state,F action) noexcept {
    auto &self=*static_cast<XmlReader *>(state);
    if(self.error)return;
    try{action(self);}
    catch(...){self.error=std::current_exception();self.stop(self.parser,0);}
  }
  static void begin(void *state,const char *name,const char **pairs) noexcept {
    dispatch(state,[&](auto &self){
      if(++self.depth>128)throw DataError("E_XML_LIMIT","XML nesting exceeds 128 elements");
      self.flush();
      self.emit("start",name,"");
      for(size_t i=0;pairs[i];i+=2)self.emit("attribute",pairs[i],pairs[i+1]);
    });
  }
  static void end(void *state,const char *name) noexcept {
    dispatch(state,[&](auto &self){
      self.flush();
      self.emit("end",name,"");
      --self.depth;
    });
  }
  static void characters(void *state,const char *value,int length) noexcept {
    dispatch(state,[&](auto &self){self.text.append(value,size_t(length));});
  }
  static void doctype(void *state,const char *,const char *,const char *,int) noexcept {
    dispatch(state,[](auto &){throw DataError("E_XML","DOCTYPE is outside the XML data contract");});
  }
};

Value xml(const std::string &input,int64_t eventLimit) {
  if(input.size()>maxText||eventLimit<1||eventLimit>16384)throw DataError("E_XML_LIMIT","XML input or event limit out of range");
  const auto &lib=xmlLibrary();
  auto make=lib.load<void *(*)(const char *)>("XML_ParserCreate");
  std::unique_ptr<void,void (*)(void *)> parser(make("UTF-8"),lib.load<void (*)(void *)>("XML_ParserFree"));
  if(!parser)throw DataError("E_XML","cannot allocate XML parser");
  XmlReader reader{parser.get(),lib.load<int (*)(void *,unsigned char)>("XML_StopParser"),Data::make(Data::List),
                   {},{},0,size_t(eventLimit)};
  lib.load<void (*)(void *,void *)>("XML_SetUserData")(parser.get(),&reader);
  lib.load<void (*)(void *,decltype(&XmlReader::begin),decltype(&XmlReader::end))>("XML_SetElementHandler")(
    parser.get(),XmlReader::begin,XmlReader::end);
  lib.load<void (*)(void *,decltype(&XmlReader::characters))>("XML_SetCharacterDataHandler")(parser.get(),XmlReader::characters);
  lib.load<void (*)(void *,decltype(&XmlReader::doctype))>("XML_SetStartDoctypeDeclHandler")(parser.get(),XmlReader::doctype);
  auto parsed=lib.load<int (*)(void *,const char *,int,int)>("XML_Parse")(parser.get(),input.data(),input.size(),1);
  if(reader.error)std::rethrow_exception(reader.error);
  if(parsed!=1)throw DataError("E_XML","malformed XML");
  reader.flush();
  return Value(std::move(reader.events));
}

nlohmann::json tomlWire(const toml::node &value,size_t depth=0) {
  if(depth>128)throw DataError("E_TOML_LIMIT","TOML nesting exceeds 128 levels");
  switch(value.type()) {
    case toml::node_type::table:{
      auto result=nlohmann::json::object();
      for(const auto &[key,child]:*value.as_table())result[std::string(key.str())]=tomlWire(child,depth+1);
      return result;
    }
    case toml::node_type::array:{
      auto result=nlohmann::json::array();
      for(const auto &child:*value.as_array())result.push_back(tomlWire(child,depth+1));
      return result;
    }
    case toml::node_type::integer:return std::to_string(value.as_integer()->get());
    case toml::node_type::floating_point:{
      auto number=value.as_floating_point()->get();
      if(!std::isfinite(number))throw DataError("E_TOML","nonfinite values cannot be represented in typed JSON");
      return number==0?0.0:number;
    }
    case toml::node_type::string:return value.as_string()->get();
    case toml::node_type::boolean:return value.as_boolean()->get();
    case toml::node_type::date:
    case toml::node_type::time:
    case toml::node_type::date_time:{
      std::ostringstream stream;
      if(auto date=value.as_date())stream<<date->get();
      if(auto time=value.as_time())stream<<time->get();
      if(auto dateTime=value.as_date_time())stream<<dateTime->get();
      return stream.str();
    }
    default:throw DataError("E_TOML","unknown TOML value");
  }
}
}

Value sdkData(SdkDataOperation operation,const Value &data,const std::string &selector,int64_t limit) {
  try {
    switch(operation) {
      case SdkDataOperation::Pack:return success(writeArchive(data,selector,archiveLimit(limit)));
      case SdkDataOperation::Unpack:return success(readArchive(byteBuffer(data.object),selector,archiveLimit(limit)));
      case SdkDataOperation::Gzip:return success(writeArchive(data,"gzip",archiveLimit(limit)));
      case SdkDataOperation::Gunzip:return success(readArchive(byteBuffer(data.object),"gzip",archiveLimit(limit)));
      case SdkDataOperation::Xml:return success(xml(data.object->text,limit));
      case SdkDataOperation::Toml:
        if(data.object->text.size()>maxText)throw DataError("E_TOML_LIMIT","TOML input exceeds 1 MiB");
        return success(Value(string(tomlWire(toml::parse(data.object->text)).dump())));
    }
    throw DataError("E_INTERNAL","unknown SDK data operation");
  }catch(const DataError &error){return failure(error.code,error.message);}
   catch(const toml::parse_error &){return failure("E_TOML","malformed TOML");}
}
}

extern "C" {
static nexrt::Handle *sdkDataCall(int64_t operation,nexrt::Handle *data,nexrt::Handle *selector,int64_t limit,
                                 nexrt::SourceLocation location){
  return nexrt::hostValue(location,[&]{
    const auto format=selector?nexrt::readHandle(selector).object->text:std::string{};
    return nexrt::sdkData(static_cast<nexrt::SdkDataOperation>(operation),nexrt::readHandle(data),format,limit);
  });
}
nexrt::Handle *nex_sdk_data(int64_t operation,nexrt::Handle *data,nexrt::Handle *selector,int64_t limit,int64_t line){
  return sdkDataCall(operation,data,selector,limit,line);
}
nexrt::Handle *nex_sdk_data_at(int64_t operation,nexrt::Handle *data,nexrt::Handle *selector,int64_t limit,int64_t line,
                               const nexrt::NativeSite *site){
  return sdkDataCall(operation,data,selector,limit,{line,site});
}
}
