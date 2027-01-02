#ifdef _WIN32
#include <winsock2.h>
#else
#include <poll.h>
#endif
#include "nex_sdk_sql.h"
#include "nex_sdk_library.h"
#include "nex_sqlite.h"
#include "nex_host.h"
#include "nex_external_resource.h"
#include "nex_platform.h"
#include "nex_incident.h"
#include <charconv>
#include <chrono>
#include <bit>
#include <cmath>
#include <exception>
#include <filesystem>
#include <cerrno>
#include <locale>
#include <memory>
#include <condition_variable>
#include <csignal>
#include <thread>
#include <atomic>
#include <sstream>

namespace nexrt {
namespace {
constexpr size_t maxBytes=1024*1024,maxStatement=65536,maxRows=4096,maxCells=65536,maxParams=128;
constexpr const char *ledger="_nex_sql_migrations";
using Poll=std::function<void()>;
using Clock=std::chrono::steady_clock;

enum SqlType {Null,Boolean,Integer,Real,Text,Blob};
const std::array<std::string,6> cases{"Null","Boolean","Integer","Real","Text","Blob"};

Value field(SqlType kind,Value value={}) {
  auto data=Data::make(Data::Enum);
  data->ordinal=kind;
  data->text="std::sql::Value::"+cases[kind];
  if(kind!=Null){data->names={"value"};data->values.push_back(std::move(value));}
  return Value(std::move(data));
}
Value column(const std::string &name,Value value) {
  auto data=Data::make(Data::Record);
  data->text="std::sql::Column";
  data->names={"name","value"};
  data->values={Value(string(name)),std::move(value)};
  return Value(std::move(data));
}
void consume(size_t &remaining,size_t count){
  if(count>remaining)throw DataError("E_SQL_LIMIT","SQL values exceed the one MiB budget");
  remaining-=count;
}
const std::vector<Value> &entries(const Value &value) {
  if(!value.object||value.object->kind!=Data::List)throw DataError("E_INTERNAL","invalid SQL input");
  if(value.object->values.size()>maxParams)throw DataError("E_SQL_LIMIT","too many SQL arguments or statements");
  return value.object->values;
}
std::pair<SqlType,const Value &> parameter(const Value &input,size_t &remaining) {
  const auto &data=*input.object;
  const auto type=static_cast<SqlType>(data.ordinal);
  if(type==Null)return {type,input};
  const auto &value=data.values.at(0);
  if(type==Text)consume(remaining,value.object->text.size());
  if(type==Blob)consume(remaining,byteBuffer(value.object).length());
  return {type,value};
}
void validateStatement(const std::string &statement) {
  if(statement.empty()||statement.size()>maxStatement||statement.find('\0')!=std::string::npos)
    throw DataError("E_SQL_STATEMENT","SQL requires 1..65536 bytes without NUL");
}
std::string migrationBody(const std::vector<Value> &statements,int64_t version) {
  if(version<1||statements.empty())throw DataError("E_SQL_MIGRATION","migration needs a positive version and at least one statement");
  std::string body;
  size_t remaining=maxBytes;
  for(const auto &item:statements){
    const auto &statement=item.object->text;
    validateStatement(statement);
    const auto length=std::to_string(statement.size())+":";
    consume(remaining,length.size()+statement.size());
    body+=length+statement;
  }
  return body;
}
int64_t integer(std::string_view text){
  int64_t value=0;
  const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
  if(result.ec!=std::errc{}||result.ptr!=text.data()+text.size())
    throw DataError("E_SQL_TYPE","SQL integer is outside the i64 range");
  return value;
}
Value finite(double value){
  if(!std::isfinite(value))throw DataError("E_SQL_TYPE","SQL real must be finite");
  return Value::floating(value);
}

std::filesystem::path systemPath(const std::string &value) {
#ifdef _WIN32
  return platform::wide(value);
#else
  return value;
#endif
}
void checkSqlite(sqlite3 *db,int result) {
  if(result==SQLITE_OK||result==SQLITE_ROW||result==SQLITE_DONE)return;
  switch(result&0xff){
    case SQLITE_BUSY:case SQLITE_LOCKED:throw DataError("E_SQL_BUSY","database is busy");
    case SQLITE_CONSTRAINT:throw DataError("E_SQL_CONSTRAINT","a SQL constraint failed");
    case SQLITE_TOOBIG:throw DataError("E_SQL_LIMIT","a SQL value exceeds its limit");
    case SQLITE_AUTH:throw DataError("E_SQL_STATEMENT","statement requires a disallowed SQL operation");
    case SQLITE_INTERRUPT:throw DataError("E_SQL_CANCELLED","database operation interrupted");
    default:throw DataError("E_SQL","SQLite operation failed: "+std::string(sqlite3_errstr(sqlite3_errcode(db))));
  }
}
struct SqliteProgress {
  const Poll &poll;
  std::exception_ptr error;
  static int step(void *opaque) noexcept {
    auto &state=*static_cast<SqliteProgress *>(opaque);
    try{if(state.poll)state.poll();return 0;}
    catch(...){state.error=std::current_exception();return 1;}
  }
};
struct Authorizer {
  sqlite3 *db;
  static int allow(void *,int action,const char *a,const char *b,const char *,const char *) noexcept {
    if((a&&sqlite3_stricmp(a,ledger)==0)||(b&&sqlite3_stricmp(b,ledger)==0))return SQLITE_DENY;
    switch(action){
      case SQLITE_ATTACH:case SQLITE_DETACH:case SQLITE_PRAGMA:
      case SQLITE_TRANSACTION:case SQLITE_SAVEPOINT:return SQLITE_DENY;
      default:return SQLITE_OK;
    }
  }
  explicit Authorizer(sqlite3 *db):db(db){checkSqlite(db,sqlite3_set_authorizer(db,allow,nullptr));}
  ~Authorizer(){sqlite3_set_authorizer(db,nullptr,nullptr);}
};

struct SqliteStatement {
  sqlite3 *db;
  sqlite3_stmt *statement=nullptr;
  SqliteStatement(sqlite3 *db,const std::string &text):db(db) {
    validateStatement(text);
    const char *tail=text.c_str();
    auto prepare=sqlite3_prepare_v2(db,tail,int(text.size()),&statement,&tail);
    try{
      checkSqlite(db,prepare);
      if(!statement)throw DataError("E_SQL_STATEMENT","expected a SQL statement");
      sqlite3_stmt *extra=nullptr;
      prepare=sqlite3_prepare_v2(db,tail,-1,&extra,nullptr);
      const bool multiple=extra!=nullptr;
      sqlite3_finalize(extra);
      if(multiple||prepare!=SQLITE_OK)throw DataError("E_SQL_STATEMENT","expected exactly one SQL statement");
    }catch(...){sqlite3_finalize(statement);throw;}
  }
  ~SqliteStatement(){sqlite3_finalize(statement);}
  void bind(const std::vector<Value> &params) {
    if(size_t(sqlite3_bind_parameter_count(statement))!=params.size())
      throw DataError("E_SQL_PARAM","parameter count does not match the statement");
    size_t remaining=maxBytes;
    for(size_t i=0;i<params.size();++i) {
      const int index=int(i+1);
      const auto [kind,value]=parameter(params[i],remaining);
      int result=SQLITE_ERROR;
      switch(kind){
        case Null:result=sqlite3_bind_null(statement,index);break;
        case Boolean:case Integer:result=sqlite3_bind_int64(statement,index,value.scalar);break;
        case Real:result=sqlite3_bind_double(statement,index,value.floating());break;
        case Text:{
          const auto &text=value.object->text;
          result=sqlite3_bind_text(statement,index,text.data(),int(text.size()),SQLITE_TRANSIENT);
          break;
        }
        case Blob:{
          const auto bytes=byteBuffer(value.object).view();
          result=bytes.empty()?sqlite3_bind_zeroblob(statement,index,0):
            sqlite3_bind_blob(statement,index,bytes.data(),int(bytes.size()),SQLITE_TRANSIENT);
          break;
        }
      }
      checkSqlite(db,result);
    }
  }
  Value readColumn(int i,size_t &remaining) {
    const auto type=sqlite3_column_type(statement,i);
    if(type==SQLITE_NULL)return field(Null);
    if(type==SQLITE_INTEGER)return field(Integer,Value(sqlite3_column_int64(statement,i)));
    if(type==SQLITE_FLOAT)return field(Real,finite(sqlite3_column_double(statement,i)));
    const auto *data=static_cast<const uint8_t *>(sqlite3_column_blob(statement,i));
    const auto size=static_cast<size_t>(sqlite3_column_bytes(statement,i));
    consume(remaining,size);
    if(type==SQLITE_TEXT)
      return field(Text,Value(string(size?std::string(reinterpret_cast<const char *>(data),size):std::string{})));
    return field(Blob,Value(bytes(ByteBuffer::copy({data,size}))));
  }
};
Value sqliteRun(sqlite3 *db,const std::string &sql,const std::vector<Value> &params,bool query,const Poll &poll) {
  Authorizer authorizer(db);
  SqliteStatement statement(db,sql);
  statement.bind(params);
  const auto width=sqlite3_column_count(statement.statement);
  if(query?(!width||!sqlite3_stmt_readonly(statement.statement)):width!=0)
    throw DataError("E_SQL_STATEMENT",query?"query requires a read-only row-producing statement":"execute requires a statement without returned rows");
  auto rows=Data::make(Data::List);
  size_t remaining=maxBytes;
  const auto before=sqlite3_total_changes64(db);
  for(;;){
    if(poll)poll();
    const auto step=sqlite3_step(statement.statement);
    checkSqlite(db,step);
    if(step==SQLITE_DONE)break;
    if(rows->values.size()>=maxRows||size_t(width)*(rows->values.size()+1)>maxCells)
      throw DataError("E_SQL_LIMIT","SQL result exceeds its row or cell limit");
    auto row=Data::make(Data::List);
    for(int i=0;i<width;++i){
      const auto name=std::string(sqlite3_column_name(statement.statement,i));
      consume(remaining,name.size());
      row->values.push_back(column(name,statement.readColumn(i,remaining)));
    }
    rows->values.emplace_back(std::move(row));
  }
  return query?Value(std::move(rows)):Value(sqlite3_total_changes64(db)-before);
}
Value sqliteMigrate(sqlite3 *db,int64_t version,const std::vector<Value> &statements,const Poll &poll) {
  const auto fingerprint=migrationBody(statements,version);
  sqlite::execute(db,"BEGIN IMMEDIATE");
  try {
    sqlite::execute(db,"CREATE TABLE IF NOT EXISTS _nex_sql_migrations(version INTEGER PRIMARY KEY, body TEXT NOT NULL)");
    {
      sqlite::Statement find(db,"SELECT body FROM _nex_sql_migrations WHERE version=?");
      find.integer(1,version);
      if(find.row()){
        if(find.value(0)!=fingerprint)throw DataError("E_SQL_MIGRATION","applied migration has different SQL");
        sqlite::execute(db,"COMMIT");
        return Value(0,true);
      }
    }
    {
      sqlite::Statement latest(db,"SELECT coalesce(max(version),0) FROM _nex_sql_migrations");
      if(latest.row()&&latest.integer(0)>=version)throw DataError("E_SQL_MIGRATION","new migration must follow the previously applied versions");
    }
    for(const auto &statement:statements)sqliteRun(db,statement.object->text,{},false,poll);
    sqlite::Statement insert(db,"INSERT INTO _nex_sql_migrations(version,body) VALUES(?,?)");
    insert.integer(1,version);
    insert.text(2,fingerprint);
    insert.row();
    if(poll)poll();
    sqlite::execute(db,"COMMIT");
    return Value(1,true);
  }catch(...){sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);throw;}
}
std::string sqlitePath() {
  const auto path=platform::environment("NEX_SQLITE_DATABASE");
  if(!path||path->empty())throw DataError("CAPABILITY","SQL database is not configured");
  if(const auto kv=platform::environment("NEX_DATABASE");kv&&!kv->empty()){
    std::error_code error;
    const auto same=std::filesystem::equivalent(systemPath(*kv),systemPath(*path),error);
    if(*kv==*path||same)throw DataError("CAPABILITY","application SQL needs a database separate from the key-value store");
  }
  return *path;
}
void configureSqlite(sqlite3 *db,int64_t timeout) {
  sqlite3_busy_timeout(db,int(std::min<int64_t>(1000,timeout)));
  sqlite::execute(db,"PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF");
  sqlite3_limit(db,SQLITE_LIMIT_LENGTH,4*int(maxBytes));
  sqlite3_limit(db,SQLITE_LIMIT_SQL_LENGTH,int(maxStatement));
  sqlite3_limit(db,SQLITE_LIMIT_COLUMN,128);
  sqlite3_limit(db,SQLITE_LIMIT_VARIABLE_NUMBER,int(maxParams));
}

Value sqliteOperation(SqlOperation operation,const std::string &statement,const std::vector<Value> &params,int64_t version,const Poll &poll,int64_t timeout=1000) {
  sqlite::Connection connection(sqlitePath());
  const auto db=connection.db;
  configureSqlite(db,timeout);
  SqliteProgress progress{poll,{}};
  sqlite3_progress_handler(db,1000,SqliteProgress::step,&progress);
  try {
    if(operation==SqlOperation::SqliteMigrate)return sqliteMigrate(db,version,params,poll);
    if(operation==SqlOperation::SqliteQuery)return sqliteRun(db,statement,params,true,poll);
    sqlite::execute(db,"BEGIN IMMEDIATE");
    try{
      auto result=sqliteRun(db,statement,params,false,poll);
      if(poll)poll();
      sqlite::execute(db,"COMMIT");
      return result;
    }catch(...){sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);throw;}
  }catch(...){if(progress.error)std::rethrow_exception(progress.error);throw;}
}

