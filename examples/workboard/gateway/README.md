# Workboard with an OIDC provider and S3

The gateway serves one browser origin. It uses Authlib for OpenID Connect with
authorization code and PKCE, and Boto3 for S3. Item storage and background jobs
run in the native NEX service with PostgreSQL. The gateway serves the sign-in,
task and attachment forms. The standalone NEX browser example remains available
with its original launch command.

## Configure the service

1. Install the two [Workboard NEX packages](../README.md#optional-postgresql-storage),
   apply the PostgreSQL migrations and build the server and worker binaries.
2. Register a confidential OIDC client for this application. Its redirect URI
   is `https://YOUR-WORKBOARD/oidc/callback`. Create a private S3 bucket. Give
   the service's identity bucket listing and object read, write and delete
   access for the `workboard/` prefix. Boto3 loads the configured AWS credential
   chain. See the [Boto3 credential guide](https://boto3.amazonaws.com/v1/documentation/api/latest/guide/credentials.html).
3. Put the OIDC client secret and two separate random hex values in private
   files readable by the service accounts. Generate each random key with
   `openssl rand -hex 32`. The gateway and the NEX backend share only the API
   key file. Configure TLS on the public reverse proxy.
4. Configure the gateway from this directory using Python 3.12 and the pinned
   dependencies in `requirements.txt`.

| Variable | Setting |
| --- | --- |
| `WORKBOARD_PUBLIC_ORIGIN` | Exact public HTTPS origin |
| `WORKBOARD_NEX_ORIGIN` | Native API origin, e.g. `http://127.0.0.1:8081` |
| `WORKBOARD_OIDC_ISSUER` | Issuer URL from the configured OIDC provider |
| `WORKBOARD_OIDC_CLIENT_ID` | Registered client ID |
| `WORKBOARD_OIDC_SECRET_FILE` | OIDC client secret file |
| `WORKBOARD_SESSION_KEY_FILE` | Gateway session key file |
| `WORKBOARD_API_KEY_FILE` | API key file shared with the native backend |
| `WORKBOARD_S3_BUCKET` | Private attachment bucket |
| `WORKBOARD_S3_ENDPOINT` | Optional HTTPS endpoint for S3-compatible storage |
| `AWS_DEFAULT_REGION` | AWS or compatible endpoint region |

Run the native binary on the same host. Use the existing auth file for
operator access to `/metrics`. The gateway key authorizes the gateway's
authenticated user mapping for `/api/`. Keep the backend bound to loopback.

```sh
SERVER --host 127.0.0.1 --port 8081 --auth /etc/workboard/operator-auth.json \
  --database /var/lib/workboard/host.sqlite --api-proxy-key "$WORKBOARD_API_KEY_FILE"

python3.12 -m venv .venv
.venv/bin/pip install -r requirements.txt
.venv/bin/gunicorn --bind 127.0.0.1:8080 --workers 2 --threads 4 'app:create_app()'
```

Schedule the compiled PostgreSQL worker on the same database. For a rolling
update, apply additive migrations, start the candidate on an unused loopback
port and verify that a signed-in user can load the board and see attachments.
Switch the reverse proxy to the candidate after the check. For rollback, point
the reverse proxy to the previous gateway and native service. Keep the same
OIDC issuer, session key, database and bucket across the switch.

The backend principal derives from the verified issuer and subject, independent
of the user's email or display name. Uploads accept one attachment per request
up to 8 MiB. Downloads stream through the gateway as attachments. Each principal
has a separate object prefix.

Use [the gateway acceptance driver](../../../tests/workboard_gateway.py) with a
dedicated test PostgreSQL database, a Dex issuer with two configured users, and
an S3-compatible endpoint. The test uploads real binary payloads through S3,
reads them back and verifies that different OIDC identities see separate
items and attachments.
