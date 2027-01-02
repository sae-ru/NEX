"""Print the requested NEX API shapes from the selected SDK in one tool call."""
import argparse
import functools
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys


WEB_FIELDS = {
    "browser_bindings",
    "browser_bindings.ui",
    "browser_bindings.ui.oidc",
    "http_file_handlers",
    "http_file_handlers.durable_jobs",
    "http_file_handlers.realtime",
}


def sdk_json(executable, *args):
    proc = subprocess.run([executable, *args, "--json"], capture_output=True,
                          encoding="utf-8", timeout=30)
    if proc.returncode:
        raise ValueError(f"nex {' '.join(args)} failed: {(proc.stderr or proc.stdout).strip()[:300]}")
    return json.loads(proc.stdout)


def type_text(text, namespace):
    # The published API numbers generic type variables by declaration order.
    return re.sub(r"\$(\d+)", r"T\1", text.replace(namespace + "::", ""))


def declaration(name, item, namespace):
    if "signature" in item:
        return item["signature"]
    slots = []
    for index, slot in enumerate(item["generics"]):
        label = f"T{index}"
        if slot["arity"]:
            label += "<" + ",".join("_" for _ in range(slot["arity"])) + ">"
        if slot["bounds"]:
            label += ": " + " + ".join(slot["bounds"])
        if "default" in slot:
            label += " = " + slot["default"]
        slots.append(label)
    head = name + ("<" + ", ".join(slots) + ">" if slots else "")
    if "parameters" in item:
        realm = item["realm"] + " " if item["realm"] != "shared" else ""
        effects = " !{" + ",".join(item["effects"]) + "}" if item["effects"] else ""
        shape = realm + head + "(" + ", ".join(item["parameters"]) + ") -> " + item["result"] + effects
    elif "fields" in item:
        shape = head + " { " + "; ".join(k + ": " + t for k, t in item["fields"]) + " }"
    else:
        shape = head + " " + json.dumps({k: v for k, v in item.items() if k != "generics"}, ensure_ascii=False)
    return type_text(shape, namespace)


def published_modules(doctor, project):
    manifest = doctor.get("sdk_manifest")
    if manifest:
        resources = Path(manifest).parent
    elif doctor.get("runtime") and Path(doctor["runtime"]).is_absolute():
        # Source builds report the selected resource tree through runtime/runtime.cpp.
        resources = Path(doctor["runtime"]).parent.parent
    else:
        return {}
    path = resources / "llm" / f"stdlib-public-api-{doctor['version']}.json"
    if not path.is_file():
        return {}
    contract = json.loads(path.read_text(encoding="utf-8"))
    if contract.get("schema") != "nex.stdlib-public-api/1":
        return {}
    language = project.get("language")
    if language and language != contract["project_language"]:
        return {}
    return contract["modules"]


def documented_module(executable, project, namespace):
    """Read one checked module when the SDK has no matching API snapshot."""
    try:
        docs = sdk_json(executable, "doc", "--kind", "stdlib", "--symbol", namespace)
    except ValueError:
        # Older compilers can advertise exports without supporting stdlib docs.
        return None
    if (docs.get("schema") != "nex.documentation/1" or docs.get("kind") != "stdlib"
            or not docs.get("ok") or project.get("language") not in (None, docs.get("language"))):
        return None
    for module in docs["modules"]:
        if module["name"] != namespace:
            continue
        functions, types = {}, {}
        for decl in module["declarations"]:
            name = decl["name"].removeprefix(namespace + "::")
            if decl["kind"] == "function":
                functions[name] = dict(signature=decl["signature"], realm=decl["realm"],
                                       effects=decl["effects"], result=decl["returns"],
                                       parameters=[p["type"] for p in decl["parameters"]])
            else:
                signature = decl["signature"]
                prefix = "$" + decl["name"] + "::"
                members = [m["signature"].replace(prefix, "").replace(namespace + "::", "")
                           for m in decl.get("members", [])]
                if members:
                    signature += " { " + "; ".join(members) + " }"
                types[name] = {"signature": signature}
        return {"functions": functions, "types": types}
    return None


