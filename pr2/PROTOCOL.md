# Спецификация бинарного протокола TSK1

## 1. Общие положения
Протокол работает поверх TCP. Данные передаются в сетевом порядке байтов (Big-Endian). Строки кодируются в UTF-8 без завершающего нуля. Все многобайтовые целые числа имеют фиксированную ширину.

## 2. Заголовок кадра (20 байт)
| Смещение | Размер | Поле | Тип |
| :--- | :--- | :--- | :--- |
| 0 | 4 | magic | "TSK1" |
| 4 | 1 | version | uint8 |
| 5 | 1 | message_type | uint8 (1=REQ, 2=RESP, 3=ERR) |
| 6 | 2 | command | uint16 |
| 8 | 8 | request_id | uint64 |
| 16 | 4 | payload_length | uint32 |

## 3. Типы данных
*   **bool**: uint8 (0 или 1).
*   **короткая строка**: uint16 (длина) + байты UTF-8.
*   **длинная строка**: uint32 (длина) + байты UTF-8.
*   **время**: uint64 (миллисекунды Unix UTC).

## 4. Коды команд
*   `0x0001` HELLO
*   `0x0002` AUTH
*   `0x0003` PING
*   `0x0004` QUIT
*   `0x0101` CREATE
*   `0x0102` GET
*   `0x0103` LIST
*   `0x0104` START_NEXT
*   `0x0105` COMPLETE
*   `0x0106` FAIL
*   `0x0107` CANCEL
*   `0x0108` STATS

## 5. Коды ошибок
*   `1` INVALID_FRAME
*   `2` UNSUPPORTED_VERSION
*   `3` UNKNOWN_COMMAND
*   `4` UNAUTHORIZED
*   `5` INVALID_TOKEN
*   `6` NOT_FOUND
*   `7` INVALID_TRANSITION
*   `8` QUEUE_EMPTY
*   `9` MESSAGE_TOO_LARGE
*   `10` INVALID_UTF8
*   `11` INVALID_ARGUMENTS
*   `12` INTERNAL_ERROR

## 6. Формат записи задания (payload)
1. `id` (короткая строка)
2. `type` (короткая строка)
3. `payload` (длинная строка)
4. `priority` (uint8, 0-100)
5. `status` (uint8: 1=QUEUED, 2=RUNNING, 3=COMPLETED, 4=FAILED, 5=CANCELLED)
6. `created_at` (uint64)
7. `updated_at` (uint64)
8. `error` (короткая строка)