struct pg_conn;
struct pg_result;
// Public libpq PGnotify layout. As with PGconn we load the ABI at runtime.
struct PgNotice {char *relname; int be_pid; char *extra; PgNotice *next;};

void validateChannel(std::string_view name){
  auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
  if(name.empty()||name.size()>63||!alpha(name.front())||
     !std::all_of(name.begin(),name.end(),[&](char c){return alpha(c)||(c>='0'&&c<='9');}))
    throw DataError("E_SQL_CHANNEL","expected a PostgreSQL channel matching [A-Za-z_][A-Za-z_0-9]{0,62}");
}

using Oid=unsigned int;
using Connection=pg_conn;
using Result=pg_result;

std::string explicitLibpq(){
  const auto path=platform::environment("NEX_LIBPQ_PATH").value_or("");
  if(!path.empty()&&!systemPath(path).is_absolute())
    throw DataError("E_SDK_LIBRARY","NEX_LIBPQ_PATH must name an absolute libpq library path");
  return path;
}
struct PostgresDriver {
#if defined(NEX_STANDALONE)
  // Only SQLite operations are reachable in a standalone executable.
  SdkLibrary library{{}};
#elif defined(_WIN32)
  SdkLibrary library{{"libpq.dll"},explicitLibpq()};
#elif defined(__APPLE__)
  SdkLibrary library{{"libpq.5.dylib","/opt/homebrew/opt/libpq/lib/libpq.5.dylib","/opt/local/lib/postgresql16/libpq.5.dylib","libpq.dylib"},explicitLibpq()};
#else
  SdkLibrary library{{"libpq.so.5","libpq.so"},explicitLibpq()};
#endif
  Connection *(*connect)(const char *const *,const char *const *,int)=library.load<decltype(connect)>("PQconnectStartParams");
  int (*connectPoll)(Connection *)=library.load<decltype(connectPoll)>("PQconnectPoll");
  int (*nonblocking)(Connection *,int)=library.load<decltype(nonblocking)>("PQsetnonblocking");
  int (*socket)(const Connection *)=library.load<decltype(socket)>("PQsocket");
  int (*flush)(Connection *)=library.load<decltype(flush)>("PQflush");
  int (*consume)(Connection *)=library.load<decltype(consume)>("PQconsumeInput");
  PgNotice *(*notifies)(Connection *)=library.load<decltype(notifies)>("PQnotifies");
  void (*freeMem)(void *)=library.load<decltype(freeMem)>("PQfreemem");
  int (*busy)(Connection *)=library.load<decltype(busy)>("PQisBusy");
  int (*status)(const Connection *)=library.load<decltype(status)>("PQstatus");
  int (*transaction)(const Connection *)=library.load<decltype(transaction)>("PQtransactionStatus");
  void (*finish)(Connection *)=library.load<decltype(finish)>("PQfinish");
  int (*send)(Connection *,const char *,int,const Oid *,const char *const *,const int *,const int *,int)=library.load<decltype(send)>("PQsendQueryParams");
  int (*singleRow)(Connection *)=library.load<decltype(singleRow)>("PQsetSingleRowMode");
  Result *(*get)(Connection *)=library.load<decltype(get)>("PQgetResult");
  void (*clear)(Result *)=library.load<decltype(clear)>("PQclear");
  int (*resultStatus)(const Result *)=library.load<decltype(resultStatus)>("PQresultStatus");
  char *(*errorField)(const Result *,int)=library.load<decltype(errorField)>("PQresultErrorField");
  int (*width)(const Result *)=library.load<decltype(width)>("PQnfields");
  char *(*name)(const Result *,int)=library.load<decltype(name)>("PQfname");
  Oid (*type)(const Result *,int)=library.load<decltype(type)>("PQftype");
  int (*missing)(const Result *,int,int)=library.load<decltype(missing)>("PQgetisnull");
  char *(*value)(const Result *,int,int)=library.load<decltype(value)>("PQgetvalue");
  int (*length)(const Result *,int,int)=library.load<decltype(length)>("PQgetlength");
  char *(*affected)(Result *)=library.load<decltype(affected)>("PQcmdTuples");
};
const PostgresDriver &postgresDriver(){
  static const PostgresDriver driver;
  return driver;
}
struct PostgresParameters {
  std::vector<std::string> encoded;
  std::vector<const char *> values;
  std::vector<int> lengths,formats;
  std::vector<Oid> types;
  explicit PostgresParameters(const std::vector<Value> &params) {
    encoded.reserve(params.size());
    size_t remaining=maxBytes;
    const char emptyBlob=0;
    for(const auto &input:params){
      const auto [kind,value]=parameter(input,remaining);
      encoded.emplace_back();
      formats.push_back(0);
      lengths.push_back(0);
      const char *data=nullptr;
      switch(kind){
        case Null:break;
        case Boolean:encoded.back()=value.scalar?"true":"false";data=encoded.back().c_str();break;
        case Integer:encoded.back()=std::to_string(value.scalar);data=encoded.back().c_str();break;
        case Real:encoded.back()=formatFloat(value.floating());data=encoded.back().c_str();break;
        case Text:
          if(value.object->text.find('\0')!=std::string::npos)
            throw DataError("E_SQL_PARAM","PostgreSQL text cannot contain NUL");
          data=value.object->text.c_str();
          break;
        case Blob:{
          const auto bytes=byteBuffer(value.object).view();
          formats.back()=1;
          lengths.back()=int(bytes.size());
          data=bytes.empty()?nullptr:reinterpret_cast<const char *>(bytes.data());
          if(!data){encoded.back().assign(1,emptyBlob);data=encoded.back().data();}
          break;
        }
      }
      values.push_back(data);
      // Infer textual types from SQL, allowing INTEGER, TEXT, JSONB and domain targets.
      types.push_back(kind==Blob?17:0);
    }
  }
};
class Postgres {
  using ResultOwner=std::unique_ptr<Result,void(*)(Result *)>;
  const PostgresDriver &api;
  std::unique_ptr<Connection,void(*)(Connection *)> connection;
  Clock::time_point deadline;

