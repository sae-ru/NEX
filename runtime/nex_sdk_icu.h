#pragma once
#include "nex_value.h"
#include <array>
#include <bit>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#include "nex_platform.h"
#elif !defined(__wasm__)
#include <dlfcn.h>
#endif

namespace nexrt::sdk_icu {
enum class Operation : int64_t { Normalize, Compare, RegexSearch, RegexFull, ZoneOffset };
namespace detail {
using Status = int32_t;
using UBool = int8_t;
using UChar = char16_t;

class Library {
  std::array<void *,2> handles{};
  std::string suffix;

  static void *open(const std::string &name) {
#if defined(_WIN32)
    auto handle=LoadLibraryExW(platform::wide(name).c_str(),nullptr,
      LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_USER_DIRS);
    return static_cast<void *>(handle);
#elif !defined(__wasm__)
    return dlopen(name.c_str(),RTLD_NOW|RTLD_LOCAL);
#else
    (void)name;
    return nullptr;
#endif
  }

  static void *find(void *handle,const std::string &name) {
#if defined(_WIN32)
    return std::bit_cast<void *>(GetProcAddress(static_cast<HMODULE>(handle),name.c_str()));
#elif !defined(__wasm__)
    return dlsym(handle,name.c_str());
#else
    (void)handle;
    (void)name;
    return nullptr;
#endif
  }

  static void close(void *handle) {
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle));
#elif !defined(__wasm__)
    dlclose(handle);
#else
    (void)handle;
#endif
  }

public:
  Library() {
#if defined(__APPLE__)
    handles[0]=open("/usr/lib/libicucore.A.dylib");
#elif defined(_WIN32)
    // Windows ships a combined, unversioned ICU library.
    handles[0]=open("icu.dll");
#else
    // Stable C APIs are renamed with the SONAME major on standard Linux builds.
    for(int major=110;major>=60;--major) {
      auto version=std::to_string(major);
      auto common=open("libicuuc.so."+version);
      if(!common)continue;
      auto i18n=open("libicui18n.so."+version);
      if(!i18n){close(common);continue;}
      if(find(common,"unorm2_normalize_"+version))suffix="_"+version;
      handles={common,i18n};
      break;
    }
#endif
  }
  Library(const Library &)=delete;
  Library &operator=(const Library &)=delete;
  ~Library(){for(auto holder:handles)if(holder)close(holder);}

  template<class F> F function(const char *name) const {
    const auto symbol=std::string(name)+suffix;
    for(auto holder:handles)
      if(holder)
        if(auto address=find(holder,symbol))return std::bit_cast<F>(address);
    throw DataError("E_ICU_UNAVAILABLE","required host ICU function is unavailable: "+std::string(name));
  }
};

inline const Library &library(){static const Library value;return value;}

inline void require(Status status,const char *code,const char *message) {
  if(status>0)throw DataError(code,std::string(message)+" (ICU "+std::to_string(status)+")");
}

inline std::u16string toUTF16(std::string_view text,std::vector<int64_t> *positions=nullptr) {
  if(text.size()>1048576)throw DataError("E_TEXT_LIMIT","text exceeds 1 MiB");
  auto convert=library().function<UChar *(*)(UChar *,int32_t,int32_t *,const char *,int32_t,Status *)>("u_strFromUTF8");
  std::u16string result(text.size()+1,0);
  int32_t written=0;
  Status status=0;
  convert(result.data(),result.size(),&written,text.data(),text.size(),&status);
  require(status,"E_UTF8","cannot convert UTF-8 to UTF-16");
  result.resize(written);
  if(positions) {
    positions->resize(result.size()+1);
    int64_t scalar=0;
    for(size_t i=0;i<result.size();++i)
      (*positions)[i]=(result[i]>=0xdc00&&result[i]<=0xdfff)?scalar-1:scalar++;
    positions->back()=scalar;
  }
  return result;
}

