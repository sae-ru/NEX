#pragma once

#include "nex_sqlite.h"
#include <set>

namespace nexrt::http_files {

struct Object {
  std::string id, name, mediaType, sha256, owner;
  int64_t size = 0;
};

struct PublicObject {
  std::string id, name, mediaType;
  int64_t size;
};

class Catalog {
  sqlite::Connection connection;
  std::string root;

  static PublicObject publicEntry(sqlite::Statement &query) {
    return {query.value(0), query.value(1), query.value(2), query.integer(3)};
  }

  Object peek(sqlite::Statement &query) const {
    return {query.value(0), query.value(1), query.value(2), query.value(3),
            query.value(4), query.integer(5)};
  }

public:
  Catalog(const std::string &database, std::string root)
      : connection(database), root(std::move(root)) {
    sqlite::execute(connection.db,
      "PRAGMA foreign_keys=ON;"
      "CREATE TABLE IF NOT EXISTS nex_http_roots(root TEXT PRIMARY KEY NOT NULL);"
      "CREATE TABLE IF NOT EXISTS nex_http_objects("
      "root TEXT NOT NULL,id TEXT NOT NULL,name TEXT NOT NULL,media_type TEXT NOT NULL,"
      "sha256 TEXT NOT NULL,owner TEXT NOT NULL,size INTEGER NOT NULL CHECK(size>=0),"
      "PRIMARY KEY(root,id));"
      "CREATE INDEX IF NOT EXISTS nex_http_object_owners ON nex_http_objects(root,owner,id);"
      "CREATE INDEX IF NOT EXISTS nex_http_object_names ON nex_http_objects(root,name,id);"
      "CREATE TABLE IF NOT EXISTS nex_http_public("
      "root TEXT NOT NULL,id TEXT NOT NULL,PRIMARY KEY(root,id),"
      "FOREIGN KEY(root,id) REFERENCES nex_http_objects(root,id) ON DELETE CASCADE);");
  }

  bool initialized() const {
    sqlite::Statement query(connection.db, "SELECT 1 FROM nex_http_roots WHERE root=?");
    query.text(1, root);
    return query.row();
  }

  void finishMigration() {
    sqlite::Statement insert(connection.db, "INSERT OR IGNORE INTO nex_http_roots VALUES(?)");
    insert.text(1, root);
    insert.row();
  }

  void insert(const std::vector<Object> &objects, bool migrating = false, bool visible = false) {
    sqlite::execute(connection.db, "BEGIN IMMEDIATE");
    try {
      for (const auto &object : objects) {
        sqlite::Statement put(connection.db, migrating ?
          "INSERT OR IGNORE INTO nex_http_objects VALUES(?,?,?,?,?,?,?)" :
          "INSERT INTO nex_http_objects VALUES(?,?,?,?,?,?,?)");
        put.text(1, root);
        put.text(2, object.id);
        put.text(3, object.name);
        put.text(4, object.mediaType);
        put.text(5, object.sha256);
        put.text(6, object.owner);
        put.integer(7, object.size);
        put.row();
        if (visible) {
          sqlite::Statement mark(connection.db, "INSERT INTO nex_http_public VALUES(?,?)");
          mark.text(1, root);
          mark.text(2, object.id);
          mark.row();
        }
      }
      sqlite::execute(connection.db, "COMMIT");
    } catch (...) {
      sqlite3_exec(connection.db, "ROLLBACK", nullptr, nullptr, nullptr);
      throw;
    }
  }

  bool isPublic(const std::string &id) const {
    sqlite::Statement find(connection.db, "SELECT 1 FROM nex_http_public WHERE root=? AND id=?");
    find.text(1, root);
    find.text(2, id);
    return find.row();
  }

  void setPublic(const std::string &id, bool visible) {
    sqlite::Statement mark(connection.db, visible ? "INSERT OR IGNORE INTO nex_http_public VALUES(?,?)" :
      "DELETE FROM nex_http_public WHERE root=? AND id=?");
    mark.text(1, root);
    mark.text(2, id);
    mark.row();
  }

  std::vector<PublicObject> listPublic(const std::string &after) const {
    sqlite::Statement query(connection.db,
      "SELECT p.id,o.name,o.media_type,o.size FROM nex_http_public p"
      " JOIN nex_http_objects o ON o.root=p.root AND o.id=p.id"
      " WHERE p.root=? AND p.id>? ORDER BY p.id LIMIT 100");
    query.text(1, root);
    query.text(2, after);
    std::vector<PublicObject> entries;
    while (query.row()) entries.push_back(publicEntry(query));
    return entries;
  }

  std::optional<PublicObject> findPublic(const std::string &key, bool byName) const {
    sqlite::Statement query(connection.db, byName ?
      "SELECT o.id,o.name,o.media_type,o.size FROM nex_http_objects o"
      " JOIN nex_http_public p ON p.root=o.root AND p.id=o.id"
      " WHERE o.root=? AND o.name=? COLLATE BINARY ORDER BY o.id LIMIT 1" :
      "SELECT o.id,o.name,o.media_type,o.size FROM nex_http_objects o"
      " JOIN nex_http_public p ON p.root=o.root AND p.id=o.id"
      " WHERE o.root=? AND o.id=?");
    query.text(1, root);
    query.text(2, key);
    if (!query.row()) return std::nullopt;
    return publicEntry(query);
  }

  std::optional<Object> get(const std::string &id) const {
    sqlite::Statement query(connection.db,
      "SELECT id,name,media_type,sha256,owner,size FROM nex_http_objects WHERE root=? AND id=?");
    query.text(1, root);
    query.text(2, id);
    if (!query.row()) return {};
    return peek(query);
  }

  std::vector<Object> list(const std::string &owner, const std::string &after) const {
    sqlite::Statement query(connection.db,
      "SELECT id,name,media_type,sha256,owner,size FROM nex_http_objects"
      " WHERE root=? AND owner=? AND id>? ORDER BY id LIMIT 100");
    query.text(1, root);
    query.text(2, owner);
    query.text(3, after);
    std::vector<Object> entries;
    while (query.row()) entries.push_back(peek(query));
    return entries;
  }

  std::vector<std::string> idsAfter(const std::string &after) const {
    sqlite::Statement query(connection.db,
      "SELECT id FROM nex_http_objects WHERE root=? AND id>? ORDER BY id LIMIT 100");
    query.text(1, root);
    query.text(2, after);
    std::vector<std::string> ids;
    while (query.row()) ids.push_back(query.value(0));
    return ids;
  }

  void erase(const std::string &id) {
    sqlite::Statement remove(connection.db, "DELETE FROM nex_http_objects WHERE root=? AND id=?");
    remove.text(1, root);
    remove.text(2, id);
    remove.row();
  }

  bool hasBatch(const std::string &prefix) const {
    sqlite::Statement next(connection.db,
      "SELECT id FROM nex_http_objects WHERE root=? AND id>? ORDER BY id LIMIT 1");
    next.text(1, root);
    next.text(2, prefix);
    return next.row() && next.value(0).starts_with(prefix);
  }

  void eraseMany(const std::set<std::string> &ids) {
    sqlite::execute(connection.db, "BEGIN IMMEDIATE");
    try {
      for (const auto &id : ids) erase(id);
      sqlite::execute(connection.db, "COMMIT");
    } catch (...) {
      sqlite3_exec(connection.db, "ROLLBACK", nullptr, nullptr, nullptr);
      throw;
    }
  }
};

} // namespace nexrt::http_files