  void checkpoint(const Poll &poll) const {
    if(poll)poll();
    if(Clock::now()>=deadline)throw DataError("E_SQL_TIMEOUT","PostgreSQL query deadline elapsed");
  }
  short waitSocket(short events,const Poll &poll,bool once=false) const {
    const auto socket=api.socket(connection.get());
    if(socket<0)throw DataError("E_SQL_CONNECT","PostgreSQL connection socket is unavailable");
    for(;;){
      checkpoint(poll);
      const auto left=std::chrono::ceil<std::chrono::milliseconds>(deadline-Clock::now());
      const auto timeout=int(std::clamp<int64_t>(left.count(),0,20));
#ifdef _WIN32
      WSAPOLLFD ready{static_cast<SOCKET>(static_cast<unsigned int>(socket)),events,0};
      const auto count=WSAPoll(&ready,1,timeout);
      if(count<0&&WSAGetLastError()!=WSAEINTR)throw DataError("E_SQL_CONNECT","PostgreSQL socket wait failed");
#else
      pollfd ready{socket,events,0};
      const auto count=::poll(&ready,1,timeout);
      if(count<0&&errno!=EINTR)throw DataError("E_SQL_CONNECT","PostgreSQL socket wait failed");
#endif
      if(count>0)return ready.revents;
      if(once&&count==0)return 0;
    }
  }
  Result *next(const Poll &poll) const {
    auto conn=connection.get();
    while(api.busy(conn)){
      waitSocket(POLLIN,poll);
      if(!api.consume(conn))throw DataError("E_SQL_CONNECT","PostgreSQL connection was interrupted");
    }
    checkpoint(poll);
    return api.get(conn);
  }
  static Connection *connect(const PostgresDriver &api,const std::string &configuration) {
    const char *keys[]={"dbname","connect_timeout","client_encoding",nullptr};
    const char *values[]={configuration.c_str(),"5","UTF8",nullptr};
    return api.connect(keys,values,1);
  }
  [[noreturn]] void raise(Result *result) const {
    const auto *field=api.errorField(result,'C');
    const std::string code=field?field:"";
    if(code.starts_with("23"))throw DataError("E_SQL_CONSTRAINT","a SQL constraint failed");
    if(code=="57014")throw DataError("E_SQL_CANCELLED","PostgreSQL query was cancelled or timed out");
    if(code=="55P03"||code=="40001"||code=="40P01")throw DataError("E_SQL_BUSY","PostgreSQL request could not acquire its database resources");
    throw DataError("E_SQL",code.empty()?"PostgreSQL connection failed":"PostgreSQL SQLSTATE "+code);
  }
  Value read(Result *result,int i,size_t &remaining) const {
    if(api.missing(result,0,i))return field(Null);
    const std::string_view text(api.value(result,0,i),size_t(api.length(result,0,i)));
    consume(remaining,text.size());
    switch(api.type(result,i)){
      case 16:return field(Boolean,Value(text=="t",true));
      case 20:case 21:case 23:return field(Integer,Value(integer(text)));
      case 700:case 701:{
        std::istringstream input{std::string(text)};
        input.imbue(std::locale::classic());
        double value=0;
        if(!(input>>std::noskipws>>value)||!input.eof())
          throw DataError("E_SQL_TYPE","unsupported PostgreSQL real");
        return field(Real,finite(value));
      }
      case 17:{
        if(!text.starts_with("\\x")||text.size()%2)throw DataError("E_SQL_TYPE","expected PostgreSQL hex bytea");
        std::vector<uint8_t> octets;
        octets.reserve((text.size()-2)/2);
        for(size_t offset=2;offset<text.size();offset+=2){
          unsigned byte=0;
          const auto parsed=std::from_chars(text.data()+offset,text.data()+offset+2,byte,16);
          if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+offset+2)
            throw DataError("E_SQL_TYPE","invalid PostgreSQL hex bytea");
          octets.push_back(static_cast<uint8_t>(byte));
        }
        return field(Blob,Value(bytes(ByteBuffer::copy(octets))));
      }
      default:return field(Text,Value(string(std::string(text))));
    }
  }
