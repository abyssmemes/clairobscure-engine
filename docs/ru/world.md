# Бесшовный мир

Мир соединяет 24 наземные локации GAMMA в один уровень с новой землёй между ними. Девять лабораторий и подземелий стоят в том же уровне отдельными помещениями, их двери переносят игрока без экрана загрузки. Названия и расстояния стыков: [`design/world-map.md`](../../design/world-map.md).

Уровень называется `l01_escape`. Файлы локаций не сливаются: движок читает каждую из её папки и сдвигает по записи в `world.ltx` ([`GammaWorld.h`](../../monolith/src/xrCore/GammaWorld.h)).

> Одного скрипта, который собирает мир с нуля, нет. Ниже отдельные программы, часть входных данных нужно подготовить вручную, см. [известные пробелы](#известные-пробелы). Чтобы изменить готовый мир, эта цепочка не нужна, хватит [редактора](#правка-готового-мира).

## Папки

| Папка | Содержимое |
| --- | --- |
| `.build/world/src` | распакованные локации, `<имя>/gamedata/levels/<имя>/…` (`SRC`) |
| `.build/world/world.json` | места локаций (`WORLD`) |
| `.build/world/land` | рабочие данные земли: высоты, дороги, вода (`LAND`) |
| `.build/world/map` | глобальная карта, `links.json`, распакованный спавн |
| `.build/world/cells` | новые номера ячеек навигации (`CELLS`) |
| `.build/world/spawn-original`, `.build/world/spawn` | распакованный спавн GAMMA и мира |
| `.build/gre-one/gamedata` | результат (`GAME`) |
| `.build/gre-one/gamedata/levels/l01_escape` | уровень мира: `world.ltx`, `*.cut`, `world.ai`, `world.edge`, `vertices.bin` (`LEVEL`) |
| `.build/gre-one/play` | папка, из которой запускается игра |

В Git ничего из этого нет. Там, где у скрипта нет параметра, он ждёт именно эти пути.

## Порядок

Запускайте из корня репозитория. Параметры описаны в первых строках каждого скрипта. Большим шагам нужно больше памяти: `node --max-old-space-size=8000 …`.

**Подготовка.** Распакуйте уровни и `all.spawn` через `xrf-cli.exe` (`archive unpack`, `spawn unpack`).

| Шаг | Скрипт | Результат |
| --- | --- | --- |
| 1 | `world-links.mjs <папка карты> <GAMMA>` | `links.json`: прямоугольники карты и переходы |
| 2 | `world-overlay.mjs <fsgame.ltx> SRC` | файлы уровней из включённых модов поверх распакованных |
| 3 | `world-layout.mjs SRC <links.json> WORLD` | `world.json`, `world.ground.json` |
| 4 | `world-list.mjs SRC WORLD <links.json> LEVEL` | `world.ltx` для движка |
| 5 | `world-cut.mjs SRC WORLD LEVEL LAND` | списки скрытой геометрии `.cut`, земля каждой локации |
| 6 | `world-ground.mjs WORLD LAND <map.dds> <links.json>` | высоты, дороги, вода |
| 7 | `world-fences.mjs SRC WORLD LEVEL LAND`, `world-hide.mjs SRC LEVEL` | старые заборы на границах и служебные щиты скрыты |
| 8 | `world-cover.mjs SRC WORLD LEVEL LAND`, запустить дважды | где у локаций есть своя земля |
| 9 | `world-rims.mjs`, `world-trees.mjs` | откосы к открытым краям, висящие деревья скрыты |
| 10 | `world-tiles.mjs SRC WORLD LAND <map.dds> GAME <образец .thm>` | земля кусками по 896 м. Растения даёт `world-biome.mjs` |
| 11 | `world-check-picture.mjs`, затем снова `world-tiles.mjs` | закрыта земля без картинки |
| 12 | `world-hom.mjs SRC WORLD LEVEL <levels> LAND` | убраны заслоны исчезнувших домов |
| 13 | `world-grass-all.mjs SRC WORLD LAND GAME` | трава через границы |
| 14 | `world-lods.mjs SRC GAME`, `world-edge.mjs SRC LAND GAME` | дальние деревья, холмы за краем |
| 15 | `world-ai.mjs SRC WORLD <world.ai> CELLS LAND` | общая навигация |
| 16 | `world-below.mjs SRC WORLD LEVEL CELLS <распакованный спавн>` | лаборатории и подземелья |
| 17 | `world-check-nav.mjs <world.ai> CELLS LAND fix` | пути лежат на земле |
| 18 | `world-spawn-all.mjs <распакованный спавн> WORLD <world.ai> CELLS <выход>` | люди, вещи и пути в одном спавне |
| 19 | `world-place-graph.mjs <places.ltx> WORLD <world.ai> <выход>` | вершины графа для мест между локациями |
| 20 | `xrf-cli.exe spawn pack <выход> --dest GAME/spawns/all.spawn -f` | упакованный спавн. `vertices.bin` из папки выхода скопируйте в `LEVEL` |

Если повторили шаг 4, повторите шаги 15 и 16: `world-list.mjs` пишет список заново, помещения нужно добавить снова.

### Проверки

| Скрипт | Что ищет |
| --- | --- |
| `world-check-seams.mjs` | дыры и ступени в земле |
| `world-check-ground.mjs` | перекрёстки без земли внизу |
| `world-check-ai.mjs` | локации, до которых нельзя дойти пешком |
| `world-check-objects.mjs` | объекты над землёй и под ней. Его отчёт — последний параметр `world-spawn-all.mjs` |

`world-map-picture.mjs` делает карту для окна Places. `world-places.mjs` превращает поляны, найденные `world-wild.mjs`, в `places.ltx`.

`world-join.mjs`, `world-nav.mjs`, `world-grass.mjs` и `world-spawn.mjs` — прежний опыт с двумя локациями, в цепочку они не входят. `world-lib.mjs` — общая библиотека.

## Правка готового мира

Откройте проект из шаблона «The whole world».

| Окно | Что делает | Какой скрипт запускает |
| --- | --- | --- |
| Land | откосы у краёв, кисти: поднять, опустить, выровнять, сгладить. Мазки лежат в `rawdata/land.json` | `world-land.mjs` с `join`, `strokes` или `check` |
| Places | лагеря, логова, аномалии, маршруты, события | `world-life.mjs` с `ground` или `find` |
| Regions | загружает в сцену несколько районов | нет |
| Nature | кисть деревьев, кустов и камыша | нет |

Места читает сама игра ([`clair_places.script`](../../sdk/world/scripts/clair_places.script)), поэтому большинство правок не требует расчёта. Расчёт `ground` нужен только местам в стороне от дорог. Пока считается земля, игра должна быть остановлена; после `ground` начните новую игру.

## Запуск

```powershell
./tools/world-tour/run.ps1 -GammaRoot '<GAMMA>'
./tools/world-tour/run.ps1 -GammaRoot '<GAMMA>' -Tour -Spawn .build/world/map/spawn
```

Первая команда копирует `sdk/world` в собранный мир и запускает его. Вторая сама обходит локации, сохраняет снимки в `.build/world-shots` и печатает замеры.

## Известные пробелы

- `.build/gre-one/play` (`fsgame.ltx`, `axr_options.ltx`, `user.ltx`) не создаёт ни один скрипт. `fsgame.ltx` имеет вид, который выдаёт `Get-GreMonolithFileSystem` из `tools/gre-gamma-profile.ps1`.
- `materials.json` в папке земли, который читают `world-cut.mjs`, `world-fences.mjs`, `world-tiles.mjs` и `world-trees.mjs`, — таблица «номер игрового материала: его имя». Скрипта, который её пишет, нет.
- `world-land.mjs` берёт образец `.thm` из `.build/gre-world`, результата прежнего опыта с двумя локациями.
- `world-links.mjs` ждёт `game_maps_single.ltx` и распакованный спавн в папке карты, `world-ground.mjs` — глобальную карту в несжатом RGBA `.dds`.
