# Расширения редактора

Расширение — папка с файлом `addon.json`. Папки проекта лежат в `addons`, готовые из SDK — здесь. Включаются в окне Plugins → Extensions, там же кнопка Create делает заготовку. Список включённых хранит `addons/enabled.json` проекта.

```
addons/my_tool/
  addon.json    name, about, author, version, needs — какие расширения нужны ему самому
  main.lua      меню, окна, инструменты и события (необязательно)
  nodes/*.txt   узлы блюпринтов, запись как в sdk/nodes/base.txt (необязательно)
  gamedata/     файлы для игры, лежат под файлами проекта (необязательно)
```

Имя папки: маленькие латинские буквы, цифры, `_` и `-`. Сохранённый скрипт перечитывается сам. Файлы `gamedata` игра видит со следующего запуска. Узлы выключенного расширения исчезают после перезапуска редактора.

## Скрипт

```lua
coe.menu("Название", function() ... end, "подсказка")   -- пункт в меню Plugins
coe.panel("Название", function() ... end)                -- окно, функция рисует его каждый кадр
coe.tool("имя", "что делает", function(args) return {} end) -- инструмент для ИИ через editor_extensions
coe.on("opened", function(level) end)                    -- ещё changed, play, stop
coe.start(function() ... end)                            -- действие
coe.include("other.lua")                                 -- ещё один файл этого расширения
coe.wait(0.5)                                            -- пауза в действии, до 60 секунд
coe.read(path), coe.write(path, text), coe.files(folder) -- файлы проекта, запись только в gamedata и rawdata
```

`coe.<операция>{...}` выполняет любую операцию редактора: `find`, `inspect`, `library`, `edit`, `select`, `camera`, `open`, `save`, `undo`, `play`, `live`, `assets`, `properties`, `interface`, `timeline`, `mixer`, `material` и другие из [GammaBridge.h](../ix/GammaBridge.h). Параметры те же, что у [инструментов MCP](../../tools/sdk-mcp/README.md). Отказ — обычная ошибка Lua. Операции работают внутри действия: в пункте меню, в кнопке, в событии, в инструменте или в `coe.start`. Прямо в рисовании окна их вызвать нельзя.

Одна операция `edit` — один шаг отмены.

В окне доступны `ui.text(text, dim)`, `ui.button(name, action)`, `ui.input(name, value)`, `ui.number(name, value, low, high, step)`, `ui.check(name, value)`, `ui.choose(name, list, value)`, `ui.same_line()`, `ui.separator(title)`, `ui.hint(text)`. Поля возвращают новое значение и признак правки.

У каждого расширения своя среда Lua без доступа к файлам и программам Windows. Скрипт, который работает дольше пяти секунд без операции или паузы, останавливается. Ошибка видна в окне Extensions, редактор продолжает работать. Операция `live` выполняет код в самой игре, там этих ограничений нет, поэтому чужие расширения включайте с тем же доверием, что и моды.