public:
  explicit Postgres(const std::string &configuration,int64_t timeout,const Poll &poll):api(postgresDriver()),connection(nullptr,api.finish),deadline(Clock::now()+std::chrono::milliseconds(timeout)){
    checkpoint(poll);
    connection.reset(connect(api,configuration));
    if(!connection||api.status(connection.get())==1)throw DataError("E_SQL_CONNECT","cannot start configured PostgreSQL connection");
    // PGRES_POLLING_WRITING is the initial assumption for PQconnectStartParams.
    int phase=2;
    while(phase!=3){
      if(phase==1||phase==2)waitSocket(phase==1?POLLIN:POLLOUT,poll);
      else if(phase!=4)throw DataError("E_SQL_CONNECT","cannot connect to configured PostgreSQL");
      checkpoint(poll);
      phase=api.connectPoll(connection.get());
    }
    if(api.nonblocking(connection.get(),1)!=0)throw DataError("E_SQL_CONNECT","cannot configure PostgreSQL connection");

  }
  void arm(int64_t timeout){deadline=Clock::now()+std::chrono::milliseconds(timeout);}
  using Notice=std::unique_ptr<PgNotice,void(*)(void *)>;
  Notice receiveSlice(const Poll &poll) const {
    auto *conn=connection.get();
    checkpoint(poll);
    if(auto *queued=api.notifies(conn))return Notice(queued,api.freeMem);
    const auto events=waitSocket(POLLIN,poll,true);
    if(!events)return Notice(nullptr,api.freeMem);
    if((events&(POLLERR|POLLHUP|POLLNVAL))||!api.consume(conn)||api.status(conn)!=0)
      throw DataError("E_SQL_CONNECT","PostgreSQL notification connection was interrupted");
    return Notice(api.notifies(conn),api.freeMem);
  }
  void commit(const Poll &poll) const {
    checkpoint(poll);
    try{run("COMMIT",{},false,poll);}
    catch(const DataError &error){
      if(error.code=="E_SQL_CONNECT"||error.code=="E_SQL_TIMEOUT"||
         (error.code=="E_SQL"&&(!idle()||error.message=="PostgreSQL result ended without completion")))
        throw DataError("E_SQL_COMMIT_UNKNOWN","connection ended before PostgreSQL confirmed commit");
      throw;
    }
  }
  void configure(int64_t timeout,const Poll &poll){
    arm(timeout);
    run("SET statement_timeout TO "+std::to_string(timeout),{},false,poll);
    run("SET bytea_output TO 'hex'",{},false,poll);
  }
  bool idle() const noexcept {return api.status(connection.get())==0&&api.transaction(connection.get())==0;}
  void start(const std::string &statement,const std::vector<Value> &inputs,const Poll &poll) const {
    validateStatement(statement);
    const PostgresParameters params(inputs);
    checkpoint(poll);
    auto conn=connection.get();
    if(!api.send(conn,statement.c_str(),int(inputs.size()),params.types.data(),params.values.data(),
       params.lengths.data(),params.formats.data(),0)||!api.singleRow(conn))
      throw DataError("E_SQL","cannot submit PostgreSQL statement");
    for(;;){
      const auto pending=api.flush(conn);
      if(pending==0)break;
      if(pending<0)throw DataError("E_SQL_CONNECT","cannot flush PostgreSQL statement");
      if(waitSocket(POLLIN|POLLOUT,poll)&POLLIN)
        if(!api.consume(conn))throw DataError("E_SQL_CONNECT","PostgreSQL connection was interrupted");
    }
  }
  Value row(Result *result,size_t &remaining) const {
    const auto width=api.width(result);
    if(width<1||width>128)throw DataError("E_SQL_LIMIT","SQL result exceeds its column limit");
    auto values=Data::make(Data::List);
    for(int i=0;i<width;++i){
      const auto name=std::string(api.name(result,i));
      consume(remaining,name.size());
      values->values.push_back(column(name,read(result,i,remaining)));
    }
    return Value(std::move(values));
  }
  // One libpq result at a time. Completion consumes the final protocol result.
  std::optional<Value> step(size_t &remaining,const Poll &poll) const {
    ResultOwner result{next(poll),api.clear};
    if(!result)throw DataError("E_SQL","PostgreSQL cursor ended without completion");
    const auto status=api.resultStatus(result.get());
    if(status==9)return row(result.get(),remaining);
    if(status==2){
      if(ResultOwner tail{next(poll),api.clear};tail)
        throw DataError("E_SQL","unexpected PostgreSQL cursor completion");
      return std::nullopt;
    }
    if(status==1)throw DataError("E_SQL_STATEMENT","cursor requires a row-producing statement");
    raise(result.get());
  }
  Value run(const std::string &statement,const std::vector<Value> &inputs,bool query,const Poll &poll) const {
    enum {CommandOK=1,TuplesOK=2,SingleTuple=9};
    start(statement,inputs,poll);
    auto rows=Data::make(Data::List);
    size_t remaining=maxBytes;
    int64_t affected=0;
    bool completed=false;
    bool wrongKind=false;
    while(ResultOwner result{next(poll),api.clear}){
      if(poll)poll();
      const auto status=api.resultStatus(result.get());
      if(status==SingleTuple){
        const auto width=api.width(result.get());
        if(!query){wrongKind=true;continue;}
        if(rows->values.size()>=maxRows||width>128||size_t(width)*(rows->values.size()+1)>maxCells)
          throw DataError("E_SQL_LIMIT","SQL result exceeds its row or cell limit");
        rows->values.push_back(row(result.get(),remaining));
      }else if(status==CommandOK||status==TuplesOK){
        completed=true;
        if(query!=(status==TuplesOK))wrongKind=true;
        if(const std::string_view count=api.affected(result.get());!count.empty())affected=integer(count);
      }else raise(result.get());
    }
    if(!completed)throw DataError("E_SQL","PostgreSQL result ended without completion");
    if(wrongKind)throw DataError("E_SQL_STATEMENT",query?"query requires returned rows":"execute requires a statement without returned rows");
    return query?Value(std::move(rows)):Value(affected);
  }
};

class PgPool {
  const std::string dsn;
  const size_t limit;
  std::mutex mutex;
  std::condition_variable available;
  size_t leased=0;
  std::vector<std::unique_ptr<Postgres>> idle;

  void put(std::unique_ptr<Postgres> connection) noexcept {
    std::lock_guard lock(mutex);
    if(connection)idle.push_back(std::move(connection));
    --leased;
    available.notify_one();
  }
public:
  PgPool(std::string configuration,size_t capacity):dsn(std::move(configuration)),limit(capacity){idle.reserve(limit);}
  bool matches(const std::string &configuration) const {return dsn==configuration;}

  class Lease {
    PgPool &pool;
    std::unique_ptr<Postgres> connection;
  public:
    Lease(PgPool &pool,std::unique_ptr<Postgres> connection):pool(pool),connection(std::move(connection)){}
    Lease(const Lease&)=delete;
    ~Lease(){if(connection){connection.reset();pool.put({});}}
    Postgres &db(){return *connection;}
    void recycle(const Poll &poll) noexcept {
      auto released=std::move(connection);
      if(released&&released->idle()){
        try{released->run("DISCARD ALL",{},false,poll);}
        catch(...){released.reset();}
      }else released.reset();
      pool.put(std::move(released));
    }
  };

  std::unique_ptr<Lease> take(int64_t timeout,const Poll &poll,bool wait){
    const auto deadline=Clock::now()+std::chrono::milliseconds(timeout);
    const Poll checkpoint=[&]{
      if(poll)poll();
      if(Clock::now()>=deadline)throw DataError("E_SQL_TIMEOUT","PostgreSQL pool or connection deadline elapsed");
    };
    std::unique_ptr<Postgres> connection;
    {
      MeasureSqlPhase poolTiming(SqlPhase::Pool);
      std::unique_lock lock(mutex);
      if(leased==limit&&currentSqlIncident)currentSqlIncident->markPoolContention();
      while(leased==limit){
        // Let I/O workers run commands that release checked-out sessions.
        if(!wait)throw DataError("E_SQL_BUSY","PostgreSQL connection pool is full");
        lock.unlock();
        checkpoint();
        lock.lock();
        available.wait_until(lock,std::min(deadline,Clock::now()+std::chrono::milliseconds(10)),[&]{return leased<limit;});
      }
      ++leased;
      if(!idle.empty()){connection=std::move(idle.back());idle.pop_back();}
    }
    try{
      checkpoint();
      if(connection){
        try{connection->configure(timeout,checkpoint);}
        catch(const DataError &){connection.reset();checkpoint();}
      }
      if(!connection){
        connection=std::make_unique<Postgres>(dsn,timeout,checkpoint);
        connection->configure(timeout,checkpoint);
      }
      return std::make_unique<Lease>(*this,std::move(connection));
    }catch(...){connection.reset();put({});throw;}
  }
};

