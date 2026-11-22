#include <iostream>
#include <string>
#include <cstring>
#include <vector>
#include "JobCore.h"

void print_usage() {
    std::cerr << "Usage: taskctl --data <path> [--format text|json] <command> [args]\n"
              << "Commands:\n"
              << "  create --type <t> --priority <p> --payload <text>\n"
              << "  get <id>\n"
              << "  list [--status <s>]\n"
              << "  start-next\n"
              << "  complete <id>\n"
              << "  fail <id> --error <text>\n"
              << "  cancel <id>\n"
              << "  stats\n";
}

int main(int argc, char* argv[]) {
    try {
        std::string data_path, format = "text", command;
        std::vector<std::string> args;

        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--data" && i + 1 < argc) data_path = argv[++i];
            else if (a == "--format" && i + 1 < argc) format = argv[++i];
            else if (command.empty() && a[0] != '-') command = a;
            else args.push_back(a);
        }

        if (data_path.empty() || command.empty()) {
            print_usage();
            return 1;
        }

        JobCore core(data_path);
        core.load_state(); // восстановление состояния из файла при старте

        if (command == "create") {
            std::string type, payload;
            int priority = -1;
            for (size_t i = 0; i < args.size(); ++i) {
                if (args[i] == "--type" && i + 1 < args.size()) type = args[++i];
                else if (args[i] == "--priority" && i + 1 < args.size()) priority = std::stoi(args[++i]);
                else if (args[i] == "--payload" && i + 1 < args.size()) payload = args[++i];
            }
            if (type.empty() || priority < 0 || payload.empty()) {
                std::cerr << "Missing required arguments for create\n";
                return 2;
            }
            std::string id = core.create_job(type, priority, payload);
            if (format == "json") std::cout << "{\"id\":\"" << id << "\"}\n";
            else std::cout << "Created job: " << id << "\n";
        }
        else if (command == "get") {
            if (args.empty()) { std::cerr << "Missing id\n"; return 2; }
            JobNode* j = core.get_job(args[0]); // O(1) поиск через хеш-таблицу
            if (!j) { std::cerr << "Job not found\n"; return 2; }
            if (format == "json") {
                std::cout << "{\"id\":\"" << j->id << "\",\"type\":\"" << j->type
                          << "\",\"status\":\"" << j->status << "\",\"priority\":" << j->priority
                          << ",\"payload\":\"" << j->payload << "\"}\n";
            } else {
                std::cout << "ID: " << j->id << "\nType: " << j->type
                          << "\nPriority: " << j->priority << "\nStatus: " << j->status
                          << "\nPayload: " << j->payload << "\nError: " << j->error << "\n";
            }
        }
        else if (command == "list") {
            std::string status_filter;
            for (size_t i = 0; i < args.size(); ++i) {
                if (args[i] == "--status" && i + 1 < args.size()) status_filter = args[++i];
            }
            core.list_jobs(status_filter); // порядок — по seq_num (создание)
        }
        else if (command == "start-next") {
            JobNode* j = core.start_next(); // извлекает из кучи, пропускает obsolete
            if (!j) {
                if (format == "json") std::cout << "{\"status\":\"empty\"}\n";
                else std::cout << "Queue is empty\n";
            } else {
                if (format == "json") std::cout << "{\"id\":\"" << j->id << "\",\"status\":\"running\"}\n";
                else std::cout << "Started job: " << j->id << "\n";
            }
        }
        else if (command == "complete") {
            if (args.empty()) { std::cerr << "Missing id\n"; return 2; }
            if (!core.complete_job(args[0])) { std::cerr << "Invalid transition or job not found\n"; return 2; }
            std::cout << "Completed\n";
        }
        else if (command == "fail") {
            if (args.empty()) { std::cerr << "Missing id\n"; return 2; }
            std::string err;
            for (size_t i = 0; i < args.size(); ++i) {
                if (args[i] == "--error" && i + 1 < args.size()) err = args[++i];
            }
            if (!core.fail_job(args[0], err)) { std::cerr << "Invalid transition or job not found\n"; return 2; }
            std::cout << "Failed\n";
        }
        else if (command == "cancel") {
            if (args.empty()) { std::cerr << "Missing id\n"; return 2; }
            if (!core.cancel_job(args[0])) { std::cerr << "Invalid transition or job not found\n"; return 2; }
            std::cout << "Cancelled\n";
        }
        else if (command == "stats") {
            core.stats(); // JSON со статистикой по статусам и очереди
        }
        else {
            std::cerr << "Unknown command: " << command << "\n";
            return 1;
        }

        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n"; // без трассировки
        return 2;
    }
}
