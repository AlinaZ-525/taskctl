#pragma once
#include <cstddef>
#include <stdexcept>
#include "JobNode.h"

class PriorityQueue {
private:
    JobNode** heap;
    size_t capacity;
    size_t count;

    size_t parent(size_t i) const { return (i - 1) / 2; }
    size_t left(size_t i) const { return 2 * i + 1; }
    size_t right(size_t i) const { return 2 * i + 2; }

    bool higher_priority(JobNode* a, JobNode* b) const {
        if (a->priority != b->priority) return a->priority > b->priority;
        return a->seq_num < b->seq_num;
    }

    void sift_up(size_t index) {
        while (index > 0 && higher_priority(heap[index], heap[parent(index)])) {
            JobNode* tmp = heap[index];
            heap[index] = heap[parent(index)];
            heap[parent(index)] = tmp;
            index = parent(index);
        }
    }

    void sift_down(size_t index) {
        size_t largest = index;
        size_t l = left(index), r = right(index);
        if (l < count && higher_priority(heap[l], heap[largest])) largest = l;
        if (r < count && higher_priority(heap[r], heap[largest])) largest = r;
        if (largest != index) {
            JobNode* tmp = heap[index];
            heap[index] = heap[largest];
            heap[largest] = tmp;
            sift_down(largest);
        }
    }

public:
    PriorityQueue(size_t init_cap = 16) : capacity(init_cap), count(0) {
        heap = new JobNode*[capacity];
    }
    ~PriorityQueue() { delete[] heap; }

    size_t size() const { return count; }
    bool empty() const { return count == 0; }

    void add(JobNode* job) {
        if (count == capacity) {
            capacity *= 2;
            JobNode** new_heap = new JobNode*[capacity];
            for (size_t i = 0; i < count; ++i) new_heap[i] = heap[i];
            delete[] heap;
            heap = new_heap;
        }
        heap[count] = job;
        sift_up(count);
        count++;
    }

    JobNode* peek() const {
        if (count == 0) throw std::runtime_error("PriorityQueue is empty");
        return heap[0];
    }

    JobNode* extract() {
        if (count == 0) throw std::runtime_error("PriorityQueue is empty");
        JobNode* top = heap[0];
        heap[0] = heap[count - 1];
        count--;
        if (count > 0) sift_down(0);
        return top;
    }
};
