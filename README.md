# MEPhI VM

Стековая виртуальная машина на C++20.

## Сборка

Требуются CMake 3.20 и компилятор C++20. Если `nlohmann/json` не установлен, CMake скачает его при настройке.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Запуск

Передайте число `5` через стандартный ввод. Программа выведет `15`.

```sh
./build/vm verify examples/sum.vm.json
./build/vm run examples/sum.vm.json
./build/vm run --trace examples/sum.vm.json
```

`verify` проверяет типы стека, инициализацию локальных переменных и сигнатуры вызовов. Команда возвращает код 0 при успехе. `run` выполняет ту же проверку перед исполнением.

В Windows используйте `build\vm.exe` или `build\Debug\vm.exe` в зависимости от генератора CMake.

## Ассемблирование

```sh
./build/vm assemble examples/branch.vmasm -o build/branch.vm.json
./build/vm run build/branch.vm.json
./build/vm disassemble build/branch.vm.json > build/branch.vmasm
./build/vm assemble build/branch.vmasm -o build/branch-roundtrip.vm.json
```

`.entry` задаёт имя точки входа. Функцию объявляют через `.func имя` и закрывают `.end`. Сигнатура задаётся директивами `.params` и `.result`, дополнительные локальные слоты перечисляются в `.locals`. Пустые `.params` и `.locals` можно опустить. Операнды `JMP` и `JMP_IF_FALSE` указывают на метки в текущей функции, а `CALL` принимает имя функции. После точки с запятой идёт комментарий. Имена с пробелами и специальными символами можно записать как JSON-строки в кавычках.
