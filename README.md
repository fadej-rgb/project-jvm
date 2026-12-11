# MEPhI VM

Стековая виртуальная машина на C++20. Текущий прогресс и открытые задачи описаны в [STATUS.md](STATUS.md).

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
./build/vm run examples/sum.vm.json
./build/vm run --trace examples/sum.vm.json
```

В Windows используйте `build\vm.exe` или `build\Debug\vm.exe` в зависимости от генератора CMake.
