#pragma once
#include "nex/language.h"
#include <array>
#include <cstdint>
#include <cstddef>
#include <string_view>

namespace nex {
struct SdkIntrinsic {
  std::string_view name, unit, module, operands;
};
inline constexpr std::array icuIntrinsics{
  SdkIntrinsic{"normalize_text","@std/unicode.nex","std::unicode","ss"},
  SdkIntrinsic{"compare_text","@std/unicode.nex","std::unicode","sss"},
  SdkIntrinsic{"regex_search","@std/regex.nex","std::regex","ss"},
  SdkIntrinsic{"regex_fullmatch","@std/regex.nex","std::regex","ss"},
  SdkIntrinsic{"named_zone_offset","@std/time_zone.nex","std::time_zone","si"}
};
inline int64_t sdkIntrinsicIndex(std::string_view name,const auto &list) {
  if(name.starts_with('$'))name.remove_prefix(1);
  for(size_t i=0;i<list.size();++i)
    if(list[i].name==name)return static_cast<int64_t>(i);
  return -1;
}
inline int64_t icuIntrinsicIndex(std::string_view name){return sdkIntrinsicIndex(name,icuIntrinsics);}
inline constexpr std::array dataIntrinsics{
  SdkIntrinsic{"archive_pack","@std/archive.nex","std::archive","asi"},
  SdkIntrinsic{"archive_unpack","@std/archive.nex","std::archive","bsi"},
  SdkIntrinsic{"gzip_encode","@std/archive.nex","std::archive","bi"},
  SdkIntrinsic{"gzip_decode","@std/archive.nex","std::archive","bi"},
  SdkIntrinsic{"parse_xml","@std/xml.nex","std::xml","ti"},
  SdkIntrinsic{"parse_toml","@std/toml.nex","std::toml","t"}
};
inline int64_t dataIntrinsicIndex(std::string_view name){return sdkIntrinsicIndex(name,dataIntrinsics);}

inline constexpr std::array utilityIntrinsics{
  SdkIntrinsic{"cli_arguments","@std/cli.nex","std::cli",""},
  SdkIntrinsic{"cli_read_stdin","@std/cli.nex","std::cli","i"},
  SdkIntrinsic{"cli_write_stdout","@std/cli.nex","std::cli","b"},
  SdkIntrinsic{"cli_write_stderr","@std/cli.nex","std::cli","b"},
  SdkIntrinsic{"fs_create_dir","@std/fs.nex","std::fs","s"},
  SdkIntrinsic{"fs_rename_entry","@std/fs.nex","std::fs","ss"},
  SdkIntrinsic{"fs_remove_file","@std/fs.nex","std::fs","s"},
  SdkIntrinsic{"fs_remove_dir","@std/fs.nex","std::fs","s"},
  SdkIntrinsic{"fs_temp_file","@std/fs.nex","std::fs","s"},
  SdkIntrinsic{"float_round_f32","@std/float_math.nex","std::float_math","f"},
  SdkIntrinsic{"float_sqrt","@std/float_math.nex","std::float_math","f"},
  SdkIntrinsic{"float_log","@std/float_math.nex","std::float_math","f"},
  SdkIntrinsic{"float_sin","@std/float_math.nex","std::float_math","f"},
  SdkIntrinsic{"float_cos","@std/float_math.nex","std::float_math","f"},
  SdkIntrinsic{"float_exp","@std/float_math.nex","std::float_math","f"}
};
inline constexpr std::array bufferIntrinsics{
  SdkIntrinsic{"buffer_allocate","@std/buffer.nex","std::buffer","ci"},
  SdkIntrinsic{"buffer_get","@std/buffer.nex","std::buffer","ci"},
  SdkIntrinsic{"buffer_put","@std/buffer.nex","std::buffer","cii"},
  SdkIntrinsic{"buffer_freeze","@std/buffer.nex","std::buffer","c"},
  SdkIntrinsic{"buffer_close","@std/buffer.nex","std::buffer","c"}
};
inline int64_t bufferIntrinsicIndex(std::string_view name){return sdkIntrinsicIndex(name,bufferIntrinsics);}

inline constexpr std::array sqlIntrinsics{
  SdkIntrinsic{"sqlite_exec","@std/sql.nex","std::sql","sp"},
  SdkIntrinsic{"sqlite_read","@std/sql.nex","std::sql","sp"},
  SdkIntrinsic{"sqlite_apply","@std/sql.nex","std::sql","ia"},
  SdkIntrinsic{"postgres_exec","@std/sql.nex","std::sql","sp"},
  SdkIntrinsic{"postgres_read","@std/sql.nex","std::sql","sp"},
  SdkIntrinsic{"postgres_apply","@std/sql.nex","std::sql","ia"}
};
inline int64_t sqlIntrinsicIndex(std::string_view name){return sdkIntrinsicIndex(name,sqlIntrinsics);}
struct SqlAsyncIntrinsic {std::string_view name,operands;char result;};
// In TaskRequestKind SQL request order.
inline constexpr std::array sqlAsyncIntrinsics{
  SqlAsyncIntrinsic{"sqlite_read_async","spi",'r'},
  SqlAsyncIntrinsic{"postgres_read_async","spi",'r'},
  SqlAsyncIntrinsic{"sqlite_exec_async","spi",'i'},
  SqlAsyncIntrinsic{"postgres_exec_async","spi",'i'},
  SqlAsyncIntrinsic{"sqlite_apply_async","iai",'b'},
  SqlAsyncIntrinsic{"postgres_apply_async","iai",'b'},
  SqlAsyncIntrinsic{"sql_begin","di",'t'},
  SqlAsyncIntrinsic{"sql_tx_read","tspi",'r'},
  SqlAsyncIntrinsic{"sql_tx_write","tspi",'i'},
  SqlAsyncIntrinsic{"sql_commit","ti",'b'},
  SqlAsyncIntrinsic{"sql_rollback","ti",'b'},
  SqlAsyncIntrinsic{"sql_open_cursor","dspi",'c'},
  SqlAsyncIntrinsic{"sql_read_cursor","cii",'r'},
  SqlAsyncIntrinsic{"sql_close_cursor","ci",'b'}
};
inline Type sqlAsyncType(char kind){
  switch(kind){
    case 'a':return Type::list(Type::Str);
    case 'b':return Type::Bool;
    case 'c':return Type::record("std::sql::Cursor");
    case 'd':return Type::record("std::sql::Database");
    case 'i':return Type::I64;
    case 'p':return Type::list(Type::record("std::sql::Value"));
    case 'r':return Type::list(Type::list(Type::record("std::sql::Column")));
    case 's':return Type::Str;
    case 't':return Type::record("std::sql::Transaction");
    default:throw Error("E_INTERNAL","unknown async SQL signature type");
  }
}
inline int64_t sqlAsyncIntrinsicIndex(std::string_view name){return sdkIntrinsicIndex(name,sqlAsyncIntrinsics);}
inline bool isAsyncSql(std::string_view name){return name.starts_with('$')&&sqlAsyncIntrinsicIndex(name)>=0;}

inline constexpr int64_t firstFileUtility=4, firstFloatUtility=9;
inline int64_t utilityIntrinsicIndex(std::string_view name){return sdkIntrinsicIndex(name,utilityIntrinsics);}
inline bool fileUtility(int64_t index){return index>=firstFileUtility&&index<firstFloatUtility;}
}
