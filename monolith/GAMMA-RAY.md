# Clair Obscure Engine на базе Monolith

Это движок Clair Obscure Project. Исходники взяты из [xray-monolith](https://github.com/themrdemonized/xray-monolith) (Modded Exes), ревизия `4770d97207b576c0614969947143df8e5ad42f0e`. Правим их прямо здесь.

Собрать — `./tools/build-monolith.ps1` из корня репозитория в PowerShell. Проверить на GAMMA — `./tools/check-monolith-world.ps1`. Результат сборки лежит в `monolith/_build` и в Git не попадает.

## Наши изменения

| Что | Где |
| --- | --- |
| Моды подключаются папками и архивами без копирования, установленная GAMMA только читается. Строки `$gre_layer_N$` и `$gre_pack_N$` в fsgame.ltx | `src/xrCore/LocatorAPI.cpp`, `.h` |
| Наша постобработка. Команда `r4_gamma_post эффекты,качество,фокус,радиус`. Эффекты складываются: 1 цвет, 2 bloom, 4 линза, 8 контактные тени, 16 история кадров. По умолчанию выключена. С MSAA не работает | `src/Layers/xrRenderPC_R4/GammaPost*`, `GammaLighting12.h`, вызовы в `r4_R_render.cpp`, `r4_rendertarget_phase_combine.cpp`, `xrRender_console.cpp` |
| Единый мир: список локаций с их местами в `levels\<уровень>\world.ltx`, спрятанные стыки в `<локация>.cut`, навигация версии 11 в `world.ai` | `src/xrCore/GammaWorld.cpp`, `src/Layers/xrRenderPC_R4/r4_loader.cpp`, `src/xrGame/level_graph.cpp` |
| Геометрия, текстуры и столкновения читаются только вокруг игрока | `src/Layers/xrRenderPC_R4/GammaGeometry.cpp`, `GammaTextures.cpp`, `src/xrCDB/GammaCollision.cpp` |
| Дальним текстурам хватает уменьшенной версии, полная читается с 40 м. Карты освещения и земли всегда полные | `src/Layers/xrRenderPC_R4/GammaTextures.cpp` |
| Одинаковые деревья и трава рисуются пачками | `src/Layers/xrRenderPC_R4/GammaTrees.cpp`, `src/Layers/xrRenderDX10/dx10DetailManager_VS.cpp` |
| Места травы готовятся понемногу, сначала ближние | `src/Layers/xrRender/DetailManager_CACHE.cpp` |
| Трава соседнего квадрата готовится заранее и подменяется целиком | `src/Layers/xrRender/DetailManager.cpp` |
| Яркость дымки держится между долями яркости неба с учётом экспозиции | `src/Layers/xrRenderPC_R4/GammaHaze.cpp` |
| Пыль, пыльца, листья, мошкара и светлячки считаются на видеокарте, правила в `gamma_ray\air.ltx`, команда `gre_air` | `src/Layers/xrRenderPC_R4/GammaAir.cpp`, `GammaAirShader.h` |
| Объёмный туман с солнцем, тенями и лампами вместо лучей GAMMA, правила в `gamma_ray\mist.ltx`, команда `gre_mist` | `src/Layers/xrRenderPC_R4/GammaMist.cpp`, `GammaMistShader.h`, `GammaKeepState.h` |
| Объёмные облака поверх неба GAMMA и их тени на земле и в тумане, правила в `gamma_ray\clouds.ltx`, команда `gre_clouds` | `src/Layers/xrRenderPC_R4/GammaClouds.cpp`, `GammaCloudsShader.h` |
| Дорожка солнца и луны, облака и круги на воде GAMMA: строки добавляются в `ssfx_water.ps` и `ssfx_water_ssr.ps` при загрузке, команда `gre_water`. Мир долго сохнет после дождя, команда `gre_wet` | `src/Layers/xrRenderPC_R4/GammaWater.cpp`, `GammaWaterShader.h`, `r4.cpp`, `src/xrEngine/Environment_misc.cpp` |
| Отражённый свет от точек вокруг игрока, команда `gre_bounce`, и солнце сквозь листву, команда `gre_leaves` | `src/Layers/xrRenderPC_R4/GammaBounce.cpp`, `GammaBounceShader.h`, `r2_R_sun.cpp`, `r4_loader.cpp`, `r4_rendertarget_phase_combine.cpp` |
| Экранные эффекты без лишних копий, `CRenderTarget::give`. Контактные тени ламп считаются, только если лампы есть | `r4_rendertarget.cpp`, `rendertarget_phase_blur.cpp`, `rendertarget_phase_smaa.cpp`, `dx10SH_Texture.cpp`, `R_Backend_Runtime.cpp` |
| Зрение NPC: стены раньше объектов, остановка на первом непрозрачном треугольнике, `COLLIDER::ray_stop_at` | `src/xrEngine/Feel_Vision.cpp`, `src/xrCDB/xrCDB.h`, `xrCDB_ray.cpp` |
| Средний и дальний слой теней солнца через кадр, команда `gre_shadow_keep` | `r2_R_sun.cpp`, `r4_rendertarget.cpp` |
| Скрытое за стенами и холмами не рисуется, по глубине прошлых кадров, команда `gre_occlusion` | `GammaOcclusion.cpp`, `HOM.cpp`, `DetailManager.cpp`, `r__dsgraph_render.cpp`, `r4_R_render.cpp` |
| Дальняя трава: простые пучки за травой сборки и земля в её цвет, команда `gre_far_grass` (метры). В GAMMA за границей травы нет ничего, её собственная трава на такую дальность слишком дорога. Цвет, рост, ветер и шейдер точек берутся у неё | `GammaMeadow.cpp`, `GammaMeadow.h`, `DetailManager.cpp`, `r4_R_render.cpp` |
| Изгиб травы считается только рядом с теми, кто её задевает | `GammaTrees.cpp`, `src/Layers/xrRenderDX10/dx10DetailManager_VS.cpp` |
| Рельеф травы присоединённых локаций берётся из папки самой локации | `src/Layers/xrRenderDX10/dx10Texture.cpp` |
| Лог пишет, кто закрыл игру: окно, клавиши или команда | `src/xrEngine/Device_wndproc.cpp`, `Xr_input.cpp`, `xr_ioc_cmd.cpp` |
| Стены и неподвижные вещи одного материала рисуются пачками, команда `gre_batches` | `GammaBatches.cpp`, `GammaGeometry.cpp`, `FVisual.cpp`, `FProgressive.cpp`, `r__dsgraph_render.cpp` |
| Хранимые тени неподвижных ламп, команда `gre_lamps_keep` | `GammaLamps.cpp`, `r2_R_lights.cpp`, `r__dsgraph_build.cpp`, `r4_rendertarget.cpp` |
| Количество каждого вида частиц, команды `gre_air_dust`, `_pollen`, `_leaves`, `_midges`, `_fireflies`. Страница настроек в MCM лежит в `sdk/world/scripts/gre_graphics_mcm.script` | `src/Layers/xrRenderPC_R4/GammaAir.cpp`, `xrRender_console.cpp` |
| Дни, когда воздух светится цветом солнца, поверх погод GAMMA, правила в `gamma_ray\glow.ltx`, команды `gre_glow`, `gre_glow_force` | `src/Layers/xrRenderPC_R4/GammaGlow.cpp`, `GammaLuck.h` |
| Дым выстрелов и взрывов остаётся в помещениях, источники — частицы GAMMA, правила в `gamma_ray\smoke.ltx`, двери его держат, команда `gre_smoke` | `src/Layers/xrRenderPC_R4/GammaSmoke.cpp`, `GammaSmokeShader.h` |
| Далёкий звук приходит с задержкой, `gre_sound_speed` в метрах в секунду | `src/xrSound/SoundRender_Core.cpp`, `src/xrGame/HudSound.cpp` |
| Загрузка не обходит память, которой пользуются другие потоки | `src/xrCore/memory_usage.cpp` |
| Звуки речи NPC ищутся по таблице, а не перебором | `src/xrGame/sound_collection_storage.cpp` |
| Файлы `mod_*.ltx` в папке погоды правят другую погоду, а не считаются новой | `src/xrEngine/Environment_misc.cpp` |
| Прозрачное берётся из списка первого прохода, мир второй раз не обходится | `src/Layers/xrRender/r__dsgraph_build.cpp`, `src/Layers/xrRenderPC_R4/r4_R_render.cpp` |
| Работа делится между ядрами: `GammaWork::parallel` | `src/xrCore/GammaWork.cpp` |
| Большие бои. Скрипты GAMMA отвечают «враг ли он» и «видно ли его» заново для каждой пары, их ответы движок помнит недолго, про игрока спрашивает всегда. Делёж целей один на группу, повторные звуки в скрипты не идут. Команда `gre_ai_rest` | `src/xrGame/GammaMemo.h`, `enemy_manager.cpp`, `visual_memory_manager.cpp`, `script_entity.cpp`, `memory_manager.cpp`, `agent_enemy_manager.cpp` |
| Формула зрения GAMMA без изменений, общие величины читаются раз за кадр | `sdk/world/scripts/gre_sight.script` |
| Время на мысли существ в кадре: `gre_ai_budget`, свободное время кадра отдаётся опоздавшим | `src/xrEngine/xrSheduler.cpp` |
| Далёкие тела меняют позу реже (`gre_far_poses`), ноги ставятся по земле до 35 м, прицел приближает | `src/Layers/xrRender/r__dsgraph_build.cpp`, `src/xrGame/CharacterPhysicsSupport.cpp` |
| Молчащее оружие не ищет свои звуки каждый кадр | `src/xrGame/HudSound.cpp`, `WeaponMagazined.cpp` |
| Дальше 250 м жители без тела. Зоны и аномалии остаются. Весь мир осматривается маленькими порциями | `src/xrGame/alife_dynamic_object.cpp`, `alife_update_manager.cpp` |
| Далёкие объекты реже обновляются и реже отдают своё состояние | `src/xrEngine/xrSheduler.cpp`, `xr_object_list.cpp` |
| Вещь исчезает вместе с хозяином, даже если появилась у него в последний миг | `CLevel::destroy_orphans` в `src/xrGame/Level.cpp` |
| Память скриптов чистится, только когда набралось достаточно мусора | `CLevel::script_gc` в `src/xrGame/Level.cpp` |
| Быстрее поиск файлов, классов Lua и клеток навигации | `src/xrCore/LocatorAPI.cpp`, `src/3rd party/luabind`, `src/xrGame/level_graph.cpp` |
| Работа в фоне: игра с `g_always_active on` не встаёт на паузу после загрузки | `src/xrEngine/device.cpp` |
| Кадры без интерфейса с ключом `--gre-clean-frame` | `src/xrGame/HUDManager.cpp` |
| Указатель объектов охватывает весь мир, иначе каждый луч зрения NPC перебирал все объекты | `src/xrCDB/ISpatial.cpp` |
| Пока игра запускается, видны заставка и благодарности авторам, список в `gamma_ray\thanks.txt`, отключить — `-nosplash` | `src/xrEngine/GammaThanks.cpp` |
| Запись видео из игры без посторонних программ: ровное время, картинка и звук в mp4, команды `gre_film`, `gre_patient` | `src/xrCore/GammaFilm.cpp`, `src/Layers/xrRenderPC_R4/GammaFilm.cpp`, OpenAL `alc.cpp` |
| Дальний обзор в несколько километров для съёмок, команда `gre_far_view` | `src/xrEngine/CameraManager.cpp`, `Environment_misc.cpp` |
| За краем карты плоские холмы с лесом и травой, без моделей и физики | `src/Layers/xrRenderPC_R4/GammaEdge.cpp`, `tools/world-edge.mjs` |
| Стаи: сотни крыс, крысиных волков, собак, кабанов и плотей бегут одной волной и рисуются одним вызовом, из Lua через `gre_swarm` | `src/xrCore/GammaSwarm.cpp`, `src/xrGame/GammaSwarm.cpp`, `src/Layers/xrRenderPC_R4/GammaSwarm.cpp` |
| Нашествие перед выбросом: сирена, поток между воюющими, укрытия, паника и стрельба NPC по схеме GAMMA | `sdk/world/scripts/gre_invasion.script` |
| Отряд: линия фронта, уверенность, обход с флангов | `src/xrGame/GammaSquad.cpp` |
| Умные укрытия не выгружаются вместе с дальними местами, иначе вылет в бою | `src/xrGame/alife_dynamic_object.cpp` |
| Модели двух АК-105, которые теряются из-за спора модов сборки | `sdk/world/configs/mod_system_zzzzzzzzzz_clair_fixes.ltx` |
| Частота молний задаётся командой `gre_thunder` | `src/xrEngine/thunderbolt.cpp` |
| Названия клавиш, которых нет в латинице, заменяются постоянными | `src/xrGame/xr_level_controller.cpp` |

## Замеры

Всё пишется только в лог. `gre_frame_log 10` раз в 10 секунд записывает цену каждой части кадра. Переменная среды `GRE_SAMPLER=10` добавляет, где проводят время главный и второй потоки, какие кадры длиннее 50 мс и почему. Выключатели для сравнения: `gre_tree_batches`, `gre_texture_stream`, `gre_geometry_stream`. Лимит полных текстур в мегабайтах — `gre_texture_budget`.

`GammaPostR4.bytecode.h` собран из `engine/GammaPostR4.hlsl` и `engine/GammaContactR4.hlsl` командой `./tools/build-r4-post.ps1`.

## Обновление из исходного проекта

Скачать нужную ревизию отдельно, получить разницу с `4770d97` и применить её к этой папке. Затем обновить ревизию здесь и повторить сборку и проверку на GAMMA.
