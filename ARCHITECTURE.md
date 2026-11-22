# Архитектура

## Взаимодействие структур
- DynamicArray<JobNode*> — основное хранилище, порядок создания.
- HashTable — индекс id -> индекс в DynamicArray.
- PriorityQueue — планировщик на бинарной куче.

## Модель задания
Поля: id, type, payload, priority (0..100), status, created_at, updated_at, error, seq_num.

## Переходы состояний
queued -> running
queued -> cancelled
running -> completed
running -> failed
Из completed/failed/cancelled переходов нет.

## Стратегия коллизий
Открытая адресация, линейное пробирование, ленивое удаление (флаг deleted).

## Изменение размера хеш-таблицы
Порог load factor 0.7, ёмкость удваивается, все элементы перехешируются.

## Согласованность очереди и индекса
При cancel задание помечается obsolete. start-next пропускает такие элементы.

## Формат хранения
JSON, version 1. Атомарная запись через data.json.tmp + rename.
