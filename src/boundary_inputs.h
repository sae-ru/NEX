#pragma once

#include "nex/verification.h"
#include "llvm/Support/ConvertUTF.h"
#include <algorithm>
#include <z3++.h>

// A collection is represented by its length and just the elements read by a
// predicate or a probe. Each leaf is a function of all enclosing indices.
// Thus x[i].n and x[j].n agree whenever i == j, even for symbolic indices.
// Unobserved cells get simple defaults when the model is materialized.
namespace nex::boundary {
using JSON = llvm::json::Value;
using Indices = std::vector<z3::expr>;
struct Stop {std::string status,message; Span span;};

struct Sym {
  z3::expr value; // scalar, length, or an unused placeholder for a record
  Type type;
  // States and obligation snapshots share immutable aggregates. A local
  // such as [previous, previous] must not duplicate an entire subtree.
  struct Data {
    std::string path;
    Indices indices;
    std::vector<Sym> parts;
  };
  std::shared_ptr<const Data> data;
  Sym(z3::expr value, Type type) : value(std::move(value)), type(std::move(type)) {}
  Sym(z3::expr value, Type type, std::vector<Sym> parts) : Sym(std::move(value), std::move(type)) {
    data = std::make_shared<Data>(Data{{}, {}, std::move(parts)});
  }
  const std::vector<Sym> &parts() const { return data->parts; }
};

inline bool supported(const Type &t) {
  return t == Type::I64 || t == Type::Bool || t == Type::Str ||
         t.kind == Type::List || t.kind == Type::Record;
}

class Inputs {
  const Program &p;
  z3::context &ctx;
  struct Leaf {std::string path; Indices indices; z3::expr term;};
  std::vector<Leaf> leaves;
  std::set<unsigned> registered;
  size_t fields = 0, comparisons = 0, literalScalars = 0;
  using Key = std::pair<std::string, std::vector<int64_t>>;
  using Cells = std::map<Key, int64_t>;

  void validate(const Type &t, Span at, unsigned depth) {
    if (depth > boundaryMaxDepth || ++fields > 256)
      throw Error("E_CONTRACT", "boundary input type exceeds the nesting or field limit", at);
    if (t.kind == Type::List) return validate(*t.element, at, depth + 1);
    if (t.kind == Type::Record) {
      const auto &s = p.structure(t.name);
      if (!s.enumeration && !s.opaqueResource) {
        for (const auto &f : s.fields) validate(f.type, at, depth + 1);
        return;
      }
    } else if (supported(t)) return;
    throw Error("E_CONTRACT", "unsupported boundary input type " + typeName(t) +
      " (expected i64, bool, str, a list or a concrete structure)", at);
  }

  Sym project(const Type &t, const std::string &path, const Indices &indices, bool character = false) {
    if (t.kind == Type::Record) {
      std::vector<Sym> parts;
      for (const auto &field : p.structure(t.name).fields)
        parts.push_back(project(field.type, path + "." + field.name, indices));
      return {ctx.int_val(0), t, std::move(parts)};
    }
    auto sort = t == Type::Bool ? ctx.bool_sort() : ctx.int_sort();
    z3::expr term(ctx);
    if (indices.empty()) term = ctx.constant(path.c_str(), sort);
    else {
      z3::sort_vector domain(ctx);
      z3::expr_vector args(ctx);
      for (const auto &i : indices) {domain.push_back(ctx.int_sort()); args.push_back(i);}
      term = ctx.function(path.c_str(), domain, sort)(args);
    }
    if (registered.insert(term.id()).second) {
      if (leaves.size() >= 8192)
        throw Stop{"unknown", "boundary projection budget exceeded", {}};
      leaves.push_back({path, indices, term});
      if (character)
        constraints.push_back(term >= 0 && term <= 0x10FFFF && (term < 0xD800 || term > 0xDFFF));
      else if (t == Type::I64)
        constraints.push_back(term >= ctx.int_val(INT64_MIN) && term <= ctx.int_val(INT64_MAX));
      else if (t != Type::Bool)
        constraints.push_back(term >= 0 && term <= (t == Type::Str ? boundaryMaxString : boundaryMaxList));
    }
    Sym result(term, t);
    if (t == Type::Str || t.kind == Type::List)
      result.data = std::make_shared<Sym::Data>(Sym::Data{path, indices, {}});
    return result;
  }

  JSON materialize(const Type &t, Key &key, const Cells &cells, size_t &remaining) const {
    if (!remaining) throw Stop{"unknown", "boundary input value budget exceeded", {}};
    --remaining;
    if (t.kind == Type::Record) {
      llvm::json::Object record;
      for (const auto &field : p.structure(t.name).fields) {
        auto size = key.first.size();
        key.first += "." + field.name;
        record[field.name] = materialize(field.type, key, cells, remaining);
        key.first.resize(size);
      }
      return record;
    }
    auto it = cells.find(key);
    int64_t value = it == cells.end() ? 0 : it->second;
    if (t == Type::I64) return std::to_string(value);
    if (t == Type::Bool) return value != 0;
    key.first += "[]";
    key.second.push_back(0);
    std::string text;
    llvm::json::Array list;
    for (int64_t index = 0; index < value; ++index) {
      key.second.back() = index;
      if (t == Type::Str) {
        auto item = cells.find(key);
        char bytes[4], *end = bytes;
        if (!llvm::ConvertCodePointToUTF8(item == cells.end() ? 'a' : unsigned(item->second), end))
          throw Error("E_INTERNAL", "invalid Unicode model value");
        text.append(bytes, end);
      } else list.push_back(materialize(*t.element, key, cells, remaining));
    }
    key.first.resize(key.first.size()-2);
    key.second.pop_back();
    return t == Type::Str ? JSON(std::move(text)) : JSON(std::move(list));
  }

public:
  z3::expr_vector constraints;
  Inputs(const Program &p, z3::context &ctx) : p(p), ctx(ctx), constraints(ctx) {}

