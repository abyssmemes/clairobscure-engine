# Устройство редактора

Страница для тех, кто меняет сам редактор. Как им пользоваться: [первые шаги](editor.md).

## Как он собирается из IX-Ray

IX-Ray в этом репозитории не лежит. `tools/editor.ps1`:

1. скачивает IX-Ray ревизии `70897f6a88a0ae4a399f030aa0018f6b99bd3145` в `.build/ix`;
2. запускает [`tools/ix-editor.mjs`](../../tools/ix-editor.mjs), который правит его исходники;
3. настраивает CMake в `.build/ix-out` и собирает `LevelEditor`, из него получается `GammaRayEditor.exe`;
4. запускает `tools/build-editor-host.ps1`, который собирает `GammaCook.exe` и `ClairSetup.exe`.

`ix-editor.mjs` — список замен по файлам. Каждая замена обязана найти своё место, иначе скрипт останавливается. Он сравнивает рабочую копию с оригиналом и известными прежними состояниями; любая другая правка в `.build/ix` считается ошибкой. `null` в списке отмечает прежнее состояние, чтобы копию с прошлыми правками можно было обновить. Поэтому не правьте `.build/ix` руками: добавьте замену, а лучше положите код в `sdk/ix`.

## Устройство `sdk/ix`

Правки вставляют только строки `#include` и вызовы. Сам код лежит в заголовках, пространство имён `GammaSDK`, и собирается вместе с редактором. Первые строки большинства файлов говорят, что файл делает.

| Группа | Файлы |
| --- | --- |
| Каркас программы | `GammaWorkspace.h` (вкладки, меню, инспектор), `GammaDock.h`, `GammaTheme.h`, `GammaCommands.h`, `GammaHierarchy.h`, `GammaHistory.h` |
| Проекты и результаты | `GammaProject.h`, `GammaProjects.h`, `GammaSetup.h`, `GammaCompile.h` |
| Игра рядом с редактором | `GammaPlayView.h` (запуск), `GammaGame.h` (страница), `GammaLink.h` (живая связь), `GammaSceneSync.h` (разница между сценой и сборкой) |
| Библиотека и импорт | `GammaCatalog.h`, `GammaThings.h`, `GammaPlace.h`, `GammaImport.h`, `GammaGltf.h`, `GammaBsp.h`, `GammaMods.h` |
| Свойства вещей | `GammaProperties.h`, `GammaMaterial.h`, `GammaTuning.h`, `GammaFactions.h` |
| Логика и сцены | `GammaGraph.h`, `GammaGraphCompiler.h`, `GammaBlueprint.h`, `GammaTimeline.h`, `GammaInterface.h`, `GammaMixer.h` |
| Большой мир | `GammaWorld.h`, `GammaLand.h`, `GammaNature.h`, `GammaPlaces.h`, `GammaWays.h` |
| Управление снаружи | `GammaBridge.h` (MCP), `GammaExtensions.h` (Lua), `GammaHand.h` (второй указатель) |

## Новый инструмент с командой MCP

Возьмите за образец [`GammaLand.h`](../../sdk/ix/GammaLand.h).

1. Создайте `sdk/ix/GammaName.h` с классом: `draw()` рисует окно, `serve(args)` отвечает на запросы. Работу держите в одном месте, чтобы кнопка и команда вели себя одинаково.
2. Зарегистрируйте окно в конце файла:

   ```cpp
   inline const bool namePanel=[] { drawPanels.push_back([] { Name::get().draw(); }); return true; }();
   ```

3. Подключите заголовок в цепочку. Например, `GammaLand.h` подключает `GammaExtensions.h`.
4. Добавьте операцию: объявите задачу в `GammaBridge.h`, добавьте `if (op=="name") return nameTask(args);` и определите `Bridge::nameTask` в своём заголовке. Заголовок, который подключается после моста, может вместо этого заполнить `Bridge::more["name"]`, как делает `GammaProjects.h`.
5. `Bridge::Task` вызывается между кадрами, пока не вернёт `true`. Результат пишите в `reply`, причину отказа — в `error`. Поток не блокируйте.
6. Добавьте `editor_name` в [`tools/sdk-mcp/editor.mjs`](../../tools/sdk-mcp/editor.mjs) со схемой `zod` и описанием, строку в его [README](../../tools/sdk-mcp/README.md) и увеличьте ожидаемое число инструментов в `check.mjs`.
7. Пересоберите через `./tools/editor.ps1` и запустите `node tools/sdk-mcp/check.mjs`. `check-editor.mjs` управляет настоящим редактором на отдельной копии проекта по умолчанию `.build/gre-gamma`.

Правка сцены должна быть одним шагом отмены. Если её должно быть видно в запущенной игре, отправьте её по живой связи.

## Расширения

Инструмент, которому не нужен C++, можно сделать расширением: папка с `addon.json` и, по желанию, `main.lua`, `nodes/*.txt` и `gamedata/`. Расширения проекта лежат в его папке `addons`, готовые — в `sdk/extensions`. Полное описание: [`sdk/extensions/README.md`](../../sdk/extensions/README.md). Пример: [`scatter`](../../sdk/extensions/scatter/main.lua).

Коротко: `coe.menu`, `coe.panel` и `coe.tool` добавляют пункт меню, окно и инструмент для ИИ; `coe.<операция>{…}` вызывает любую операцию моста; `ui.*` рисует элементы управления. Скрипты расширений не имеют доступа к файлам и программам Windows, кроме файлов проекта через `coe.read` и `coe.write`. Операция `live` исполняет код в игре уже без этих ограничений, поэтому доверяйте расширению не больше, чем моду.

## Узлы блюпринтов

Узлы — это текст, а не C++. Основной набор лежит в [`sdk/nodes/base.txt`](../../sdk/nodes/base.txt), формат описан в его первых строках. Проект добавляет свои в `rawdata/blueprints/nodes/*.txt`, расширение — в `nodes/*.txt`.

```
[money] World / Give money | reward roubles
in: >, amount:number=1000
out: >
run: db.actor:give_money($amount)
```

| Строка | Смысл |
| --- | --- |
| `[id] Группа / Имя \| слова` | идентификатор, место в меню, слова для поиска |
| `in`, `out` | контакты типов `number`, `flag`, `text`, `place`, `object`, `any`. `>` — ход исполнения. `!name` — значение без контакта |
| `run` | Lua действия |
| `is` | выражение Lua, которое даёт значение |
| `on`, `of`, `take` | обратный вызов скриптов, из которого приходит событие |
| `when` | условие, которого ждёт событие |

Граф собирается в `gamedata/scripts/bp_<имя>.script`, исполняет его [`gre_bp.script`](../../sdk/play/gamedata/scripts/gre_bp.script). Примеры графов: [`sdk/nodes/examples`](../../sdk/nodes/examples).
