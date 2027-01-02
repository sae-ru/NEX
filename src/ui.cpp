#include "nex/ui.h"
#include "nex/language.h"
#include "nex_json.h"
#include "third_party/json.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <random>
#include <regex>
#include <set>
#include <sstream>

namespace nex {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

void require(bool ok, const std::string &message) {
  if (!ok)
    throw Error("E_UI_GENERATE", message);
}

Json manifest(const fs::path &path) {
  require(!fs::is_symlink(path) && fs::is_regular_file(path) && fs::file_size(path) <= 65536,
          "expected a local manifest up to 64 KiB");
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), {}};
  require(file && text.find('\0') == std::string::npos, "cannot read UI manifest");
  nexrt::validateJSONText(text);
  return Json::parse(text);
}

void fields(const Json &value, const std::set<std::string> &allowed) {
  require(value.is_object(), "expected UI object");
  for (const auto &[key, field] : value.items())
    require(allowed.contains(key), "unexpected UI manifest field");
}

std::string join(const std::vector<std::string> &items, const std::string &separator = ", ") {
  std::string result;
  for (const auto &s : items) {
    if (!result.empty())
      result += separator;
    result += s;
  }
  return result;
}

struct Generator {
  Json packages;
  std::set<std::string> names;
  std::ostringstream nex, ts;

  explicit Generator(const fs::path &kit) : packages(manifest(kit / "web/npm.json")) {
    nex << "module ui_bindings;\nimport \"std/web.nex\" as web;\n";
    ts << "import type { BrowserBindingProps } from \"../binding-contract.ts\";\n";
  }

  void dependencies(const Json &extra) {
    static const std::regex package(R"((@[a-z0-9-]+/)?[a-z0-9][a-z0-9._-]*)");
    static const std::regex version(R"((0|[1-9][0-9]*)(\.(0|[1-9][0-9]*)){2})");
    auto &deps = packages.at("dependencies");
    require(extra.is_object() && extra.size() <= 32, "invalid dependencies");
    for (const auto &[key, pin] : extra.items()) {
      require(key.size() <= 214 && std::regex_match(key, package) && key.find("..") == std::string::npos &&
                  !deps.contains(key) && pin.is_string() && pin.get_ref<const std::string &>().size() <= 48 &&
                  std::regex_match(pin.get<std::string>(), version),
              "dependencies require exact versions and unique names");
      deps[key] = pin;
    }
  }

  void widget(const Json &item) {
    static const std::regex namePattern("[a-z][a-z0-9_]{0,30}");
    static const std::regex identifier("[A-Za-z][A-Za-z0-9]{0,50}");
    static const std::regex eventName("on[A-Z][A-Za-z0-9]{0,30}");
    static const std::set<std::string> keywords = {
        "module", "import", "as",   "pub",   "fn",     "test",     "server", "client", "shared",
        "struct", "enum",   "if",   "else",  "return", "for",      "while",  "in",     "let",
        "var",    "match",  "true", "false", "break",  "continue", "throw",  "try",    "catch"};
    static const std::set<std::string> reserved = {"style",       "dangerouslysetinnerhtml",
                                                   "innerhtml",   "ref",
                                                   "key",         "children",
                                                   "constructor", "prototype",
                                                   "srcdoc",      "src",
                                                   "href",        "action",
                                                   "formaction"};
    fields(item, {"name", "package", "export", "props", "events", "children"});
    const auto name = item.at("name").get<std::string>();
    const auto package = item.at("package").get<std::string>();
    const auto symbol = item.at("export").get<std::string>();
    require(std::regex_match(name, namePattern) && !keywords.contains(name) && !name.ends_with('_') &&
                names.insert(name).second,
            "invalid or repeated widget name");
    require(packages.at("dependencies").contains(package) && std::regex_match(symbol, identifier) &&
                symbol != "default",
            "expected a pinned package and named export");
    const auto props = item.value("props", Json::object()), events = item.value("events", Json::object());
    require(props.is_object() && props.size() <= 24 && events.is_object() && events.size() <= 16,
            "component limits");
    std::string suffix = name;
    std::replace(suffix.begin(), suffix.end(), '_', '-');
    const auto tag = "binding-gen-" + suffix, index = std::to_string(names.size() - 1);
    const auto component = "Imported" + index, adapter = "Widget" + index;
    ts << "import { " << symbol << " as " << component << " } from \"" << package << "\";\n"
       << "export function " << adapter << "({attributes,emit,children}: BrowserBindingProps) {\n";
    std::vector<std::string> args, attributes, jsx, callbacks, signals;
    auto lower = [](std::string key) {
      for (auto &c : key)
        if (c >= 'A' && c <= 'Z')
          c += 'a' - 'A';
      return key;
    };
    for (const auto &[key, kind] : props.items()) {
      require(std::regex_match(key, identifier) && !reserved.contains(lower(key)) &&
                  !lower(key).starts_with("on"),
              "unsupported React prop");
      require(kind == "str" || kind == "bool" || kind == "i64", "unsupported property type");
      const auto wire = "p" + std::to_string(attributes.size()), arg = "p_" + key;
      args.push_back(arg + ": " + kind.get<std::string>());
      attributes.push_back("web::attr(\"" + wire + "\", " + (kind == "str" ? arg : "str(" + arg + ")") + ")");
      ts << "  const " << wire << " = attributes." << wire << ";\n  if (";
      std::string expression = wire;
      if (kind == "i64") {
        ts << "!/^(-?[1-9][0-9]*|0)$/.test(" << wire << ") || !Number.isSafeInteger(Number(" << wire << "))";
        expression = "Number(" + wire + ")";
      } else if (kind == "bool") {
        ts << wire << " !== \"true\" && " << wire << " !== \"false\"";
        expression += " === \"true\"";
      } else
        ts << "typeof " << wire << " !== \"string\"";
      ts << ") throw new Error(\"Invalid " << key << "\");\n";
      jsx.push_back(key + "={" + expression + "}");
    }
    for (const auto &[key, kind] : events.items()) {
      const auto signal = lower(key);
      require(std::regex_match(key, eventName) &&
                  std::find(signals.begin(), signals.end(), signal) == signals.end(),
              "invalid or repeated event");
      signals.push_back(signal);
      args.push_back("event_" + key + ": str");
      callbacks.push_back("web::on(\"" + signal + "\", event_" + key + ")");
      std::string param, value;
      if (kind == "click")
        value = "\"\"";
      else if (kind == "bool") {
        param = "v: boolean";
        value = "String(v)";
      } else if (kind == "str") {
        param = "v: string";
        value = "v";
      } else if (kind == "input") {
        param = "e: {target: {value: string}}";
        value = "e.target.value";
      } else
        require(false, "invalid event type");
      jsx.push_back(key + "={(" + param + ") => emit(\"" + signal + "\", " + value + ")}");
    }
    const bool children = item.value("children", false);
    if (children) {
      args.push_back("content: list<web::View>");
      jsx.push_back("children={children}");
    }
    ts << "  return <" << component << ' ' << join(jsx, " ") << " />;\n}\n";
    nex << "\npub fn " << name << "(" << join(args) << ") -> web::View {\n  return web::element(\"" << tag
        << "\", [" << join(attributes) << "], [" << join(callbacks) << "], " << (children ? "content" : "[]")
        << ");\n}\n";
    packages.at("bindings")
        .push_back({{"tag", tag}, {"source", "generated.tsx"}, {"export", adapter}, {"events", signals}});
  }
};