std::string postgresConfiguration(){
  auto configuration=platform::environment("NEX_POSTGRES_DSN");
  if(!configuration||configuration->empty())throw DataError("CAPABILITY","PostgreSQL database is not configured");
  return *configuration;
}

PgPool &postgresPool(){
  auto configuration=postgresConfiguration();
  // Idle connections are destroyed before libpq at shutdown.
  (void)postgresDriver();
  static PgPool pool(configuration,[]{
    const auto value=platform::environment("NEX_POSTGRES_POOL_SIZE").value_or("8");
    int size=0;
    const auto parsed=std::from_chars(value.data(),value.data()+value.size(),size);
    if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||size<1||size>64)
      throw DataError("E_SQL_POOL","NEX_POSTGRES_POOL_SIZE must be in 1..64");
    return size_t(size);
  }());
  if(!pool.matches(configuration))throw DataError("E_SQL_POOL","PostgreSQL DSN changed after pool initialization");
  return pool;
}

void validateMigrationCommand(const std::string &statement) {
  // Migrations use DDL and DML. A short allowlist keeps transaction or session
  // commands from ending the encompassing migration or changing its context.
  const auto start=statement.find_first_not_of(" \t\r\n");
  if(start==std::string::npos)throw DataError("E_SQL_STATEMENT","empty migration statement");
  const auto end=statement.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz",start);
  std::string keyword=statement.substr(start,end-start);
  for(auto &ch:keyword)if(ch>='a'&&ch<='z')ch-=char('a'-'A');
  if(keyword!="CREATE"&&keyword!="ALTER"&&keyword!="DROP"&&keyword!="INSERT"&&
     keyword!="UPDATE"&&keyword!="DELETE"&&keyword!="TRUNCATE"&&keyword!="COMMENT")
    throw DataError("E_SQL_STATEMENT","PostgreSQL migration needs a DDL or DML statement");
}
Value postgresOperation(SqlOperation operation,const std::string &statement,const std::vector<Value> &params,int64_t version,const Poll &poll,int64_t timeout=5000,bool wait=true) {
  auto lease=postgresPool().take(timeout,poll,wait);
  auto &db=lease->db();
  if(operation!=SqlOperation::PostgresMigrate){
    const bool query=operation==SqlOperation::PostgresQuery;
    db.run(query?"BEGIN READ ONLY":"BEGIN",{},false,poll);
    auto output=db.run(statement,params,query,poll);
    db.commit(poll);
    lease->recycle(poll);
    return output;
  }
  const auto fingerprint=migrationBody(params,version);
  db.run("BEGIN",{},false,poll);
  db.run("SELECT pg_catalog.pg_advisory_xact_lock(1210079930,1736680041)",{},true,poll);
  db.run("CREATE TABLE IF NOT EXISTS _nex_sql_migrations(version bigint PRIMARY KEY, body text NOT NULL)",{},false,poll);
  const std::vector id{field(Integer,Value(version))};
  const auto record=db.run("SELECT body FROM _nex_sql_migrations WHERE version=$1",id,true,poll);
  if(!record.object->values.empty()){
    const auto &body=record.object->values.at(0).object->values.at(0).object->values.at(1).object->values.at(0).object->text;
    if(body!=fingerprint)throw DataError("E_SQL_MIGRATION","applied migration has different SQL");
    db.commit(poll);
    lease->recycle(poll);
    return Value(0,true);
  }
  const auto previous=db.run("SELECT 1 FROM _nex_sql_migrations WHERE version>=$1 LIMIT 1",id,true,poll);
  if(!previous.object->values.empty())throw DataError("E_SQL_MIGRATION","new migration must follow previously applied versions");
  for(const auto &item:params){
    const auto &sql=item.object->text;
    validateMigrationCommand(sql);
    db.run(sql,{},false,poll);
  }
  db.run("INSERT INTO _nex_sql_migrations(version,body) VALUES($1,$2)",
    {id.front(),field(Text,Value(string(fingerprint)))},false,poll);
  db.commit(poll);
  lease->recycle(poll);
  return Value(1,true);
}
}

struct SessionSql::Impl {
  PgPool pool;
  explicit Impl(std::string dsn):pool(std::move(dsn),8){}

  Value run(const std::string &statement,const std::vector<std::string> &inputs,bool query){
    std::vector<Value> args;
    for(const auto &input:inputs)args.push_back(field(Text,Value(string(input))));
    auto lease=pool.take(5000,{},true);
    auto result=lease->db().run(statement,args,query,{});
    lease->recycle({});
    return result;
  }
};
SessionSql::SessionSql(std::string dsn):impl(std::make_shared<Impl>(std::move(dsn))){}
std::optional<std::string> SessionSql::one(const std::string &statement,
                                          const std::vector<std::string> &inputs) const {
  const auto result=impl->run(statement,inputs,true);
  const auto &rows=result.object->values;
  if(rows.empty())return {};
  if(rows.size()!=1||rows.front().object->values.size()!=1)
    throw DataError("E_SQL","expected one session record");
  const auto &value=rows.front().object->values.at(0).object->values.at(1);
  if(value.object->ordinal!=Text)throw DataError("E_SQL","session payload must be text");
  return value.object->values.at(0).object->text;
}
int64_t SessionSql::execute(const std::string &statement,const std::vector<std::string> &inputs) const {
  return impl->run(statement,inputs,false).scalar;
}

namespace {
// External I/O does not retain any source Value, Cell, closure or Handle.
struct SqlParameter {
  SqlType type;
  int64_t scalar=0;
  std::string bytes;
};

struct SqlPacket {
  std::vector<uint8_t> data;
  size_t position=0;

  void put(uint64_t value){
    requireSpace(8);
    for(unsigned i=0;i<8;++i){data.push_back(static_cast<uint8_t>(value));value>>=8;}
  }
  void requireSpace(size_t count) const {
    if(count>maxBytes-data.size())throw DataError("E_SQL_LIMIT","serialized SQL rows exceed one MiB");
  }
  void putBytes(std::span<const uint8_t> value){
    put(value.size());
    requireSpace(value.size());
    data.insert(data.end(),value.begin(),value.end());
  }
  void putText(const std::string &text){
    putBytes({reinterpret_cast<const uint8_t *>(text.data()),text.size()});
  }
  uint64_t get(){
    auto data=read(8);
    uint64_t value=0;
    for(unsigned i=0;i<8;++i)value|=uint64_t(data[i])<<(8*i);
    return value;
  }
  std::span<const uint8_t> read(size_t size){
    if(size>data.size()-position)throw DataError("E_TASK_STATE","incomplete SQL completion");
    auto result=std::span(data).subspan(position,size);
    position+=size;
    return result;
  }
  std::span<const uint8_t> getBytes(){
    const auto size=get();
    if(size>maxBytes)throw DataError("E_TASK_STATE","invalid SQL completion length");
    return read(static_cast<size_t>(size));
  }
  std::string getText(){
    const auto bytes=getBytes();
    return {reinterpret_cast<const char *>(bytes.data()),bytes.size()};
  }
};

void serialize(SqlPacket &packet,const Value &rows){
  packet.put(rows.object->values.size());
  for(const auto &row:rows.object->values){
    packet.put(row.object->values.size());
    for(const auto &item:row.object->values){
      packet.putText(item.object->values[0].object->text);
      const auto &data=*item.object->values[1].object;
      packet.put(static_cast<uint64_t>(data.ordinal));
      if(data.ordinal==Null)continue;
      const auto &value=data.values[0];
      if(data.ordinal==Text)packet.putText(value.object->text);
      else if(data.ordinal==Blob)packet.putBytes(byteBuffer(value.object).view());
      else packet.put(std::bit_cast<uint64_t>(value.scalar));
    }
  }
}
Value deserialize(SqlPacket &packet){
  auto rows=Data::make(Data::List);
  const auto count=packet.get();
  if(count>maxRows)throw DataError("E_TASK_STATE","invalid SQL completion row count");
  for(uint64_t i=0;i<count;++i){
    const auto width=packet.get();
    if(width>128)throw DataError("E_TASK_STATE","invalid SQL completion column count");
    auto row=Data::make(Data::List);
    for(uint64_t j=0;j<width;++j){
      const auto name=packet.getText();
      const auto type=packet.get();
      Value value;
      switch(type){
        case Null:break;
        case Text:value=Value(string(packet.getText()));break;
        case Blob:value=Value(bytes(ByteBuffer::copy(packet.getBytes())));break;
        case Boolean:case Integer:case Real:
          value=Value::taggedScalar(std::bit_cast<int64_t>(packet.get()),type==Boolean?1:type==Real?2:0);
          break;
        default:throw DataError("E_TASK_STATE","invalid SQL completion type");
      }
      row->values.push_back(column(name,field(static_cast<SqlType>(type),std::move(value))));
    }
    rows->values.emplace_back(std::move(row));
  }
  if(packet.position!=packet.data.size())throw DataError("E_TASK_STATE","trailing SQL completion payload");
  return Value(std::move(rows));
}

class SqlSession {
  std::unique_ptr<sqlite::Connection> local;
  std::unique_ptr<PgPool::Lease> remote;
  std::unique_ptr<SqliteStatement> cursor;
  bool eof=false;

