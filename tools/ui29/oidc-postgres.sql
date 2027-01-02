-- Apply once in a dedicated session database as its owner. Grant the runtime
-- role SELECT, INSERT, UPDATE and DELETE on this table only.
CREATE TABLE IF NOT EXISTS public.nex_oidc_sessions_v1 (
    scope text NOT NULL,
    handle text NOT NULL CHECK (handle ~ '^s[0-9a-f]{64}$'),
    payload text NOT NULL,
    expires_at bigint NOT NULL,
    revision bigint NOT NULL DEFAULT 0,
    PRIMARY KEY (scope, handle)
);
CREATE INDEX IF NOT EXISTS nex_oidc_expiry_v1
    ON public.nex_oidc_sessions_v1 (scope, expires_at);
