# taskctl — локальное ядро управления заданиями

## Сборка
g++ -std=c++17 -Iinclude src/main.cpp src/JobCore.cpp src/Persistence.cpp -o taskctl
g++ -std=c++17 -Iinclude tests/test_all.cpp src/JobCore.cpp src/Persistence.cpp -o test_all
g++ -std=c++17 -Iinclude src/benchmark.cpp src/JobCore.cpp src/Persistence.cpp -o benchmark

## Запуск
./taskctl --data <path> [--format text|json] <command> ...

## Команды
- create --type <t> --priority <p> --payload <text>
- get <id>
- list [--status <s>]
- start-next
- complete <id>
- fail <id> --error <text>
- cancel <id>
- stats

## Форматы
--format text (по умолчанию), --format json

## Коды возврата
- 0 — успех
- 1 — ошибка аргументов
- 2 — ошибка выполнения (недопустимый переход, не найден ID и т.п.)

## Порядок списка
list выводит задания в порядке создания (по seq_num).

## Пустая очередь
start-next при пустой очереди печатает "Queue is empty" (text) или {"status":"empty"} (json), код 0.

## Хранение
Файл JSON, version 1. Атомарная замена через .tmp + rename.
