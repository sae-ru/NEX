![NEX. Путь от упавшего теста к функции в примере доски задач.](docs/assets/nex-header.svg)

# NEX — Neural Execution Language

**Язык и SDK для разработки с ИИ-агентом.** Новый агент получает незнакомый репозиторий, находит функцию по упавшему тесту и собирает проверенный бинарник. Рабочему приложению модель не нужна.

[Скачать SDK 2.8.0 с `--standalone`](https://github.com/sae-ru/NEX/releases/tag/v2.8.0) · [Быстрый старт](#запустите-первую-программу) · [VS Code](#разработка-в-vs-code) · [Агенты для разработки](#разработка-с-агентом) · [English](README.md)

[![Core CI](https://github.com/sae-ru/NEX/actions/workflows/core.yml/badge.svg?branch=main)](https://github.com/sae-ru/NEX/actions/workflows/core.yml) · [Запросить функцию](https://github.com/sae-ru/NEX/issues) · [MIT](LICENSE) · [Language 0.30](docs/language.md)

[Что нового в SDK 2.8.0](#что-нового-в-sdk-280) · [Пример с переводами](examples/source-syntax/README.md) · [Проверка автоисправлений](docs/local-repair-030-2026-12-12.ru.md)

**Стабильный SDK 2.8.0 · язык 0.30 · [NEX Developer Tools 0.1.22](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.22).** Соберите утилиту или HTTP-сервер в один исполняемый файл. На машине запуска SDK не нужен. [Проверки по платформам](https://github.com/sae-ru/NEX/releases/download/v2.8.0/qualification.json)

[Пакеты и OpenAPI](docs/native-packages.ru.md) · [Внешний JSON](docs/external-json.md) · [JetStream без Python](docs/dependency-clients.md#jetstream) · [Импорт и проверка моделей](docs/model-tools.md) · [Нативные тензоры, ONNX Runtime, OpenCV, GPU и NPU](docs/tensor.md) · [Замеры тензорных операций](docs/sdk-2.2-checks.md)

[Плотные массивы и SIMD](docs/dense.md) · [Модели ONNX, RKNN и PyTorch](docs/models.md#reusable-model-sessions) · [Измерения на CPU, Metal и CUDA](docs/nex-2.0.md)

## Запустите первую программу

**Скачайте SDK 2.8.0**, чтобы попробовать `nex find`, `nex prompt` и `nex sample`. [Windows x64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-windows-x86_64.tar.gz) · [macOS 27.2+ ARM64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-macos-arm64.tar.gz) · [Linux x86-64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-x86_64.tar.gz) · [Linux ARM64](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-arm64.tar.gz)

Есть отдельные архивы для Linux со старыми версиями glibc. [Astra Linux x86-64, glibc 2.28](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-x86_64-glibc2.28.tar.gz) · [Debian 12 ARM64, glibc 2.36](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-sdk-2.8.0-linux-arm64-glibc2.36.tar.gz) · [Как выбрать архив](docs/getting-started.ru.md#установить-sdk-для-linux-или-windows-из-релиза)

В SDK есть [пул PostgreSQL и потоковые курсоры](docs/stdlib-application.md#sqlite-and-postgresql)
и [диагностика задержек HTTP и SQL](docs/server.md#sql-incident-traces-for-native-task-handlers).
Будущие задачи перечислены в [PLAN.md](PLAN.md).

Сверьте контрольную сумму, распакуйте архив и добавьте каталог `bin` в PATH. Затем выполните команды ниже. [SHA256SUMS](https://github.com/sae-ru/NEX/releases/download/v2.8.0/SHA256SUMS) · [Требования](https://github.com/sae-ru/NEX/releases/tag/v2.8.0)

```sh
nex doctor --json
nex init nex-demo
cd nex-demo
nex test
nex run
```

Тест `app::sum_test` пройдёт, а программа напечатает `55`. Чтобы увидеть
диагностику, замените `total + i` на `total - i` в `src/main.nex` и
выполните `nex test --json`. Перед сборкой верните `total + i`.

В примере Workboard есть браузерный интерфейс, нативный HTTP-сервер и SQLite.
[Исходники и запуск Workboard](examples/workboard/README.md)

### Как получить один исполняемый файл

В каталоге `nex-demo` выполните

```sh
mkdir dist
nex build src/main.nex --standalone -o dist/hello
```

Скопируйте на другую машину с той же ОС и архитектурой только `dist/hello`. Программа напечатает `55`. В Windows укажите `-o dist/hello.exe`.

Для HTTP-сервера с точкой входа `main.nex` используйте `nex build main.nex --target server --standalone -o dist/backend`. Поддерживаемые библиотеки, включая SQLite и OpenSSL, и тексты лицензий входят в бинарник. Настройки, сертификаты, база данных и веб-ресурсы остаются отдельно. Для PostgreSQL и внешних библиотек через FFI выберите обычную сборку.

[Возможности и ограничения](docs/standalone.md) · [Результаты проверок автономных программ](https://github.com/sae-ru/NEX/releases/download/v2.8.0/standalone.json)

## Что нового в SDK 2.8.0

- [Мобильным приложениям](docs/mobile.md) доступны камера, геолокация, файлы, уведомления, датчики и другие функции устройства. [Пример](examples/mobile-device) проверяет две операции с числами float32 через OpenGL ES на Android и Metal на iOS. Профиль HyperOS предназначен для Xiaomi на базе Android. Поддержка HarmonyOS экспериментальная.
- [Диагностика памяти](docs/memcheck.md) связывает оставшиеся выделения с функциями и ревизиями графа. В стартовом проекте выполните `nex memcheck src/main.nex --stress --iterations 5 --json`.
- [Новые библиотеки](docs/sdk27.md) добавляют многомерные представления, диапазоны, отбор по рангу, плотные числовые массивы, двоичные протоколы, преобразование чисел, временную память и обработку ошибок.

### Серверные возможности, появившиеся в SDK 2.5

Сервер может дождаться события от базы данных, проверить сессию по заголовкам и вернуть ответ в нужном клиенту формате. Для каждой операции есть пример. Выполните команду из последнего столбца в каталоге проекта.

| Задача | API | Пример |
| --- | --- | --- |
| Получить уведомление после фиксации транзакции | [LISTEN и NOTIFY](docs/stdlib-application.md#postgresql-listen-and-notify) на отдельном соединении с отменой и таймаутом | `nex find "postgresql listen notify"` |
| Проверить Bearer и Cookie в приложении | [Бинарный HTTP](docs/server.md#binary-api-and-application-authentication), повторяющиеся заголовки, ответы 206 и 416 | `nex find "http api headers"` |
| Получить одинаковые байты JSON для ETag | [Сортировка ключей, экранирование и разделители](docs/external-json.md#deterministic-formatting) | `nex find "json dumps"` |
| Слушать каналы между запусками задач | [Служба уведомлений PostgreSQL](docs/stdlib-application.md#postgresql-notification-service) | `nex find "postgres service listen"` |
| Авторизовать WebSocket на том же сервере | [Маршруты и Upgrade](docs/server.md#multiple-routes-and-websocket-admission) | `nex find "http websocket upgrade"` |
| Отправить уведомление PostgreSQL группе клиентов WebSocket | [Подписки и доставка](docs/server.md#push-to-an-authorized-websocket-topic) | `nex find "websocket push"` |
| Остановить выполняющийся запрос из другого POST | [Кооперативная отмена операций](docs/server.md#cooperative-cancellation-between-requests) | `nex find "http cancel operation"` |
| Передать большой буфер нативной задаче | [Лимит двоичных данных FFI](docs/task-foreign-prototype.md#binary-task-arguments) | `nex find "ffi bytes"` |

Для первого примера нужны libpq и `NEX_POSTGRES_DSN`. Передача авторизации приложению требует явного флага `--api-auth handler`. Обычная проверка учётных данных включена по умолчанию.

### Как найти и закрепить версию пакета

Команда `nex find` ищет по задаче в проекте, стандартной библиотеке и пакетах SDK. Попробуйте в новом проекте найти операцию OpenCV и подключить её исходники.

```sh
nex find "opencv" --limit 1
nex dep add nex_adapters@0.1.0 --registry https://raw.githubusercontent.com/sae-ru/NEX/8ef85ef0769983369c8157bdaabfa6982488e80a/registry
nex dep verify --json
```

Для установки без сети укажите в `--registry` путь к каталогу `share/nex/registry` распакованного SDK. Эти команды проверяют пакет и его зависимости. Для выполнения операции установите [адаптер OpenCV](tools/optional_packages/README.md). Именно этот пакет запускает отдельный процесс Python. [Нативный адаптер OpenCV](docs/tensor.md) работает в процессе приложения. Для работы с C и C++ внутри процесса используйте [генератор привязок](docs/native-packages.ru.md). Для REST API доступен `nex openapi`.

В SDK есть [массивы чисел, изменяемые контейнеры и SIMD](docs/dense.md), [отображение файлов](docs/files.md) и [повторное использование сессий моделей](docs/models.md#reusable-model-sessions). Драйверы и библиотеки моделей устанавливаются отдельно.

### Пример на языке 0.30

В примере второй перевод создаётся на основе первого. Поля можно перечислять в любом порядке. `with` меняет сумму в копии, поэтому первый перевод сохраняет исходное значение. Для проверки сохраните код в `main.nex` и выполните `nex test main.nex --json`.

```nex
module payments;

struct Transfer {
  source: str;
  destination: str;
  cents: i64;
}

fn total(items: list<Transfer>) -> i64 {
  var sum = 0;
  for item in items {
    sum = sum + item.cents;
  }
  return sum;
}

test fn copy_keeps_original() -> unit {
  let first = Transfer(destination: "B", source: "A", cents: 1000);
  let second = first with { cents: 500 };
  assert(first.cents == 1000);
  assert(total([first, second]) == 1500);
}
```

- **Типы и структуры.** Для `let` и `var` компилятор выводит тип из начального значения. Если данных недостаточно, укажите тип явно, например `let ids: list<i64> = [];`. Выражения в именованных полях выполняются один раз в порядке записи.
- **Цикл `for`.** Можно обойти список, строку по символам Unicode или байтовую последовательность. Цикл запоминает исходную последовательность при входе. Переприсваивание переменной внутри цикла не меняет обход.
- **Результаты и присваивания.** Для каждого `result<T>` компилятор проверяет чтение до перезаписи или выхода на каждом анализируемом пути. Учитываются ветки, `match`, циклы, короткое замыкание, `?`, исключения и `finally`. Для прочих локальных значений достаточно одного достижимого чтения. Потерянный результат даёт `E_UNUSED_RESULT`, непрочитанное значение или отброшенное чистое выражение — `E_UNUSED_VALUE`. Для намеренного пропуска есть `discard: expr;`.
- **Переход на строгую проверку.** `nex init` включает `"strict_results": true`. В существующем проекте без этой настройки `nex check` показывает предупреждения. Сначала запустите `nex check --strict --json`, исправьте замечания и затем включите настройку в `nex.json`. При `apply` и `import` действует политика принимающего проекта.

| Задача | Команда и результат |
|---|---|
| Проверить исправления | [`nex fix --all --json`](docs/fixes.md) последовательно проверяет до 16 правок в одном файле. Поддерживаются опечатки в именах и полях, распространение ошибки через `?` и сохранение результата `push`, `set` или `with`. После просмотра примените `nex fix --all --apply --json` и повторите тесты. При отказе файл останется без изменений. |
| Разобрать упавший тест | [`nex test --show-values --json`](docs/diagnostics.md#assertion-values) показывает ограниченные по размеру значения операндов. Для сравнения на равенство доступны `actual` и `expected`. Проверьте `truncated`. Включайте вывод только на данных, которые можно записывать в журнал. |
| Передать агенту нужный код | `nex context --kind brief --symbol payments::total --json` показывает исходник, сигнатуры вызовов и связанные тесты. Контекст функции и `nex test --repair-context --json` раскрывают вызовы из замыканий и контрактов, скрывая служебные функции. |
| Найти подходящий API | [`nex find "сохранить текст в файл" --limit 1`](docs/cli.md#checking-and-testing-030-source) различает чтение и запись. Запрос `nex find "group by" --limit 1 --json` возвращает пример группировки. Сигнатуры берутся из выбранного SDK. |
| Найти ошибку внутри диапазона | В каталоге [примера с переводами](examples/source-syntax/README.md) выполните `nex contract --kind boundaries --symbol transfers::fee --directory generated --json`. Запустите полученную команду `test_argv` в каталоге `generated`. |

[Генератор тестов по контрактам](docs/source-contracts.md#boundary-tests) принимает чистые функции с 1–8 параметрами. Поддерживаются `i64`, `bool`, `str`, списки и структуры, в том числе вложенные. Генератор проверяет, допускают ли предусловия пустые строки и списки, один элемент и значения у границ длины. Лимиты генерации доступны через `nex describe --field source_syntax.boundary_tests --json`. Поле `counterexamples` содержит найденные входы, а статус `partial` указывает на неполный анализ. Пустой список контрпримеров не доказывает корректность.

В [локальном эксперименте на Qwen3.8 27B](docs/local-repair-030-2026-12-12.ru.md) предварительный запуск `nex fix` исправил 4 из 10 небольших задач. Остальные 6 потребовали обращения к модели. Расход сократился с 1314 до 837 токенов, на 36,3% относительно прямых запросов на NEX. Результат относится к этому набору задач.

## Попробуйте на настоящей ошибке

На доске задач перетащите карточку дважды. Сервер подтверждает второй ход, затем приходит ответ на первый. Карточка возвращается в прежнюю колонку. В репозитории есть стартовая версия с этим дефектом. Чтобы воспроизвести его, выполните из корня клона NEX:

```sh
cd experiments/quality/codex-board-late-reply/starter
nex test checks.nex --json
```

Тест `delayed_move_reply` должен упасть. Откройте эту папку в новом чате агента и дайте ему одно задание:

> Исправь обработку запоздавшего ответа сервера. Сохрани публичные сигнатуры и сетевой протокол. Запусти тот же тест после правки.

SDK умеет показать исходник функции, её вызовы и связанные тесты. Для передачи результата другому разработчику сохраните Git-коммит, ревизию из `nex check --json`, отчёт `nex build --revision <ревизия> --json` и SHA-256 бинарника. [Условие и принятое исправление](experiments/quality/codex-board-late-reply/README.md) · [Контракт CLI](docs/cli-consumer-contract.md)

## Разработка в VS Code

Установите SDK NEX и расширение **NEX Language Tools**. В VS Code откройте
**Extensions → Install from VSIX…** и выберите файл `.vsix`. Если VS Code
не находит `nex` в PATH, укажите путь к исполняемому файлу SDK в
`nex.compilerPath`. [Скачать VSIX 0.10.0](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-language-tools-0.10.0.vsix) · [Как собрать и установить расширение](editor/vscode/README.md#install-the-extension)

Откройте `examples/workboard`. Вызовите **NEX: Build Project**, выберите
**Server and Web**, затем вызовите **NEX: Run Project**. Расширение запустит
сервер и откроет приложение в браузере. Для входа скопируйте токен через
**NEX: Copy Development Token**. Сервер останавливается командой
**NEX: Stop Project**. [Инструкция Workboard](examples/workboard/README.md#build-run-and-test-in-vs-code)

## Разработка с агентом

Установите [NEX Developer Tools 0.1.22](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.22) отдельно. В готовые [архивы SDK 2.8.0](docs/sdk-build.md#agent-tools-in-the-installed-sdk) входит тот же навык. Для запроса `decimal.parse_i64` навык читает справку только по модулю `std::decimal`. В `nex.compilerPath` в VS Code укажите тот же исполняемый файл, который вызываете из терминала.

**Codex.** Добавьте каталог GitHub и установите плагин, затем в новом чате вызовите `$nex-developer-tools:nex-programming`.

```sh
codex plugin marketplace add sae-ru/NEX --ref codex-plugin-v0.1.22 --sparse .agents/plugins --sparse plugins/nex
codex plugin add nex-developer-tools@nex-plugins
codex plugin list --marketplace nex-plugins --json
```

[Скачать плагин Codex 0.1.22](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-developer-tools-0.1.22-codex.zip) · [SHA-256](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-developer-tools-0.1.22-codex.sha256)

**Claude Code.** Установите общий плагин NEX из локальной копии репозитория или из свежей сборки SDK. В каталоге приложения вызовите `/nex-developer-tools:nex-programming`. [Установка в Claude Code](docs/getting-started.ru.md#claude-code)

**Hermes и DeepSeek Harness.** Распакуйте каталог `nex-programming` из ZIP в `~/.hermes/skills/` для Hermes или в `~/.dsh/skills/` либо `.agents/skills/` проекта для DeepSeek Harness. В агенте вызовите `/nex-programming`. [Скачать навык 0.1.22](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-programming-0.1.22.zip) · [SHA-256](https://github.com/sae-ru/NEX/releases/download/v2.8.0/nex-programming-0.1.22.sha256)

Команда `nex prompt` прикладывает к заданию выбранные сигнатуры, доступный исходник точки входа и команду для правки и проверки. Полученный текст можно передать в первое сообщение любого агента. [Пример вызова](docs/cli.md#prepare-a-coding-task-before-starting-the-agent) · [Инструкции для агентов](llms.txt) · [Установка из архива](docs/codex-plugin-install.md#установка)

## Не хватает функции в языке или SDK?

Опишите задачу в `nex find`, например `nex find "сохранить текст в файл" --limit 1`. Если нужной возможности нет, [запросите её реализацию в NEX Issues](https://github.com/sae-ru/NEX/issues). Сначала поищите похожие заявки. В новой заявке укажите версии SDK и языка, целевую платформу, короткий пример и ожидаемый результат.

ИИ-агент может подготовить заявку на вымышленных данных. Публиковать её можно только с разрешения пользователя.

## Что показали измерения

### Создание программы и доработка в новом сеансе

NEX даёт агенту короткое задание с контекстом из самого проекта. Для новой программы SDK подставляет сигнатуры выбранных операций и команду для записи исходника и проверки примеров. При доработке он прикладывает текущую точку входа и сценарий запуска. Агент может начать с правки даже без истории чата.

| Нативный NEX | Выручка из CSV | Добавление возвратов | Всего токенов |
|---|---:|---:|---:|
| Прежний процесс с плагином 0.1.8 | 148 081 | 87 378 | 235 459 |
| Задание через `nex prompt` | 22 819 | 23 651 | **46 470** |

На этой задаче расход сократился на **80,3%**, включая кешированный вход и все попытки. На каждом этапе один вызов инструмента записал код и проверил примеры. Независимая приёмка сравнила результаты побайтно на 3 и 6 примерах. Измерен один прогон каждого варианта на macOS. [Методика и счётчики](experiments/quality/codex-native-csv/README.md)

### Расход токенов на примере доски задач

24 ноября 2026 года Codex (`gpt-6.2-sol`) исправил ошибку в трёх реализациях Shift board.
Запоздавший ответ сервера возвращал карточку в прежнюю колонку. Все девять правок с первой
попытки прошли открытый тест, скрытые проверки и два одинаковых сценария в Chrome.

| Язык | Принято / попыток | Вход без кеша | Вход из кеша | Выход | Всего за 3 запуска | На принятое исправление |
|---|---:|---:|---:|---:|---:|---:|
| NEX SDK 1.0.0 | 3/3 | 15 056 | 156 416 | 948 | 172 420 | 57 473 |
| C++20 | 3/3 | 17 318 | 212 992 | 1 034 | 231 344 | 77 115 |
| Python | 3/3 | 17 413 | 240 640 | 1 756 | 259 809 | 86 603 |

На этой ошибке NEX потребовал **на 25,5% меньше токенов, чем C++20, и на 33,6% меньше, чем Python**.
В сумму вошли весь вход и выход всех попыток. Вход из кеша учтён один раз.
[Методика и результаты по запускам](experiments/quality/codex-board-languages/README.md) · [Счётчики Codex и патчи](experiments/quality/codex-board-languages/results.json)

Эти прогоны проверили создание программы и ремонт незнакомого кода. Отдельная проверка для всей концепции — передать другой команде только репозиторий и архив выпуска, а спустя полгода попросить её определить ревизию бинарника, исправить новый сбой и повторить приёмку на целевых платформах. Такой сквозной результат ещё предстоит измерить.

### Другие измерения

Другие замеры Codex охватывают [складской биллинг на трёх языках](docs/codex-billing-languages-2026-11-23.ru.md), [три задачи сопровождения NEX](docs/codex-maintenance-2026-11-22.ru.md) и [диагностику в многомодульном проекте](docs/codex-multimodule-2026-11-22.ru.md). В обзоре языка также приведены результаты локальной Qwen, время пересборки и скорость исполнения программ. [Другие измерения](docs/overview.ru.md#измерения)

На одном Mac медианное время целочисленного теста составило 0,296170 с для NEX 0.162.2, 0,290189 с для C++ с проверкой переполнения и 7,610111 с для Python. [Результаты теста](docs/evidence/macos-e63-sdk-complete-0.162.2-2026-11-09.json)

## Что можно разрабатывать

Реализованы модули, обобщения и трейты, неизменяемые агрегаты, линейное
построение list/text/bytes, Unicode-строки и байты, проверяемая арифметика,
типизированные ошибки и `finally`, структурированные задачи, история графа,
компоненты проектов, нативные библиотеки, HTTP/API и браузерные адаптеры,
отладка, профилирование и ограниченная скалярная верификация.

Один проект может разделять переносимую логику между нативным сервером и
TypeScript / React / Vite клиентом. Устройства подключаются явными доверенными
провайдерами. [Подробное описание](docs/overview.ru.md) разделяет возможности
языка и фактически проверенные платформы.

## Состояние разработки

В сборке для разработки **SDK 2.9.0** используется язык **0.30**.
[Создать проект с React и Ant Design](docs/sdk29.md) можно командой `nex ui starter --directory demo`.
Для [входа через Keycloak по OIDC](docs/sdk29.md#oidc-and-keycloak) используйте `nex ui oidc --directory demo`.
Генератор и сервер работают без Python. Сервер сам обновляет токены. Для нескольких экземпляров
приложения можно включить [общие сессии в PostgreSQL](docs/sdk29.md#multiple-server-instances) через `--oidc`.
Сервер проверяет пользователя, права на запись, её версию и допустимость изменения.
В опубликованном SDK 2.8.0 этих команд ещё нет.

В [руководстве](docs/sdk27.md) описаны многомерные представления, ленивые операции, отбор по рангу, работа с двоичными данными, числами и типизированными аренами. [Мобильный адаптер](docs/mobile.md) подключает функции устройств Android, Xiaomi HyperOS и iOS по явному списку. В [примере](examples/mobile-device) показаны GPS, камера и вычисления на GPU. Поддержка HarmonyOS экспериментальная. Команда [nex memcheck](docs/memcheck.md) показывает, где выделена оставшаяся память, и проверяет серверы и ускорители.

В стабильном SDK версия компилятора **2.8.0**, языка **0.30**, ABI задач **7/8**. Графы 0.28 и 0.29
можно просматривать и явно мигрировать с сохранением истории. **SDK 2.8.0**
доступен для macOS ARM64, Windows x64, Linux x86-64 и Linux ARM64.
[Скачать SDK](https://github.com/sae-ru/NEX/releases/tag/v2.8.0) · [Совместимость](docs/compatibility.ru.md)

В SDK 1.2.0 для языка 0.30 появились потоковое чтение и запись CSV, строгий разбор десятичных целых и запись всех байтов при частичной записи в файл. [Справочник стандартной библиотеки](docs/stdlib.md#streaming-csv-and-file-io)

Проверка перехода с SDK 2.5.0 охватывает документированное поведение исходников 0.30,
публичные сигнатуры стандартной библиотеки, поля ответов CLI и восстановление
истории проекта. Четыре стандартных архива SDK сравнили с предыдущим
стабильным SDK 2.5.0. Два архива для старых glibc прошли отдельную проверку
нативной установки и запуска. [Условия совместимости](docs/compatibility.ru.md) · [Результаты сравнения](https://github.com/sae-ru/NEX/releases/download/v2.8.0/compatibility.json) · [Проверки на Astra и Debian](https://github.com/sae-ru/NEX/releases/download/v2.8.0/qualification-legacy-linux.json)

Язык 0.30 поддерживает типизированные ячейки, [ссылочные задачи](docs/reference-tasks.md),
[постоянное состояние UI](docs/persistent-ui.md), нативные библиотеки и
[C++-сессии приложения](docs/native-task-sessions.md).
[Отладка](docs/reference-provider-debugging.md) и
[профилирование](docs/reference-task-profiling.md) охватывают библиотеки с
исходниками. Задачи самостоятельного HTTP-сервера 0.30 можно отлаживать в
[LLDB/DAP](docs/server-debugging.md#owner-thread-http-tasks-in-030) и профилировать
под заданной нагрузкой. [Условия совместимости](docs/compatibility.ru.md) описывают
контракты языка и проектов. Обязательный пример SDK [Workboard](examples/workboard/README.md)
объединяет браузер, HTTP/задачи, SQLite, экспорт/восстановление файлов и Worker.
Библиотеки включают [хеш-карту/множество](docs/hash-containers.md),
[упорядоченные карты](docs/ordered-containers.md),
[очереди, стек и кучу](docs/sequence-containers.md).
Есть явные домены [Java int](docs/java-integers.md)/[long](docs/java-long.md);
внутреннее [ядро IEEE](docs/ieee-numeric.md) пока не предоставляет типов языка.

Команда `nex guide --kind prompt` выводит правила программирования из SDK 1.0.0
(1 833 байта в UTF-8). В замере на Qwen использовалась более ранняя версия этих
правил. В отчёте приведены все 60 исходов и отмечены попытки, для которых
неизвестен расход токенов. [Инструкция для модели](llm/SYSTEM_PROMPT.md) · [Отчёт о замере](docs/llm-cost-qwen38-27b-2026-11-17.ru.md)
[Подготовка следующего протокола](docs/llm-entry-v3.md) добавляет справки по задачам
и байтам, а также семантику языка для ревьюера. [Пилот на трёх попытках](docs/evidence/llm-response-envelope-v4-0.280.1-2026-11-17.json)
проверил обработку ответов модели. Все три решения прошли приёмку.

| Платформа | Проверено | Область применения |
|---|---|---|
| macOS ARM64 | Перенос и восстановление SDK, выполнение ядер Metal | Apple Silicon |
| Windows x64 | Перенос и восстановление SDK, выполнение ядер CUDA | Поддержка CUDA зависит от устройства и драйвера |
| Linux x86-64 | Перенос и восстановление SDK, нативная сборка приложения на Fedora | Для нативной сборки нужны совместимые системные библиотеки |
| Linux ARM64 | Перенос и восстановление SDK, GPU и NPU на CIX P1 и RK3588 | Модели устройств, операции и версии окружений указаны в [отчёте по устройствам для SDK 1.0](https://github.com/sae-ru/NEX/releases/download/v1.0.0/qualification.json) |
| iOS Simulator | [Debug/Release, запуск и живой ввод](docs/evidence/mobile-ios-release-0.244.0-2026-11-13.json) | Устройства, подписание, Store |
| Android emulator | [signed release APK, запуск и ввод](docs/evidence/mobile-android-release-signed-0.244.0-2026-11-13.json) | Play Store |
| macOS desktop app | [Автономное приложение и живой ввод](docs/evidence/desktop-macos-interaction-0.244.0-2026-11-13.json) | Developer ID/notarization |

HTTP-отладка и профилирование задач внутри библиотек-провайдеров, передача ссылок между параллельными
потоками, общая компиляция GPU/NPU, Apple NPU, полный нативный desktop UI, Studio,
конвертеры и остальные [условия миграции](docs/migration-readiness.md) остаются
открытыми. [Пункты1–6](docs/implementation-1-6.md) и [PLAN](PLAN.md) сохраняют их.
CUDA/OpenCL охватывают только описанные подмножества.

[STATUS.md](STATUS.md), [руководство CI](docs/ci.md) и [результаты](docs/evidence/)
содержат точные исходники, хеши и исходные сбои. SDK для macOS ARM64 использует подписи ad-hoc. Для него нужны macOS 27, Apple SDK и Python. Для веб-сборок также нужны Node.js и npm.

## Сборка и использование

Начните с [актуальной инструкции](docs/getting-started.ru.md). Для сборки из
исходников нужны C++20, CMake 3.25+, LLVM/MLIR 22.1.x или 23.1.x, SQLite, OpenSSL 3 или 4, Z3 и
Python 3.10+. Полный CTest включает веб/TypeScript: для него нужны также
Node.js 22.18+, npm и закреплённые lock-файлом зависимости.
В Unix ELF-проверкам нужны также `ld.lld` и `llvm-ar` из выбранного LLVM22.1/23.1. При отдельной
установке LLD задайте `-DNEX_ELF_TEST_LD=/абсолютный/путь/к/ld.lld`.

После конфигурации для короткого цикла разработки есть [слой core из 17 групп](docs/testing.md):

```sh
cmake --build build --target nex_core_tests -j 4
ctest --test-dir build -L '^core$' --output-on-failure
```

Ему нужны собранный компилятор и Python. Веб-зависимости не требуются.
Метки также выделяют browser/platform/sdk/scale.

[Пресеты разработки](docs/development-build.md) также дают одну команду
`cmake --workflow --preset dev-core` с отдельными каталогами Debug/Release.
Проверка отчётов и границы автоматизации описаны в [руководстве CI](docs/ci.md).
Чтобы собрать SDK, плагин Codex и отдельный навык из чистого checkout, запустите
`python3 -B tools/sdk_build.py run --with-plugins` с конфигурацией платформы и новым
каталогом для результатов. [Руководство по сборке](docs/sdk-build.md)
К релизу приложен отчёт о приёмке каждого переносимого архива.
[Результаты SDK 2.8.0 по платформам](https://github.com/sae-ru/NEX/releases/download/v2.8.0/qualification.json)

Полный цикл для согласованного этапа приёмки:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
npm --prefix web ci --cache "$PWD/build/npm-cache" --ignore-scripts --no-audit --no-fund
NEX_TSC="$PWD/web/node_modules/typescript/bin/tsc" \
NEX_NPM_CACHE="$PWD/build/npm-cache" \
ctest --test-dir build --output-on-failure
cmake --install build --prefix /absolute/path/to/nex-sdk
```

Сохранённые результаты CTest проверяет [сверка реестра и JUnit](docs/ctest-results.md).
Она учитывает обязательные подготовительные группы и отклоняет неполные
прогоны и пропуски групп.

Каталоги `bin/nex` и `share/nex` должны оставаться вместе. Обычная установка
CMake использует зависимости компьютера сборки; [переносимый SDK](docs/sdk.md)
упаковывается и проверяется отдельно.

```sh
nex doctor --json
nex describe --kind index --json
nex init /path/to/my-app
```

## Документация

[Индекс документации](docs/INDEX.md) · [Спецификация](docs/language.md) · [Грамматика](docs/grammar.ebnf) ·
[Архитектура](docs/architecture.md) · [Веб](docs/web.md) ·
[Сборка проектов](docs/project-build.md) · [Ошибки](docs/exceptions.md) ·
[Отладка](docs/debugging.md) · [Профилирование](docs/profiling.md) ·
[Критерии качества](docs/quality.md) · [Передача работы на Windows](docs/windows-handoff-current.md)

Для агентов предусмотрены [llms.txt](llms.txt), [AGENTS.md](AGENTS.md),
[BOOTSTRAP](llm/BOOTSTRAP.md) и [контракт программирования](llm/SYSTEM_PROMPT.md).
План и исторические записи включают ещё не реализованное; проверяйте выбранный
компилятор и соответствующие результаты испытаний.

## Лицензия

Код и документация NEX распространяются под [MIT](LICENSE). Сторонние компоненты
сохраняют собственные [лицензии и уведомления](THIRD_PARTY.md).
