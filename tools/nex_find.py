"""Find checked NEX APIs locally or with an explicitly selected HTTPS registry."""
import argparse
import json
from pathlib import Path
import os
import shlex
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nex_dep import (DIGEST, MAX_BYTES, NAME, VERSION, document, host_platform, identity,
                     host_catalogue, native_grant, native_sample, package, read_regular,
                     registry_fetch, registry_root, registry_package, require, transport_package)
from nex_registry import INDEX_LIMIT

REGISTRY = "https://sae-ru.github.io/NEX/registry"
IMPORT = re.compile(r'^import "([^"]+)" as \w+;', re.MULTILINE)
STOP = frozenset("a an and by can for from i in is me my nex of on or the to using that with how need use "
                 "как мне нужно на и в из с по для который программа функцию библиотеку сделать".split())


def words(value):
    return set(re.findall(r"[^\W_]+", value.casefold())) - STOP


def search_terms(value):
    # Keep operation words. Dropping "write" causes a tie with file_read_text.
    task = words(value)
    aliases = {"save": "write", "saving": "write", "writing": "write",
               "reading": "read", "load": "read", "записать": "write",
               "сохранить": "write", "запись": "write", "прочитать": "read",
               "читать": "read", "чтение": "read", "файл": "file",
               "файла": "file", "файле": "file", "текст": "text",
               "строку": "string", "байты": "bytes", "скачать": "get", "загрузить": "put",
               "отправить": "publish", "удалить": "remove", "диапазон": "range",
               "получить": "get", "download": "get", "upload": "put",
               "сжать": "compress", "распаковать": "decompress", "разжать": "decompress",
               "закодировать": "encode", "декодировать": "decode", "страниц": "pages"}
    task.update(aliases[w] for w in tuple(task) if w in aliases)
    if task & {"webp", "png", "jpeg", "jpg"}:
        if task & {"write", "создать", "create", "кодировать"}:
            task.add("encode")
        if task & {"read", "открыть", "open"}:
            task.add("decode")
    # "group by" is an operation, not a match for "process group".
    if re.search(r"\bgroup[\s_-]+by\b", value.casefold()):
        task.add("by")
    return task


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
                   for part in parts if part not in STOP or part == "by"]
        if matches and all(matches):
            match.update(set.union(*matches))
            phrases += int(len(matches) > 1)
    return match, phrases


def symbols_score(text, task, name, imports, description):
    normalized = re.sub(r"[^\w]+", "::", text.strip().casefold()).strip(":")
    qualified = name.casefold()
    # Preserve the common archive query. "ranges.zip" and "zip lists"
    # still select the paired-iteration operation.
    if normalized == "zip" and qualified == "std::archive::pack":
        return 101, {"zip"}
    if (qualified == "std::ranges::zip" and "zip" in task and "exact" not in task
            and task & {"list", "lists", "ranges", "списки", "списков", "списка"}):
        return 100, task & {"zip", "list", "lists", "ranges", "списки", "списков", "списка"}
    if normalized in (qualified, qualified.removeprefix("std::"), qualified.split("::")[-1]):
        return 100, words(name) & task
    name_words = words(name + " " + " ".join(imports)) - {"std", "nex"}
    directions = {"read", "write"}
    if (task & directions and name_words & directions
            and not task & name_words & directions):
        return 0, set()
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
               "install_argv": ["nex", "dep", "add", recipe["package"], "--sha256", sha256, "--registry", REGISTRY]}
    return found, package



