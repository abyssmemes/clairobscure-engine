# Monolith в Gamma-Ray

Это основной движок Gamma-Ray. Исходники взяты из [xray-monolith](https://github.com/themrdemonized/xray-monolith) (Modded Exes), ревизия `4770d97207b576c0614969947143df8e5ad42f0e`. Правим их прямо здесь.

Собрать — `./tools/build-monolith.ps1` из корня репозитория в PowerShell. Проверить на GAMMA — `./tools/check-monolith-world.ps1`. Результат сборки лежит в `monolith/_build` и в Git не попадает.

## Наши изменения

| Что | Где |
| --- | --- |
| Моды подключаются папками и архивами без копирования, установленная GAMMA только читается. Строки `$gre_layer_N$` и `$gre_pack_N$` в fsgame.ltx | `src/xrCore/LocatorAPI.cpp`, `.h` |
| Наша постобработка. Команда `r4_gamma_post эффекты,качество,фокус,радиус`. Эффекты складываются: 1 цвет, 2 bloom, 4 линза, 8 контактные тени, 16 история кадров. По умолчанию выключена. С MSAA не работает | `src/Layers/xrRenderPC_R4/GammaPost*`, `GammaLighting12.h`, вызовы в `r4_R_render.cpp`, `r4_rendertarget_phase_combine.cpp`, `xrRender_console.cpp` |
| Кадры без интерфейса с ключом `--gre-clean-frame` | `src/xrGame/HUDManager.cpp` |

`GammaPostR4.bytecode.h` собран из `engine/GammaPostR4.hlsl` и `engine/GammaContactR4.hlsl` командой `./tools/build-r4-post.ps1`.

## Обновление из исходного проекта

Скачать нужную ревизию отдельно, получить разницу с `4770d97` и применить её к этой папке. Затем обновить ревизию здесь и повторить сборку и проверку на GAMMA.
