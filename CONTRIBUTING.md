# Contributing / Как участвовать

## English

### Report a problem

Open an issue with:

1. what you did, what you expected and what happened;
2. the build, Windows version, graphics card and driver;
3. the end of the log ([where logs are](docs/en/troubleshooting.md#logs)). Remove your user name from paths first;
4. a picture, if the problem is visible.

Reports about co-op, voice and network matches are especially useful: they have not been tested with live people.

### Change the code

1. [Build](docs/en/build.md) the engine or the editor.
2. Find the owner of the data in [Architecture](docs/en/architecture.md) and use what already exists in GAMMA, Monolith and IX-Ray before writing your own.
3. Make a branch and keep a pull request to one subject.
4. Say how you checked it. For graphics add pictures from the same place with the change on and off; for speed, the same scene before and after.

| Where | Rule |
| --- | --- |
| `monolith/src` | Edited in place. New files start with `Gamma`. Add a line to `monolith/GAMMA-RAY.md` |
| Editor | Code goes to `sdk/ix`, hooks to `tools/ix-editor.mjs`. Do not edit `.build/ix` |
| New editor tool | Also gets an [MCP command](docs/en/sdk.md#adding-a-tool-with-an-mcp-command) |
| Tools | `node tools/sdk-mcp/check.mjs` must pass |
| Documentation | Change `docs/en` and `docs/ru` together |
| Encoding | Keep it: many X-Ray sources and Russian game texts are Windows-1251 |

Do not commit game assets, `.build`, `nvngx_dlss.dll`, logs, personal paths or keys. Name the author and licence of any borrowed code.

## Русский

### Сообщить о проблеме

Создайте issue и укажите:

1. что вы делали, чего ждали и что произошло;
2. сборку, версию Windows, видеокарту и драйвер;
3. конец журнала ([где лежат журналы](docs/ru/troubleshooting.md#журналы)). Сначала уберите из путей своё имя пользователя;
4. снимок, если проблему видно.

Особенно полезны сообщения о кооперативе, голосе и матче по сети: с живыми людьми они не проверены.

### Изменить код

1. [Соберите](docs/ru/build.md) движок или редактор.
2. Найдите владельца данных в [архитектуре](docs/ru/architecture.md). Прежде чем писать своё, используйте то, что уже есть в GAMMA, Monolith и IX-Ray.
3. Сделайте ветку. Один pull request — одна тема.
4. Напишите, как проверили. Для графики приложите снимки с одного места с правкой и без неё, для скорости — одну и ту же сцену до и после.

| Где | Правило |
| --- | --- |
| `monolith/src` | Правится на месте. Новые файлы начинаются с `Gamma`. Добавьте строку в `monolith/GAMMA-RAY.md` |
| Редактор | Код — в `sdk/ix`, подключение — в `tools/ix-editor.mjs`. `.build/ix` не правьте |
| Новый инструмент редактора | Получает и [команду MCP](docs/ru/sdk.md#новый-инструмент-с-командой-mcp) |
| Инструменты | `node tools/sdk-mcp/check.mjs` должен проходить |
| Документация | Меняйте `docs/en` и `docs/ru` вместе |
| Кодировка | Сохраняйте: многие исходники X-Ray и русские тексты игры записаны в Windows-1251 |

Не добавляйте в Git игровые ассеты, `.build`, `nvngx_dlss.dll`, журналы, личные пути и ключи. У заимствованного кода указывайте автора и лицензию.
