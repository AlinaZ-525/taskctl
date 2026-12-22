# Task HTTP API (практика 3)

## Сборка
```bash
cd ~/taskctl/pr3
g++ -std=c++17 -O2 -Ithird_party -I. \
    api/main.cpp api/handlers.cpp api/errors.cpp \
    auth/auth.cpp config/config.cpp mapping/model.cpp \
    pool/tcp_pool.cpp backend/backend_client.cpp \
    third_party/protocol.cpp -lpthread -o webapi
g++ -std=c++17 -Ithird_party tests/fake_backend.cpp third_party/protocol.cpp -o tests/fake_backend -lpthread
