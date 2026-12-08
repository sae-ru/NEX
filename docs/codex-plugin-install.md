# NEX Developer Tools for Codex

Дистрибутив для Codex заканчивается на `-codex.zip`. Архив и его контрольная сумма доступны в релизе. [NEX Developer Tools 0.1.14](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.14)

## Установка

Распакуйте архив `nex-developer-tools-<версия>-codex.zip` в постоянный каталог. Например, на macOS и Linux подойдёт `~/.local/share/nex/codex-marketplace`, на Windows — `%LOCALAPPDATA%\NEX\codex-marketplace`. Сохраните входящую в архив скрытую папку `.agents`. Откройте терминал в распакованном каталоге рядом с этим README и выполните

```sh
codex plugin marketplace add .
codex plugin add nex-developer-tools@nex-plugins
codex plugin list --marketplace nex-plugins --json
```

В результате последней команды у плагина должны быть нужная `version` и значения `installed: true`, `enabled: true`. В новом чате Codex вызовите `$nex-developer-tools:nex-programming`. Для сборки программ нужен отдельно установленный SDK NEX с командой `nex` в `PATH`.

Если раньше каталог `nex-plugins` был подключён из рабочей копии NEX, команда `codex plugin marketplace list --json` покажет прежний путь. Выполните `codex plugin marketplace remove nex-plugins`, затем три команды установки из распакованного каталога.

Для обновления распакуйте следующий выпуск в тот же постоянный каталог и снова выполните `codex plugin add nex-developer-tools@nex-plugins`. Соседний с ZIP файл `.sha256` содержит контрольную сумму всего архива.

## Installation

Download the `-codex.zip` archive and its checksum from the release. Extract it into a permanent directory, keeping the hidden `.agents` folder. From the directory containing the extracted README, run the three Codex commands above. The last command reports the installed version and whether the plugin is enabled. Open a new Codex chat and invoke `$nex-developer-tools:nex-programming`. Compiling NEX programs requires the separate NEX SDK on `PATH`. [NEX Developer Tools 0.1.14](https://github.com/sae-ru/NEX/releases/tag/codex-plugin-v0.1.14)

If `codex plugin marketplace list --json` shows an earlier source for `nex-plugins`, remove that registration with `codex plugin marketplace remove nex-plugins` before adding the extracted directory. For an upgrade, extract the new distribution at the same path and run `codex plugin add nex-developer-tools@nex-plugins` again. Each distribution ships with a SHA-256 checksum.
