# BanditVM

Стековая виртуальная машина на C++20 с собственным языком Bandit и [пошаговым отладчиком](#отладчик). Программу можно написать на Bandit, собрать из ассемблера или подготовить сразу в [байткоде](docs/bytecode.md).

| Файл | Назначение |
| --- | --- |
| `.bandit` | Исходник для компилятора Python |
| `.bvasm` | Ассемблер BanditVM |
| `.bvo.json` | Объектный модуль с импортами и экспортами |
| `.bvm.json` | Исполняемый байткод версии 1 |

При переходе с прежней версии вместо `vm` запускайте `banditvm`. Расширения служат подсказкой. Старые файлы `.mvm`, `.vmasm`, `.vmo.json` и `.vm.json` можно передавать тем же командам без преобразования.

## Сборка

Требуются CMake 3.20 или новее и компилятор C++20. Для компилятора `.bandit` и сквозных тестов нужен Python 3.10 или новее. CMake ищет установленный `nlohmann/json` версии 3.11 или новее. Если пакет не найден, CMake скачает версию 3.11.3 и проверит SHA-256 архива.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Для многоконфигурационного генератора, например Visual Studio, укажите `--config Debug` при сборке и `-C Debug` при запуске CTest. Сборку только C++-инструментов можно настроить с `-DBUILD_TESTING=OFF`.

Для сборки без сети можно передать CMake путь к распакованным исходникам библиотеки с файлом `CMakeLists.txt` через `-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=/path/to/json`.

## Запуск

Одна сборка запускает разные программы. Сумма от 1 до 5 равна `15`, а проверка знака для 1 и 0 выдаёт `true` и `false`.

```sh
./build/banditvm verify examples/sum.bvm.json
printf '5\n' | ./build/banditvm run examples/sum.bvm.json
printf '1\n' | ./build/banditvm run examples/branch.bvm.json
printf '0\n' | ./build/banditvm run examples/branch.bvm.json
```

`verify` проверяет типы стека, инициализацию локальных переменных и сигнатуры вызовов. Команда возвращает код 0 при успехе. `run` выполняет ту же проверку перед исполнением.

Код завершения `0` означает успех, `1` — ошибку файла или программы, `2` — неверные аргументы CLI. Вывод программы остаётся в stdout. Диагностика и трассировка идут в stderr. Трассировка показывает функцию, номер и имя инструкции, а также стек перед исполнением.

В Windows используйте `build\banditvm.exe` или `build\Debug\banditvm.exe` в зависимости от генератора CMake. В PowerShell передать число можно командой `"5" | .\build\Debug\banditvm.exe run examples/sum.bvm.json`.

## Ассемблирование

```sh
./build/banditvm assemble examples/branch.bvasm -o build/branch.bvm.json
./build/banditvm run build/branch.bvm.json
./build/banditvm disassemble build/branch.bvm.json > build/branch.bvasm
./build/banditvm assemble build/branch.bvasm -o build/branch-roundtrip.bvm.json
```

`.entry` задаёт имя точки входа. Функцию объявляют через `.func имя` и закрывают `.end`. Сигнатура задаётся директивами `.params` и `.result`, дополнительные локальные слоты перечисляются в `.locals`. Пустые `.params` и `.locals` можно опустить. Операнды `JMP` и `JMP_IF_FALSE` указывают на метки в текущей функции, а `CALL` принимает имя функции. После точки с запятой идёт комментарий. Имена с пробелами и специальными символами можно записать как JSON-строки в кавычках.

В Windows PowerShell 5 для записи вывода дизассемблера в UTF-8 используйте `| Set-Content -Encoding UTF8 build/branch.bvasm`.

## Связывание модулей

```sh
./build/banditvm assemble --module examples/app.bvasm -o build/app.bvo.json
./build/banditvm assemble --module examples/math.bvasm -o build/math.bvo.json
./build/banditvm link --entry app.main build/app.bvo.json build/math.bvo.json -o build/demo.bvm.json
./build/banditvm run build/demo.bvm.json
```

Программа удваивает число из стандартного ввода. В модуле `.module имя` заменяет `.entry`. Директива `.import имя [типы параметров] -> тип` объявляет внешнюю функцию, а `.export имя функция` связывает экспортируемое имя с локальной функцией. Связыватель разрешает импорты по полному имени экспорта. Точку входа выбирает `--entry`.

Объектный файл JSON версии 1 содержит поля `module`, `functions`, `imports` и `exports`. Импорт хранит `name`, `params` и `result`, экспорт — `name` и локальный индекс `function`. Внутренний `CALL` использует локальный индекс, внешний — объект `{"import": 0}` с индексом импорта. В исполняемом файле оба вида вызовов используют итоговые индексы функций.

## Компиляция `.bandit`

```sh
python3 tools/compiler.py examples/sum.bandit -o build/compiled-sum.bvm.json
./build/banditvm verify build/compiled-sum.bvm.json
./build/banditvm run build/compiled-sum.bvm.json
```

На Windows можно использовать `py -3` вместо `python3`. Пример суммирует числа от 1 до введённого числа и на входе `5` печатает `15`.

Исходник содержит блок `main` и функции вида `fn name(x: i64) -> i64 { return x; }`. В языке есть типы `i64` и `bool`, объявления `let`, присваивания, блоки, `if/else`, `while`, вызовы, `read()` и `print(expr)`. Вложенный блок может объявлять своё имя, перекрывая внешнее. Логические `&&` и `||` вычисляют правую часть только при необходимости. Ошибка компиляции указывает файл, строку и столбец.

## Отладчик

Соберите [факториал](examples/factorial.bandit) с отладочной информацией и запустите его с числом 5 из файла.

```sh
python3 tools/compiler.py -g examples/factorial.bandit -o build/factorial.bvm.json
./build/banditvm debug build/factorial.bvm.json --input examples/factorial.txt
```

В приглашении `bandit>` введите команды по одной.

```text
break factorial:10
continue
locals
stack
delete factorial:10
next
stack
finish
continue
quit
```

Первый `continue` остановит машину перед рекурсивным вызовом. В кадре `n = 5`, на стеке `[5, 4]`. Снимите точку останова, чтобы пропустить её в рекурсии. После `next` стек содержит `[5, 24]`, после `finish` управление возвращается в `main`. Последний `continue` печатает `120`.

| Команда | Действие |
| --- | --- |
| `step` или `s` | Выполнить одну инструкцию с заходом в вызов |
| `next` или `n` | Выполнить одну инструкцию, пройти вызов до возврата в тот же кадр |
| `finish` или `f` | Дойти до возврата из текущей функции, в точке входа — до завершения |
| `continue` или `c` | Продолжить выполнение |
| `break factorial:10` или `b factorial:10` | Остановиться перед инструкцией 10 в функции `factorial`. Нумерация с нуля |
| `break factorial.bandit:5` или `b 5` | Выбрать первую инструкцию строки 5 в заданном или текущем файле. Нужен `-g` |
| `breakpoints`, `delete factorial:10` | Показать точки, удалить точку по адресу или строке |
| `where`, `list` | Показать текущую инструкцию или соседние. `>` отмечает текущую, `*` — точку останова |
| `frames` | Показать стек вызовов. Кадр 0 — текущий |
| `stack`, `locals` | Посмотреть стек операндов или типы и значения слотов. Можно указать номер кадра, например `locals 1` |
| `help`, `quit` или `q` | Справка и выход |

Команды читаются из stdin. Гостевая программа читает только файл `--input`. Без него первый `read()` получит конец ввода. Отладчик пишет в stderr, вывод гостевой программы остаётся в stdout. Для воспроизведения сеанса из файла выполните в Bash

```sh
./build/banditvm debug build/factorial.bvm.json --input examples/factorial.txt < examples/factorial.debug
```

И `run`, и `debug` проверяют программу перед запуском и используют один интерпретатор. Без `-g` доступны адреса инструкций и номера переменных. Точки останова действуют и внутри `next` и `finish`. При повторном проходе цикла точка срабатывает снова.

После ошибки или `HALT` состояние остаётся доступным для осмотра. Для повторного запуска откройте новый сеанс. После ошибки исполнения код выхода равен 1 даже при последующем `quit`. Неверная команда оставляет программу на месте.

За одну команду отладчик проходит до 100 000 инструкций, после чего снова ждёт команду. При глубине 1024 кадра отладчик останавливается перед следующим вызовом. Эти ограничения действуют только в `debug`.

## Рекурсия и диагностика

```sh
python3 tools/compiler.py examples/factorial.bandit -o build/factorial.bvm.json
printf '5\n' | ./build/banditvm run --trace build/factorial.bvm.json
./build/banditvm verify examples/invalid-stack.bvm.json
python3 tools/compiler.py examples/divide.bandit -o build/divide.bvm.json
./build/banditvm verify build/divide.bvm.json
printf '0\n' | ./build/banditvm run build/divide.bvm.json
```

Факториал печатает `120`. В трассе после `factorial:10 CALL [5, 4]` начинается новый кадр с пустым стеком. Перед умножением в исходном кадре на стеке лежат `[5, 24]`.

Две команды намеренно завершаются с кодом 1. В `invalid-stack.bvm.json` верификатор отклоняет слияние ветвей с типами `bool` и `i64` в `main:5`. Программа `divide` проходит проверку, а при вводе нуля выдаёт ошибку исполнения в `main:4`.

Верификатор проверяет типы и инициализацию, но не гарантирует завершение программы. В режиме `run` время исполнения и глубина стека вызовов не ограничены самой ВМ. Глубина вложенности исходных конструкций ограничена рекурсией Python.
