#pragma once

#include "nex_value.h"
#include <sqlite3.h>

namespace nexrt::sqlite {
struct Connection {
  sqlite3 *db=nullptr;
  explicit Connection(const std::string &path){
    if(path.empty()||path==":memory:"||path.starts_with("file:")||path.find('\0')!=std::string::npos)throw DataError("VALIDATION","database capability requires a filesystem path");
    int rc=sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_NOMUTEX,nullptr);
    if(rc!=SQLITE_OK){if(db)sqlite3_close(db);db=nullptr;throw DataError("E_STORE","cannot open configured database");}
    sqlite3_busy_timeout(db,1000);sqlite3_extended_result_codes(db,1);
    if(sqlite3_exec(db,"PRAGMA synchronous=FULL",nullptr,nullptr,nullptr)!=SQLITE_OK){sqlite3_close(db);db=nullptr;throw DataError("E_STORE","cannot configure database durability");}
  }
  Connection(const Connection &)=delete;
  Connection &operator=(const Connection &)=delete;
  ~Connection(){if(db)sqlite3_close(db);}
};
inline void verify(sqlite3 *db,int status){
  if(status==SQLITE_OK||status==SQLITE_ROW||status==SQLITE_DONE)return;
  int code=sqlite3_extended_errcode(db)&0xff;throw DataError(code==SQLITE_BUSY||code==SQLITE_LOCKED?"STORE_BUSY":"E_STORE","database operation failed");
}
inline void execute(sqlite3 *db,const char *sql){verify(db,sqlite3_exec(db,sql,nullptr,nullptr,nullptr));}
struct Statement {
  sqlite3 *db;sqlite3_stmt *statement=nullptr;
  Statement(sqlite3 *db,const char *sql):db(db){int result=sqlite3_prepare_v2(db,sql,-1,&statement,nullptr);if(result!=SQLITE_OK){sqlite3_finalize(statement);statement=nullptr;verify(db,result);}}
  Statement(const Statement &)=delete;
  Statement &operator=(const Statement &)=delete;
  ~Statement(){sqlite3_finalize(statement);}
  void text(int at,const std::string &value){verify(db,sqlite3_bind_text(statement,at,value.data(),int(value.size()),SQLITE_TRANSIENT));}
  void integer(int at,int64_t value){verify(db,sqlite3_bind_int64(statement,at,value));}
  int64_t integer(int at)const{return sqlite3_column_int64(statement,at);}
  bool row(){int result=sqlite3_step(statement);verify(db,result);return result==SQLITE_ROW;}
  std::string value(int at){auto *data=sqlite3_column_blob(statement,at);return data?std::string(static_cast<const char*>(data),sqlite3_column_bytes(statement,at)):"";}
};
}