def show_entry(project):
    entry = project.get("entry")
    if not entry:
        print("No entry in nex.json here. For a new application use nex init PATH.")
        return
    if not isinstance(entry, str):
        raise ValueError("nex.json entry must be a path string")
    print(f"Project language {project.get('language', 'SDK default')} | entry {entry}")
    path = Path(entry).resolve()
    if Path.cwd() not in path.parents or not path.is_file():
        print("The entry is outside this directory or unavailable.")
        return
    with path.open("rb") as stream:
        source = stream.read(6145)
    if len(source) > 6144:
        print("Entry exceeds 6 KiB. Use nex context with the affected symbol.")
    else:
        print(source.decode("utf-8").rstrip("\n"))


def show_launcher(executable):
    launcher = Path("run").resolve()
    if Path.cwd() not in launcher.parents or not launcher.is_file():
        print("Launch from the directory containing nex.json:", shell_command([executable, "run", "--quiet"]))
        return
    print("Project launcher: ./run")
    with launcher.open("rb") as stream:
        script = stream.read(2049)
    if len(script) <= 2048 and script.startswith(b"#!"):
        try:
            print(script.decode("utf-8").rstrip("\n"))
        except UnicodeDecodeError:
            pass


def module_lines(info, contract, member, start=False):
    namespace = info["module"]
    names = list(dict.fromkeys(member.split(","))) if member else []
    lines = [f'import "{info["import"]}" as lib_{namespace.split("::")[-1]};']
    # Some older SDKs export discovery names without the versioned signature file.
    if not contract:
        exports = {*info["functions"], *(t.partition("<")[0] for t in info.get("types", []))}
        for name in names:
            if name not in exports:
                raise ValueError(f"No advertised {namespace}::{name}")
        lines.append("SDK signatures unavailable here. Source: " + info["resource"])
        lines.append("Exports: " + ", ".join(names or info["functions"]))
        return lines
    types = contract["types"]
    functions = contract["functions"]
    if start and not member:
        # Keep returned value records. The function signatures already name the
        # collections and handles passed back to this module as receivers.
        returns = " ".join(call["result"] for call in functions.values())
        returned = set(re.findall(re.escape(namespace) + r"::(\w+)", returns))
        receivers = {call["parameters"][0].partition("<")[0] for call in functions.values() if call["parameters"]}
        types = {name: item for name, item in types.items()
                 if name in returned and namespace + "::" + name not in receivers}
    public = {**types, **functions}
    for name in names or public:
        if name not in public:
            raise ValueError(f"Unknown {namespace}::{name}. Exports: " + ", ".join(public))
        lines.append("  " + declaration(name, public[name], namespace))
    if not member or len(names) > 1:
        lines.extend(f"  {key}: {info[key]}" for key in ("ordering", "lookup", "callbacks") if key in info)
    return lines


def builtin_name(signature):
    return re.split(r"[<(]", signature, maxsplit=1)[0]