def remote_packages(registry, task, search, available, include):
    index = document(registry_fetch(registry + "/index.json", INDEX_LIMIT))
    rows = index.get("releases")
    require(index.get("schema") == "nex.registry-index/1" and isinstance(rows, list)
            and len(rows) <= 4096, "invalid registry index")
    by_key, candidates = {}, []
    for row in rows:
        require(isinstance(row, dict), "invalid registry row")
        name, version = row.get("name"), row.get("version")
        identity(name, version)
        key = name, version
        require(key not in by_key and isinstance(row.get("sha256"), str) and DIGEST.fullmatch(row["sha256"]),
                "duplicate or invalid indexed release")
        if row.get("platform") is not None and row["platform"] != host_platform():
            continue
        by_key[key] = row
        require(all(isinstance(row.get(k), list) and all(isinstance(s, str) for s in row[k])
                    for k in ("keywords", "symbols")), "invalid registry search hints")
        if "@" in search and search.strip() != f"{name}@{version}":
            continue
        hits = words(name) & task
        keywords, _ = query_terms(task, row["keywords"])
        operations = words(" ".join(row["symbols"])) & task
        score = 4 * len(hits | keywords) + len(operations)
        if score:
            candidates.append((-score, key))

    # Resolve only matching releases and their exact dependency closure.
    visiting = set()
    fetched = 0

    def get(key):
        nonlocal fetched
        if key in available:
            return
        require(key in by_key and key not in visiting, "missing or cyclic dependency in registry index")
        require(fetched < 16, "remote search reached 16 releases, narrow your query")
        visiting.add(key)
        fetched += 1
        release = registry_package(registry, *key)
        require(release[0] == by_key[key]["sha256"], "registry release does not match index SHA-256")
        for dep in release[1].items():
            get(dep)
        visiting.remove(key)
        include(*key, release, False, registry)

    for _, key in sorted(candidates)[:4]:
        get(key)


def indexed_packages(registries, project, task, search):
    """Build a bounded offline index from immutable releases and installed pins.

    Keep source text only. Registry metadata is a search hint, never authority for
    a signature, an install hook, a grant or an invocation.
    """
    available = {}
    remaining = MAX_BYTES * 4

    def include(name, version, release, installed, origin=None):
        nonlocal remaining
        digest, deps, files = release
        remaining -= sum(map(len, files.values()))
        require(remaining >= 0 and len(available) < 256, "offline package index exceeds budget")
        meta = document(files["nex-package.json"])
        if "native" in meta and meta["native"]["platform"] != host_platform():
            return
        sources = {p: data for p, data in files.items() if p.endswith(".nex")}
        if "native" in meta:
            exports = document(files["bundle/manifest.json"])["exports"]
            meta["_host"] = host_catalogue({name: native_grant(name, digest, meta, exports)})[0]
        meta["_registry"] = origin
        available[name, version] = (digest, deps, sources, meta, installed)

    if project:
        state = document(read_regular(project / "nex.json", 1048576))
        pins = state.get("packages", {})
        vendor = project / "vendor"
        if isinstance(pins, dict) and vendor.is_dir() and not vendor.is_symlink():
            for name, pin in sorted(pins.items()):
                if not isinstance(pin, dict):
                    continue
                version, digest = pin.get("version"), pin.get("sha256")
                if not NAME.fullmatch(name) or not isinstance(version, str) or not VERSION.fullmatch(version):
                    continue
                if not isinstance(digest, str) or not DIGEST.fullmatch(digest):
                    continue
                folder = vendor / f"{name}-{digest}"
                if state.get("libraries", {}).get(name) != folder.relative_to(project).as_posix():
                    continue
                if folder.is_dir():
                    release = package(folder, name, version)
                    require(release[0] == digest, f"vendored package changed: {name}@{version}")
                    include(name, version, release, True)
    installed = {key[0] for key in available}
    for registry in registries:
        if isinstance(registry, str):
            remote_packages(registry, task, search, available, include)
            continue
        for folder in sorted(registry.iterdir()):
            if folder.is_symlink() or not folder.is_dir() or not NAME.fullmatch(folder.name):
                continue
            name = folder.name
            if name in installed:
                continue
            for path in sorted(folder.iterdir()):
                if path.is_symlink() or not (path.is_dir() or path.suffix == ".json"):
                    continue
                version = path.name if path.is_dir() else path.stem
                if not VERSION.fullmatch(version) or (name, version) in available:
                    continue
                identity(name, version)
                include(name, version, registry_package(registry, name, version), False, registry)
    return available


