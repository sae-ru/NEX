"""Create an offline, typed JSON client for a deliberately bounded OpenAPI 3 profile."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nex_dep import NAME, document, identity, read_regular, require
from nex_registry import export_release


def identifier(value):
    require(isinstance(value, str) and NAME.fullmatch(value), f"expected a NEX identifier, got {value!r}")
    return value


def json_body(message):
    require(isinstance(message, dict) and isinstance(message.get("content"), dict),
            "a JSON message body is required")
    body = message["content"].get("application/json")
    require(isinstance(body, dict) and isinstance(body.get("schema"), dict), "expected an application/json schema")
    return body["schema"]


class Client:
    def __init__(self, spec):
        require(isinstance(spec.get("openapi"), str) and re.fullmatch(r"3\.[01]\.\d+", spec["openapi"]),
                "expected OpenAPI 3.0 or 3.1 JSON")
        self.spec = spec
        self.schemas = spec.get("components", {}).get("schemas", {})
        self.types = {}
        self.functions = {}

    def wire(self, schema, name, depth=0):
        require(isinstance(schema, dict) and depth <= 16, "invalid, recursive or deeply nested schema")
        require(not schema.get("nullable") and not set(schema) & {"anyOf", "oneOf", "allOf", "not", "enum", "const"},
                f"unsupported alternatives or nullable data for {name}")
        if "$ref" in schema:
            path = schema["$ref"]
            require(isinstance(path, str) and path.startswith("#/components/schemas/"), "only local schema references are supported")
            ref = identifier(path.removeprefix("#/components/schemas/"))
            require(ref in self.schemas, f"unknown schema {ref}")
            return self.wire(self.schemas[ref], ref, depth + 1)
        kind = schema.get("type")
        if kind == "array":
            return "list<" + self.wire(schema.get("items"), name + "Item", depth + 1) + ">"
        if kind == "object":
            fields = schema.get("properties")
            required = schema.get("required")
            require(isinstance(fields, dict) and fields and isinstance(required, list)
                    and set(required) == set(fields) and not schema.get("additionalProperties", False),
                    f"{name} needs fixed required fields")
            lines = [f"pub struct {identifier(name)} {{"]
            for field, value in sorted(fields.items()):
                field_type = self.wire(value, name + "_" + identifier(field), depth + 1)
                lines.append(f"  {field}: {field_type};")
            definition = "\n".join([*lines, "}"])
            require(self.types.setdefault(name, definition) == definition, f"conflicting definitions for {name}")
            return name
        require(kind != "integer", "JSON integer bodies are not NEX decimal-string i64 values")
        if kind == "string" and schema.get("x-nex-type") in ("i64", "bytes"):
            return schema["x-nex-type"]
        types = {"string": "str", "boolean": "bool", "number": "f64"}
        require(kind in types, f"unsupported JSON schema type {kind!r}")
        return types[kind]

    def operation(self, path, method, op, common):
        name = identifier(op.get("operationId"))
        require(name not in self.functions and len(self.functions) < 128, f"duplicate or excess operation {name}")
        require(not op.get("security", self.spec.get("security")), "authentication schemes require an explicit adapter")
        require(re.fullmatch(r"/[a-zA-Z0-9_~./{}-]*", path), f"unsupported path {path}")
        params = ["ctx: http::Client", "authority: str", "base: str"]
        route = set(re.findall(r"\{(\w+)\}", path))
        bound = set()
        query = []
        for parameter in [*common, *op.get("parameters", [])]:
            key = identifier(parameter.get("name"))
            location = parameter.get("in")
            require(location in ("path", "query") and parameter.get("required") is True and key not in bound
                    and parameter.get("style", "simple" if location == "path" else "form")
                    == ("simple" if location == "path" else "form") and not parameter.get("allowReserved"),
                    f"expected distinct, required path/query parameters for {name}")
            require((key in route) == (location == "path"), f"path differs from parameter {key}")
            bound.add(key)
            kind = parameter["schema"]["type"]
            require(kind in ("string", "integer"), f"unsupported parameter type {kind}")
            params.append("arg_" + key + (": str" if kind == "string" else ": i64"))
            if location == "query":
                query.append(key)
        require(route <= bound and not re.search(r"[{}]", re.sub(r"\{\w+\}", "", path)), f"unbound parameter in {path}")
        parts = ["base"]
        for piece in re.split(r"(\{\w+\})", path):
            if piece.startswith("{"):
                parts.append("http::url_component(str(arg_" + piece[1:-1] + "))")
            elif piece:
                parts.append(json.dumps(piece))
        for i, key in enumerate(query):
            parts += [json.dumps(("&" if i else "?") + key + "="), f"http::url_component(str(arg_{key}))"]
        body = 'utf8_bytes("")'
        if "requestBody" in op:
            request = op["requestBody"]
            require(request.get("required") is True, "only required request bodies are supported")
            params.append("payload: " + self.wire(json_body(request), name + "Request"))
            body = "utf8_bytes(encode_json(payload))"
        params.append("timeout_ms: i64")
        success = [(code, msg) for code, msg in op["responses"].items() if code.startswith("2")]
        require(len(success) == 1 and re.fullmatch(r"2\d\d", success[0][0]), f"{name} requires one 2xx response")
        code, message = success[0]
        result = self.wire(json_body(message), name + "Response")
        lines = [f"/// {method.upper()} {path}",
                 f"pub server fn {name}({', '.join(params)}) -> result<{result}> !{{task, ffi}} {{",
                 f"  let url: str = {' + '.join(parts)};",
                 f'  let request: http::Request = http::request(authority, "{method.upper()}", url, {body}, timeout_ms);']
        target = "request"
        if "requestBody" in op:
            lines.append('  let json_request: http::Request = http::with_header(request, "Content-Type", "application/json");')
            target = "json_request"
        lines += [f"  let response: http::Response = http::execute(ctx, {target})?;",
                  f"  if response.status != {code} {{",
                  '    return err("HTTP_STATUS", "unexpected HTTP " + str(response.status));',
                  "  }", f"  return http::json<{result}>(response);", "}"]
        self.functions[name] = "\n".join(lines)

    def generate(self, name):
        for path, item in sorted(self.spec["paths"].items()):
            for method, operation in sorted(item.items()):
                if method in ("parameters", "summary", "description"):
                    continue
                require(method in ("get", "post", "put", "patch", "delete"), f"unsupported path member {method}")
                self.operation(path, method, operation, item.get("parameters", []))
        require(self.functions, "no supported operations")
        return "\n\n".join([f'module {name}::requests;\nimport "std/http_client.nex" as http;',
                           *self.types.values(), *self.functions.values()]) + "\n"


def main():
    parser = argparse.ArgumentParser(prog="nex openapi")
    parser.add_argument("spec", type=Path)
    parser.add_argument("--directory", type=Path, required=True)
    parser.add_argument("--nex", required=True)
    parser.add_argument("--name")
    parser.add_argument("--version")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        identity(args.name, args.version)
        client = Client(document(read_regular(args.spec, 2 * 1024 * 1024)))
        source = client.generate(args.name).encode()
        require(len(source) <= 1048576, "generated client exceeds 1 MiB")
        with tempfile.TemporaryDirectory(prefix="nex-openapi-") as scratch:
            root = Path(scratch)
            folder = root / "package"
            folder.mkdir()
            (folder / "client.nex").write_bytes(source)
            (folder / "nex-package.json").write_text(json.dumps({"schema": "nex.package/1",
                "name": args.name, "version": args.version}), encoding="utf8")
            (root / "nex.json").write_text(json.dumps({"schema": "nex.project/1",
                "entry": "package/client.nex", "language": "0.30"}), encoding="utf8")
            check = subprocess.run([args.nex, "check"], cwd=root, capture_output=True, timeout=60,
                                   encoding="utf8", errors="replace")
            require(check.returncode == 0, (check.stderr or check.stdout).strip()[:700])
            release = export_release(folder, args.directory, args.name, args.version)
        report = {"schema": "nex.openapi-client/1", "ok": True, "package": args.name + "@" + args.version,
                  "release": str(release), "import": args.name + "/client.nex", "operations": sorted(client.functions),
                  "sha256": document(release.read_bytes())["sha256"]}
        print(json.dumps(report) if args.json else release)
        return 0
    except (ValueError, OSError, TypeError, AttributeError, KeyError, RecursionError, subprocess.TimeoutExpired) as error:
        if args.json:
            print(json.dumps({"ok": False, "code": "E_OPENAPI", "message": str(error)}))
        else:
            print(f"E_OPENAPI: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
