#pragma once
#include "nex_files.h"
#include <algorithm>

namespace nexrt::file_scan {
struct Entry {
  std::string path, kind;
  int64_t size, modified;
};

inline void bounds(int64_t depth,int64_t limit) {
  if(depth < -1 || depth > 32 || limit < 1 || limit > 4096)
    throw DataError("E_DIRECTORY_LIMIT","expected depth -1..32 and 1..4096 entries");
}

inline void append(std::vector<Entry> &entries,Entry item,int64_t limit) {
  if(entries.size() >= static_cast<size_t>(limit))
    throw DataError("E_DIRECTORY_LIMIT","directory listing exceeds entry limit");
  if(item.path.size() > TextFiles::pathLimit)
    throw DataError("E_DIRECTORY_LIMIT","directory entry path exceeds supported length");
  unicodeOffsets(item.path,false);
  entries.push_back(std::move(item));
}

inline Value result(std::vector<Entry> entries) {
  std::sort(entries.begin(),entries.end(),[](const auto &a,const auto &b){return a.path<b.path;});
  auto values=Data::make(Data::List);
  values->values.reserve(entries.size()*4);
  for(const auto &entry:entries) {
    values->values.emplace_back(string(entry.path));
    values->values.emplace_back(string(entry.kind));
    values->values.emplace_back(string(std::to_string(entry.size)));
    values->values.emplace_back(string(std::to_string(entry.modified)));
  }
  return success(Value(std::move(values)));
}
}