def checked_package(nex, available, key, relative, project):
    """Resolve exact dependencies and ask the compiler about an isolated import."""
    digest, _, _, _, installed = available[key]
    if installed:
        # The validated vendor tree already has the project's exact dependency
        # roots. Inspect it directly, including on read-only agent mounts.
        entry = f"vendor/{key[0]}-{digest}/{relative}"
        doc = checked_json(nex, "doc", entry, cwd=project)
        rows = []
        for _, row in declarations(doc, "project"):
            if row["imports"] in (["./" + entry], [key[0] + "/" + relative]):
                row["imports"] = [key[0] + "/" + relative]
                rows.append(row)
        return rows
    with tempfile.TemporaryDirectory(prefix="nex-find-") as directory:
        root = Path(directory)
        versions = {}
        libraries = {}

        def visit(current):
            name, version = current
            if name in versions:
                require(versions[name] == version and name in libraries, f"conflict or cycle at {name}")
                return
            versions[name] = version
            require(current in available, f"missing local dependency {name}@{version}")
            _, deps, files, _, _ = available[current]
            for dep in deps.items():
                visit(dep)
            libraries[name] = "vendor/" + name
            for path, source in files.items():
                dest = root / libraries[name] / path
                dest.parent.mkdir(exist_ok=True, parents=True)
                dest.write_bytes(source)

        visit(key)
        location = key[0] + "/" + relative
        (root / "nex.json").write_text(json.dumps({"schema": "nex.project/1", "language": "0.30",
            "entry": "demo.nex", "libraries": libraries}), encoding="utf8")
        (root / "demo.nex").write_text(f'module discovery;\nimport "{location}" as library;\n', encoding="utf8")
        doc = checked_json(nex, "doc", "--include-packages", cwd=root)
        return [row for _, row in declarations(doc, "registry") if row["imports"] == [location]]


def registry_candidates(nex, search, task, registries, project):
    packages = indexed_packages(registries, project, task, search)
    selected = []
    for key, (_, _, files, meta, installed) in packages.items():
        name, version = key
        if "@" in search and search.strip() != f"{name}@{version}":
            continue
        keywords = meta.get("keywords", [])
        require(isinstance(keywords, list) and all(isinstance(k, str) for k in keywords),
                f"invalid search keywords for {name}")
        related, _ = query_terms(task, keywords)
        related.update(words(name) & task)
        exact_package = search.casefold().strip() in (name.casefold(), f"{name}@{version}".casefold())
        for relative, blob in files.items():
            text = blob.decode("utf8")
            # Only a prefilter. Never print an unchecked declaration.
            names = re.findall(r"\bpub\s+(?:(?:shared|client|server|extern)\s+)*fn\s+(\w+)", text)
            if not names:
                continue
            overlap = task & words(" ".join(names))
            description_hits = task & words(" ".join(re.findall(r"^\s*///(.*)$", text, re.MULTILINE)))
            if not (related or overlap or exact_package or len(description_hits) >= min(2, len(task))):
                continue
            selected.append((-(len(related) * 3 + len(overlap) + int(exact_package) * 10),
                             key, relative, related, exact_package))
    for _, key, relative, related, exact_package in sorted(selected)[:12]:
        name, version = key
        digest, _, _, meta, installed = packages[key]
        package_id = f"{name}@{version}"
        info = {"id": package_id, "sha256": digest, "installed": installed,
                "kind": "native" if "native" in meta else "source"}
        if not installed:
            info["install_argv"] = ["nex", "dep", "add", package_id, "--sha256", digest, "--registry", str(meta["_registry"])]
        if "native" in meta:
            info.update(platform=meta["native"]["platform"], host_argv=["nex", "dep", "host", name])
        for row in checked_package(nex, packages, key, relative, project):
            score, hits = symbols_score(search, task, row["symbol"], row["imports"], row["description"])
            if not related and not exact_package and not score:
                continue
            score += 12 * len(related) + 30 * int(exact_package) + 2 * int(installed)
            if related and task & words(row["symbol"].split("::")[-1]):
                score += 6
            if installed:
                row["scope"] = "project"
            if "native" in meta and relative == "bindings.nex":
                function = row["symbol"].split("::")[-1]
                samples = meta.get("examples", {})
                if isinstance(samples, dict) and function in samples:
                    source = native_sample(name, function, samples[function])
                    row["example"] = {"file": "demo.nex", "source": source,
                                      "argv": ["nex", "test", "demo.nex", "--foreign", meta["_host"]]}
            row["package"] = info
            yield score, row["symbol"], hits | related, None, row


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


