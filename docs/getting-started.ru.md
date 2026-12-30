# Начать работу с NEX

**SDK 2.5.0** доступен для macOS ARM64, Windows x64, Linux x86-64 и Linux ARM64. Новые проекты используют язык **0.30**.
SDK использует 0.30 для обычной разработки. Старые графы можно просматривать и мигрировать.
Обычный CLI поддерживает читаемый исходный код, runtime-контракты и явную
миграцию старых графов с сохранением истории.

[English](getting-started.en.md) · [Описание](overview.ru.md)

Выберите опубликованный тег, у которого в разделе Assets есть архив для вашей ОС
и процессора, а также файл `SHA256SUMS`. Системные требования указаны
в описании релиза. [Свежий релиз на GitHub](https://github.com/sae-ru/NEX/releases/latest)

После установки выполните `nex doctor --json`. Для этого выпуска ожидаются `version` равное `2.5.0` и `language` равное `0.30`. В новом проекте выполните `nex find "opencv" --limit 1`. [Инструкция по пакетам](native-packages.ru.md) объясняет, какие операции требуют внешних библиотек.

Для [сборки в один файл](standalone.md) выберите тег `v2.5.0+standalone.1`. Исходный выпуск `v2.5.0` сообщает ту же версию. В новой сборке `nex help build` показывает параметр `--standalone`.

## Установить SDK для Linux или Windows из релиза

Откройте пустой каталог, в котором хотите хранить SDK. При запуске команд
введите тег релиза и **точное имя архива** из списка Assets. Храните весь
распакованный каталог вместе. PATH изменяется только в текущем терминале.

**Linux (Bash).** Команда `uname -m` показывает архитектуру, а
`getconf GNU_LIBC_VERSION` — системную версию glibc. Для SDK 2.5.0 выберите один
из архивов ниже. Контрольная сумма каждого есть в `SHA256SUMS`.

| Система | Архив |
| --- | --- |
| x86-64 с glibc 2.38 или новее | [Стандартный x86-64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-x86_64.tar.gz) |
| ARM64 с glibc 2.38 или новее | [Стандартный ARM64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-arm64.tar.gz) |
| Astra Linux x86-64, проверено на glibc 2.28 | [Astra x86-64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-x86_64-glibc2.28.tar.gz) |
| Debian 12 ARM64, проверено на glibc 2.36 | [Debian ARM64](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-sdk-2.5.0-linux-arm64-glibc2.36.tar.gz) |

Архив Astra содержит файлы C/C++ для линковки. Debian и стандартные архивы
используют заголовки и стартовые объектные файлы GCC из системы.
Для `--standalone` также нужна статическая библиотека C для целевой платформы.
Требования к библиотекам каждого архива указаны в релизе и в `share/nex/sdk-bundle.json`.
Для скриптов SDK нужен Python 3.10 или новее. [Проверки установки на Astra и Debian](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/qualification-legacy-linux.json)

```bash
read -r -p 'Release tag: ' tag
read -r -p 'Archive filename: ' archive
url_tag=$(printf '%s' "$tag" | sed 's/+/%2B/g')
url="https://github.com/sae-ru/NEX/releases/download/$url_tag"
curl -fL "$url/$archive" -o "$archive" &&
  curl -fL "$url/SHA256SUMS" -o SHA256SUMS &&
  awk -v name="$archive" '$2 == name {print; ++found} END {if (found != 1) exit 1}' SHA256SUMS > "$archive.sha256" &&
  sha256sum --check --strict "$archive.sha256" &&
  tar -xzf "$archive" &&
  sdk_bin="$(pwd -P)/${archive%.tar.gz}/bin" &&
  test -x "$sdk_bin/nex" &&
  export PATH="$sdk_bin:$PATH" &&
  nex doctor --json
```

**Windows x64 (PowerShell).** Выберите `nex-sdk-<версия>-windows-x86_64.tar.gz`
и сверьте его контрольную сумму по файлу `SHA256SUMS`. Для распаковки используется системная команда `tar.exe`.

Выполните команды в обычном PowerShell. Для скриптов SDK установите Python
3.10+ для Windows. Для веб-проектов также нужны Node.js 22.18+ и npm. Для живой
отладки установите LLDB и lldb-dap для Windows.

```powershell
$tag = Read-Host 'Release tag'
$archive = Read-Host 'Archive filename'
$url = "https://github.com/sae-ru/NEX/releases/download/$([Uri]::EscapeDataString($tag))"
Invoke-WebRequest -UseBasicParsing -ErrorAction Stop -Uri "$url/$archive" -OutFile $archive
Invoke-WebRequest -UseBasicParsing -ErrorAction Stop -Uri "$url/SHA256SUMS" -OutFile SHA256SUMS
$entries = @(Get-Content -LiteralPath SHA256SUMS -ErrorAction Stop | Where-Object {
    $fields = $_.Trim() -split '\s+', 2
    $fields.Count -eq 2 -and $fields[1] -ceq $archive
})
if ($entries.Count -ne 1) { throw 'Expected exactly one checksum for the archive' }
$sum = ($entries[0].Trim() -split '\s+', 2)[0]
if ($sum -notmatch '^[0-9a-fA-F]{64}$' -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $archive -ErrorAction Stop).Hash -ine $sum) {
    throw 'Archive checksum or filename mismatch'
}
tar.exe -xzf $archive
if ($LASTEXITCODE -ne 0) { throw 'Archive extraction failed' }
$bin = (Resolve-Path -LiteralPath (Join-Path ($archive -replace '\.tar\.gz$', '') 'bin') -ErrorAction Stop).Path
if (!(Test-Path -LiteralPath (Join-Path $bin 'nex.exe') -PathType Leaf)) { throw 'Missing bin/nex.exe' }
$env:Path = "$bin;$env:Path"
nex.exe doctor --json
```

Затем в том же терминале перейдите в свой обычный каталог проектов и
[создайте приложение](#создать-приложение). Если в релизе нет SDK для вашей
платформы, воспользуйтесь инструкцией по сборке из исходников ниже.

## Установить SDK для macOS ARM64

Для нативной сборки под macOS компилятор из SDK 2.5.0 определяет путь через
`xcrun --sdk macosx --show-sdk-path`, если переменная `SDKROOT` не задана.
Это работает и при прямом вызове из редактора или сгенерированного сценария.
Явно выбранный компилятор и настройки сборки сохраняют приоритет.

Перед полной проверкой SDK выполните в том же терминале `export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"`. Скрипт `sdk_acceptance.py` собирает пример на C11 напрямую через Clang, которому нужен путь к заголовкам Apple. [Подробная инструкция](sdk.md#relocatable-macos-development-bundle-027-under-validation)

[SDK 2.5.0](https://github.com/sae-ru/NEX/releases/tag/v2.5.0%2Bstandalone.1) требует macOS 27.2+ на ARM64, Apple command-line
tools с macOS SDK и Python 3.10+. Для веб-сборок нужны также Node.js 22.18+ и npm.
Переносимый архив для разработки включает выбранный компилятор и зависимости
библиотек. Храните весь распакованный каталог вместе.

В пустом каталоге введите тег релиза (например, `v2.5.0+standalone.1`). Архив останется
в этом каталоге. Для каждого тега создаётся отдельный каталог под `~/.local/nex`,
даже если версия SDK совпадает.

```sh
printf 'Release tag (e.g. v2.5.0+standalone.1): '
IFS= read -r tag
printf 'Archive filename (e.g. nex-sdk-2.5.0-macos-arm64.tar.gz): '
IFS= read -r archive
url_tag=$(printf '%s' "$tag" | sed 's/+/%2B/g')
url="https://github.com/sae-ru/NEX/releases/download/$url_tag"
sdk_dir="$HOME/.local/nex/$tag"
curl -fL "$url/$archive" -o "$archive" &&
  curl -fL "$url/SHA256SUMS" -o SHA256SUMS &&
  awk -v name="$archive" '$2 == name {print; ++found} END {if (found != 1) exit 1}' SHA256SUMS > "$archive.sha256" &&
  shasum -a 256 -c "$archive.sha256" &&
  mkdir -p "$sdk_dir" &&
  tar -xzf "$archive" -C "$sdk_dir" &&
  sdkroot_path="$(xcrun --sdk macosx --show-sdk-path)" &&
  export SDKROOT="$sdkroot_path" &&
  export PATH="$sdk_dir/${archive%.tar.gz}/bin:$PATH" &&
  nex doctor --json &&
  nex describe --kind index --json
```

[Результаты приёмки](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/qualification.json) закрепляют
исходный коммит, архив и проверки перенесённой/восстановленной установок.
Подписи ad-hoc. Developer ID и notarization остаются отдельными этапами.

## Собрать актуальную версию

Установите C++20, CMake3.25+, LLVM **и MLIR22.1.x или 23.1.x**, SQLite3.37+, OpenSSL **3 или4**,
Z3 с файлами разработки и Python3.10+. Для веба/TypeScript нужны Node.js22.18+
и npm. Нативному исполнению нужен компилятор/SDK целевой платформы, живой
отладке — совместимый LLDB. Сохраняйте `web/package-lock.json` репозитория.

В Unix полному набору тестов исходников также нужны matching LLVM `ld.lld` и `llvm-ar`
для [проверок выбора ELF-библиотек](native-runtime-search.md). Если ELF LLD
установлен отдельно, добавьте `-DNEX_ELF_TEST_LD=/absolute/path/to/ld.lld` к
команде конфигурации CMake ниже. Этот параметр независим от `NEX_WASM_LD`.

```sh
git clone --branch main https://github.com/sae-ru/NEX.git
cd NEX
git rev-parse HEAD
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
npm --prefix web ci --cache "$PWD/build/npm-cache" --ignore-scripts --no-audit --no-fund
NEX_TSC="$PWD/web/node_modules/typescript/bin/tsc" \
NEX_NPM_CACHE="$PWD/build/npm-cache" \
ctest --test-dir build --output-on-failure
cmake --install build --prefix /absolute/path/to/nex-sdk
export PATH="/absolute/path/to/nex-sdk/bin:$PATH"
nex doctor --json
nex describe --kind index --json
```

В Windows обычной установке через CMake с LLVM-MinGW могут понадобиться DLL из
`clang64/bin` того комплекта, которым собирали NEX. Запустите установленный
`nex.exe` в оболочке сборки или добавьте этот каталог в PATH текущего сеанса
PowerShell. У переносимого архива выпуска необходимые DLL лежат рядом с
`nex.exe`. [Установка переносимого SDK Windows](#установить-sdk-для-linux-или-windows-из-релиза)

```powershell
$llvmBin = (Resolve-Path -LiteralPath (Read-Host 'Каталог bin LLVM-MinGW из сборки NEX') -ErrorAction Stop).Path
$env:Path = "$llvmBin;$env:Path"
$prefix = (Resolve-Path -LiteralPath (Read-Host 'Каталог установки CMake') -ErrorAction Stop).Path
& (Join-Path $prefix 'bin/nex.exe') doctor --json
```

Полный набор тестов исходников включает TypeScript, даже если вашему приложению
не нужен браузерный клиент. `npm ci` устанавливает точные версии из lock-файла;
`NEX_TSC` и `NEX_NPM_CACHE` выбирают этот компилятор и заполненный кэш для тестов.
Команды выше выполняются из корня репозитория. В PowerShell перед CTest задайте:

```powershell
$env:NEX_TSC = (Resolve-Path web/node_modules/typescript/bin/tsc).Path
$env:NEX_NPM_CACHE = (Resolve-Path build/npm-cache).Path
ctest --test-dir build --output-on-failure
```

Укажите `LLVM_DIR`, `MLIR_DIR`, `OPENSSL_ROOT_DIR`, `NEX_Z3_ROOT`, если CMake не
находит выбранные зависимости. Дополнительным DNS/HTTP-группам нужны явные
`NEX_CARES_PREFIX` / `NEX_HTTP_PREFIX`. Там, где нет автоматического определения
владельца файлов, тестам упаковки нужен настоящий операторский
`NEX_PACKAGE_NOTICES_FILE`. Число тестов зависит от конфигурации. Рецепты:
[SDK](sdk.md), [Linux](linux.md), [Windows](windows-handoff-current.md).
Используйте согласованный OpenSSL 3 или 4: оба диапазона принимаются, OpenSSL 4 проверен на Fedora 45.
Приёмка SDK относится к конкретному архиву; см. [руководство SDK](sdk.md) и
[результаты платформ](../README.ru.md#состояние-разработки).

## Прежние архивы SDK

Выберите архив для своей платформы в [GitHub Releases](https://github.com/sae-ru/NEX/releases)
и проверьте опубликованную SHA256 перед распаковкой. Для каждого выпуска
указаны исходный коммит, поддерживаемый компьютер и область приёмки.

[Квитанция macOS ARM64 SDK0.162](releases/0.162.0.json) закрепляет точный архив
`nex-sdk-0.162.0-macos-arm64-development.tar.gz`, минимум macOS27.0:

```text
SHA256 c1393c94709d3e3290d39b1a60da7ad78e28705bfa6cea539e74ff7e40bc6208
```

Это исторический архив 0.162.0. Для текущей реализации выберите соответствующий
опубликованный SDK или соберите снимок исходников по инструкции выше и проверьте
фактические `doctor` и `describe`. Клонирование
`main` выбирает опубликованный HEAD ветки: его версия может отличаться от ещё
не опубликованного рабочего checkout. [Версия 0.159](https://github.com/sae-ru/NEX/releases/tag/v0.159.0)
тоже сохраняет свою отдельную историческую область.

Храните `bin/nex` и `share/nex` вместе. Выбирайте свою ОС/архитектуру: бинарник
macOS ARM64 не запускается под Windows. Обычная установка CMake использует
локальные зависимости; переносимые архивы требуют отдельной проверки замыкания
зависимостей и переноса. В квитанции0.162 проверены настоящие Python3.10.22/3.14.9,
запрет чтения исходников и зависимостей, перенесённый и восстановленный SDK без
права записи, веб-сборки и живая отладка. Внутренние ресурсы архива закреплены
снимком; актуальный статус публикации смотрите в этой инструкции в Git.

Проверьте версии языка, инструментария и пути через `doctor` и `describe`.
При работе из GUI-агента выполните эти команды и в его терминале.

## Создать приложение

```sh
nex init my-app --language-version 0.30
cd my-app
nex check --json
nex test --json
nex run --json
nex build --profile release --json
```

Редактируйте `.nex` и повторяйте check/test. Собранная нативная программа может работать без
NEX и LLM, когда доступны её фактические зависимости среды исполнения и системы.
Путь артефакта указан в JSON сборки. [examples/learn](../examples/learn)
показывает значения, типизированные ошибки и параллельную обработку данных на CPU.

`nex.json` задаёт язык, вход и библиотеки. `nex.build.json` добавляет компоненты,
а `nex lock` закрепляет зависимости. Старой истории графа нужна явная миграция;
замена номера версии её не выполняет.

## Что хранить в Git

Исходники, манифесты, lock-файлы, тесты, согласованные постановки задач и контракты, нужные
ресурсы и конфигурацию сборки. Исключайте пароли, локальные разрешения (grants), ключи,
кэши, бинарники и `node_modules`. [Пример `.gitignore` и команды Git для проекта](quickstart.md#3-что-хранить-в-git)

До первого `git add` добавьте в корневой `.gitattributes` следующую строку и
сохраните файл в Git.

```gitattributes
*.nex -text
```

В `nex.lock.json` записаны хеши точных байтов исходников импортированных
библиотек. С этим правилом Git сохраняет окончания строк LF и CRLF даже при
`core.autocrlf=true` в Windows. Если после клонирования появился `E_LOCK`,
выполните `git ls-files --eol -- '*.nex'` и сравните библиотеку с исходной
рабочей копией перед обновлением хеша. Добавьте исходники библиотек из
`vendor/` в Git вместе с манифестом и lock-файлом. В клоне запустите
`nex test --json`.

Git исходников сам по себе не хранит полную историю ревизий/ID семантического
хранилища. Для неё используйте snapshot/export отдельно от генерируемых кэшей:

```sh
nex snapshot --directory ../my-app-snapshot --json
```

При распространении runtime-кода NEX сохраняйте его [MIT-уведомление](../LICENSE)
и уведомления сторонних компонентов. Для собственных исходников приложения
можно выбрать свою лицензию.

Перед переносом хранилища или сменой языка прочитайте [snapshots](snapshots.md),
[history](history.md) и [руководство миграции на текущий язык](source-contract-migration.md).
Для графов до 0.18 поле `origin_verified: false` означает, что историческая
семантическая идентичность не подтверждена. Даже при `target_valid: true`
сначала проверьте архивный исходник и перенос отдельной копии, сохранив оригинал.

## Как подключить LLM

Установите [NEX Developer Tools 0.1.22](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.22) отдельно. В [архивы SDK 2.5.0](sdk-build.md#agent-tools-in-the-installed-sdk) входит тот же навык.
Поставьте каталог `bin` этого SDK первым в PATH текущего сеанса. Команда
`nex describe --field source_syntax --json` покажет доступный синтаксис.

Дайте модели [BOOTSTRAP](../llm/BOOTSTRAP.md) и [контракт программирования](../llm/SYSTEM_PROMPT.md).
Она должна получать возможности от компилятора, запрашивать ограниченный
контекст символов и проверять поведение. [LEARNING](../llm/LEARNING.md) содержит
краткую точку входа. Приёмку определяют компилятор и тесты, а не уверенность ответа.

Чтобы работать с Hermes или Codex, добавьте инструкции в `AGENTS.md` рядом с
`nex.json` и сохраните файл в Git вместе с приложением.

```markdown
Сохрани версию языка из nex.json. Прочитай `nex guide --kind prompt` один раз для этой сборки SDK.
При упавшем тесте один раз для этой сборки проверь `nex help test`. Если там есть `--repair-context`, запусти `nex test ENTRY --repair-context --json`, подставив entry из nex.json. Иначе используй `python3 nex-repair-context.py` (в Windows — `py -3 nex-repair-context.py`). Начни с проверки assert и фрагмента функции.
После правки запусти `nex test --symbol NAME --json` на текущем коде. Для всего проекта запусти `nex test --json`.
```

Для готовых архивов SDK 1.0 скачайте скрипт рядом с `nex.json`.
В этом каталоге запустите `python3 nex-repair-context.py`, а в Windows —
`py -3 nex-repair-context.py`. Скрипт возьмёт точку входа из проекта и найдёт
`nex` в PATH. Передайте агенту полученный JSON. Если для исправления нужен
код вызываемой функции, выберите её команду из `repair_context.inspect`.
[Скачать скрипт](https://github.com/sae-ru/NEX/releases/download/v1.0.0/nex-repair-context.py) · [Контрольные суммы](https://github.com/sae-ru/NEX/releases/download/v1.0.0/SHA256SUMS)

### Hermes

Распакуйте [отдельный навык 0.1.22](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-programming-0.1.22.zip) в `~/.hermes/skills/`. Файл должен оказаться в `~/.hermes/skills/nex-programming/SKILL.md`. В Hermes вызовите `/nex-programming`. [Руководство по навыкам Hermes](https://hermesagent.com/docs/user-guide/features/skills)

Запустите `hermes` из каталога приложения. Команда `/context` в Hermes показывает,
какие инструкции проекта он загрузил. Если в проекте есть собственный `.hermes.md`,
добавьте инструкции NEX в него. Попросите агента выполнить в своём терминале
`nex doctor --json`, затем `nex test --json`. Для терминала Docker или SSH команда
`nex` должна быть доступна внутри соответствующего окружения.

### Codex

Установите NEX Developer Tools 0.1.22 и откройте каталог проекта. В новом чате
Codex вызовите `$nex-developer-tools:nex-programming`. [Скачать плагин Codex](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-developer-tools-0.1.22-codex.zip) · [Инструкция установки](codex-plugin-install.md#установка)

### Claude Code

Установите NEX и проверьте, что `nex doctor` запускается в том же окружении,
что и Claude Code. Подключите каталог плагинов из локальной копии NEX:

```sh
claude plugin marketplace add /абсолютный/путь/к/NEX
claude plugin install nex-developer-tools@nex-plugins
```

В SDK, собранном из этих исходников, каталог находится в `<sdk>/share/nex`.
Когда манифест появится в основной ветке GitHub, можно скачать только
каталог и папку плагина:

```sh
claude plugin marketplace add sae-ru/NEX --sparse .claude-plugin plugins/nex
```

В Claude Code откройте папку приложения и введите
`/nex-developer-tools:nex-programming Исправь упавший тест и запусти его снова.`
Если нужен навык для одного проекта, скопируйте весь каталог
`plugins/nex/skills/nex-programming` в `.claude/skills/` приложения и вызовите
`/nex-programming`. [Установка плагинов в Claude Code](https://code.claude.com/docs/en/plugins/install)

### DeepSeek Harness

Скачайте [nex-programming-0.1.22.zip](https://github.com/sae-ru/NEX/releases/download/v2.5.0%2Bstandalone.1/nex-programming-0.1.22.zip) и распакуйте в `.agents/skills/` в корне приложения. Harness найдёт файл `.agents/skills/nex-programming/SKILL.md` и загрузит инструкции по запросу.

Чтобы получить навык из текущей ветки `main`, выполните команды Git в Bash или PowerShell.

```sh
git clone --depth 1 --filter=blob:none --sparse https://github.com/sae-ru/NEX.git nex-skill-src
git -C nex-skill-src sparse-checkout set plugins/nex/skills/nex-programming
```

Скопируйте весь каталог `nex-skill-src/plugins/nex/skills/nex-programming` в `.agents/skills/` в корне приложения NEX. Сохраните его в Git, чтобы навык получили и другие разработчики. Для всех ваших проектов скопируйте каталог в `~/.dsh/skills/` или в `skills/` внутри настроенного каталога DSH.

Откройте проект в Harness и введите `/nex-programming Исправь упавший тест и запусти его снова.` Добавьте `nex` в PATH терминала агента или передайте ему полный путь к программе. Harness Desktop 0.2.2-rc.5 загрузил навык из обоих каталогов. В примере из комплекта после исправления результата с 23 на 42 прошёл нативный тест. [Навык на GitHub](https://github.com/sae-ru/NEX/tree/main/plugins/nex/skills/nex-programming) · [Как Harness находит навыки](https://github.com/deepseek-ai/deepseek-harness/blob/master/docs/subsystems/skills.md)