inline std::string toUTF8(std::u16string_view text) {
  auto convert=library().function<char *(*)(char *,int32_t,int32_t *,const UChar *,int32_t,Status *)>("u_strToUTF8");
  std::string result(text.size()*3+1,0);
  int32_t written=0;
  Status status=0;
  convert(result.data(),result.size(),&written,text.data(),text.size(),&status);
  require(status,"E_UTF8","cannot convert UTF-16 to UTF-8");
  result.resize(written);
  return result;
}

inline Value normalize(const std::string &value,const std::string &form) {
  const char *name=nullptr;
  if(form=="NFC")name="unorm2_getNFCInstance";
  if(form=="NFD")name="unorm2_getNFDInstance";
  if(form=="NFKC")name="unorm2_getNFKCInstance";
  if(form=="NFKD")name="unorm2_getNFKDInstance";
  if(!name)throw DataError("E_NORMALIZATION","expected NFC, NFD, NFKC or NFKD");
  const auto &icu=library();
  Status status=0;
  auto normalizer=icu.function<const void *(*)(Status *)>(name)(&status);
  require(status,"E_NORMALIZATION","cannot create normalizer");
  const auto input=toUTF16(value);
  auto normal=icu.function<int32_t (*)(const void *,const UChar *,int32_t,UChar *,int32_t,Status *)>("unorm2_normalize");
  auto length=normal(normalizer,input.data(),input.size(),nullptr,0,&status);
  if(status!=15)require(status,"E_NORMALIZATION","cannot normalize text"); // U_BUFFER_OVERFLOW_ERROR
  if(length<0||length>1048576)throw DataError("E_TEXT_LIMIT","normalized text exceeds limit");
  status=0;
  std::u16string normalized(length+1,0);
  auto written=normal(normalizer,input.data(),input.size(),normalized.data(),normalized.size(),&status);
  require(status,"E_NORMALIZATION","cannot normalize text");
  normalized.resize(written);
  return Value(string(toUTF8(normalized)));
}

inline Value compare(const std::string &left,const std::string &right,const std::string &locale) {
  if(locale.empty()||locale.size()>128||locale.find('\0')!=std::string::npos)
    throw DataError("E_LOCALE","expected an explicit BCP 47 locale");
  const auto &icu=library();
  std::array<char,256> id{};
  int32_t parsed=0;
  Status status=0;
  icu.function<int32_t (*)(const char *,char *,int32_t,int32_t *,Status *)>("uloc_forLanguageTag")(
    locale.c_str(),id.data(),id.size(),&parsed,&status);
  require(status,"E_LOCALE","invalid locale");
  if(parsed!=static_cast<int32_t>(locale.size()))throw DataError("E_LOCALE","invalid BCP 47 locale");
  auto open=icu.function<void *(*)(const char *,Status *)>("ucol_open");
  std::unique_ptr<void,void (*)(void *)> collator(open(id.data(),&status),icu.function<void (*)(void *)>("ucol_close"));
  require(status,"E_LOCALE","cannot open collator");
  const auto a=toUTF16(left),b=toUTF16(right);
  return Value(int64_t(icu.function<int32_t (*)(const void *,const UChar *,int32_t,const UChar *,int32_t)>("ucol_strcoll")(
    collator.get(),a.data(),a.size(),b.data(),b.size())));
}