def sdk_declarations(nex, catalogue, candidates, task, search, floor):
    # Limit expensive semantic checks to candidate modules. Only nex doc may
    # supply a declaration, signature or description. Fall back to the full SDK
    # for broad queries, non-standard layouts or ambiguous module headers.
    needed = {name.rsplit("::", 1)[0] for _, _, _, recipe, _ in candidates
              if recipe and not recipe.get("package") for name in recipe["symbols"] if "::" in name}
    modules = set()
    files = sorted((catalogue.parent.parent / "lib").glob("*.nex"))
    for path in files:
        source = path.read_text(encoding="utf-8")
        header = re.search(r"^module\s+([\w:]+)\s*;", source, re.MULTILINE)
        if not header:
            break
        name = header.group(1)
        # Match the same text fields as symbols_score, allowing extra hits.
        exports = re.findall(r"\bpub\s+(?:(?:shared|client|server)\s+)?fn\s+(\w+)", source)
        comments = re.findall(r"^\s*///(.*)$", source, re.MULTILINE)
        documentation = " ".join(comments)
        if name in needed or any(
                symbols_score(search, task, name + "::" + fn, [path.name], documentation)[0] >= floor
                for fn in exports):
            modules.add(name)
    else:
        if files and len(modules) <= 8 and needed <= modules:
            for name in sorted(modules):
                yield from declarations(checked_json(nex, "doc", "--kind", "stdlib", "--symbol", name), "sdk")
            return
    yield from declarations(checked_json(nex, "doc", "--kind", "stdlib"), "sdk")


def tensor_api(task, catalogue, search=""):
    """Match only the native adapter, never advertise an installed accelerator."""
    tags = {"tensor", "тензор", "тензоры", "safetensors", "dlpack", "cublas", "cudnn", "tensorrt",
            "onnx", "rknn", "libtorch", "nvdec", "zhouyi", "torchscript", "milvus", "sigv4", "rtsp", "nvjpeg", "nvenc", "videotoolbox", "rkmpp", "qsv", "video", "видео"}
    explicit = task & tags or task & {"opencv", "ffmpeg", "cuda"} and task & {
        "native", "нативный", "прямой", "resize", "gemm", "nchw", "relu", "без"}
    api = catalogue.parent.parent / "tools/tensor/api.def"
    # Keep compound operation names discoverable without an additional
    # provider keyword, while leaving generic queries to the standard library.
    query = search.strip().casefold().removeprefix("tensor::")
    compound = "_" in query and re.fullmatch(r"[a-z0-9_]+", query)
    ffmpeg_frames = "ffmpeg" in task and task & {"кадры", "кадров", "frames"}
    if not (explicit or compound or ffmpeg_frames) or not api.is_file():
        return
    hints = {"gemm":"cublas matmul", "relu":"cudnn", "upload":"gpu cuda",
             "open_onnx":"onnx tensorrt zhouyi", "infer":"inference batch инференс",
             "open_torch":"libtorch torchscript dlpack", "load_weight":"safetensors weights вес веса",
             "forward_many":"multi multiple inputs outputs несколько входов выходов", "open_nvdec":"nvdec", "open_rtsp":"rtsp",
             "frames_at":"video timestamps extract кадры меткам", "frames_at_jpeg":"jpeg timestamps extract кадры",
             "decode_batch":"video batch frames пакет кадров", "seek_us":"video seek timestamp позиция",
             "open_video_backend":"videotoolbox qsv rkmpp", "encode_video":"nvenc h264 hevc",
             "open_rknn":"rknn", "zeros":"tensor тензор тензоры",
             "next_cuda_rgb":"nvdec cuda rgb", "telemetry":"metrics очередь queue метрики",
             "milvus_search":"vector search поиск", "s3_open":"stream download потоковое",
             "prepare_shaped":"shape dynamic axes profile", "view_bytes":"zero copy",
             "s3":"sigv4", "normalize":"nchw nhwc", "decode":"opencv jpeg", "open_video":"ffmpeg"}
    for row in api.read_text(encoding="utf8").splitlines():
        if not row or row.startswith("#"):
            continue
        feature, name, params, result = row.split("|")
        video = feature in {"ffmpeg", "nvdec", "nvjpeg"}
        exact = video and name == query
        if not explicit and not (exact or video and ffmpeg_frames):
            continue
        if feature == "outputs":
            feature = "torch" if task & {"torch", "libtorch", "torchscript"} else "ort"
        hits = task & (words(name) | words(hints.get(name, "")) | {feature})
        if not hits:
            continue
        score = 60 + 30*len(hits) + 24*len(task & words(name)) + 8*len(task & words(hints.get(name,"")))
        if exact:
            score += 200
        features = "cuda ort" if feature == "ort" and task & {"cuda", "tensorrt"} else feature
        title = "tensor::" + name
        desc = f"SDK 2.4 native provider. NX_FEATURES='{features}' bash tools/tensor/build.sh NEW_DIR"
        if feature in {"ort", "torch", "rknn", "weights"} or name in {"open_video", "open_nvdec", "open_video_backend", "open_cached_video"}:
            desc += " ARTIFACT"
        guide = "video" if video else "tensor"
        desc += f". See docs/{guide}.md for dependencies. Run the binary with --nex-foreign foreign.json."
        example = None
        if name == "frames_at_jpeg":
            desc = ('Set NEX_TENSOR_MODEL_DIR to the directory with clip.mp4 (at least 1 s). '
                    'NX_FEATURES=ffmpeg bash "$NEX_SDK/share/nex/tools/tensor/build.sh" reader '
                    '"$NEX_TENSOR_MODEL_DIR/clip.mp4"\nSave demo.nex and run inside reader. See docs/video.md.')
            example = {"file": "demo.nex", "source": (api.parent/"video_example.nex").read_text(encoding="utf8"),
                       "argv": ["nex", "run", "demo.nex", "--foreign", "foreign.json", "--profile", "release"]}
        yield score, title, hits, None, {
            "symbol": title, "scope": "native provider", "imports": ["./tensor.nex"],
            "signature": f"pub server extern fn {name}({params}) -> result<{result}> !{{ffi}}",
            "description": desc, "example": example}


