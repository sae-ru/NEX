#pragma once

#include "nex_http_realtime.h"

namespace nexrt::http_files {

class DurableJobs {
  static constexpr int maxAttempts = 5;
  struct Job {
    std::string id, user, name, payload, path, lease;
    int64_t attempt;
  };

  std::string database, application;
  int64_t leaseMilliseconds;
  std::function<bool(const realtime::Event &)> handler;
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  std::jthread worker;

  static int64_t now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  }

  std::optional<Job> claim(sqlite::Connection &connection) {
    const auto time = now();
    {
      sqlite::Statement ready(connection.db,
        "SELECT 1 FROM nex_http_jobs WHERE app=?"
        " AND ((state='queued' AND ready_at<=?) OR (state='running' AND lease_until<=?)) LIMIT 1");
      ready.text(1, application);
      ready.integer(2, time);
      ready.integer(3, time);
      if (!ready.row()) return {};
    }
    {
      sqlite::Statement expire(connection.db,
        "UPDATE nex_http_jobs SET state='failed',payload='',lease='',lease_until=0,ready_at=?"
        " WHERE app=? AND state='running' AND attempts>=? AND lease_until<=?");
      expire.integer(1, time);
      expire.text(2, application);
      expire.integer(3, maxAttempts);
      expire.integer(4, time);
      expire.row();
    }
    auto lease = randomId();
    sqlite::Statement take(connection.db,
      "UPDATE nex_http_jobs SET state='running', attempts=attempts+1,"
      " lease_until=?, lease=?"
      " WHERE (app,id)=(SELECT app,id FROM nex_http_jobs WHERE app=? AND attempts<?"
      " AND ((state='queued' AND ready_at<=?) OR (state='running' AND lease_until<=?))"
      " ORDER BY ready_at,id LIMIT 1) RETURNING id,owner,name,payload,path,attempts");
    take.integer(1, time+leaseMilliseconds);
    take.text(2, lease);
    take.text(3, application);
    take.integer(4, maxAttempts);
    take.integer(5, time);
    take.integer(6, time);
    if (!take.row()) return {};
    Job job{take.value(0), take.value(1), take.value(2), take.value(3), take.value(4),
            std::move(lease), take.integer(5)};
    take.row();
    return job;
  }

  void complete(sqlite::Connection &connection, const Job &job, bool succeeded) {
    sqlite::Statement update(connection.db,
      "UPDATE nex_http_jobs SET state=?, payload=CASE WHEN ? THEN '' ELSE payload END,"
      " ready_at=?, lease_until=0, lease='' WHERE app=? AND id=? AND lease=?");
    const bool finished = succeeded || job.attempt >= maxAttempts;
    update.text(1, succeeded ? "done" : finished ? "failed" : "queued");
    update.integer(2, finished);
    update.integer(3, now() + (finished ? 0 : (int64_t(1000) << (job.attempt-1))));
    update.text(4, application);
    update.text(5, job.id);
    update.text(6, job.lease);
    update.row();
  }

  void run(std::stop_token stop) {
    auto collectAt = realtime::Clock::time_point::min();
    while (!stop.stop_requested()) {
      try {
        sqlite::Connection connection(database);
        while (!stop.stop_requested()) {
          if (realtime::Clock::now() >= collectAt) {
            sqlite::Statement collect(connection.db,
              "DELETE FROM nex_http_jobs WHERE app=? AND state IN ('done','failed') AND ready_at<?");
            collect.text(1, application);
            collect.integer(2, now()-int64_t(7)*24*60*60*1000);
            collect.row();
            collectAt = realtime::Clock::now()+std::chrono::hours(1);
          }
          if (auto job = claim(connection)) {
            realtime::Event event;
            event.kind = "job";
            event.topic = job->name;
            event.jobId = job->id;
            event.attempt = job->attempt;
            event.path = job->path;
            event.user = job->user;
            event.text = job->payload;
            event.cancelled = cancelled;
            bool succeeded = false;
            try { succeeded = handler(event); }
            catch (...) {}
            complete(connection, *job, succeeded);
          } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
          }
        }
      } catch (const DataError &error) {
        if (error.code != "STORE_BUSY")
          std::fprintf(stderr, "NEX durable jobs: %s\n", error.code.c_str());
        if (!stop.stop_requested()) std::this_thread::sleep_for(std::chrono::milliseconds(300));
      }
    }
  }

