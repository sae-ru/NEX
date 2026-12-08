"""Find checked NEX APIs and short, maintained examples without a network or model."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nex_dep import read_regular, transport_package

REGISTRY = "https://sae-ru.github.io/NEX/registry"
IMPORT = re.compile(r'^import "([^"]+)" as \w+;', re.MULTILINE)
STOP = frozenset("a an and by can for from i in is me my nex of on or the to using that with how need use write "
                 "как мне нужно на и в из с по для который программа функцию библиотеку сделать".split())


def words(value):
    return set(re.findall(r"[^\W_]+", value.casefold())) - STOP


def checked_json(nex, *args, cwd=None):
    result = subprocess.run([nex, *args, "--json"], cwd=cwd, capture_output=True,
                            encoding="utf-8", timeout=30)
    if result.returncode:
        raise ValueError((result.stderr or result.stdout).strip()[:220])
    return json.loads(result.stdout)


def imports_for(module):
    location = module["file"]
    if location.startswith("@std/"):
        return ["std/" + location.removeprefix("@std/")]
    if location.startswith("@pkg/"):
        return [location.removeprefix("@pkg/")]
    return ["./" + location] if location.endswith(".nex") else []


def declarations(document, scope):
    for module in document["modules"]:
        for declaration in module["declarations"]:
            if declaration["kind"] != "function":
                continue
            yield declaration["name"], {
                "imports": imports_for(module), "scope": scope,
                "signature": declaration["signature"], "symbol": declaration["name"],
                "description": declaration["doc"]["description"],
            }


def query_terms(task, terms):
    match = set()
    phrases = 0
    for term in terms:
        parts = re.findall(r"[^\W_]+\*?", term.casefold())
        matches = [{word for word in task if word.startswith(part[:-1])}
                   if part.endswith("*") else task & {part}
                   for part in parts if part not in STOP]
        if matches and all(matches):
            match.update(set.union(*matches))
            phrases += int(len(matches) > 1)
    return match, phrases


def symbols_score(text, task, name, imports, description):
    normalized = re.sub(r"[^\w]+", "::", text.strip().casefold()).strip(":")
    qualified = name.casefold()
    if normalized in (qualified, qualified.removeprefix("std::"), qualified.split("::")[-1]):
        return 100, words(name) & task
    name_words = words(name + " " + " ".join(imports)) - {"std", "nex"}
    primary = task & name_words
    secondary = (task & words(description)) - primary
    if not primary and (not secondary or len(task) > 1 and len(secondary) < 2):
        return 0, set()
    return 8 * len(primary) + min(4, len(secondary)), primary | secondary


def package_declarations(nex, recipe, registry):
    name, _, version = recipe["package"].partition("@")
    release = registry / name / (version + ".json")
    sha256, dependencies, files = transport_package(read_regular(release, 1024 * 1024), name, version)
    if dependencies:
        raise ValueError("a bundled discovery recipe requires a self-contained source package")
    with tempfile.TemporaryDirectory(prefix="nex-find-") as temporary:
        root = Path(temporary)
        vendor = root / "vendor" / name
        for relative, contents in files.items():
            target = vendor / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(contents)
        entry = root / "demo.nex"
        entry.write_text(recipe["source"], encoding="utf8")
        (root / "nex.json").write_text(json.dumps({"schema": "nex.project/1", "language": "0.30",
            "entry": entry.name, "libraries": {name: vendor.relative_to(root).as_posix()}}), encoding="utf8")
        found = dict(declarations(checked_json(nex, "doc", "--symbol", recipe["symbols"][0].rsplit("::", 1)[0], cwd=root), "registry"))
    package = {"id": recipe["package"], "sha256": sha256,
               "install_argv": ["nex", "dep", "add", recipe["package"], "--registry", REGISTRY]}
    return found, package


def recipe_card(recipe, available, package=None):
    selected = [available[symbol] for symbol in recipe["symbols"]]
    example = {"file": "demo.nex", "source": recipe["source"], "argv": ["nex", "test", "demo.nex"]}
    for key in ("environment", "files"):
        if key in recipe:
            example[key] = recipe[key]
    card = {"scope": "registry" if package else "sdk", "title": recipe["title"],
            "imports": IMPORT.findall(recipe["source"]),
            "declarations": [{"symbol": item["symbol"], "signature": item["signature"]} for item in selected],
            "example": example}
    if recipe.get("requirements"):
        card["requirements"] = recipe["requirements"]
    if package:
        card["package"] = package
    return card


def selected_cards(nex, search, language, catalogue, project, limit):
    task = words(search)
    if not task:
        return [], None
    standard = {}
    recipes = []
    if language == "0.30":
        standard = dict(declarations(checked_json(nex, "doc", "--kind", "stdlib"), "sdk"))
        builtins = checked_json(nex, "describe", "--field", "builtins")["value"]
        for signature in builtins:
            name = re.split(r"[<(]", signature, maxsplit=1)[0]
            standard.setdefault(name, {"imports": [], "scope": "sdk", "symbol": name,
                                       "signature": signature, "description": ""})
        recipes = json.loads(catalogue.read_text(encoding="utf8"))["recipes"]

    project_check = None
    project_api = {}
    if project:
        try:
            project_api = dict(declarations(checked_json(nex, "doc", "--include-packages", cwd=project), "project"))
            project_check = "checked"
        except (ValueError, subprocess.TimeoutExpired):
            project_check = "unavailable"

    candidates = []
    for recipe in recipes:
        hits, phrases = query_terms(task, recipe["terms"])
        exact = max((symbols_score(search, task, name, [], "")[0] for name in recipe["symbols"]), default=0)
        if hits or exact == 100:
            candidates.append((15 * len(hits) + 10 * phrases + (101 if exact == 100 else 0),
                               recipe["title"], hits, recipe, None))
    for name, declaration in {**project_api, **standard}.items():
        score, hits = symbols_score(search, task, name, declaration["imports"], declaration["description"])
        if score:
            candidates.append((score, name, hits, None, declaration))
    candidates.sort(key=lambda item: (-item[0], item[1]))

    results = []
    covered = set()
    symbols = set()
    for score, title, hits, recipe, declaration in candidates:
        if len(results) == limit:
            break
        if results and (score < 8 or (hits and hits <= covered)):
            continue
        if recipe:
            if symbols.intersection(recipe["symbols"]):
                continue
            if recipe.get("package"):
                available, package = package_declarations(nex, recipe, catalogue.parent.parent / "registry")
            else:
                available, package = standard, None
            card = recipe_card(recipe, available, package)
        else:
            if declaration["symbol"] in symbols:
                continue
            card = {"scope": declaration["scope"], "title": title, "imports": declaration["imports"],
                    "declarations": [{"symbol": declaration["symbol"], "signature": declaration["signature"]}],
                    "example": None}
            if declaration["description"]:
                card["description"] = declaration["description"][:360]
        results.append(card)
        symbols.update(row["symbol"] for row in card["declarations"])
        covered.update(hits)
    return results, project_check


def render(report):
    if not report["results"]:
        if report["language"] != "0.30":
            return "No matching checked project API. Bundled examples target language 0.30."
        return "No matching NEX API. Try a format, operation, or qualified function name."
    sections = []
    for item in report["results"]:
        example = item["example"]
        lines = [item["title"] + " [" + item["scope"] + "]"]
        if item.get("package"):
            lines.append("Install: " + " ".join(item["package"]["install_argv"]))
        if item["imports"]:
            lines.append("Import: " + ", ".join(item["imports"]))
        lines.extend(row["signature"] for row in item["declarations"])
        if item.get("description"):
            lines.append(item["description"])
        if item.get("requirements"):
            lines.append(item["requirements"])
        if example:
            lines.extend(["demo.nex", example["source"].rstrip()])
            if example.get("files"):
                lines.append("Fixtures: " + json.dumps(example["files"], ensure_ascii=False))
            if example.get("environment"):
                lines.append("Environment: " + ", ".join(key + "=" + value for key, value in example["environment"].items()))
            lines.append("Check: " + " ".join(example["argv"]))
        else:
            lines.append("No maintained runnable example for this match.")
        sections.append("\n".join(lines))
    return "\n\n".join(sections)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nex", required=True)
    parser.add_argument("--catalogue", required=True, type=Path)
    parser.add_argument("--language", required=True)
    parser.add_argument("--project", type=Path)
    parser.add_argument("--limit", type=int, default=2)
    parser.add_argument("--task", required=True)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        if not args.task.strip() or len(args.task.encode("utf8")) > 1024 or not 1 <= args.limit <= 4:
            raise ValueError("find requires a nonempty task up to 1024 bytes and --limit 1..4")
        results, project = selected_cards(args.nex, args.task, args.language, args.catalogue, args.project, args.limit)
        report = {"schema": "nex.find/1", "ok": True, "language": args.language,
                  "project_api": project, "results": results}
        print(json.dumps(report, ensure_ascii=False) if args.json else render(report))
        return 0
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
        message = str(error)[:300]
        if args.json:
            print(json.dumps({"ok": False, "code": "E_FIND", "message": message}, ensure_ascii=False))
        else:
            print("NEX API search: " + message, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