def jetstream_api(task, catalogue):
    """Use the actual public signatures from the platform kit template."""
    provider = catalogue.parent.parent / "tools/jetstream_provider/bindings.nex.in"
    tags = task & {"jetstream", "nats"}
    if not tags or not provider.is_file():
        return
    hints = {"queue": "native compose connection pool docker очередь",
             "fetch_raw": "pull batch receive пакет получить",
             "settle_raw": "ack nak progress term confirm подтвердить",
             "publish_headers_raw": "send publish dedup публикация отправить",
             "consumer_raw": "durable consumer", "payload_at_raw": "body bytes",
             "kv_read_raw": "get read", "kv_write_raw": "set put"}
    for row in provider.read_text(encoding="utf8").splitlines():
        decl = re.match(r"pub server (?:extern )?fn (\w+)\(", row)
        if not decl:
            continue
        name = decl[1]
        matches = task & (words(name) | words(hints.get(name, "")))
        if not matches and name != "queue":
            continue
        title = "jetstream_bindings::" + name
        desc = ("SDK 2.3 native JetStream kit (Linux/macOS). Extract a matching kit or set "
                "NATS_ROOT and NATS_LICENSE and run bash tools/jetstream_provider/build.sh NEW_DIR. "
                "Set NEX_JETSTREAM_ENDPOINTS and run with --nex-foreign foreign.json. "
                "See tools/jetstream_provider/smoke.nex.")
        yield 85 + 40 * len(matches), title, tags | matches, None, {
            "symbol": title, "scope": "native provider", "imports": ["./bindings.nex"],
            "signature": row.split(" = foreign(")[0].split(" { return")[0], "description": desc}


def ui_tools(task, catalogue):
    if not (catalogue.parent.parent / "tools/ui29/starter.json").is_file():
        return
    for words, mode, info in [
        ({"oidc", "keycloak"}, "oidc", "Native OIDC, roles and automatic token refresh. Pass --oidc CONFIG.json. For shared sessions apply oidc-postgres.sql and configure session_store. See docs/sdk29.md."),
        ({"react", "antd", "antdesign"}, "starter", "React + Ant Design, translations, server paging, edits and offline queue. Use CONFIG.json instead of starter for your own React exports. See docs/sdk29.md."),
    ]:
        match = task & words
        if mode == "starter" and {"ant", "design"} <= task:
            match |= {"ant", "design"}
        if match:
            command = "nex ui " + mode
            yield 14 if mode == "starter" else 170, command, match, None, {
                "symbol": command, "scope": "SDK tool", "imports": [],
                "signature": command + " --directory NEW", "description": info,
            }


