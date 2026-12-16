# MEPhI VM

Стековая виртуальная машина на C++20. Формат исполняемого файла и набор инструкций описаны в [документации байткода](docs/bytecode.md).

## Сборка

Требуются CMake 3.20 или новее и компилятор C++20. Для компилятора `.mvm` и сквозных тестов нужен Python 3.10 или новее. CMake ищет установленный `nlohmann/json` версии 3.11 или новее. Если пакет не найден, CMake скачает версию 3.11.3 и проверит SHA-256 архива.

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
./build/vm verify examples/sum.vm.json
printf '5\n' | ./build/vm run examples/sum.vm.json
printf '1\n' | ./build/vm run examples/branch.vm.json
printf '0\n' | ./build/vm run examples/branch.vm.json
```

`verify` проверяет типы стека, инициализацию локальных переменных и сигнатуры вызовов. Команда возвращает код 0 при успехе. `run` выполняет ту же проверку перед исполнением.

Код завершения `0` означает успех, `1` — ошибку файла или программы, `2` — неверные аргументы CLI. Вывод программы остаётся в stdout. Диагностика и трассировка идут в stderr. Трассировка показывает функцию, номер и имя инструкции, а также стек перед исполнением.

В Windows используйте `build\vm.exe` или `build\Debug\vm.exe` в зависимости от генератора CMake. В PowerShell передать число можно командой `"5" | .\build\Debug\vm.exe run examples/sum.vm.json`.

## Ассемблирование

```sh
./build/vm assemble examples/branch.vmasm -o build/branch.vm.json
./build/vm run build/branch.vm.json
./build/vm disassemble build/branch.vm.json > build/branch.vmasm
./build/vm assemble build/branch.vmasm -o build/branch-roundtrip.vm.json
```

`.entry` задаёт имя точки входа. Функцию объявляют через `.func имя` и закрывают `.end`. Сигнатура задаётся директивами `.params` и `.result`, дополнительные локальные слоты перечисляются в `.locals`. Пустые `.params` и `.locals` можно опустить. Операнды `JMP` и `JMP_IF_FALSE` указывают на метки в текущей функции, а `CALL` принимает имя функции. После точки с запятой идёт комментарий. Имена с пробелами и специальными символами можно записать как JSON-строки в кавычках.

В Windows PowerShell 5 для записи вывода дизассемблера в UTF-8 используйте `| Set-Content -Encoding UTF8 build/branch.vmasm`.

## Связывание модулей

```sh
./build/vm assemble --module examples/app.vmasm -o build/app.vmo.json
./build/vm assemble --module examples/math.vmasm -o build/math.vmo.json
./build/vm link --entry app.main build/app.vmo.json build/math.vmo.json -o build/demo.vm.json
./build/vm run build/demo.vm.json
```

Программа удваивает число из стандартного ввода. В модуле `.module имя` заменяет `.entry`. Директива `.import имя [типы параметров] -> тип` объявляет внешнюю функцию, а `.export имя функция` связывает экспортируемое имя с локальной функцией. Связыватель разрешает импорты по полному имени экспорта. Точку входа выбирает `--entry`.

Объектный файл JSON версии 1 содержит поля `module`, `functions`, `imports` и `exports`. Импорт хранит `name`, `params` и `result`, экспорт — `name` и локальный индекс `function`. Внутренний `CALL` использует локальный индекс, внешний — объект `{"import": 0}` с индексом импорта. В исполняемом файле оба вида вызовов используют итоговые индексы функций.

## Компиляция `.mvm`

```sh
python3 tools/compiler.py examples/sum.mvm -o build/compiled-sum.vm.json
./build/vm verify build/compiled-sum.vm.json
./build/vm run build/compiled-sum.vm.json
```

На Windows можно использовать `py -3` вместо `python3`. Пример суммирует числа от 1 до введённого числа и на входе `5` печатает `15`.

Исходник содержит блок `main` и функции вида `fn name(x: i64) -> i64 { return x; }`. В языке есть типы `i64` и `bool`, объявления `let`, присваивания, блоки, `if/else`, `while`, вызовы, `read()` и `print(expr)`. Вложенный блок может объявлять своё имя, перекрывая внешнее. Логические `&&` и `||` вычисляют правую часть только при необходимости. Ошибка компиляции указывает файл, строку и столбец.

## Рекурсия и диагностика

```sh
python3 tools/compiler.py examples/factorial.mvm -o build/factorial.vm.json
printf '5\n' | ./build/vm run --trace build/factorial.vm.json
./build/vm verify examples/invalid-stack.vm.json
python3 tools/compiler.py examples/divide.mvm -o build/divide.vm.json
./build/vm verify build/divide.vm.json
printf '0\n' | ./build/vm run build/divide.vm.json
```

Факториал печатает `120`. В трассе после `factorial:10 CALL [5, 4]` начинается новый кадр с пустым стеком. Перед умножением в исходном кадре на стеке лежат `[5, 24]`.

Две команды намеренно завершаются с кодом 1. В `invalid-stack.vm.json` верификатор отклоняет слияние ветвей с типами `bool` и `i64` в `main:5`. Программа `divide` проходит проверку, а при вводе нуля выдаёт ошибку исполнения в `main:4`.

Верификатор проверяет типы и инициализацию, но не гарантирует завершение программы. Время исполнения и глубина стека вызовов не ограничены самой ВМ. Глубина вложенности исходных конструкций ограничена рекурсией Python.
