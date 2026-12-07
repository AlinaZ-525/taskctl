# Практика 2: Сетевой сервер и бинарный протокол

## Сборка
```bash
# Сервер
g++ -std=c++17 -Iinclude practice2/server/server.cpp practice2/codec/protocol.cpp practice2/core/JobCore.cpp practice2/core/Persistence.cpp -o practice2/server -lpthread

# Клиент
g++ -std=c++17 -Iinclude practice2/client/client.cpp practice2/codec/protocol.cpp -o practice2/client