inline Value regex(const std::string &pattern,const std::string &text,bool full) {
  if(pattern.size()>4096)throw DataError("E_REGEX_LIMIT","pattern exceeds 4096 bytes");
  const auto &icu=library();
  const auto expression=toUTF16(pattern);
  std::vector<int64_t> positions;
  const auto input=toUTF16(text,full?nullptr:&positions);
  Status status=0;
  auto open=icu.function<void *(*)(const UChar *,int32_t,uint32_t,void *,Status *)>("uregex_open");
  // ICU treats an explicitly zero length pattern as an error. The empty pattern
  // is the same as a non-capturing group with an empty body.
  const auto *source=expression.empty()?u"(?:)":expression.data();
  auto count=expression.empty()?4:static_cast<int32_t>(expression.size());
  std::unique_ptr<void,void (*)(void *)> re(open(source,count,0,nullptr,&status),
                                         icu.function<void (*)(void *)>("uregex_close"));
  require(status,"E_REGEX","invalid regular expression");
  const auto time=icu.function<void (*)(void *,int32_t,Status *)>("uregex_setTimeLimit");
  const auto stack=icu.function<void (*)(void *,int32_t,Status *)>("uregex_setStackLimit");
  const auto textFor=icu.function<void (*)(void *,const UChar *,int32_t,Status *)>("uregex_setText");
  time(re.get(),100000,&status);
  stack(re.get(),1048576,&status);
  textFor(re.get(),input.data(),input.size(),&status);
  require(status,"E_REGEX","cannot set matcher input");
  const auto match=icu.function<UBool (*)(void *,int32_t,Status *)>(full?"uregex_matches":"uregex_find");
  const bool found=match(re.get(),0,&status);
  require(status,"E_REGEX","match failed or exceeded processing limits");
  if(full)return Value(found,true);
  auto groups=Data::make(Data::List);
  if(found) {
    const auto start=icu.function<int32_t (*)(void *,int32_t,Status *)>("uregex_start");
    const auto end=icu.function<int32_t (*)(void *,int32_t,Status *)>("uregex_end");
    const auto size=icu.function<int32_t (*)(void *,Status *)>("uregex_groupCount")(re.get(),&status);
    require(status,"E_REGEX","cannot read groups");
    for(int32_t group=0;group<=size;++group) {
      const auto first=start(re.get(),group,&status),last=end(re.get(),group,&status);
      require(status,"E_REGEX","cannot read group boundaries");
      groups->values.emplace_back(first<0?int64_t(-1):positions.at(first));
      groups->values.emplace_back(last<0?int64_t(-1):positions.at(last));
    }
  }
  return Value(std::move(groups));
}

inline Value zoneOffset(const std::string &zone,int64_t unixSeconds) {
  if(zone.empty()||zone.size()>255||unixSeconds < -62167305600LL||unixSeconds > 253402387199LL)
    throw DataError("E_TIME_ZONE","invalid IANA zone or date outside supported range");
  if(zone=="UTC")return Value(int64_t(0));
  const auto &icu=library();
  const auto id=toUTF16(zone);
  std::array<UChar,256> canonical{};
  Status status=0;
  UBool known=0;
  icu.function<int32_t (*)(const UChar *,int32_t,UChar *,int32_t,UBool *,Status *)>("ucal_getCanonicalTimeZoneID")(
    id.data(),id.size(),canonical.data(),canonical.size(),&known,&status);
  if(!known||status>0)throw DataError("E_TIME_ZONE","unknown IANA time zone");
  auto open=icu.function<void *(*)(const UChar *,int32_t,const char *,int32_t,Status *)>("ucal_open");
  std::unique_ptr<void,void (*)(void *)> cal(open(id.data(),id.size(),"en_US_POSIX",1,&status),
                                           icu.function<void (*)(void *)>("ucal_close"));
  require(status,"E_TIME_ZONE","cannot open time zone");
  icu.function<void (*)(void *,double,Status *)>("ucal_setMillis")(cal.get(),double(unixSeconds)*1000,&status);
  auto get=icu.function<int32_t (*)(const void *,int32_t,Status *)>("ucal_get");
  constexpr int32_t zoneOffsetField=15,dstOffsetField=16;
  const auto base=get(cal.get(),zoneOffsetField,&status);
  const auto seasonal=get(cal.get(),dstOffsetField,&status);
  require(status,"E_TIME_ZONE","cannot read UTC offset");
  return Value((int64_t(base)+seasonal)/1000);
}
}

inline Value call(Operation operation,const std::string &a,const std::string &b,const std::string &c,int64_t number) {
  try {
    switch(operation) {
      case Operation::Normalize:return success(detail::normalize(a,b));
      case Operation::Compare:return success(detail::compare(a,b,c));
      case Operation::RegexSearch:return success(detail::regex(a,b,false));
      case Operation::RegexFull:return success(detail::regex(a,b,true));
      case Operation::ZoneOffset:return success(detail::zoneOffset(a,number));
    }
    throw DataError("E_INTERNAL","unknown ICU operation");
  } catch(const DataError &error) {return failure(error.code,error.message);}
}
}