def startup_lines(requests, direct_builtins, modules, contracts, field, grants_shown):
    """Find caller requirements in the selected SDK's declarations."""
    calls = []
    hash_callbacks = False
    for module, member in requests:
        info = modules[module]
        contract = contracts.get(info["import"])
        if not contract:
            return ["Consult the module source above for its required realm and effects."]
        functions = contract["functions"]
        for name in (member.split(",") if member else functions):
            if name not in functions:  # Explicit type selector.
                continue
            call = functions[name]
            calls.append(call)
            if "hash" in info.get("callbacks", "") and any(p.startswith("fn(") for p in call["parameters"]):
                hash_callbacks = True

    effects = {effect for call in calls for effect in call["effects"]}
    realms = {call["realm"] for call in calls}
    for signature in direct_builtins:
        for match in re.findall(r"!\{([^}]+)\}", signature):
            effects.update(effect.strip() for effect in match.split(","))
        realms.update(re.findall(r"\[(server|client)\]", signature))
    effects_concrete = sorted(effect for effect in effects if effect.isidentifier())
    lines = []
    if realms <= {"server", "shared"}:
        realm = "server " if "server" in realms or "fs" in effects else ""
        annotation = " !{" + ",".join(effects_concrete) + "}" if effects_concrete else ""
        lines.append("Caller: " + realm + "fn main() -> i64" + annotation + " { return 0; }")
        if effects.difference(effects_concrete):
            lines.append("Include the effects of the callbacks you pass.")
    else:
        lines.append("Selected realms: " + ", ".join(sorted(realms)) + ". Keep calls in their declared realms.")

    shapes = list(direct_builtins)
    for call in calls:
        shapes.extend(call["parameters"])
        shapes.append(call["result"])
    types = set(re.findall(r"\b[a-zA-Z_]\w*\b", " ".join(shapes)))
    wanted = set()
    if "file" in types:
        wanted.update(("file_open_read", "file_open_write", "file_open_append", "file_flush", "file_close"))
    if "result" in types:
        wanted.update(("is_ok", "unwrap", "error_code"))
    if "bytes" in types:
        wanted.update(("utf8_bytes", "decode_utf8"))
    if types.intersection(("str", "list", "bytes")):
        wanted.add("len")
    for signature in field("builtins"):
        scalar_conversion = "str" in types and signature == "str(T) -> str"
        if signature not in direct_builtins and (builtin_name(signature) in wanted or scalar_conversion):
            lines.append("  " + signature)
    if "fs" in effects and not grants_shown:
        grant = field("file_environment")
        lines.append(f"Files: {grant['root']}=<absolute directory>, {grant['write']} for writes.")
    if hash_callbacks and "hash" in modules:
        info = modules["hash"]
        contract = contracts.get(info["import"])
        if contract and "equal" in contract["functions"]:
            choices = [member for module, member in requests if module == "hash"]
            shown = {name for member in choices for name in (member.split(",") if member else contract["functions"])}
            missing = [name for name in contract["functions"] if name not in shown]
            if missing:
                extra = module_lines(info, contract, ",".join(missing))
                lines.extend(extra[1:] if choices else extra)
            lines.append("Pass the hash function matching the key type and lib_hash::equal to the constructor.")
    return lines


def shell_command(words):
    if os.name == "nt":
        # PowerShell accepts straight and typographic single quotes as delimiters.
        quoted = ["'" + re.sub("['\u2018-\u201b]", lambda m: "'" + m[0], word) + "'" for word in words]
        return "& " + " ".join(quoted)
    return shlex.join(words)


