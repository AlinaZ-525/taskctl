#pragma once
#include <cstdint>
#include <string>
#include <cstddef>
#include <stdexcept>

struct Bucket {
    std::string key;
    int value;
    bool occupied;
    bool deleted;
    Bucket() : value(-1), occupied(false), deleted(false) {}
};

class HashTable {
private:
    Bucket* table;
    size_t capacity;
    size_t count;
    size_t deleted_count;
    size_t resize_count;
    double max_load_factor;
    const double LOAD_THRESHOLD = 0.7;

    size_t hash(const std::string& key) const {
        size_t h = 0;
        for (char c : key) h = h * 31 + static_cast<unsigned char>(c);
        return h % capacity;
    }

    void resize() {
        size_t old_cap = capacity;
        Bucket* old_table = table;
        capacity *= 2;
        table = new Bucket[capacity];
        count = 0;
        deleted_count = 0;
        resize_count++;
        for (size_t i = 0; i < old_cap; ++i) {
            if (old_table[i].occupied && !old_table[i].deleted) {
                add(old_table[i].key, old_table[i].value);
            }
        }
        delete[] old_table;
    }

public:
    HashTable(size_t init_cap = 8)
        : capacity(init_cap), count(0), deleted_count(0),
          resize_count(0), max_load_factor(0.0) {
        table = new Bucket[capacity];
    }
    ~HashTable() { delete[] table; }

    size_t size() const { return count; }
    size_t get_resize_count() const { return resize_count; }
    double get_max_load_factor() const { return max_load_factor; }

    void add(const std::string& key, int value) {
        double current_load = static_cast<double>(count + deleted_count) / capacity;
        if (current_load > max_load_factor) max_load_factor = current_load;

        if ((count + deleted_count) >= capacity * LOAD_THRESHOLD) resize();

        size_t index = hash(key);
        size_t first_deleted = SIZE_MAX;

        while (true) {
            if (!table[index].occupied) {
                if (first_deleted != SIZE_MAX) index = first_deleted;
                table[index].key = key;
                table[index].value = value;
                table[index].occupied = true;
                table[index].deleted = false;
                count++;
                return;
            } else if (table[index].deleted) {
                if (first_deleted == SIZE_MAX) first_deleted = index;
            } else if (table[index].key == key) {
                table[index].value = value;
                return;
            }
            index = (index + 1) % capacity;
        }
    }

    int get(const std::string& key) const {
        size_t index = hash(key);
        while (table[index].occupied) {
            if (!table[index].deleted && table[index].key == key) {
                return table[index].value;
            }
            index = (index + 1) % capacity;
        }
        return -1;
    }

    bool contains(const std::string& key) const { return get(key) != -1; }

    void remove(const std::string& key) {
        size_t index = hash(key);
        while (table[index].occupied) {
            if (!table[index].deleted && table[index].key == key) {
                table[index].deleted = true;
                table[index].occupied = false;
                count--;
                deleted_count++;
                return;
            }
            index = (index + 1) % capacity;
        }
    }
};
