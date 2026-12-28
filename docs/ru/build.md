# Сборка из исходников

Нужна тем, кто меняет движок или редактор. Чтобы играть, читайте [установку](install.md).

`<GAMMA>` ниже — папка установленной S.T.A.L.K.E.R. Anomaly GAMMA, та, где лежат `Anomaly` и `Gamma`. Скрипты её только читают.

## Требования

| Что | Для чего |
| --- | --- |
| Windows x64 | всё |
| Visual Studio 2022 Build Tools: C++ x64, набор v143, Windows SDK, CMake | движок и редактор |
| PowerShell 7 (`pwsh`) | скрипты сборки. Самому редактору хватает PowerShell из Windows |
| Git | скачивание IX-Ray и X-Ray Forge |
| Node.js 22.15 или новее | правки редактора, инструменты мира, MCP-сервер |
| [rustup](https://rustup.rs) | X-Ray Forge; закреплённый Rust скрипт скачает сам |
| GAMMA с профилем Mod Organizer 2 `G.A.M.M.A` | запуск проекта из исходников |

Игровых ассетов в репозитории нет. Всё скачанное и собранное попадает в `.build`, кроме движка: он собирается в `monolith/_build`.

## Движок

```powershell
./tools/build-monolith.ps1         # полная оптимизация
./tools/build-monolith.ps1 -Fast   # быстрая сборка для разработки
```

Результат: `monolith/_build/_game/bin_dbg/AnomalyDX11.exe`. Журнал: `.build/monolith-DX11.log`. Первая сборка скачивает пакеты ATL от Microsoft.

Проверка на Кордоне с полным профилем GAMMA:

```powershell
./tools/check-monolith-world.ps1 -GammaProfile '<GAMMA>' -Shots .build/world-shots/monolith
```

Наши шейдеры, которые хранятся собранными, пересобирают `tools/post.ps1` (постобработка) и `tools/rays.ps1` (лучи).

### DLSS

DLSS необязателен. Положите NVIDIA DLSS SDK в `.build/vendor/DLSS` до сборки. Без него в движке будет только своё масштабирование.

`nvngx_dlss.dll` в проект не входит. Возьмите файл у NVIDIA на её условиях и положите рядом с `AnomalyDX11.exe`.

## Редактор

```powershell
./tools/editor.ps1 -WithRuntime    # первый раз: редактор и X-Ray Forge
./tools/editor.ps1                 # потом: редактор и его программы
```

| Параметр | Смысл |
| --- | --- |
| `-WithRuntime` | собрать и X-Ray Forge, проверить библиотеки редактора |
| `-Jobs 1…8` | число параллельных компиляторов, по умолчанию 2. Чем больше, тем больше нужно памяти |
| `-ConfigureOnly` | только скачать, внести правки и настроить |
| `-Rebuild` | собрать всё заново |
| `-Target` | `LevelEditor`, `xrLevelBuilder` или `Both` |

| Результат | Путь |
| --- | --- |
| Редактор | `.build/ix-out/bin/RelWithDebInfo/GammaRayEditor.exe` |
| Программа установщика | `ClairSetup.exe` рядом с редактором |
| Сборщик уровней | `.build/gre-cook/GammaCook.exe` |
| X-Ray Forge | `.build/xrf-tools/target/release/xrf-cli.exe` |

Журналы: `.build/ix-config.log`, `.build/ix-build.log`, `.build/xrf-build.log`.

## Первый проект

Сначала соберите движок и редактор. Затем:

```powershell
./tools/editor-project.ps1 -Project '<папка проекта>' -GammaProfile '<GAMMA>' -Empty -Open
```

`-Empty` создаёт самостоятельную игру с землёй и игроком. `-Import l01_escape` вместо него разбирает для правки Кордон, это занимает несколько минут. Тот же проект потом открывается так: `-Project '<папка проекта>' -GammaProfile '<GAMMA>' -Open`.

> Папка из `-GammaProfile` запоминается в `.build/library-root.txt`, её же использует окно Projects в редакторе. Это установленная GAMMA или [библиотека ассетов](install.md).

Большой мир нужен только проектам из шаблона «The whole world»: [как он собирается](world.md).

## Проверки

| Команда | Что делает |
| --- | --- |
| `npm ci --prefix tools/sdk-mcp --ignore-scripts`, затем `node tools/sdk-mcp/check.mjs` | проверяет MCP-сервер |
| `node tools/sdk-mcp/check-editor.mjs` | управляет настоящим редактором на копии проекта по умолчанию |
| `./tools/check-editor-project.ps1` | открывает, правит и сохраняет проект; `-CookAndPlay`, `-Prefab`, `-Text`, `-Weather` выбирают другие проверки |

## Подготовка выпуска

`tools/release/stage.ps1` раскладывает библиотеку и игру, `tools/release/pack.cpp` сжимает их в `ClairObscure-Setup.exe` и части не больше 1,9 ГБ. Упаковщик использует тот же код, что и редактор (`sdk/ix/GammaSetup.h`), установщик лежит в `sdk/setup/setup.cpp`.

```powershell
./tools/release/stage.ps1 -GammaProfile '<GAMMA>' -World .build/gre-one/gamedata -Out '<папка>'
```

`-Without '*имя*'` не берёт указанные файлы мира. `pack.cpp` собирается как C++20, запуск без параметров покажет его аргументы. Установщик скачивает части по заданному там адресу, а части рядом с ним берёт в первую очередь.
