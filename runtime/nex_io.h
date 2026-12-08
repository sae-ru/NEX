#pragma once
#include "nex_value.h"
#include "nex_platform.h"
#include <cstdlib>
#include <functional>

namespace nexrt {
inline Value readEnvironment(const std::string &name){
  if(name.empty()||name.size()>256||name.find_first_of("=\0",0,2)!=std::string::npos)return failure("VALIDATION","invalid environment variable name");
  try{
    auto text=platform::environment(name);if(!text)return failure("NOT_FOUND","environment variable is not defined");
    return success(Value(string(*text)));
  }catch(const DataError &error){return failure(error.code,error.message);}
}
class Database {
  struct Impl;std::unique_ptr<Impl> impl;
public:
  enum class TransactionStart { Immediate, OnFirstOperation };
  static void initialize(const std::string &path);
  Database(const std::string &path,const std::string &principal,bool writable);
  Database(const std::string &path,const std::string &principal,bool writable,TransactionStart start);
  ~Database();
  Database(const Database&)=delete;
  Database &operator=(const Database&)=delete;
  Value get(const std::string &key);
  Value put(const std::string &key,const std::string &value);
  Value remove(const std::string &key);
  Value keys(const std::string &prefix);
  Value commit();
  void rollback();
};
class StorageScope {
  Database *previous;
public:
  explicit StorageScope(Database &database);
  ~StorageScope();
  StorageScope(const StorageScope&)=delete;
  StorageScope &operator=(const StorageScope&)=delete;
};
class HttpCatalogScope {
public:
  using Query = std::function<Value(int64_t, const std::string &)>;
  explicit HttpCatalogScope(Query query);
  ~HttpCatalogScope();
  HttpCatalogScope(const HttpCatalogScope &) = delete;
  HttpCatalogScope &operator=(const HttpCatalogScope &) = delete;
private:
  Query query;
  const Query *previous;
};
Value httpPublicQuery(int64_t operation, const std::string &key);
Value storageGet(const std::string &key);
Value storagePut(const std::string &key,const std::string &value);
Value storageRemove(const std::string &key);
Value storageKeys(const std::string &prefix);
}