void writeUI(const fs::path &path, const std::string &data) {
  std::ofstream file(path, std::ios::binary);
  file << data;
  file.close();
  require(bool(file), "cannot write UI file");
}
} // namespace

int generateUI(const fs::path &kit, const std::string &source, const fs::path &output, bool report) {
  try {
    const bool starter = source == "starter" || source == "oidc";
    auto path = starter ? kit / "starter.json" : fs::path(source);
    auto spec = manifest(path);
    fields(spec, {"schema", "components", "dependencies"});
    require(spec.at("schema") == "nex.ui/1", "expected nex.ui/1");
    Generator generator(kit);
    auto deps = spec.value("dependencies", Json::object());
    generator.dependencies(deps);
    auto &items = spec.at("components");
    require(items.is_array() && !items.empty() &&
                items.size() + generator.packages.at("bindings").size() <= 32,
            "invalid component count");
    for (const auto &widget : items)
      generator.widget(widget);
    if (starter)
      generator.nex << "\npub fn uses_oidc() -> bool {\n  return " << (source == "oidc" ? "true" : "false")
                    << ";\n}\n";
    require(!fs::exists(output) && !fs::is_symlink(output), "destination must be new");
    const auto root = fs::absolute(output).parent_path();
    fs::create_directories(root);
    auto stage = root / (".nex-ui-" + std::to_string(std::random_device{}()));
    require(fs::create_directory(stage), "cannot create staging directory");
    try {
      fs::copy(kit / "web", stage / "web", fs::copy_options::recursive);
      for (auto file : {"package-lock.json", "npm-notices.txt"}) {
        if (deps.empty())
          break;
        const auto input = path.parent_path() / file;
        require(!fs::is_symlink(input) && fs::is_regular_file(input), "missing package lock or notices");
        fs::copy_file(input, stage / "web" / file, fs::copy_options::overwrite_existing);
      }
      writeUI(stage / "web/npm.json", generator.packages.dump(2) + "\n");
      writeUI(stage / "ui_bindings.nex", generator.nex.str());
      writeUI(stage / "web/bindings/generated.tsx", generator.ts.str());
      if (starter) {
        fs::copy_file(kit / "project.json", stage / "nex.json");
        for (auto file : {"main.nex", "server.nex", "provision.nex", "report.mjs", "visual.mjs"})
          fs::copy_file(kit / file, stage / file);
        if (source == "oidc") {
          fs::copy_file(kit / "oidc.example.json", stage / "oidc.example.json");
          fs::copy_file(kit / "oidc-postgres.sql", stage / "oidc-postgres.sql");
        }
      }
      require(!fs::exists(output) && !fs::is_symlink(output), "destination exists");
      fs::rename(stage, output);
    } catch (...) {
      std::error_code error;
      fs::remove_all(stage, error);
      throw;
    }
    if (report) {
      Json result = {{"ok", true},
                     {"directory", output.string()},
                     {"module", "ui_bindings.nex"},
                     {"bindings", generator.packages.at("bindings").size()},
                     {"starter", starter}};
      std::cout << result.dump() << '\n';
    } else
      std::cout << "ui_bindings.nex\n";
    return 0;
  } catch (const Error &) {
    throw;
  } catch (const std::exception &) {
    throw Error("E_UI_GENERATE", "invalid UI inputs or unwritable destination");
  }
}
} // namespace nex
