"""OIDC sign-in and S3 attachments for the native NEX Workboard service."""
from datetime import timedelta
import hashlib
import hmac
import json
import os
from pathlib import Path
import re
import secrets
from urllib.parse import quote, unquote, urlsplit

import boto3
from authlib.integrations.base_client import OAuthError
from authlib.integrations.flask_client import OAuth
from botocore.config import Config
from botocore.exceptions import BotoCoreError, ClientError
from joserfc.errors import JoseError
from flask import Flask, Response, abort, redirect, render_template, request, session, stream_with_context
from requests import Session, RequestException

MAX_UPLOAD = 8 * 1024 * 1024
OBJECT_ID = re.compile(r"[0-9a-f]{32}")
GATEWAY_KEY = re.compile(r"[0-9a-f]{64}")
READ_TIMEOUT = (3, 10)


def secret(settings, name):
    value = Path(settings[name]).read_text(encoding="ascii").strip()
    if not GATEWAY_KEY.fullmatch(value):
        raise ValueError(f"{name} must contain exactly 64 lowercase hex characters")
    return value


def origin(value, *, loopback=False):
    parsed = urlsplit(value)
    if (not parsed.hostname or parsed.username or parsed.password or parsed.path
            or parsed.query or parsed.fragment
            or (parsed.scheme != "https" and not (parsed.scheme == "http" and parsed.hostname == "127.0.0.1"))
            or (loopback and parsed.hostname != "127.0.0.1")):
        raise ValueError("expected an HTTPS origin or an explicit 127.0.0.1 origin")
    return value


