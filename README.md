<p align="center">
  <img src="branding/Clair-Obscure-Engine-Icon.png" width="144" height="144" alt="Clair Obscure Project">
</p>

# Clair Obscure Project

Движок и редактор для S.T.A.L.K.E.R. на основе технологий и ассетов Anomaly GAMMA. Цель — единый бесшовный мир с сильной графикой, один современный SDK и игра, которая ставится одним установщиком. Платформа — Windows x64.

[План](design/sdk-roadmap.md) · [Точка остановки](design/sdk-handoff.md) · [Архитектура](design/sdk-architecture.md) · [Правила разработки](AGENTS.md)

## Что где лежит

| Папка | Содержимое |
| --- | --- |
| [monolith](monolith/GAMMA-RAY.md) | Основной движок: Monolith (Modded Exes) с нашими изменениями |
| `sdk/ix` | Наши доработки редактора на базе IX-Ray SDK |
| `sdk/world` | Скрипты единого мира, [как он собирается](design/world-map.md) |
| `tools` | Сборка, проверки и подготовка данных |
| `design` | План, аудит GAMMA и описания систем |
| `engine`, `Advanced-X-Ray` | Прежний движок AXR. Только источник кода, [удалим после переноса](design/axr-donor.md) |
| `концепт` | Картинки и ролики, хранятся локально |

## Собрать и проверить движок

Нужны Visual Studio 2022 Build Tools с C++ x64, Windows SDK, PowerShell 7 и установленная GAMMA. Установка GAMMA только читается.

```powershell
./tools/build-monolith.ps1
./tools/check-monolith-world.ps1 -GammaProfile 'F:/Anomaly Gamma' -Shots .build/world-shots/monolith
```

Ключ `-Fast` у сборки отключает полную оптимизацию и подходит для разработки. Проверка запускает Кордон на полном профиле GAMMA и сохраняет кадры.

## Собрать редактор

```powershell
./tools/editor.ps1
```

Редактор открывает локации установленной GAMMA. Им можно управлять через [MCP](tools/sdk-mcp/README.md).

```powershell
./tools/editor-project.ps1 -Open
```

## Основа проекта

Clair Obscure Project — неофициальный проект. Прежнее название — Gamma-Ray, оно осталось в именах папок, файлов и команд. Движок основан на [xray-monolith](https://github.com/themrdemonized/xray-monolith), редактор — на [IX-Ray](https://github.com/ixray-team/ixray-1.6-stcop). Лицензия движка — в [monolith/License.txt](monolith/License.txt).