  void discard() noexcept {cursor.reset();local.reset();remote.reset();}
  template<class Action> decltype(auto) sqliteAction(const Poll &poll,Action action) {
    SqliteProgress progress{poll,{}};
    auto *db=local->db;
    sqlite3_progress_handler(db,1000,SqliteProgress::step,&progress);
    struct Clear {sqlite3 *db;~Clear(){sqlite3_progress_handler(db,0,nullptr,nullptr);}} clear{db};
    try{return action(db);}
    catch(...){if(progress.error)std::rethrow_exception(progress.error);throw;}
  }
  static void allowQuery(const std::string &sql){
    // A read-write transaction must not interpret a query as transaction control.
    const auto start=sql.find_first_not_of(" \t\r\n");
    const auto end=start==std::string::npos?start:sql.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz",start);
    auto keyword=start==std::string::npos?std::string():sql.substr(start,end-start);
    for(auto &ch:keyword)if(ch>='a'&&ch<='z')ch-=char('a'-'A');
    if(keyword!="SELECT"&&keyword!="VALUES"&&keyword!="WITH"&&keyword!="TABLE")
      throw DataError("E_SQL_STATEMENT","PostgreSQL query requires SELECT, VALUES, WITH or TABLE");
  }
public:
  std::mutex mutex;
  SqlSession(bool postgres,bool readOnly,int64_t timeout,const Poll &poll){
    if(postgres){
      remote=postgresPool().take(timeout,poll,false);
      remote->db().run(readOnly?"BEGIN READ ONLY":"BEGIN",{},false,poll);
    }else{
      local=std::make_unique<sqlite::Connection>(sqlitePath());
      configureSqlite(local->db,timeout);
      sqlite::execute(local->db,readOnly?"BEGIN":"BEGIN IMMEDIATE");
    }
  }
  void start(const std::string &statement,const std::vector<Value> &params,const Poll &poll){
    if(remote){
      allowQuery(statement);
      remote->db().run("SET LOCAL statement_timeout TO 30000",{},false,poll);
      remote->db().start(statement,params,poll);
    }else sqliteAction(poll,[&](sqlite3 *db){
      Authorizer authorizer(db);
      cursor=std::make_unique<SqliteStatement>(db,statement);
      cursor->bind(params);
      if(!sqlite3_column_count(cursor->statement)||!sqlite3_stmt_readonly(cursor->statement))
        throw DataError("E_SQL_STATEMENT","cursor requires a read-only row-producing statement");
    });
  }
  Value command(const std::string &statement,const std::vector<Value> &params,bool query,int64_t timeout,const Poll &poll){
    if(!local&&!remote)throw DataError("E_SQL_CLOSED","transaction is closed");
    try{
      if(local){
        sqlite3_busy_timeout(local->db,int(std::min<int64_t>(1000,timeout)));
        return sqliteAction(poll,[&](sqlite3 *db){return sqliteRun(db,statement,params,query,poll);});
      }
      if(query)allowQuery(statement);else validateMigrationCommand(statement);
      remote->db().arm(timeout);
      remote->db().run("SET LOCAL statement_timeout TO "+std::to_string(timeout),{},false,poll);
      return remote->db().run(statement,params,query,poll);
    }catch(...){discard();throw;}
  }
  void notify(const std::string &name,const std::string &payload,int64_t timeout,const Poll &poll){
    if(!remote)throw DataError("E_SQL_STATEMENT","postgres_notify requires an active PostgreSQL transaction");
    command("SELECT pg_catalog.pg_notify($1,$2)",
      {field(Text,Value(string(name))),field(Text,Value(string(payload)))},true,timeout,poll);
  }
  void finish(bool commit,int64_t timeout,const Poll &poll){
    if(!local&&!remote)throw DataError("E_SQL_CLOSED","transaction is closed");
    try{
      cursor.reset();
      if(remote){
        remote->db().arm(timeout);
        if(commit)remote->db().commit(poll);
        else remote->db().run("ROLLBACK",{},false,poll);
        remote->recycle(poll);
      }else sqliteAction(poll,[&](sqlite3 *db){if(poll)poll();sqlite::execute(db,commit?"COMMIT":"ROLLBACK");});
    }catch(...){discard();throw;}
    discard();
  }
  Value read(size_t count,int64_t timeout,const Poll &poll){
    auto rows=Data::make(Data::List);
    if(eof)return Value(std::move(rows));
    if(!local&&!remote)throw DataError("E_SQL_CLOSED","cursor is closed");
    bool end=false;
    size_t remaining=maxBytes;
    try{
      if(remote){
        remote->db().arm(timeout);
        while(rows->values.size()<count){
          auto row=remote->db().step(remaining,poll);
          if(!row){end=true;break;}
          rows->values.push_back(std::move(*row));
        }
      }else sqliteAction(poll,[&](sqlite3 *db){
        Authorizer authorizer(db);
        const int width=sqlite3_column_count(cursor->statement);
        while(rows->values.size()<count){
          if(poll)poll();
          const auto step=sqlite3_step(cursor->statement);
          checkSqlite(db,step);
          if(step==SQLITE_DONE){end=true;break;}
          auto row=Data::make(Data::List);
          for(int i=0;i<width;++i){
            const auto name=std::string(sqlite3_column_name(cursor->statement,i));
            consume(remaining,name.size());
            row->values.push_back(column(name,cursor->readColumn(i,remaining)));
          }
          rows->values.emplace_back(std::move(row));
        }
      });
      if(end){finish(true,timeout,poll);eof=true;}
      return Value(std::move(rows));
    }catch(...){discard();throw;}
  }
  void abort() noexcept{discard();}
};

struct PgListener {
  std::mutex mutex;
  std::weak_ptr<int> reader;
  std::unique_ptr<Postgres> connection;
  PgListener(const std::string &name,int64_t timeout,const Poll &poll)
    :connection(std::make_unique<Postgres>(postgresConfiguration(),timeout,poll)){
    // Identifier validated before submission. Quoting preserves case.
    connection->run("LISTEN \"" + name + "\"",{},false,poll);
  }
};
const ExternalResourceType<PgListener> &listenerType(){
  static const ExternalResourceType<PgListener> type("std::sql::Listener","3f8da425eb298536cf0d7a68f093f67dd7a447992e7fd128b4d8030811dae170");
  return type;
}

const ExternalResourceType<SqlSession> &sqlType(bool cursor){
  static const ExternalResourceType<SqlSession> transaction("std::sql::Transaction","85f9b2c3326e6608305d2d0c685e906e5b2d4006390c06e232ff0966967afdcf");
  static const ExternalResourceType<SqlSession> stream("std::sql::Cursor","ff89fe9673ffad9fb268758e63511147d51428d1eebfeeafe2e2d5b745d7e7ba");
  return cursor?stream:transaction;
}

}

