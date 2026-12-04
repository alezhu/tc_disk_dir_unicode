# DiskDir Unicode — WCX-плагин для Total Commander

[![build](https://github.com/alezhu/tc_disk_dir_unicode/actions/workflows/build.yml/badge.svg)](https://github.com/alezhu/tc_disk_dir_unicode/actions/workflows/build.yml)

Плагин-упаковщик (WCX) для [Total Commander](https://www.ghisler.com/): создаёт
текстовый каталог файлов и папок, не сохраняя их содержимое. При «распаковке»
файлы копируются из исходных мест, поэтому каталог можно использовать для
инвентаризации дисков, поиска и печати списков.

Это C++17-реализация оригинального **DiskDir 1.3** (Pascal) с добавленной
поддержкой Unicode (экспорты с суффиксом `W`) и 64-битной сборкой.

## Возможности

- Две сборки из одного CMake-проекта:
  - `diskdir.wcx` — 32-битная;
  - `diskdir.wcx64` — 64-битная.
- Unicode-экспорты WCX API: `OpenArchiveW`, `ReadHeaderExW`, `ProcessFileW`,
  `PackFilesW`, `DeleteFilesW`, `SetChangeVolProcW`, `SetProcessDataProcW`.
  ANSI-экспорты (`OpenArchive`, `ReadHeaderEx`, `ProcessFile`, `PackFiles` и др.)
  сохранены для совместимости.
- Список записывается в UTF-8 с BOM и CRLF. Читаются:
  - UTF-8 с BOM и без BOM;
  - UTF-16 LE/BE с BOM;
  - старые ANSI-списки (текущая кодовая страница Windows).
- Поддержка путей длиннее `MAX_PATH` (через префикс `\\?\`).
- Размеры файлов больше 4 ГБ (`ReadHeaderEx`).
- Формат списка совместим с оригинальным DiskDir 1.3.
- Смоук-тесты (CTest): упаковка/чтение/распаковка, кириллица, ANSI-список,
  длинные пути.

## Сборка

Требования:

- Windows 10/11;
- Visual Studio 2019/2022/2026 с рабочей нагрузкой **Desktop development with C++**
  (компилятор MSVC, Windows SDK);
- CMake 3.21 или новее;
- Git.

Клонирование с субмодулем WCX-SDK:

```powershell
git clone --recursive https://github.com/alezhu/tc_disk_dir_unicode.git
cd tc_disk_dir_unicode
# если репозиторий уже склонирован без субмодуля:
git submodule update --init --recursive
```

Сборка обеих версий одной командой:

```powershell
.\build.ps1
```

Скрипт сам находит установленный Visual Studio, собирает `x86` и `x64`,
запускает тесты и складывает готовые файлы в `dist\`:

```
dist\diskdir.wcx
dist\diskdir.wcx64
```

Параметры: `-Configuration Debug|Release` (по умолчанию `Release`),
`-NoTests`, `-Clean`.

### Сборка вручную

```powershell
cmake -S . -B build\x86 -A Win32
cmake --build build\x86 --config Release

cmake -S . -B build\x64 -A x64
cmake --build build\x64 --config Release

ctest --test-dir build\x64 -C Release --output-on-failure
```

CMake выбирает установленный по умолчанию генератор Visual Studio. При
необходимости укажите явно, например:

```powershell
cmake -S . -B build\x86 -G "Visual Studio 17 2022" -A Win32
```

Готовые DLL лежат в `build\x86\bin\Release\diskdir.wcx` и
`build\x64\bin\Release\diskdir.wcx64`. Расширения задаются автоматически по
разрядности.

## Установка в Total Commander

1. Скопируйте `diskdir.wcx` и `diskdir.wcx64` в одну папку, например
   `%COMMANDER_PATH%\Plugins\wcx\DiskDir\`.
2. В Total Commander: **Конфигурация → Настройки → Упаковщики → Настроить
   плагины-упаковщики… → Добавить**.
3. Укажите `diskdir.wcx` (64-битный Total Commander возьмёт `diskdir.wcx64` из
   той же папки) и расширение файлов-каталогов, например `txt`.
4. Создание каталога: выделите файлы → **Файлы → Упаковать** → выберите имя с
   зарегистрированным расширением (например, `catalog.txt`).
5. Просмотр: Enter на файле каталога (или Ctrl+PgDn).

Пример записи в `wincmd.ini`:

```ini
[PackerPlugins]
txt=C:\Program Files\totalcmd\Plugins\wcx\DiskDir\diskdir.wcx
```

Плагин не изменяет существующие каталоги: `PackFiles` возвращает
`E_NOT_SUPPORTED`, если файл уже существует. `DeleteFiles` также не
поддерживается — как и в оригинале.

## Формат каталога

Подробности — в [docs/ARCHIVE_FORMAT.md](docs/ARCHIVE_FORMAT.md). Кратко:

```
[необязательная первая строка: исходный каталог]

имя_файла<TAB>размер<TAB>ГГГГ.М.Д<TAB>Ч:М.С
подкаталог\<TAB>0<TAB>ГГГГ.М.Д<TAB>Ч:М.С
подкаталог\файл<TAB>размер<TAB>ГГГГ.М.Д<TAB>Ч:М.С
```

- Строка без табуляции в начале файла считается исходным каталогом.
- Строки с `\` на конце описывают каталоги.
- Имя без `\` относится к последнему встреченному каталогу.
- Абсолютные имена (с буквой диска) используются как есть.

## Отличия от оригинального DiskDir 1.3

- Реализация на C++ (Win32 API), Unicode и 64 бита.
- Список всегда пишется в UTF-8 с BOM; старые ANSI-списки по-прежнему читаются.
- Исправлено разрешение путей при распаковке: источник определяется по
  абсолютному/относительному имени, а не только склейкой `SrcDir + FileName`.
- Файлы записываются с путём относительно исходного каталога (а не только с
  именем), поэтому каталог не зависит от наличия строк-подкаталогов.
- Каталоги создаются и при `PK_EXTRACT` для каталога.
- Поддержка длинных путей и размеров > 4 ГБ.
- `SubPath` игнорируется (как и в оригинале).
- Содержимое файлов не сохраняется: распаковка требует наличия исходных файлов.

## Структура проекта

```
CMakeLists.txt              сборка плагина и тестов
build.ps1                   сборка x86 + x64 одной командой
src/
  diskdir.cpp               экспорты WCX, упаковка
  archive.cpp/.h            чтение списка и распаковка
  text_file.cpp/.h          чтение/запись текста с BOM
  unicode.cpp/.h            UTF-8/UTF-16/ANSI
  path_utils.cpp/.h         пути, длинные пути, FAT-время
  diskdir.rc, resource.h    ресурсы, иконка, версия
tests/plugin_test.cpp       смоук-тест загружает DLL и проверяет API
third_party/WCX-SDK/        git submodule
docs/ARCHIVE_FORMAT.md      описание формата
```

## Лицензия и благодарности

Новый код распространяется по лицензии MIT (см. [LICENSE](LICENSE)).
Проект является переработкой DiskDir 1.3; авторские права на оригинальную идею
и формат принадлежат Christian Ghisler (см. [NOTICE.md](NOTICE.md)).
