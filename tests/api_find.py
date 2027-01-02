"""Check the shipped API search results and execute their maintained examples."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

RESOURCES = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(RESOURCES / "tools"))
from nex_dep import transport_package


def invoke(nex, cwd, *args, environment=None, success=True):
    result = subprocess.run([nex, *args, "--json"], cwd=cwd, check=False, text=True,
                            capture_output=True, timeout=120, env=environment)
    assert (result.returncode == 0) == success, (args, result.stdout, result.stderr)
    return json.loads(result.stdout)


def manifest(root, language="0.30", libraries=None):
    data = {"schema": "nex.project/1", "entry": "demo.nex", "language": language, "strict_results": True}
    if libraries:
        data["libraries"] = libraries
    (root / "nex.json").write_text(json.dumps(data), encoding="utf-8")


def check_examples(nex, root, interpreter):
    examples = json.loads((RESOURCES / "llm/api-recipes.json").read_text(encoding="utf-8"))["recipes"]
    executed = 0
    for index, recipe in enumerate(examples):
        case = root / str(index)
        case.mkdir()
        libraries = {}
        if recipe.get("package"):
            name, version = recipe["package"].split("@")
            payload = (RESOURCES / "registry" / name / (version + ".json")).read_bytes()
            _, _, files = transport_package(payload, name, version)
            libraries[name] = "vendor/" + name
            for relative, content in files.items():
                path = case / libraries[name] / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content)
        manifest(case, libraries=libraries)
        (case / "demo.nex").write_text(recipe["source"], encoding="utf-8")
        for path, content in recipe.get("files", {}).items():
            (case / path).write_text(content, encoding="utf-8")
        environment = dict(os.environ)
        for name, value in recipe.get("environment", {}).items():
            environment[name] = value.replace("{project}", str(case))
        if recipe.get("requires_postgresql") and not environment.get("NEX_POSTGRES_DSN"):
            assert invoke(nex, case, "check", environment=environment)["ok"]
        else:
            flags = ["--interpreter-only"] if interpreter else []
            result = invoke(nex, case, "test", *flags, environment=environment)
            assert result["ok"] and result["tests"], (recipe["title"], result)
            executed += 1
    return len(examples), executed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nex", type=Path)
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    nex = args.nex.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="nex-api-find-") as folder:
        scratch = Path(folder).resolve()
        # A configured TEMP may live inside a legacy checkout on the Windows stand.
        # Keep the project-free discovery cases independent from any parent manifest.
        if any((parent / "nex.json").is_file() for parent in scratch.parents):
            manifest(scratch)
            (scratch / "demo.nex").write_text("module scratch;\n", encoding="utf8")
        root = scratch / "case"
        root.mkdir()
        for query, symbol in (("Ant Design таблица", "std::ui::table"), ("React форма", "std::ui::form"),
                              ("i18n", "std::i18n::translate"), ("offline queue", "std::ui::outbox"),
                              ("Keycloak", "nex ui oidc"), ("React", "nex ui starter"),
                              ("PostGIS", "std::geo::point"), ("MapLibre", "std::ui::map_view")):
            top = invoke(nex, root, "find", query, "--limit", "1")["results"][0]
            assert top["declarations"][0]["symbol"] == symbol, top
        result = invoke(nex, root, "find", "прочитать CSV и разобрать целое число")
        assert result["schema"] == "nex.find/1" and result["language"] == "0.30", result
        assert {name for row in result["results"] for name in row["imports"]} == {"std/csv.nex", "std/decimal.nex"}, result
        exact = invoke(nex, root, "find", "preserve exact trailing zero fractional timestamp precision format utc ISO 8601", "--limit", "1")["results"]
        assert len(exact) == 1 and exact[0]["example"]["argv"] == ["nex", "test", "demo.nex"], exact
        assert exact[0]["imports"] == ["std/time_format.nex"], exact
        assert any("normalize_iso8601_utc" in item["signature"] for item in exact[0]["declarations"]), exact
        assert ".1200Z" in exact[0]["example"]["source"], exact
        for query, symbol in [
            ("write the entire text to a file", "file_write_text"),
            ("сохранить текст в файл", "file_write_text"),
            ("postgresql listen notify", "std::sql::postgres_listen"),
            ("websocket push", "std::http::websocket_publish"),
            ("http cancel operation", "std::http::cancel_operation"),
            ("http api headers", "std::http::header_values"),
            ("json dumps", "std::json::dumps"),
            ("read text from a file", "file_read_text"),
            ("прочитать текст из файла", "file_read_text"),
            ("write csv", "std::csv::write_row"),
            ("group by", "std::map::put"),
            ("sum the amounts in a list", "std::lists::fold"),
        ]:
            card = invoke(nex, root, "find", query, "--limit", "1")["results"][0]
            assert symbol in {row["symbol"] for row in card["declarations"]}, (query, card)
        for query in ("frames_at_jpeg", "извлечь кадры из видео в JPEG", "video frames at jpeg"):
            video = invoke(nex, root, "find", query, "--limit", "1")["results"][0]
            assert video["title"] == "tensor::frames_at_jpeg" and video["imports"] == ["./tensor.nex"], video
            assert video["example"]["source"] == (RESOURCES/"tools/tensor/video_example.nex").read_text()
        package = invoke(nex, root, "find", "persistent background job queue", "--limit", "1")["results"][0]
        assert package["package"]["id"] == "workboard_jobs@0.1.0"
        assert "workboard_jobs/queue.nex" in package["imports"]
        assert not (root / "nex.json").exists() and not (root / "vendor").exists()
        described = invoke(nex, root, "find", "zip", "--limit", "1")["results"]
        assert described[0]["imports"] == ["std/archive.nex"], described
        for query, title in (("ranges.zip", "std::ranges::zip"),
                             ("zip lists", "std::ranges::zip"),
                             ("HarmonyOS HAP", "mobile_project.py --platform harmonyos"),
                             ("mobile camera", "std::mobile::photo"),
                             ("mobile GPS", "std::mobile::location"),
                             ("mobile GPU", "std::mobile::gpu_affine"),
                             ("Xiaomi HyperOS", "mobile_project.py --platform hyperos"),
                             ("Android WebView", "mobile_project.py --platform android"),
                             ("parse_radix_i64", "std::numeric::parse_radix_i64")):
            found = invoke(nex, root, "find", query, "--limit", "1")["results"]
            assert found and found[0]["title"] == title, (query, found)
            if query == "HarmonyOS HAP":
                assert "--build-hap [--run-hap HDC_TARGET]" in found[0]["declarations"][0]["signature"]
        assert not invoke(nex, root, "find", "zxqv nonexistent")["results"]
        assert not invoke(nex, root, "find", "UTC", "--limit", "5", success=False)["ok"]
        denied = scratch / "denied"
        denied.mkdir()
        manifest(denied)
        for realm, effects, code in (("server", "", "E_EFFECT"), ("client", " !{io}", "E_REALM")):
            (denied / "demo.nex").write_text(
                'module denied; import "std/http.nex" as http; ' +
                realm + ' fn check_flag() -> result<bool>' + effects +
                ' { return http::operation_cancelled(); }', encoding="utf8")
            assert invoke(nex, denied, "check", success=False)["code"] == code
        manifest(root, "0.28")
        assert invoke(nex, root, "find", "UTC", success=False)["code"] == "E_LANGUAGE_VERSION"
        manifest(root, "0.30")
        (root / "demo.nex").write_text("module demo; pub fn crate_tariff() -> i64 { return 42; }", encoding="utf8")
        local = invoke(nex, root, "find", "crate tariff")["results"]
        assert local[0]["scope"] == "project" and "crate_tariff" in local[0]["declarations"][0]["signature"], local
        assert invoke(nex, root, "find", "UTC")["results"]
        assert invoke(nex, root, "find", "UTC", "--language-version", "0.30")["results"]
        vendor = root / "vendor" / "sample"
        vendor.mkdir(parents=True)
        (vendor / "units.nex").write_text(
            'module sample::units; pub fn warehouse_crates() -> i64 { return 8; }', encoding="utf8")
        manifest(root, libraries={"sample": "vendor/sample"})
        (root / "demo.nex").write_text(
            'module demo; import "sample/units.nex" as units; pub fn count()->i64{return units::warehouse_crates();}',
            encoding="utf8")
        imported = invoke(nex, root, "find", "warehouse crates", "--limit", "1")["results"]
        assert imported[0]["scope"] == "project" and imported[0]["imports"] == ["sample/units.nex"], imported
        (root / "demo.nex").write_text("invalid project source", encoding="utf8")
        manifest(root, "0.30")
        fallback = invoke(nex, root, "find", "UTC")
        assert fallback["project_api"] == "unavailable" and fallback["results"], fallback
        assert not (root / ".nex").exists()
        total, executed = check_examples(nex, root, not args.native)
        print(json.dumps({"ok": True, "examples_checked": total, "examples_executed": executed,
                          "native": args.native}))


if __name__ == "__main__":
    main()