def mobile_tools(task, catalogue):
    if not (catalogue.parent.parent / "tools/mobile_project.py").is_file():
        return
    cards = [
        ({"camera", "photo", "камера", "фото"}, "photo", "camera", "mobile::Media"),
        ({"gps", "geolocation", "геолокация"}, "location", "location", "mobile::Position"),
        ({"barcode", "qr", "сканер"}, "scan", "barcode", "str"),
        ({"ble"}, "ble_scan", "ble", "list<mobile::Peripheral>"),
        ({"bluetooth"}, "bluetooth", "bluetooth", "list<mobile::Peripheral>"),
        ({"accelerometer", "акселерометр"}, "acceleration", "sensors", "mobile::Vector"),
        ({"gyroscope", "гироскоп"}, "gyroscope", "sensors", "mobile::Vector"),
        ({"compass", "компас"}, "compass", "sensors", "f64"),
        ({"biometrics", "faceid", "биометрия"}, "authenticate", "biometrics", "bool"),
        ({"haptics", "vibration", "вибрация"}, "vibrate", "haptics", "bool"),
        ({"microphone", "микрофон"}, "record", "audio", "mobile::Media"),
        ({"gallery", "галерея"}, "gallery", "gallery", "mobile::Media"),
        ({"geocode", "геокодирование"}, "geocode", "maps", "mobile::Position"),
        ({"apns","fcm"}, "push_token", "push", "str"),
    ]
    if task & {"mobile", "phone", "smartphone", "ios", "android", "xiaomi", "телефон", "мобильный"}:
        if task & {"matmul", "matrices", "матриц"}:
            cards.insert(0, ({"matmul", "matrices", "матриц"}, "gpu_matmul", "gpu", "mobile::Compute"))
        else:
            cards.append(({"gpu", "metal", "gles"}, "gpu_affine", "gpu", "mobile::Compute"))
        cards += [({"nfc"}, "nfc_read", "nfc", "str"), ({"usb"}, "usb", "usb", "list<mobile::Peripheral>"),
                  ({"contacts"}, "contact", "contacts", "mobile::Contact"),
                  ({"push"}, "push_token", "push", "str"), ({"battery"}, "device", "device", "mobile::Device")]
        cards.append(({"location"}, "location", "location", "mobile::Position"))
    for terms, name, feature, reply in cards:
        if task & terms:
            title = "std::mobile::" + name
            suffix, values = {
                "gpu_matmul": (", rows: i64, inner: i64, cols: i64, left: list<f64>, right: list<f64>", ", 1, 2, 1, [1.0, 2.0], [3.0, 4.0]"),
                "gpu_affine": (", values: list<f64>, scale: f64, bias: f64", ", [1.0, -2.0, 3.0], 2.0, 1.0"),
                "record": (", seconds: i64", ", 5"),
                "authenticate": (", reason: str", ', "Confirm action"'),
                "geocode": (", address: str", ', "Berlin"'),
            }.get(name, ("", ""))
            params = "id: str" + suffix
            source = ('module demo;\nimport "std/mobile.nex" as mobile;\n'
                      'test fn request() -> unit {\n  let cmd = mobile::' + name + '("sample"' + values + ');\n'
                      '  assert(cmd.kind == "mobile" && cmd.id == "sample");\n}\n')
            yield 175, title, task & terms, None, {
                "symbol": title, "scope": "sdk", "imports": ["std/mobile.nex"],
                "signature": "pub fn " + name + "(" + params + ") -> net::Command",
                "example": {"file":"demo.nex", "source":source, "argv":["nex","test","demo.nex"]},
                "description": "Enable " + feature + " with --mobile-features. Decode with mobile::reply<" + reply + ">(event, request). See docs/mobile.md and examples/mobile-device.",
            }
    for target, terms, option, description in (
        ("hyperos", {"xiaomi", "hyperos", "redmi", "poco"}, "--mobile-features MANIFEST.json",
         "Android-compatible Xiaomi HyperOS. Use std/mobile.nex and a manifest of allowed features. See docs/mobile.md."),
        ("harmonyos", {"harmonyos", "hap", "arkweb", "huawei", "hdc"}, "--build-hap [--run-hap HDC_TARGET]",
         "Generate an offline HarmonyOS 5+ ArkWeb project from examples/mobile-counter/main.nex. Build with Hvigor. Only --run-hap installs and launches on a selected target. See docs/mobile.md."),
        ("android", {"android", "capacitor", "webview"}, "--android-modules MANIFEST.json",
         "Generate a Capacitor project from examples/mobile-scanner/main.nex with --android-modules examples/mobile-scanner/android.json. Allowlisted actions, typed replies, redelivery and explicit acknowledgement. See docs/mobile.md."),
    ):
        hits = task & terms
        if hits:
            title = "mobile_project.py --platform " + target
            yield 150, title, hits, None, {
                "symbol": title, "scope": "SDK tool", "imports": [],
                "signature": ("python3 tools/mobile_project.py main.nex --nex /path/to/nex "
                              "--app-id dev.example.demo --name Demo --directory NEW --platform " + target
                              + " --artifact-cache CACHE [" + option + "]"),
                "description": description,
            }


