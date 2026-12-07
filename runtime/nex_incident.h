#pragma once
#include "nex_host.h"
#include <cstdio>
#include <memory>
#include <span>
#include <utility>

extern "C" const char *nex_application_identity() noexcept;

namespace nexrt {
struct IncidentContext {
  std::string trace, request;
};
inline thread_local std::shared_ptr<const IncidentContext> currentIncident;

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
  if(!currentIncident||!location.site||!location.site->site)return;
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
