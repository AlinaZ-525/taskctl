#include "JobCore.h"
#include "Json.h"
#include <fstream>
#include <iostream>
#include <cstdio>
#include <stdexcept>

// ЗАГРУЗКА СОСТОЯНИЯ
void JobCore::load_state() {
    // Пытаемся открыть файл на чтение.
    std::ifstream in(data_path);

    // Создаём пустое состояние (save_state запишет валидный JSON с version:1 и пустым массивом jobs)
    if (!in) {
        save_state();
        return;
    }

    // Читаем весь файл в строку
    std::stringstream ss;
    ss << in.rdbuf();
    std::string content = ss.str();

    // Ищем поле "version". Если его нет — файл точно битый
    if (content.find("\"version\":") == std::string::npos) {
        throw std::runtime_error("Corrupted file: no version field");
    }

    // Проверяем, что версия именно 1
    if (content.find("\"version\": 1") == std::string::npos &&
        content.find("\"version\":1") == std::string::npos) {
        throw std::runtime_error("Unsupported file version");
    }

    // Разбор JSON
    size_t pos = 0;
    while ((pos = content.find("{", pos)) != std::string::npos) {
        // Проверяем: если сразу после {  идёт "version", пропускаем — это не объект задания
        size_t end = content.find("}", pos);
        if (end == std::string::npos) break;
        std::string obj = content.substr(pos, end - pos + 1);

        auto extract_field = [&](const std::string& key) -> std::string {
            std::string pattern = "\"" + key + "\":";
            size_t k = obj.find(pattern);
            if (k == std::string::npos) return "";
            k += pattern.size();
            if (obj[k] == '"') {
                size_t e = obj.find("\"", k + 1);
                return unescape_json(obj.substr(k + 1, e - k - 1));
            } else {
                size_t e = obj.find_first_of(",}", k);
                return obj.substr(k, e - k);
            }
        };

        // Извлекаем id (если поле пустое — это не объект задания)
        std::string id = extract_field("id");
        if (!id.empty() && !index.contains(id)) {
            // Восстанавливаем задание по полям из JSON
            JobNode* job = new JobNode();
            job->id        = id;
            job->type      = extract_field("type");
            job->payload   = extract_field("payload");
            job->priority  = std::stoi(extract_field("priority"));
            job->status    = extract_field("status");
            job->created_at = extract_field("created_at");
            job->updated_at = extract_field("updated_at");
            job->error     = extract_field("error");
            job->seq_num   = std::stoull(extract_field("seq_num"));

            // Кладём в основное хранилище и индекс
            jobs.add(job);
            index.add(id, static_cast<int>(jobs.size() - 1));

            // Если задание в статусе queued — оно должно вернуться в кучу, иначе планировщик "забудет" о нём после перезапуска
            if (job->status == "queued") scheduler.add(job);

            // Счётчик
            if (job->seq_num >= next_seq) next_seq = job->seq_num + 1;
        }
        pos = end + 1;
    }
}

// СОХРАНЕНИЕ СОСТОЯНИЯ
// Вызывается после каждой успешной изменяющей операции: атомарность (если запись оборвалась — старый файл цел); версионирование (version: 1); корректный JSON даже при кавычках/переносах в строках
void JobCore::save_state() {
    // Временный путь: к исходному добавляем ".tmp"
    std::string tmp_path = data_path + ".tmp";

    // Открываем временный файл на запись (если не открывается (например, нет прав) — бросаем исключение)
    std::ofstream out(tmp_path);
    if (!out) throw std::runtime_error("Cannot open temp file for writing");

    // Пишем заголовок JSON с версией
    out << "{\n  \"version\": 1,\n  \"jobs\": [\n";

    // Проходим по всем заданиям в порядке создания
    for (size_t i = 0; i < jobs.size(); ++i) {
        JobNode* j = jobs.get(i);

        // Строковые поля оборачиваем в escape_json, чтобы кавычки и спецсимволы не ломали JSON
        out << "    {"
            << "\"id\":\"" << escape_json(j->id) << "\","
            << "\"type\":\"" << escape_json(j->type) << "\","
            << "\"payload\":\"" << escape_json(j->payload) << "\","
            << "\"priority\":" << j->priority << ","
            << "\"status\":\"" << j->status << "\","
            << "\"created_at\":\"" << j->created_at << "\","
            << "\"updated_at\":\"" << j->updated_at << "\","
            << "\"error\":\"" << escape_json(j->error) << "\","
            << "\"seq_num\":" << j->seq_num
            << "}";

        // Запятая между объектами, но не после последнего
        if (i + 1 < jobs.size()) out << ",";
        out << "\n";
    }

    // Закрываем JSON-массив и объект
    out << "  ]\n}\n";

    // Закрываем файл перед rename, чтобы буферы точно сбросились на диск (flush + close)
    out.close();

    // Атомарная замена: tmp -> data_path (если rename вернул не 0 — что-то пошло не так, бросаем исключение). Старый data.json при этом не тронут
    if (std::rename(tmp_path.c_str(), data_path.c_str()) != 0) {
        throw std::runtime_error("Failed to replace data file (rename)");
    }
}
