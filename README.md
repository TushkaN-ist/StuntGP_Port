# StuntGP Port

Выберите платформу командой `git switch Vita`, `git switch PSP` или `git switch Web`. Команды сборки выполняются из корня репозитория.

| Ветка | Команда | Что получится |
|---|---|---|
| `Vita` | `python -B SGP_Vita/build.py --game-only` | VPK без игровых данных |
| `PSP` | `python -B SGP_PSP/build.py play` | EBOOT.PBP |
| `Web` | `python -B SGP_Web/build.py --package` | Локальный сайт и ZIP с игровыми данными |

В каждой ветке есть инструкция в папке соответствующей платформы. Общий сетевой сервер находится в `SGP_PSP/relay.py`. Ветка Web также содержит используемые ею исходники движка в `SGP_Vita/source`. Для сборки Web переключаться на Vita не требуется.

## Инструменты и игровые данные

Используйте Python 3.11 или новее. Для Vita нужен VitaSDK, для PSP — PSPDEV, для Web — Emscripten. В ветке Web доступен скрипт `tools/setup-emsdk.ps1`. При установленном Emscripten можно задать путь к SDK через `EMSDK`.

Игровые ресурсы, установленные SDK, профили и результаты сборок исключены из Git. Для полной сборки используйте файлы своей установки игры.

- **Vita** принимает путь к корню игры через `python -B SGP_Vita/build.py --retail "C:\Team17\SGP"`. Укажите свой путь к данным.
- **PSP** для запуска и упаковки ожидает в корне репозитория `wads`, `meshdata` и `sound/Music`. Команда `python -B SGP_PSP/run.py play --build --package` создаёт архив для консоли.
- **Web** для упаковки использует те же каталоги, а также `game`, `graphics24`, `GAME.CFG`, `detail.cfg` и `language.cfg`. Для проверки подготовки исходников без игровых данных выполните `python -B SGP_Web/build.py --stage`.

Для обычной сборки PSP достаточно файлов ветки PSP. Скриптам обновления движка и таблиц PSP дополнительно нужен каталог `SGP_Vita/source` из ветки Vita.