namespace {
std::atomic_flag stopping = ATOMIC_FLAG_INIT;
void stopService(int) { stopping.test_and_set(); }
struct ServiceSignals {
  using Handler=void(*)(int);
  Handler interrupt,terminate;
  ServiceSignals(){
    stopping.clear();
    interrupt=std::signal(SIGINT,stopService);
    terminate=std::signal(SIGTERM,stopService);
  }
  ~ServiceSignals(){
    if(interrupt!=SIG_ERR)std::signal(SIGINT,interrupt);
    if(terminate!=SIG_ERR)std::signal(SIGTERM,terminate);
  }
};
}

// The subscription belongs to the process, never to an event task. In
// particular no request deadline, pool lease or task value survives dispatch.
int64_t runPostgresService(const std::vector<std::string> &channels,
    const std::function<int64_t(std::string,std::string,int)> &dispatch,
    const std::function<bool()> &stopRequested){
  for(const auto &channel:channels)validateChannel(channel);
  // Embedded listeners share the HTTP host's signal handling.
  std::optional<ServiceSignals> signals;
  if(!stopRequested)signals.emplace();
  struct Stop {};
  auto check=[&](){if(stopRequested?stopRequested():stopping.test())throw Stop{};};
  try{
    for(;;){
      check();
      try{
        Postgres connection(postgresConfiguration(),5000,check);
        for(const auto &channel:channels)
          connection.run("LISTEN \""+channel+"\"",{},false,check);
        std::fprintf(stderr,"NEX_PG_READY %zu\n",channels.size());
        for(;;){
          connection.arm(5000);
          auto note=connection.receiveSlice(check);
          if(!note)continue;
          check();
          auto status=dispatch(note->relname,note->extra,note->be_pid);
          if(status)return status;
        }
      }catch(const DataError &error){
        if(error.code!="E_SQL_CONNECT"&&error.code!="E_SQL_TIMEOUT")throw;
        std::fprintf(stderr,"NEX_PG_DISCONNECTED %s\n",error.code.c_str());
      }
      for(int i=0;i<25;++i){check();std::this_thread::sleep_for(std::chrono::milliseconds(20));}
    }
  }catch(const Stop &){}
  return 0;
}

struct PreparedSqlRequest::Work final:TaskExternalOperation {
  const TaskRequestKind request;
  const std::shared_ptr<SqlIncidentOperation> timing;
  bool postgres=false;
  std::string statement;
  int64_t timeout=0,version=0,batch=0;
  Clock::time_point deadline;
  std::vector<SqlParameter> input;
  std::vector<std::string> statements;
  ExternalResourceBorrow session;
  std::unique_ptr<SqlSession> opened;
  std::unique_ptr<PgListener> listener;
  std::shared_ptr<int> reader;
  std::string payload;

  TaskExternalResult listen(const Poll &poll){
    if(request==TaskRequestKind::SqlListen){
      listener=std::make_unique<PgListener>(statement,timeout,poll);
      return {};
    }
    auto &subscription=session.value(listenerType());
    std::unique_lock lock(subscription.mutex,std::try_to_lock);
    if(!lock.owns_lock())throw DataError("E_SQL_BUSY","listener is in use");
    if(request==TaskRequestKind::SqlCloseListener){
      subscription.connection.reset();
      return {};
    }
    if(!subscription.connection)throw DataError("E_SQL_CLOSED","listener is closed");
    if(!reader){
      if(!subscription.reader.expired())throw DataError("E_SQL_BUSY","listener already has a reader");
      reader=std::make_shared<int>(0);
      subscription.reader=reader;
      subscription.connection->arm(timeout);
    }
    try{
      auto event=subscription.connection->receiveSlice(poll);
      if(!event)return {{},{},{},true};
      SqlPacket packet;
      packet.putText(event->relname);
      packet.putText(event->extra);
      packet.put(event->be_pid);
      return {std::move(packet.data),{},{}};
    }catch(const DataError &error){
      if(error.code=="E_SQL_CONNECT")subscription.connection.reset();
      throw;
    }
  }

  Work(TaskRequestKind request,std::shared_ptr<SqlIncidentOperation> timing)
    :request(request),timing(std::move(timing)){}
  void copyParams(const Value &params){
    size_t remaining=maxBytes-statement.size();
    for(const auto &item:entries(params)){
      const auto [type,value]=parameter(item,remaining);
      auto &param=input.emplace_back(SqlParameter{type});
      if(type==Text)param.bytes=value.object->text;
      else if(type==Blob){
        const auto view=byteBuffer(value.object).view();
        if(!view.empty())param.bytes.assign(reinterpret_cast<const char *>(view.data()),view.size());
      }else if(type!=Null)param.scalar=value.scalar;
    }
  }
  std::vector<Value> parameters() const {
    std::vector<Value> params;
    for(const auto &param:input){
      Value value;
      switch(param.type){
        case Null:break;
        case Text:value=Value(string(param.bytes));break;
        case Blob:{
          const auto *begin=reinterpret_cast<const uint8_t *>(param.bytes.data());
          value=Value(bytes(ByteBuffer::copy({begin,param.bytes.size()})));
          break;
        }
        case Integer:case Boolean:case Real:
          value=Value::taggedScalar(param.scalar,param.type==Boolean?1:param.type==Real?2:0);break;
      }
      params.push_back(field(param.type,std::move(value)));
    }
    return params;
  }

  bool stream() const {
    return request==TaskRequestKind::SqlOpenCursor||request==TaskRequestKind::SqlReadCursor||
      request==TaskRequestKind::SqlCloseCursor;
  }
  bool returnsRows() const {
    return request==TaskRequestKind::SqliteQuery||request==TaskRequestKind::PostgresQuery||
      request==TaskRequestKind::SqlTxQuery||request==TaskRequestKind::SqlReadCursor;
  }
  Value execute(const Poll &poll,std::unique_lock<std::mutex> &lock,SqlSession *&activeSession){
    using enum TaskRequestKind;
    switch(request){
      case SqlBegin:case SqlOpenCursor:
        opened=std::make_unique<SqlSession>(postgres,stream(),timeout,poll);
        if(stream())opened->start(statement,parameters(),poll);
        return {};
      case SqlTxQuery:case SqlTxExecute:case SqlNotify:case SqlCommit:case SqlRollback:case SqlReadCursor:case SqlCloseCursor:{
        auto &active=session.value(sqlType(stream()));
        lock=std::unique_lock(active.mutex,std::try_to_lock);
        if(!lock.owns_lock())throw DataError("E_SQL_BUSY","SQL resource already has an active operation");
        activeSession=&active;
        if(request==SqlNotify){active.notify(statement,payload,timeout,poll);return Value(1,true);}
        if(request==SqlCloseCursor){active.abort();return Value(1,true);}
        if(request==SqlCommit||request==SqlRollback){
          active.finish(request==SqlCommit,timeout,poll);
          return Value(1,true);
        }
        if(request==SqlReadCursor)return active.read(size_t(batch),timeout,poll);
        return active.command(statement,parameters(),request==SqlTxQuery,timeout,poll);
      }
      default:break;
    }
    SqlOperation operation;
    switch(request){
      case SqliteQuery:operation=SqlOperation::SqliteQuery;break;
      case PostgresQuery:operation=SqlOperation::PostgresQuery;break;
      case SqliteExecute:operation=SqlOperation::SqliteExecute;break;
      case PostgresExecute:operation=SqlOperation::PostgresExecute;break;
      case SqliteMigrate:operation=SqlOperation::SqliteMigrate;break;
      case PostgresMigrate:operation=SqlOperation::PostgresMigrate;break;
      default:throw DataError("E_TASK_STATE","unknown SQL request");
    }
    auto params=parameters();
    for(const auto &sql:statements)params.emplace_back(string(sql));
    const bool pg=request==PostgresQuery||request==PostgresExecute||request==PostgresMigrate;
    return pg?postgresOperation(operation,statement,params,version,poll,timeout,false):
      sqliteOperation(operation,statement,params,version,poll,timeout);
  }

