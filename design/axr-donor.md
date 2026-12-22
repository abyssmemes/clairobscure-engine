# Что забрать из AXR до его удаления

[План](sdk-roadmap.md) · [Наш движок](../monolith/GAMMA-RAY.md)

Основной движок теперь Monolith. Advanced X-Ray (AXR) не развиваем и не собираем. Он остаётся только источником кода. Когда все строки ниже перенесены или отклонены, AXR удаляется целиком по [списку в конце](#removal).

Основание — сравнение исходников AXR `823d7af7` и Monolith `4770d972` 22 декабря 2026 года. В игре ничего из этого списка на Monolith ещё не проверено. Перед каждым переносом сначала проверить, не делает ли GAMMA то же самое скриптами или шейдерами. Если делает, строка получает статус «не берём».

## Из самого AXR

Файлы лежат в `Advanced-X-Ray/SourcesAXR`.

| № | Что | Зачем | Где смотреть | Статус |
| --- | --- | --- | --- | --- |
| 1 | Задержка звука по расстоянию | Далёкий выстрел сначала видно, потом слышно | `xrSound/SoundRender_Core.cpp`, `psUseDistDelay`, `psSoundSpeed` | взять первым |
| 2 | Стационарное оружие | Пулемёты, за которые можно встать. В Monolith только старый `WeaponStatMgun` | `xrGame/WeaponMounted.*`, `ActorMountedWeapon.cpp` | взять |
| 3 | Двустволки отдельным классом | Правильная логика двух стволов | `xrGame/WeaponDoubleBarrelShotgun.*` | взять, проверить скрипты GAMMA |
| 4 | Подвижные детали оружия | Части модели двигаются из кода, например при смене режима огня | `xrGame/WeaponBonesController.*` | взять |
| 5 | Навесное оружия | Сравнить со Script Attachment в Monolith | `xrGame/WeaponAttaches.*` | решить после сравнения |
| 6 | Туман войны на карте КПК | Для локации-рогалика | `xrGame/LevelFogOfWar.*` | взять к рогалику |
| 7 | Навыки персонажа | Основа прокачки для «Сталкер Сюрвайвор» | `xrGame/ActorSkills.*` | взять к режиму |
| 8 | Стекло шлема, кровь и иней на экране | Только если лучше эффектов GAMMA | `xrGame/DynamicHudGlass.*`, `Layers/xrRender/rendertarget_phase_hud_*` | решить после сравнения |
| 9 | FXAA и DLAA | Варианты сглаживания кроме SMAA. DLAA здесь обычный шейдер | `Layers/xrRenderPC_R4/r4_rendertarget_phase_fxaa.cpp`, `Layers/xrRender/rendertarget_phase_dlaa.cpp` | решить после сравнения |
| 10 | Рюкзаки и ремкомплекты в движке | Только если не хватит скриптов GAMMA | `xrGame/CustomBackpack.*`, `RepairKit.*` | решить после сравнения |
| 11 | Трава в отдельном потоке | Возможный выигрыш в FPS | `Layers/xrRender/DetailManager.cpp`, `R2FLAG_EXP_MT_DETAILS` | измерить |

**Не берём.** Шейдеры SSS, лужи, bloom и цветокоррекцию из AXR: такие эффекты уже есть в GAMMA. Поддержку «Теней Чернобыля» и «Чистого неба». Старую панель `editor`. Параллельную загрузку текстур, кэш шейдеров, SMAA, сгибание травы и видимые патроны: в Monolith уже есть.

## Наши наработки поверх AXR

Файлы лежат в `engine`. Они написаны под рендер AXR, поэтому переносится код эффекта, а подключение к кадру делается заново.

| № | Что | Где смотреть | Статус |
| --- | --- | --- | --- |
| 12 | Цвет, bloom, линза, автофокус, контактные тени | Уже в `monolith/src/Layers/xrRenderPC_R4/GammaPost*` | собрано, проверить в кадре |
| 13 | Рассеяние света и туман | `GammaScatter*`, `GammaVolume*` | перенести |
| 14 | Облака | `GammaClouds*` | перенести |
| 15 | Вода, преломление, следы на воде | `GammaWater*`, `GammaTrailR4.inl` | сравнить с SSFX в GAMMA, перенести лучшее |
| 16 | Намокание и высыхание | `GammaWet*`, `GammaRainTimingR4.inl` | сравнить с GAMMA |
| 17 | Детальные текстуры и параллакс | `GammaDetailR4.inl` | сравнить с GAMMA |
| 18 | Локальные источники света и тени ламп | `GammaLights*`, `GammaLightR4.*`, `GammaLampShadows.inl` | перенести |
| 19 | Погодные профили и циклы | `GammaWeather*` | связать с погодой GAMMA и редактором |
| 20 | Общие координаты двух уровней, стыки, секторы | `GammaAtlas*`, `GammaSeam.inl`, `GammaSpatial.*`, `GammaPortals.inl` | не берём: в Monolith сделано заново, [единый мир](world-map.md) |
| 21 | Подгрузка регионов, текстур и коллизии | `GammaRegionPlan.h`, `GammaMapStream.inl`, `GammaLevelResidency.inl`, `GammaCollisionPages.inl` | не берём: в Monolith своя подгрузка, `GammaGeometry`, `GammaTextures`, `GammaCollision` |
| 22 | Маршруты NPC между уровнями и постоянные ID | `GammaNavigation.*`, `GammaRegistry*`, `GammaResidents.*` | основа бесшовного мира |
| 23 | Сохранение мира с несколькими регионами | `GammaSave.*` | основа бесшовного мира |
| 24 | Исправления утечек и ускорение ядра | `Gamma*Release.inl`, `GammaSoundIndex.inl`, `GammaShaderVm.inl`, `GammaFramePacer.h` | проверить, есть ли проблема в Monolith |
| 25 | DX12 и трассировка | `GammaHorizon.*`, `Gamma*12.*`, `GammaRay*` | в последнюю очередь, [план](sdk-roadmap.md#dx12) |

Совместимость AXR с модами GAMMA (`GammaModdedExes.inl`, `GammaXml*`, `Gamma*Lua.inl` и похожие) не переносим: Monolith выполняет эти вызовы сам.

Описания прежних реализаций — [рендер](render-upgrade.md), [Horizon](horizon.md), [погода](weather.md), [общие координаты](atlas.md), [навигация](navigation.md), [сохранения](world-save.md), [подгрузка](streaming-roadmap.md).

<a id="removal"></a>

## Когда и что удалить

AXR удаляется, когда выполнены три условия:

- у каждой строки в таблицах стоит итог: «перенесено» со ссылкой на код и проверку либо «не берём» с причиной;
- кнопка Play в редакторе запускает Monolith, а не старый `GammaXR.dll`;
- шейдеры `GammaPost*` собираются без папки `.build/axr`.

После этого удалить подмодуль `Advanced-X-Ray` и запись в `.gitmodules`, папку `engine`, `.build/axr`, `.build/gre-source`, `.build/gre-xrlink`, `.build/gre-core`. Из `tools` — `build.ps1`, `stage*.mjs`, `patch-*.mjs`, `stale-objects.mjs`, `link-gre-xray.ps1`, `build-editor-host.ps1`, `check-gamma-lua.*`, `check-dltx.cpp`, `check-*-r4.*`, `check-r4-*`. Загрузку ATL из `build.ps1` сначала перенести в `build-monolith.ps1`. Затем убрать этот документ и описания прежних реализаций.
