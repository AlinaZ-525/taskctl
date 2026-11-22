#pragma once
#include <stdexcept>
#include <cstddef>

template <typename T>
class DynamicArray {
private:
    T* data;
    size_t capacity;
    size_t count;
    size_t resize_count;

    void resize(size_t new_cap) {
        T* new_data = new T[new_cap];
        for (size_t i = 0; i < count; ++i) new_data[i] = data[i];
        delete[] data;
        data = new_data;
        capacity = new_cap;
        resize_count++;
    }

public:
    DynamicArray(size_t init_cap = 2)
        : capacity(init_cap), count(0), resize_count(0) {
        data = new T[capacity];
    }
    ~DynamicArray() { delete[] data; }

    size_t size() const { return count; }
    size_t get_capacity() const { return capacity; }
    size_t get_resize_count() const { return resize_count; }

    T& get(size_t index) {
        if (index >= count) throw std::out_of_range("DynamicArray: index out of range");
        return data[index];
    }
    const T& get(size_t index) const {
        if (index >= count) throw std::out_of_range("DynamicArray: index out of range");
        return data[index];
    }

    void add(const T& element) {
        if (count == capacity) resize(capacity * 2);
        data[count++] = element;
    }

    void set(size_t index, const T& element) {
        if (index >= count) throw std::out_of_range("DynamicArray: index out of range");
        data[index] = element;
    }

    void remove(size_t index) {
        if (index >= count) throw std::out_of_range("DynamicArray: index out of range");
        for (size_t i = index; i < count - 1; ++i) data[i] = data[i + 1];
        count--;
    }
};
