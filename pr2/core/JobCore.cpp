#include "JobCore.h"
#include "Json.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <chrono>
#include <ctime>
#include <cstdlib>

// ВСПОМОГАТЕЛЬНЫЕ ФУНКЦИИ

// Возвращает текущее локальное время в формате ISO-8601 (используется для заполнения полей created_at и updated_at)
std::string JobCore::now_str() {
    auto now = std::chrono::system_clock::now();
    auto t = std::chrono::system_clock::to_time_t(now);
    char buf[64];
    struct tm* tm_info = localtime(&t);
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", tm_info);
    return std::string(buf);
}

// Конструктор ядра (принимает путь к файлу, в котором будет храниться состояние)
JobCore::JobCore(const std::string& path) : next_seq(1), data_path(path) {} // начинаем в 1, чтобы первое задание получило 1

// Деструктор (проходит по всем заданиям в массиве и освобождает память, чтобы не было утечек)
JobCore::~JobCore() {
    for (size_t i = 0; i < jobs.size(); ++i) delete jobs.get(i);
}

// Проверка: разрешён ли переход из состояния from в состояние to.
bool JobCore::is_valid_transition(const std::string& from, const std::string& to) {
    if (from == "queued" && to == "running") return true;
    if (from == "queued" && to == "cancelled") return true;
    if (from == "running" && to == "completed") return true;
    if (from == "running" && to == "failed") return true;
    return false;
}

// ОБЯЗАТЕЛЬНЫЕ ОПЕРАЦИИ ЯДРА

// Обновление всех трёх структур
std::string JobCore::create_job(const std::string& type, int priority, const std::string& payload) {
    // Валидация приоритета
    if (priority < 0 || priority > 100) {
        throw std::runtime_error("Priority must be in [0, 100]");
    }

    // Генерация уникального id
    std::string id = "job-" + std::to_string(next_seq) + "-" + std::to_string(rand() % 10000);

    // Создаём узел задания и заполняем обязательные поля
    JobNode* job = new JobNode();
    job->id = id;
    job->type = type;
    job->payload = payload;
    job->priority = priority;
    job->status = "queued";       // новое задание всегда в очереди
    job->created_at = now_str();
    job->updated_at = job->created_at;
    job->seq_num = next_seq++;    // порядковый номер для FIFO

    // Обновляем три структуры.
    jobs.add(job);                                              // основное хранилище
    index.add(id, static_cast<int>(jobs.size() - 1));           // индекс id -> позиция
    scheduler.add(job);                                         // планировщик

    // Сохраняем состояние на диск
    if(save_enabled) save_state();

    return id;
}

// GET — найти задание по идентификатору (сначала хеш-таблица даёт индекс, потом массив — указатель. если не найдено — возвращает nullptr)
JobNode* JobCore::get_job(const std::string& id) {
    int idx = index.get(id);            // -1, если ключа нет
    if (idx == -1) return nullptr;
    return jobs.get(static_cast<size_t>(idx));
}

// LIST — вывести список заданий с фильтром по статусу
void JobCore::list_jobs(const std::string& status_filter) {
    for (size_t i = 0; i < jobs.size(); ++i) {
        JobNode* j = jobs.get(i);
        if (!status_filter.empty() && j->status != status_filter) continue;
        std::cout << j->id << " | " << j->type << " | pr=" << j->priority
                  << " | " << j->status << " | " << j->created_at << "\n";
    }
}

// START-NEXT — выбрать задание с наибольшим приоритетом (при равном приоритете — созданное раньше) и перевести его в running, если очередь пуста (или все задания в ней устарели) — возвращаем nullptr
// CLI превратит nullptr в документированный ответ "Queue is empty"
JobNode* JobCore::start_next() {
    while (!scheduler.empty()) {
        JobNode* job = scheduler.peek();        // верх кучи — максимальный приоритет

        // Пропуск устаревших элементов (если задание уже не в queued (отменено/завершено) — выбрасываем из кучи и идём дальше)
        if (job->status != "queued") {
            scheduler.extract();
            continue;
        }

        // Нашли валидное задание — извлекаем и переводим в running.
        scheduler.extract();
        job->status = "running";
        job->updated_at = now_str();
        if (save_enabled) save_state();
        return job;
    }

    return nullptr;   // очередь пуста
}

// COMPLETE — успешно завершить задание (CLI вернёт код 2)
bool JobCore::complete_job(const std::string& id) {
    JobNode* job = get_job(id);
    if (!job) return false; // задания нет
    if (!is_valid_transition(job->status, "completed")) return false; // FSM запрещает
    job->status = "completed";
    job->updated_at = now_str();
    if (save_enabled) save_state();
    return true;
}

// FAIL — завершить с ошибкой (текст ошибки сохраняется в поле error)
bool JobCore::fail_job(const std::string& id, const std::string& error) {
    JobNode* job = get_job(id);
    if (!job) return false;
    if (!is_valid_transition(job->status, "failed")) return false;
    job->status = "failed";
    job->error = error;             // сохраняем текст ошибки
    job->updated_at = now_str();
    if (save_enabled) save_state();
    return true;
}

// CANCEL — отменить задание
bool JobCore::cancel_job(const std::string& id) {
    JobNode* job = get_job(id);
    if (!job) return false;
    if (!is_valid_transition(job->status, "cancelled")) return false;
    job->status = "cancelled";
    job->obsolete = true;           // флаг для ленивого пропуска в start_next
    job->updated_at = now_str();
    if (save_enabled) save_state();
    return true;
}

// STATS — вернуть статистику по заданиям: общее количество; количество в каждом из 5 состояний; размер очереди (сколько элементов физически в куче); максимальный приоритет среди ожидающих (верх кучи)
void JobCore::stats() {
    size_t total = jobs.size();
    size_t queued = 0, running = 0, completed = 0, failed = 0, cancelled = 0;

    // Проходим по всем заданиям и считаем по статусам.
    for (size_t i = 0; i < jobs.size(); ++i) {
        JobNode* j = jobs.get(i);
        if (j->status == "queued") queued++;
        else if (j->status == "running") running++;
        else if (j->status == "completed") completed++;
        else if (j->status == "failed") failed++;
        else if (j->status == "cancelled") cancelled++;
    }

    // Максимальный приоритет среди ожидающих
    // Если куча пуста — ставим -1
    int max_priority = -1;
    if (!scheduler.empty()) max_priority = scheduler.peek()->priority;

    std::cout << "{\n";
    std::cout << "  \"total\": " << total << ",\n";
    std::cout << "  \"queued\": " << queued << ",\n";
    std::cout << "  \"running\": " << running << ",\n";
    std::cout << "  \"completed\": " << completed << ",\n";
    std::cout << "  \"failed\": " << failed << ",\n";
    std::cout << "  \"cancelled\": " << cancelled << ",\n";
    std::cout << "  \"queue_size\": " << scheduler.size() << ",\n";
    std::cout << "  \"max_priority\": " << max_priority << "\n";
    std::cout << "}\n";
}
