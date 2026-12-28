#pragma once
#include "nex_value.h"
#include "nex_task_external.h"
#include "nex_task_protocol.h"
#include <functional>

namespace nexrt {
enum class SqlOperation {SqliteExecute,SqliteQuery,SqliteMigrate,PostgresExecute,PostgresQuery,PostgresMigrate};
Value sdkSql(SqlOperation operation,const std::string &statement,const Value &inputs,int64_t version,
             const std::function<void()> &poll);
bool ordinarySqlFailure(const DataError &error);
int64_t runPostgresService(const std::vector<std::string> &channels,
    const std::function<int64_t(std::string,std::string,int)> &dispatch,
    const std::function<bool()> &stopRequested = {});
struct SqlIncidentOperation;
class PreparedSqlRequest {
  struct Work;
  std::shared_ptr<Work> work;
  ResourceRegionAuthority region;
  ExternalResource owner;
public:
  static constexpr size_t reservation=2*1024*1024;
  PreparedSqlRequest(TaskRequestKind request,std::span<const Value> operands,ResourceRegionAuthority region={},
                     std::shared_ptr<SqlIncidentOperation> timing={});
  std::shared_ptr<TaskExternalOperation> operation() const;
  Value admit(TaskExternalResult result) const;
};
}