  TaskExternalResult run(const TaskExternalControl &control) override {
    struct Binding {
      SqlIncidentOperation *previous;
      ~Binding(){currentSqlIncident=previous;}
    } binding{std::exchange(currentSqlIncident,timing.get())};
    std::unique_lock<std::mutex> lock;
    SqlSession *active=nullptr;
    try{
      const Poll poll=[&]{
        control.checkpoint();
        if(active||request==TaskRequestKind::SqlNextNotification||request==TaskRequestKind::SqlCloseListener)session.check();
        if(Clock::now()>=deadline)throw DataError("E_SQL_TIMEOUT","SQL operation deadline elapsed");
      };
      poll();
      if(request==TaskRequestKind::SqlListen||request==TaskRequestKind::SqlNextNotification||
         request==TaskRequestKind::SqlCloseListener){
        MeasureSqlPhase execution(SqlPhase::Execute);
        return listen(poll);
      }
      const auto result=[&]{
        MeasureSqlPhase execution(SqlPhase::Execute);
        return execute(poll,lock,active);
      }();
      SqlPacket packet;
      if(returnsRows()){
        packet.data.reserve(maxBytes);
        serialize(packet,result);
      }else if(!opened)packet.put(std::bit_cast<uint64_t>(result.scalar));
      return {std::move(packet.data),{},{}};
    }catch(const DataError &error){
      if(active)active->abort();
      return {{},error.code,error.message};
    }catch(...){if(active)active->abort();throw;}
  }
};

PreparedSqlRequest::PreparedSqlRequest(TaskRequestKind request,std::span<const Value> operands,
    ResourceRegionAuthority authority,std::shared_ptr<SqlIncidentOperation> timing)
    :work(std::make_shared<Work>(request,std::move(timing))),region(std::move(authority)){
  using enum TaskRequestKind;
  if(!sqlTaskRequest(request)||operands.size()!=sqlTaskOperandCount(request)||operands.back().tag!=Value::Integer)
    throw DataError("E_TASK_STATE","invalid checked SQL request");
  work->timeout=operands.back().scalar;
  if(work->timeout<1||work->timeout>30000)throw DataError("E_SQL_TIMEOUT","SQL timeout must be in 1..30000 ms");
  work->deadline=Clock::now()+std::chrono::milliseconds(work->timeout);
  const auto stringAt=[&](size_t at) -> const std::string & {
    const auto &value=operands[at];
    if(!value.object||value.object->kind!=Data::String)throw DataError("E_TASK_STATE","invalid SQL statement operand");
    return value.object->text;
  };
  const auto statement=[&](size_t offset){
    work->statement=stringAt(offset);
    validateStatement(work->statement);
    work->copyParams(operands[offset+1]);
  };
  if(request==SqlListen){
    if(!region)throw DataError("E_TASK_STATE","missing subscription task scope");
    validateChannel(stringAt(0));
    work->statement=stringAt(0);
  }else if(request==SqlNextNotification||request==SqlCloseListener){
    owner=externalResource(operands[0].object);
    work->session=owner.borrowInRegion(region,listenerType());
  }else if(request==SqlBegin||request==SqlOpenCursor){
    if(!region||!operands[0].object||operands[0].object->kind!=Data::Enum)
      throw DataError("E_TASK_STATE","invalid SQL resource creation request");
    work->postgres=operands[0].object->ordinal==1;
    if(request==SqlOpenCursor)statement(1);
  }else if(sqlSessionRequest(request)){
    owner=externalResource(operands[0].object);
    work->session=owner.borrowInRegion(region,sqlType(work->stream()));
    if(request==SqlNotify){
      validateChannel(stringAt(1));
      const auto &payload=stringAt(2);
      if(payload.size()>=8000||payload.find('\0')!=std::string::npos)
        throw DataError("E_SQL_PARAM","PostgreSQL payload must be below 8000 bytes without NUL");
      work->statement=stringAt(1);
      work->payload=payload;
    }
    if(request==SqlTxQuery||request==SqlTxExecute)statement(1);
    if(request==SqlReadCursor){
      work->batch=operands[1].scalar;
      if(work->batch<1||work->batch>128)
        throw DataError("E_SQL_LIMIT","cursor batch size must be in 1..128");
    }
  }else if(request==SqliteMigrate||request==PostgresMigrate){
    work->version=operands[0].scalar;
    size_t remaining=maxBytes;
    for(const auto &item:entries(operands[1])){
      const auto &sql=item.object->text;
      validateStatement(sql);
      consume(remaining,sql.size());
      work->statements.push_back(sql);
    }
  }else statement(0);
}
std::shared_ptr<TaskExternalOperation> PreparedSqlRequest::operation() const {return work;}
Value PreparedSqlRequest::admit(TaskExternalResult result) const {
  using enum TaskRequestKind;
  const auto request=work->request;
  if(!result.errorCode.empty())return failure(result.errorCode,result.errorMessage);
  if(work->listener){
    static const ResourceDomain listeners(64);
    static const ResourceByteBudget capacity(64*maxBytes);
    static const auto pin=std::make_shared<int>(0);
    auto resource=ExternalResource::makeInRegion(listeners.access(),region,listenerType(),std::span(&capacity,1),maxBytes,pin,{},
      [&](const ResourcePermit &){return std::move(work->listener);});
    return success(Value(externalValue(std::move(resource))));
  }
  if(request==SqlCloseListener){owner.close();return success(Value(1,true));}
  if(work->opened){
    static const ResourceDomain physical(128);
    static const ResourceByteBudget capacity(128*maxBytes);
    static const auto pin=std::make_shared<int>(0);
    auto resource=ExternalResource::makeInRegion(physical.access(),region,sqlType(work->stream()),std::span(&capacity,1),maxBytes,pin,{},
      [&](const ResourcePermit &){return std::move(work->opened);});
    return success(Value(externalValue(std::move(resource))));
  }
  SqlPacket packet{std::move(result.bytes)};
  if(request==SqlNextNotification){
    auto data=Data::make(Data::Record);
    data->text="std::sql::Notification";
    data->names={"channel","payload","pid"};
    data->values={Value(string(packet.getText())),Value(string(packet.getText())),Value(int64_t(packet.get()))};
    return success(Value(std::move(data)));
  }
  if(work->returnsRows())return success(deserialize(packet));
  if(request==SqlCommit||request==SqlRollback||request==SqlCloseCursor)owner.close();
  const auto scalar=std::bit_cast<int64_t>(packet.get());
  const bool boolean=request==SqlNotify||request==SqliteMigrate||request==PostgresMigrate||
    request==SqlCommit||request==SqlRollback||request==SqlCloseCursor;
  return success(Value(scalar,boolean));
}
bool ordinarySqlFailure(const DataError &error){
  return error.code.starts_with("E_SQL")||error.code=="E_RESOURCE_CLOSED"||error.code=="E_RESOURCE_LIMIT"||
    error.code=="CAPABILITY"||error.code=="E_SDK_LIBRARY";
}

Value sdkSql(SqlOperation operation,const std::string &statement,const Value &inputs,int64_t version,
             const std::function<void()> &poll){
  try{
    if(poll)poll();
    const auto &params=entries(inputs);
    return success(operation<=SqlOperation::SqliteMigrate?
      sqliteOperation(operation,statement,params,version,poll):postgresOperation(operation,statement,params,version,poll));
  }catch(const DataError &error){return failure(error.code,error.message);}
}
}

extern "C" {
nexrt::Handle *nex_sdk_sql_at(int64_t operation,nexrt::Handle *statement,nexrt::Handle *inputs,int64_t version,
                             int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostValue(location,[&]{
    return nexrt::sdkSql(static_cast<nexrt::SqlOperation>(operation),
      statement?nexrt::readHandle(statement).object->text:std::string{},nexrt::readHandle(inputs),version,
      [&]{nexrt::pollHostOperation(location);});
  });
}
nexrt::Handle *nex_sdk_sql(int64_t operation,nexrt::Handle *statement,nexrt::Handle *inputs,int64_t version,int64_t line){
  return nex_sdk_sql_at(operation,statement,inputs,version,line,nullptr);
}
}
