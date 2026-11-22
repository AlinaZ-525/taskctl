# Анализ сложности

| Операция | Структура | Сложность |
|---|---|---|
| add | DynamicArray | O(1) амортизированное |
| get/remove | DynamicArray | O(1) / O(n) |
| add/get/remove | HashTable | O(1) среднее |
| add | PriorityQueue | O(log n) |
| peek | PriorityQueue | O(1) |
| extract | PriorityQueue | O(log n) |
| create_job | Ядро | O(log n) |
| get_job | Ядро | O(1) |
| list_jobs | Ядро | O(n) |
| start_next | Ядро | O(log n) амортизированное |
| complete/fail/cancel | Ядро | O(1) + запись файла |
| stats | Ядро | O(n) |

## Ожидаемые результаты бенчмарка (100 000 заданий)
- Добавление: сотни миллисекунд.
- Поиск: десятки миллисекунд.
- Извлечение: сотни миллисекунд.
- Расширений хеш-таблицы: ~15.
- Максимальный load factor: ~0.7.
