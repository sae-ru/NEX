#pragma once
#include "nex_host.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <span>
#include <utility>

extern "C" const char *nex_application_identity() noexcept;

namespace nexrt {
using IncidentClock=std::chrono::steady_clock;
inline uint64_t incidentMicros(IncidentClock::duration duration) {
  return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
}

enum class SqlPhase {Queued, Pool, Execute, Finished};
struct SqlObservation {
  SqlPhase phase=SqlPhase::Queued;
  uint64_t queued=0,pool=0,execution=0;
  bool poolContended=false;
  uint64_t elapsed() const {return queued+pool+execution;}
  void add(SqlPhase stage,uint64_t duration) {
    switch(stage){
      case SqlPhase::Queued:queued+=duration;break;
      case SqlPhase::Pool:pool+=duration;break;
      case SqlPhase::Execute:execution+=duration;break;
      case SqlPhase::Finished:break;
    }
  }
};
struct SqlIncidentOperation {
  const NativeSite *site;
  size_t task;
  std::array<const NativeSite *,8> callers;
  mutable std::mutex mutex;
  SqlObservation observation;
  IncidentClock::time_point since=IncidentClock::now();
  SqlIncidentOperation(const NativeSite *site,size_t task,std::array<const NativeSite *,8> callers)
    :site(site),task(task),callers(callers){}
  SqlPhase enter(SqlPhase stage) {
    std::lock_guard lock(mutex);
    auto previous=observation.phase;
    if(previous==SqlPhase::Finished)return previous;
    const auto now=IncidentClock::now();
    observation.add(previous,incidentMicros(now-since));
    observation.phase=stage;
    since=now;
    return previous;
  }
  void markPoolContention(){
    std::lock_guard lock(mutex);
    observation.poolContended=true;
  }
  SqlObservation sample() const {
    std::lock_guard lock(mutex);
    auto value=observation;
    value.add(value.phase,incidentMicros(IncidentClock::now()-since));
    return value;
  }
};
inline thread_local SqlIncidentOperation *currentSqlIncident=nullptr;

class MeasureSqlPhase {
  SqlIncidentOperation *operation=currentSqlIncident;
  SqlPhase previous;
public:
  explicit MeasureSqlPhase(SqlPhase phase)
    :previous(operation?operation->enter(phase):SqlPhase::Finished){}
  ~MeasureSqlPhase(){if(operation)operation->enter(previous);}
  MeasureSqlPhase(const MeasureSqlPhase &)=delete;
};

struct IncidentSnapshot {
  uint64_t sqlQueued=0,pool=0,execution=0,poolContentions=0;
  std::shared_ptr<SqlIncidentOperation> operation;
  SqlObservation observed;
  void add(const std::shared_ptr<SqlIncidentOperation> &item,bool preferActive=false) {
    auto value=item->sample();
    sqlQueued+=value.queued;
    pool+=value.pool;
    execution+=value.execution;
    poolContentions+=value.poolContended;
    if(!operation||preferActive||value.elapsed()>observed.elapsed()){
      operation=item;
      observed=value;
    }
  }
};
struct IncidentContext {
  const std::string trace,request;
  const uint64_t httpQueue;
  const IncidentClock::time_point started=IncidentClock::now();
  mutable std::mutex mutex;
  mutable std::vector<std::shared_ptr<SqlIncidentOperation>> active;
  mutable IncidentSnapshot completed;
  IncidentContext(std::string trace,std::string request,uint64_t httpQueue)
    :trace(std::move(trace)),request(std::move(request)),httpQueue(httpQueue){}
  IncidentSnapshot sample(bool inProgress=false) const {
    std::lock_guard lock(mutex);
    auto value=completed;
    bool preferActive=inProgress;
    for(const auto &operation:active){
      value.add(operation,preferActive);
      preferActive=false;
    }
    return value;
  }
};
inline thread_local std::shared_ptr<const IncidentContext> currentIncident;

class ObserveSqlIncident {
  std::shared_ptr<const IncidentContext> context=currentIncident;
public:
  std::shared_ptr<SqlIncidentOperation> operation;
  ObserveSqlIncident(const NativeSite *site,size_t task,std::array<const NativeSite *,8> callers) noexcept {
    if(!context)return;
    try{
      auto selected=std::make_shared<SqlIncidentOperation>(site,task,callers);
      std::lock_guard lock(context->mutex);
      context->active.push_back(selected);
      operation=std::move(selected);
    }catch(...){/* Timing is optional if the observation cannot be allocated. */}
  }
  ~ObserveSqlIncident(){
    if(!operation)return;
    std::lock_guard lock(context->mutex);
    operation->enter(SqlPhase::Finished);
    context->completed.add(operation);
    std::erase(context->active,operation);
  }
  ObserveSqlIncident(const ObserveSqlIncident &)=delete;
};

class IncidentBinding {
  std::shared_ptr<const IncidentContext> previous;
public:
  explicit IncidentBinding(std::shared_ptr<const IncidentContext> selected) noexcept
    :previous(std::exchange(currentIncident,std::move(selected))){}
  ~IncidentBinding(){currentIncident=std::move(previous);}
  IncidentBinding(const IncidentBinding &)=delete;
  IncidentBinding &operator=(const IncidentBinding &)=delete;
};

inline void sqlIncident(const SourceLocation &location,size_t task,std::string_view stage,
                        std::string_view code,int64_t durationMs,std::span<const NativeSite *const> callers) noexcept {
  if(!currentIncident||currentIncident->trace.empty()||!location.site||!location.site->site)return;
  try{
    const auto *identity=nex_application_identity();
    if(!identity)return;
    const auto &incident=*currentIncident;
    auto record="{\"schema\":\"nex.incident/1\",\"trace_id\":"+quoted(incident.trace)+
      ",\"request_id\":"+quoted(incident.request)+",\"application\":"+identity+
      ",\"task_id\":"+std::to_string(task)+
      ",\"operation_site\":"+quoted(location.site->site)+",\"stage\":"+quoted(std::string(stage))+
      ",\"error_code\":"+quoted(std::string(code))+",\"duration_ms\":"+std::to_string(durationMs)+",\"caller_sites\":[";
    bool first=true;
    for(const auto *caller:callers){
      if(!caller||!caller->site)continue;
      if(!first)record+=',';
      record+=quoted(caller->site);first=false;
    }
    record+="]}\n";
    std::fwrite(record.data(),1,record.size(),stderr);
  }catch(...){/* A diagnostic cannot change the SQL result or task outcome. */}
}
}