def create_app(settings=None):
    settings = os.environ if settings is None else settings
    public = origin(settings["WORKBOARD_PUBLIC_ORIGIN"])
    backend = origin(settings["WORKBOARD_NEX_ORIGIN"], loopback=True)
    issuer = settings["WORKBOARD_OIDC_ISSUER"]
    issuer_url = urlsplit(issuer)
    origin(f"{issuer_url.scheme}://{issuer_url.netloc}")
    if issuer_url.query or issuer_url.fragment:
        raise ValueError("issuer must be a clean OIDC issuer URL")
    endpoint = settings.get("WORKBOARD_S3_ENDPOINT")
    if endpoint:
        origin(endpoint)
    bucket = settings["WORKBOARD_S3_BUCKET"]
    api_key = secret(settings, "WORKBOARD_API_KEY_FILE")
    oidc_secret = Path(settings["WORKBOARD_OIDC_SECRET_FILE"]).read_text(encoding="utf-8").rstrip("\r\n")

    app = Flask(__name__)
    app.config.update(
        SECRET_KEY=secret(settings, "WORKBOARD_SESSION_KEY_FILE"),
        SESSION_COOKIE_NAME="workboard",
        SESSION_COOKIE_HTTPONLY=True,
        SESSION_COOKIE_SECURE=public.startswith("https://"),
        SESSION_COOKIE_SAMESITE="Lax",
        PERMANENT_SESSION_LIFETIME=timedelta(hours=1),
        SESSION_REFRESH_EACH_REQUEST=False,
        MAX_CONTENT_LENGTH=MAX_UPLOAD + 64 * 1024,
        MAX_FORM_PARTS=4,
    )
    oidc = OAuth(app).register(
        "workboard", client_id=settings["WORKBOARD_OIDC_CLIENT_ID"], client_secret=oidc_secret,
        server_metadata_url=issuer.rstrip("/") + "/.well-known/openid-configuration",
        client_kwargs={"scope": "openid", "code_challenge_method": "S256"},
    )
    s3 = boto3.client("s3", endpoint_url=endpoint, config=Config(
        signature_version="s3v4", connect_timeout=3, read_timeout=15,
        retries={"total_max_attempts": 2}, s3={"addressing_style": "path" if endpoint else "auto"},
    ))

    def principal():
        value = session.get("principal")
        if not value:
            abort(401)
        return value

    def prefix():
        return "workboard/" + principal() + "/"

    def verify_form():
        expected = session.get("csrf", "")
        submitted = request.form.get("csrf", "")
        if (not expected or request.headers.get("Origin") != public
                or not submitted.isascii() or not hmac.compare_digest(expected, submitted)):
            abort(403)

    def board(method, route, value=None):
        headers = {"X-NEX-Proxy-Key": api_key, "X-NEX-Principal": principal()}
        parent = request.headers.get("traceparent")
        if parent:
            headers["traceparent"] = parent
        with Session() as client:
            client.trust_env = False
            result = client.request(method, backend + route, headers=headers, json=value,
                                    timeout=READ_TIMEOUT, allow_redirects=False)
            if not result.ok:
                response = Response(result.content, result.status_code, content_type="application/json")
                if result.headers.get("X-Trace-Id"):
                    response.headers["X-Trace-Id"] = result.headers["X-Trace-Id"]
                abort(response)
            return result.json()

    def attachment(key, root):
        ref, _, encoded = key.removeprefix(root).partition("/")
        if OBJECT_ID.fullmatch(ref) and encoded:
            return {"id": ref, "name": unquote(encoded)}
        return None

    def locate(ref):
        if not OBJECT_ID.fullmatch(ref):
            abort(404)
        root = prefix()
        result = s3.list_objects_v2(Bucket=bucket, Prefix=f"{root}{ref}/", MaxKeys=1)
        if not result.get("Contents"):
            abort(404)
        return result["Contents"][0]["Key"]

    @app.after_request
    def browser_headers(response):
        response.headers.setdefault("Cache-Control", "no-store")
        response.headers.setdefault("X-Content-Type-Options", "nosniff")
        response.headers.setdefault("Referrer-Policy", "no-referrer")
        return response

    @app.errorhandler(ClientError)
    @app.errorhandler(BotoCoreError)
    @app.errorhandler(RequestException)
    def unavailable(_error):
        return {"error": "service_unavailable"}, 503

    @app.get("/health")
    def health():
        return {"ok": True}

    @app.get("/login")
    def login():
        return oidc.authorize_redirect(public + "/oidc/callback")

    @app.get("/oidc/callback")
    def callback():
        try:
            user = oidc.authorize_access_token(timeout=10).get("userinfo")
        except (OAuthError, JoseError, RequestException):
            abort(401)
        if not user or user.get("iss") != issuer or not isinstance(user.get("sub"), str) or not user["sub"]:
            abort(401)
        identity = json.dumps([issuer, user["sub"]], ensure_ascii=True, separators=(",", ":"))
        session.clear()
        session["principal"] = "oidc-" + hashlib.sha256(identity.encode("ascii")).hexdigest()
        session["csrf"] = secrets.token_urlsafe(32)
        session.permanent = True
        return redirect("/", code=303)

    @app.post("/logout")
    def logout():
        verify_form()
        session.clear()
        return redirect("/", code=303)

    @app.get("/")
    def home():
        if not session.get("principal"):
            return render_template("board.html", csrf=None)
        snapshot = board("GET", "/api/items")["snapshot"]
        jobs = board("GET", "/api/jobs")
        root = prefix()
        after = request.args.get("after", root)
        if not after.startswith(root) or len(after) > 700:
            abort(400)
        page = s3.list_objects_v2(Bucket=bucket, Prefix=root, MaxKeys=30, StartAfter=after)
        objects = page.get("Contents", [])
        files = [item for obj in objects if (item := attachment(obj["Key"], root))]
        next_key = objects[-1]["Key"] if objects and page.get("IsTruncated") else None
        return render_template("board.html", items=snapshot["items"], jobs=jobs, files=files,
                               after=next_key, csrf=session["csrf"])

    @app.post("/items")
    def add_item():
        verify_form()
        board("POST", "/api/items", {"text": request.form.get("text", "")})
        return redirect("/", code=303)

    @app.post("/items/<int:item_id>")
    def change_item(item_id):
        verify_form()
        board("PUT", "/api/items", {"id": str(item_id), "done": request.form.get("done") == "1"})
        return redirect("/", code=303)

    @app.post("/jobs")
    def queue_summary():
        verify_form()
        board("POST", "/api/jobs")
        return redirect("/", code=303)

    @app.post("/attachments")
    def upload():
        verify_form()
        file = request.files.get("attachment")
        name = file.filename if file else ""
        if not name or len(name.encode("utf-8")) > 180 or any(ord(c) < 32 or c in "/\\" for c in name):
            abort(400)
        size = file.stream.seek(0, 2)
        if size > MAX_UPLOAD:
            abort(413)
        file.stream.seek(0)
        key = prefix() + secrets.token_hex(16) + "/" + quote(name, safe="")
        s3.put_object(Bucket=bucket, Key=key, Body=file.stream, ContentLength=size,
                      ContentType="application/octet-stream")
        return redirect("/", code=303)

    @app.get("/attachments/<ref>")
    def download(ref):
        key = locate(ref)
        result = s3.get_object(Bucket=bucket, Key=key)
        body = result["Body"]
        name = attachment(key, prefix())["name"]

        def chunks():
            try:
                yield from body.iter_chunks(chunk_size=65536)
            finally:
                body.close()

        return Response(stream_with_context(chunks()), content_type="application/octet-stream", headers={
            "Content-Length": str(result["ContentLength"]),
            "Content-Disposition": f'attachment; filename="{ref}"; filename*=UTF-8\'\'{quote(name, safe="")}',
        })

    @app.post("/attachments/<ref>/delete")
    def remove(ref):
        verify_form()
        s3.delete_object(Bucket=bucket, Key=locate(ref))
        return redirect("/", code=303)

    return app
