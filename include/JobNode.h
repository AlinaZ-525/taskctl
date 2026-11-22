#pragma once
#include <string>

// Модель задания
struct JobNode {
    std::string id;
    std::string type;
    std::string payload;
    int priority;
    std::string status;
    std::string created_at;
    std::string updated_at;
    std::string error;
    unsigned long long seq_num;
    bool obsolete;

    JobNode() : priority(0), seq_num(0), obsolete(false) {}
};