  Sym parameter(const Param &param) {
    validate(param.type, param.span, 0);
    return project(param.type, "input." + param.name, {});
  }

  Sym text(const std::string &s, Span at) {
    std::vector<Sym> parts;
    auto ptr = reinterpret_cast<const llvm::UTF8 *>(s.data());
    const auto *end = ptr + s.size();
    while (ptr < end) {
      llvm::UTF32 cp;
      if (llvm::convertUTF8Sequence(&ptr, end, &cp, llvm::strictConversion) != llvm::conversionOK)
        throw Error("E_INTERNAL", "invalid checked string literal", at);
      if (parts.size() >= boundaryMaxString || ++literalScalars > 65536)
        throw Stop{"unsupported", "string literal exceeds the boundary generation limit", at};
      parts.emplace_back(ctx.int_val(cp), Type::I64);
    }
    auto length = ctx.int_val(unsigned(parts.size()));
    return {length, Type::Str, std::move(parts)};
  }

  // The caller establishes bounds. For strings the projected element is a
  // scalar code point; the language-level index operation wraps it as str.
  Sym element(const Sym &base, const z3::expr &index) {
    if (base.data->path.empty()) {
      int64_t n = 0;
      if (!index.simplify().is_numeral_i64(n) || n < 0 || size_t(n) >= base.parts().size())
        throw Stop{"unsupported", "literal indexing requires a valid constant index", {}};
      return base.parts()[size_t(n)];
    }
    auto indices = base.data->indices;
    indices.push_back(index);
    return project(base.type == Type::Str ? Type(Type::I64) : *base.type.element,
                   base.data->path + "[]", indices, base.type == Type::Str);
  }

  // Probe duplicates and distinct neighbours even when the default value
  // (e.g. an empty label in a record) would stop a consumer at the first row.
  z3::expr small(const Sym &s, bool alternate) {
    if (s.type == Type::Bool) return s.value == ctx.bool_val(alternate);
    if (s.type == Type::I64) return s.value == (alternate ? 1 : 0);
    if (s.type.kind == Type::Record) {
      auto test = ctx.bool_val(true);
      for (const auto &field : s.parts()) test = test && small(field, alternate);
      return test;
    }
    auto first = element(s, ctx.int_val(0));
    return s.value == 1 && (s.type == Type::Str ? first.value == (alternate ? 'b' : 'a')
                                             : small(first, alternate));
  }

  z3::expr equal(const Sym &a, const Sym &b, Span at) {
    if (++comparisons > 50000) throw Stop{"unknown", "boundary comparison budget exceeded", at};
    if (a.data && a.data == b.data) return ctx.bool_val(true);
    if (a.type.kind == Type::Record) {
      auto result = ctx.bool_val(true);
      for (size_t i = 0; i < a.parts().size(); ++i)
        result = result && equal(a.parts()[i], b.parts().at(i), at);
      return result;
    }
    if (a.type.kind != Type::List && a.type != Type::Str) return a.value == b.value;
    if (!a.data->path.empty() && !b.data->path.empty()) {
      if (z3::eq(a.value, b.value)) return ctx.bool_val(true);
      throw Stop{"unsupported", "collection equality requires one literal operand", at};
    }
    const auto &literal = a.data->path.empty() ? a : b;
    const auto &other = a.data->path.empty() ? b : a;
    if (other.data->path.empty() && other.parts().size() != literal.parts().size()) return ctx.bool_val(false);
    auto result = a.value == b.value;
    for (size_t i = 0; i < literal.parts().size(); ++i)
      result = result && equal(literal.parts()[i], element(other, ctx.int_val(unsigned(i))), at);
    return result;
  }

  JSON values(const Function &f, const z3::model &model) const {
    Cells cells;
    for (const auto &leaf : leaves) {
      Key key{leaf.path, {}};
      for (const auto &index : leaf.indices) {
        int64_t n;
        if (!model.eval(index, true).is_numeral_i64(n) || n < 0 || n >= std::max(boundaryMaxString, boundaryMaxList))
          break; // an out-of-bounds access on a skipped path
        key.second.push_back(n);
      }
      if (key.second.size() != leaf.indices.size()) continue;
      auto v = model.eval(leaf.term, true);
      cells.emplace(std::move(key), v.is_bool() ? int64_t(v.is_true()) : v.get_numeral_int64());
    }
    llvm::json::Object row;
    size_t remaining = boundaryMaxNodes;
    for (const auto &param : f.params) {
      Key key{"input." + param.name, {}};
      row[param.name] = materialize(param.type, key, cells, remaining);
    }
    return row;
  }
};
} // namespace nex::boundary