def selected_cards(nex, search, language, catalogue, project, limit, registry=None):
    task = search_terms(search)
    if not task:
        return [], None
    standard = {}
    bundled = (catalogue.parent.parent / "registry").resolve()
    registries = [bundled]
    if registry is not None:
        registry = registry_root(str(registry))
        require(isinstance(registry, str) or registry.is_dir(), "find requires a directory or HTTPS registry")
        if registry != bundled:
            registries.insert(0, registry)
    candidates = list(registry_candidates(nex, search, task, registries, project))
    if language == "0.30":
        candidates.extend(ui_tools(task, catalogue))
        candidates.extend(mobile_tools(task, catalogue))
        candidates.extend(tensor_api(task, catalogue, search))
        candidates.extend(jetstream_api(task, catalogue))
        recipes = json.loads(catalogue.read_text(encoding="utf8"))["recipes"]
        for recipe in recipes:
            hits, phrases = query_terms(task, recipe["terms"])
            exact = any(symbols_score(search, task, name, [], "")[0] == 100 for name in recipe["symbols"])
            if hits or exact:
                candidates.append((15 * len(hits) + 10 * phrases + (101 if exact else 0),
                                   recipe["title"], hits, recipe, None))
        builtins = checked_json(nex, "describe", "--field", "builtins")["value"]
        for signature in builtins:
            name = re.split(r"[<(]", signature, maxsplit=1)[0]
            standard.setdefault(name, {"imports": [], "scope": "sdk", "symbol": name,
                                       "signature": signature, "description": ""})

        floor = 1
        if limit == 1:
            # A checked builtin or recipe is a lower bound for the best match.
            floor = max([1, *(item[0] for item in candidates),
                         *(symbols_score(search, task, name, [], "")[0] for name in standard)])
        standard.update(sdk_declarations(nex, catalogue, candidates, task, search, floor))

    project_check = None
    project_api = {}
    if project:
        try:
            project_api = dict(declarations(checked_json(nex, "doc", "--include-packages", cwd=project), "project"))
            project_check = "checked"
        except (ValueError, subprocess.TimeoutExpired):
            project_check = "unavailable"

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
                    "example": declaration.get("example")}
            if "package" in declaration:
                card["package"] = declaration["package"]
                if "host_argv" in declaration["package"]:
                    card["requirements"] = "Native code requires an explicit trusted host catalogue via --foreign."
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
            package = item["package"]
            command = subprocess.list2cmdline if os.name == "nt" else shlex.join
            lines.append("Package: " + package["id"] + (" (installed)" if package.get("installed") else ""))
            if package.get("install_argv"):
                lines.append("Install: " + command(package["install_argv"]))
            if package.get("host_argv"):
                lines.append("After review: " + command(package["host_argv"]))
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
        elif item["scope"] != "SDK tool":
            lines.append("No maintained runnable example for this match.")
        sections.append("\n".join(lines))
    return "\n\n".join(sections)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nex", required=True)
    parser.add_argument("--catalogue", required=True, type=Path)
    parser.add_argument("--language", required=True)
    parser.add_argument("--project", type=Path)
    parser.add_argument("--registry")
    parser.add_argument("--limit", type=int, default=2)
    parser.add_argument("--task", required=True)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        if not args.task.strip() or len(args.task.encode("utf8")) > 1024 or not 1 <= args.limit <= 4:
            raise ValueError("find requires a nonempty task up to 1024 bytes and --limit 1..4")
        results, project = selected_cards(args.nex, args.task, args.language, args.catalogue, args.project, args.limit, args.registry)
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
