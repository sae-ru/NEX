#include "nex_io.h"
#include "nex_sqlite.h"

namespace nexrt {
namespace {
thread_local Database *currentDatabase=nullptr;
thread_local const HttpCatalogScope::Query *currentHttpCatalog=nullptr;
using namespace sqlite;
bool validKey(const std::string &key,bool prefix=false){return (prefix||!key.empty())&&key.size()<=1024&&key.find('\0')==std::string::npos;}
Value operation(const std::function<Value(Database&)> &call,bool writable){
  if(currentDatabase)return call(*currentDatabase);
  try{
    auto path=platform::environment("NEX_DATABASE"),owner=platform::environment("NEX_STORAGE_OWNER");
    if(!path||path->empty())return failure("CAPABILITY","database capability is not configured");
    Database::initialize(*path);Database database(*path,owner?*owner:"local",writable);auto result=call(database);
    if(!isSuccess(result)){database.rollback();return result;}
    auto committed=database.commit();return isSuccess(committed)?result:committed;
  }catch(const DataError &e){return failure(e.code,e.message);}
}
}
struct Database::Impl {
  Connection connection;std::string principal;bool writable,active=false,failed=false,pendingStart=false;
  Impl(const std::string &path,const std::string &principal,bool writable,bool deferred):connection(path),principal(principal),writable(writable),pendingStart(deferred){
    unicodeOffsets(principal,false);if(principal.empty()||principal.size()>256||principal.find('\0')!=std::string::npos)throw DataError("VALIDATION","invalid database principal");
    if(!deferred)start();
  }
  void start(){
    execute(connection.db,writable?"BEGIN IMMEDIATE":"BEGIN");active=true;pendingStart=false;
  }
  void ensureStarted(){if(pendingStart)start();}
};
void Database::initialize(const std::string &path){
  Connection connection(path);
  {Statement mode(connection.db,"PRAGMA journal_mode");if(!mode.row())throw DataError("E_STORE","cannot read database journal mode");auto current=mode.value(0);if(current!="wal"){sqlite3_finalize(mode.statement);mode.statement=nullptr;execute(connection.db,"PRAGMA journal_mode=WAL");}}
  execute(connection.db,"PRAGMA synchronous=FULL; CREATE TABLE IF NOT EXISTS nex_kv(owner TEXT NOT NULL,key TEXT NOT NULL,value BLOB NOT NULL,PRIMARY KEY(owner,key));");
  {
    Statement columns(connection.db,"PRAGMA table_info(nex_kv)");
    const std::vector<std::string> names={"owner","key","value"},types={"TEXT","TEXT","BLOB"};size_t count=0;
    while(columns.row()){
      if(count>=3||columns.value(1)!=names[count]||columns.value(2)!=types[count]||sqlite3_column_int(columns.statement,3)!=1||sqlite3_column_int(columns.statement,5)!=(count<2?int(count)+1:0))throw DataError("E_STORE_SCHEMA","incompatible storage table schema");++count;
    }
    if(count!=3)throw DataError("E_STORE_SCHEMA","incompatible storage table schema");
    Statement indices(connection.db,"SELECT name FROM pragma_index_list('nex_kv') WHERE origin='pk' AND \"unique\"=1 AND partial=0");
    if(!indices.row())throw DataError("E_STORE_SCHEMA","storage table requires a primary index");auto name=indices.value(0);
    Statement fields(connection.db,"SELECT name,coll FROM pragma_index_xinfo(?) WHERE key=1 ORDER BY seqno");fields.text(1,name);count=0;
    while(fields.row()){if(count>=2||fields.value(0)!=names[count]||fields.value(1)!="BINARY")throw DataError("E_STORE_SCHEMA","storage principal/key collation must be binary");++count;}
    if(count!=2)throw DataError("E_STORE_SCHEMA","incompatible storage primary index");
  }
}
Database::Database(const std::string &path,const std::string &principal,bool writable):Database(path,principal,writable,TransactionStart::Immediate){}
Database::Database(const std::string &path,const std::string &principal,bool writable,TransactionStart start):impl(std::make_unique<Impl>(path,principal,writable,start==TransactionStart::OnFirstOperation)){}
Database::~Database(){rollback();}
void Database::rollback(){impl->pendingStart=false;if(impl->active){sqlite3_exec(impl->connection.db,"ROLLBACK",nullptr,nullptr,nullptr);impl->active=false;}}
Value Database::commit(){
  if(!impl->active&&!impl->pendingStart)return failure("E_STORE","transaction is no longer active");
  if(impl->failed){rollback();return failure("TRANSACTION_ABORTED","a storage operation failed; transaction rolled back");}
  if(impl->pendingStart){impl->pendingStart=false;return success(Value(1,true));}
  try{execute(impl->connection.db,"COMMIT");impl->active=false;return success(Value(1,true));}
  catch(const DataError &e){rollback();return failure(e.code,e.message);}
}
Value Database::get(const std::string &key){
  if(!validKey(key))return failure("VALIDATION","invalid storage key");
  try{
    impl->ensureStarted();Statement q(impl->connection.db,"SELECT value FROM nex_kv WHERE owner=? AND key=?");q.text(1,impl->principal);q.text(2,key);
    if(!q.row())return failure("NOT_FOUND","storage key does not exist");return success(Value(string(q.value(0))));
  }catch(const DataError &e){impl->failed=true;return failure(e.code,e.message);}
}
Value Database::put(const std::string &key,const std::string &value){
  if(!impl->writable||!validKey(key)||value.size()>1024*1024){impl->failed=true;return failure("VALIDATION","write is not allowed or storage key/value exceeds limits");}
  try{
    impl->ensureStarted();Statement q(impl->connection.db,"INSERT INTO nex_kv(owner,key,value) VALUES(?,?,?) ON CONFLICT(owner,key) DO UPDATE SET value=excluded.value");q.text(1,impl->principal);q.text(2,key);
    verify(impl->connection.db,sqlite3_bind_blob(q.statement,3,value.data(),int(value.size()),SQLITE_TRANSIENT));q.row();return success(Value(1,true));
  }catch(const DataError &e){impl->failed=true;return failure(e.code,e.message);}
}
Value Database::remove(const std::string &key){
  if(!impl->writable||!validKey(key)){impl->failed=true;return failure("VALIDATION","write is not allowed or storage key is invalid");}
  try{impl->ensureStarted();Statement q(impl->connection.db,"DELETE FROM nex_kv WHERE owner=? AND key=?");q.text(1,impl->principal);q.text(2,key);q.row();return success(Value(sqlite3_changes(impl->connection.db)!=0,true));}
  catch(const DataError &e){impl->failed=true;return failure(e.code,e.message);}
}
Value Database::keys(const std::string &prefix){
  if(!validKey(prefix,true))return failure("VALIDATION","invalid storage prefix");
  try{
    impl->ensureStarted();Statement q(impl->connection.db,"SELECT key FROM nex_kv WHERE owner=? AND substr(key,1,length(?))=? ORDER BY key COLLATE BINARY LIMIT 10001");q.text(1,impl->principal);q.text(2,prefix);q.text(3,prefix);
    auto data=Data::make(Data::List);while(q.row()){if(data->values.size()==10000)return failure("LIMIT","storage key result exceeds item limit");data->values.emplace_back(string(q.value(0)));}return success(Value(data));
  }catch(const DataError &e){impl->failed=true;return failure(e.code,e.message);}
}
StorageScope::StorageScope(Database &database):previous(currentDatabase){currentDatabase=&database;}
StorageScope::~StorageScope(){currentDatabase=previous;}
HttpCatalogScope::HttpCatalogScope(Query query)
    :query(std::move(query)),previous(currentHttpCatalog){currentHttpCatalog=&this->query;}
HttpCatalogScope::~HttpCatalogScope(){currentHttpCatalog=previous;}
Value httpPublicQuery(int64_t operation,const std::string &key){
  if(!currentHttpCatalog)return failure("CAPABILITY","HTTP file catalog is unavailable");
  return (*currentHttpCatalog)(operation,key);
}
Value storageGet(const std::string &key){return operation([&](Database &db){return db.get(key);},false);}
Value storagePut(const std::string &key,const std::string &value){return operation([&](Database &db){return db.put(key,value);},true);}
Value storageRemove(const std::string &key){return operation([&](Database &db){return db.remove(key);},true);}
Value storageKeys(const std::string &prefix){return operation([&](Database &db){return db.keys(prefix);},false);}
}
