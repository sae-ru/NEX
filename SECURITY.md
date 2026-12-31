# NEX security policy

## Report a vulnerability privately

Use [Report a vulnerability](https://github.com/sae-ru/NEX/security/advisories/new)
on GitHub. Keep details in the private report until disclosure is coordinated.
Use [public issues](https://github.com/sae-ru/NEX/issues) for ordinary bugs and
feature requests.

Please include the following information when available.

- The SDK version or commit, operating system, architecture and build profile.
- The affected component, such as the compiler, runtime, SDK tools, an adapter
  or an application built with NEX.
- The expected behavior, observed impact and any required configuration or
  permissions.
- A minimal example with synthetic data and steps to reproduce the behavior.
  For generated binaries, include the build key or binary digest if available.

Remove credentials, private keys, personal data and proprietary source code
from logs and examples before sharing them.

## Versions and fixes

The [latest stable SDK](https://github.com/sae-ru/NEX/releases/latest) and
`main` are the starting points for security fixes. At SDK 2.8.0 the current
source language is 0.30. The [compatibility policy](docs/compatibility.md)
describes language and graph migration. It does not guarantee security
backports to older SDKs. Reports about older versions are welcome.

Maintainers use the private report to discuss reproduction, affected
versions, mitigations and disclosure timing. Check
[security advisories](https://github.com/sae-ru/NEX/security/advisories)
and [release notes](https://github.com/sae-ru/NEX/releases) for published
fixes. If a fix affects generated code or the linked runtime, rebuild and
redeploy affected applications with the corrected SDK.
