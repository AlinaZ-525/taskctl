#include <iostream>
#include <cassert>
#include <cstdio>
#include "DynamicArray.h"
#include "HashTable.h"
#include "PriorityQueue.h"
#include "JobCore.h"

// Тест 1: Динамический массив
// Проверяет: пустую структуру, добавление, доступ, удаление, расширение
void test_dynamic_array() {
    DynamicArray<int> arr(2);
    assert(arr.size() == 0); // пустая структура
    arr.add(1); arr.add(2); // в пределах вместимости
    assert(arr.size() == 2);
    assert(arr.get(0) == 1 && arr.get(1) == 2); // доступ по индексу
    arr.remove(0); // удаление
    assert(arr.size() == 1 && arr.get(0) == 2);
    for (int i = 0; i < 100; ++i) arr.add(i); // расширение
    assert(arr.size() == 101);
    std::cout << "[OK] DynamicArray\n";
}

// Тест 2: Хеш-таблица
// Проверяет: добавление, поиск, изменение, удаление, коллизии, расширение
void test_hash_table() {
    HashTable ht;
    ht.add("a", 1); ht.add("b", 2);
    assert(ht.get("a") == 1 && ht.get("b") == 2); // поиск
    ht.add("a", 10); // повторное добавление ключа
    assert(ht.get("a") == 10);
    ht.remove("a"); // удаление
    assert(!ht.contains("a")); // отсутствующий ключ
    for (int i = 0; i < 1000; ++i) ht.add("key" + std::to_string(i), i); // коллизии + расширение
    assert(ht.get("key999") == 999);
    std::cout << "[OK] HashTable\n";
}

// Тест 3: Приоритетная очередь
// Проверяет: извлечение по приоритету и FIFO при равном приоритете
void test_priority_queue() {
    PriorityQueue pq;
    JobNode a, b, c;
    a.priority = 10; a.seq_num = 1;
    b.priority = 50; b.seq_num = 2;
    c.priority = 10; c.seq_num = 3;
    pq.add(&a); pq.add(&b); pq.add(&c);
    assert(pq.peek() == &b); // максимальный приоритет наверху
    pq.extract();
    assert(pq.peek() == &a); // при равном приоритете — кто раньше создан
    pq.extract();
    assert(pq.peek() == &c);
    std::cout << "[OK] PriorityQueue\n";
}

// Тест 4: FSM ядра
// Проверяет: разрешённые и запрещённые переходы состояний
void test_core_fsm() {
    std::remove("test_core.json");
    JobCore core("test_core.json");
    std::string id = core.create_job("type1", 50, "payload1");
    assert(core.get_job(id)->status == "queued"); // создаётся в queued
    assert(!core.complete_job(id)); // запрещено: queued -> completed
    assert(core.get_job(id)->status == "queued"); // статус не изменился
    JobNode* j = core.start_next(); // разрешено: queued -> running
    assert(j && j->id == id && j->status == "running");
    assert(core.complete_job(id)); // разрешено: running -> completed
    assert(core.get_job(id)->status == "completed");
    std::cout << "[OK] Core FSM\n";
}

// Тест 5: Ленивое удаление при cancel
// Проверяет: отменённое задание не возвращается start-next, даже если физически осталось в куче
void test_cancel_lazy() {
    std::remove("test_cancel.json");
    JobCore core("test_cancel.json");
    std::string id1 = core.create_job("t", 10, "a");
    std::string id2 = core.create_job("t", 20, "b");
    std::string id3 = core.create_job("t", 30, "c");
    assert(core.cancel_job(id2)); // отменяем задание из середины
    JobNode* j1 = core.start_next();
    assert(j1 && j1->id == id3); // первым идёт приоритет 30
    JobNode* j2 = core.start_next();
    assert(j2 && j2->id == id1); // затем приоритет 10, id2 пропущен
    JobNode* j3 = core.start_next();
    assert(j3 == nullptr); // очередь пуста
    std::cout << "[OK] Cancel lazy deletion\n";
}

// Тест 6: Сохранение и восстановление
// Проверяет: после пересоздания ядра состояние загружается из файла
void test_persistence() {
    std::remove("test_persist.json");
    {
        JobCore core("test_persist.json");
        core.create_job("t", 42, "data"); // запись на диск
    }
    {
        JobCore core("test_persist.json");
        core.load_state(); // чтение с диска
        assert(core.get_all_jobs().size() == 1);
        assert(core.get_all_jobs().get(0)->priority == 42);
    }
    std::cout << "[OK] Persistence\n";
}

int main() {
    test_dynamic_array();
    test_hash_table();
    test_priority_queue();
    test_core_fsm();
    test_cancel_lazy();
    test_persistence();
    std::cout << "All tests passed!\n";
    return 0;
}
