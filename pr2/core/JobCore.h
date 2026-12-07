#pragma once
#include <string>
#include "DynamicArray.h"
#include "HashTable.h"
#include "PriorityQueue.h"
#include "JobNode.h"

class JobCore {
private:
    DynamicArray<JobNode*> jobs;
    HashTable index;
    PriorityQueue scheduler;
    unsigned long long next_seq;
    std::string data_path;
    bool save_enabled = true;

    std::string now_str();
    bool is_valid_transition(const std::string& from, const std::string& to);

public:
    JobCore(const std::string& path);
    ~JobCore();

    std::string create_job(const std::string& type, int priority, const std::string& payload);
    JobNode* get_job(const std::string& id);
    void list_jobs(const std::string& status_filter = "");
    JobNode* start_next();
    bool complete_job(const std::string& id);
    bool fail_job(const std::string& id, const std::string& error);
    bool cancel_job(const std::string& id);
    void stats();
    void disable_save() { save_enabled = false; }
    void load_state();
    void save_state();

    DynamicArray<JobNode*>& get_all_jobs() { return jobs; }
    HashTable& get_index() { return index; }
    size_t get_scheduler_size() const { return scheduler.size(); }
};