public:
  DurableJobs(const std::string &path, const std::string &app, uint64_t timeout,
              std::function<bool(const realtime::Event &)> onJob)
      : database(path), application(app), leaseMilliseconds(int64_t(timeout)+6000),
        handler(std::move(onJob)) {
    sqlite::Connection connection(database);
    sqlite::execute(connection.db,
      "CREATE TABLE IF NOT EXISTS nex_http_jobs("
      "app TEXT NOT NULL,id TEXT NOT NULL,owner TEXT NOT NULL,name TEXT NOT NULL,"
      "dedup TEXT NOT NULL,path TEXT NOT NULL,payload TEXT NOT NULL,state TEXT NOT NULL,"
      "attempts INTEGER NOT NULL DEFAULT 0,ready_at INTEGER NOT NULL,"
      "lease_until INTEGER NOT NULL DEFAULT 0,lease TEXT NOT NULL DEFAULT '',"
      "PRIMARY KEY(app,id),UNIQUE(app,owner,name,dedup));"
      "CREATE INDEX IF NOT EXISTS nex_http_job_claim ON nex_http_jobs(app,state,ready_at,id);"
      "CREATE INDEX IF NOT EXISTS nex_http_job_owner ON nex_http_jobs(app,owner,id);");
  }

  void start() { worker = std::jthread([this](std::stop_token stop) { run(stop); }); }

  void stop() {
    if (!worker.joinable()) return;
    *cancelled = true;
    worker.request_stop();
    worker.join();
  }

  ~DurableJobs() { stop(); }

  std::string enqueue(const std::string &owner, const std::string &name, const std::string &key,
                      const std::string &path, const std::string &payload) const {
    sqlite::Connection connection(database);
    auto id = randomId();
    sqlite::Statement put(connection.db,
      "INSERT INTO nex_http_jobs(app,id,owner,name,dedup,path,payload,state,ready_at)"
      " SELECT ?,?,?,?,?,?,?,'queued',? WHERE"
      " (SELECT COUNT(*) FROM nex_http_jobs WHERE app=? AND state IN ('queued','running'))<4096"
      " OR EXISTS(SELECT 1 FROM nex_http_jobs WHERE app=? AND owner=? AND name=? AND dedup=?)"
      " ON CONFLICT(app,owner,name,dedup) DO UPDATE SET dedup=excluded.dedup RETURNING id");
    put.text(1, application);
    put.text(2, id);
    put.text(3, owner);
    put.text(4, name);
    put.text(5, key);
    put.text(6, path);
    put.text(7, payload);
    put.integer(8, now());
    put.text(9, application);
    put.text(10, application);
    put.text(11, owner);
    put.text(12, name);
    put.text(13, key);
    if (!put.row()) throw Failure{503, "JOB_QUEUE_FULL"};
    id = put.value(0);
    put.row();
    return id;
  }

  std::vector<MediaJob> list(const std::string &owner) const {
    sqlite::Connection connection(database);
    sqlite::Statement query(connection.db,
      "SELECT id,state FROM nex_http_jobs WHERE app=? AND owner=? ORDER BY ready_at DESC,id DESC LIMIT 100");
    query.text(1, application);
    query.text(2, owner);
    std::vector<MediaJob> jobs;
    while (query.row()) {
      auto state = query.value(1);
      jobs.push_back({query.value(0), owner, state, "", state=="failed"?"RETRIES_EXHAUSTED":""});
    }
    return jobs;
  }
};

}