def lookup(executable, selectors, show_project=False, start=False, sample_files=None, show_commands=True):
    @functools.lru_cache(maxsize=None)
    def field(name):
        return sdk_json(executable, "describe", "--field", name)["value"]

    manifest = Path("nex.json")
    project = json.loads(manifest.read_text(encoding="utf-8")) if manifest.is_file() else {}
    if not isinstance(project, dict):
        raise ValueError("nex.json must contain a project object")
    if show_project and not selectors:
        show_entry(project)
        if project.get("entry"):
            show_launcher(executable)
        return 0
    doctor = sdk_json(executable, "doctor")
    print("NEX SDK", doctor["version"], "| T0, T1 are generic parameters; ?0 denotes a callback effect")
    if show_project:
        show_entry(project)
    if start and show_commands:
        print(f"Entry {project.get('entry', 'from nex.json')} | project language {project.get('language', 'SDK default')}")
    if not selectors and not start:
        return 0
    modules = field("standard_library.modules")
    contracts = {}

    def contract_for(info):
        # Resolve selectors first. A full stdlib scan can outlive the prompt
        # timeout in debug builds, even when only one function is requested.
        if not contracts:
            contracts.update(published_modules(doctor, project))
        path = info["import"]
        if path not in contracts:
            contracts[path] = documented_module(executable, project, info["module"])
        return contracts[path]

    requests = []
    direct_builtins = []
    failed = False
    for selector in dict.fromkeys(selectors):
        try:
            if selector == "modules":
                lines = [", ".join(modules)]
            elif selector in WEB_FIELDS:
                lines = [selector, json.dumps(field(selector), ensure_ascii=False, separators=(",", ":"))]
            elif selector == "files":
                grant, limits = field("file_environment"), field("file_limits")
                lines = [f"Standalone file grants: {grant['root']}=<absolute directory>, {grant['write']} for writes; paths are relative.",
                         f"Whole-file byte limits: text {limits['text_bytes']}, binary {limits['binary_bytes']}."]
                signatures = [s for s in field("builtins") if s.startswith(("file_", "utf8_bytes(", "decode_utf8("))]
                lines += signatures
                direct_builtins.extend(signatures)
                if any(s.startswith("file_read(") for s in lines):
                    lines.append("For larger files use bounded chunks. Empty read at positive size means EOF. "
                                 "A write may be partial; advance by the returned count. Close each handle.")
            else:
                module, _, member = selector.partition(".")
                if module in modules:
                    info = modules[module]
                    lines = module_lines(info, contract_for(info), member, start)
                    requests.append((module, member))
                else:
                    builtin = selector.removeprefix("builtin:")
                    lines = [s for s in field("builtins") if builtin_name(s) == builtin]
                    if lines:
                        direct_builtins.extend(lines)
                    else:
                        owners = [k + "." + selector for k, m in modules.items() if selector in m["functions"]]
                        if len(owners) == 1:
                            module = owners[0].partition(".")[0]
                            info = modules[module]
                            lines = module_lines(info, contract_for(info), selector)
                            requests.append((module, selector))
                        else:
                            near = sorted({builtin_name(s) for s in field("builtins") if builtin_name(s).startswith(builtin + "_")})
                            hint = ", ".join(owners or near) or "modules: " + ", ".join(modules)
                            raise ValueError(f"No unique SDK operation '{selector}'; {hint}")
            print("\n".join(lines))
        except ValueError as error:
            print(str(error), file=sys.stderr)
            failed = True
    if start and not failed:
        print("\n".join(startup_lines(requests, direct_builtins, modules, contracts, field, "files" in selectors)))
        if not show_commands:
            return 0
        print("Launch from the directory containing nex.json:", shell_command([executable, "run", "--quiet"]))
        if sample_files and field("cli_interface").get("sample_command"):
            source, output = sample_files
            print("Check file examples from the project root with JSON pairs on stdin")
            print(shell_command([executable, "sample", "--input", source, "--output", output]))
        else:
            if sample_files:
                print("For file examples on this SDK, run the project launcher in a temporary project copy.")
            print("Check declared tests from the project root")
            print(shell_command([executable, "test", "--json"]))
    return int(failed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("selector", nargs="*", help="module, module.member[,member...], builtin name, web SDK field, files or modules")
    parser.add_argument("--nex", default="nex", help="project's compiler executable")
    view = parser.add_mutually_exclusive_group()
    view.add_argument("--project", action="store_true", help="show entry source up to 6 KiB; without selectors also show the project launcher")
    view.add_argument("--start", action="store_true", help="show a standalone caller and related SDK operations in one lookup")
    parser.add_argument("--sample", nargs=2, metavar=("INPUT", "OUTPUT"),
                        help="with --start, print the file-example command for the paths the application opens")
    args = parser.parse_args()
    if args.sample and not args.start:
        parser.error("--sample requires --start")
    if not args.selector and not (args.project or args.start):
        parser.error("supply a selector, --project or --start")
    try:
        return lookup(args.nex, args.selector, args.project, args.start, args.sample)
    except (OSError, KeyError, ValueError, subprocess.TimeoutExpired) as error:
        print(f"NEX SDK lookup: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
