#include <iostream>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <vector>
#include <mutex>
#include <atomic>
#include <fstream>
#include <windows.h>
#include <cstdio>
using namespace std;

double get_kernel_time_seconds() {
    FILETIME creation{}, exit_t{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &creation, &exit_t, &kernel, &user);
    ULARGE_INTEGER k;
    k.LowPart  = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    return k.QuadPart * 1e-7;
}

#define maxSize 20000000

long long *mass;
long long *m_copy;
long long m_size;

std::ofstream file("results.csv");

pair<float,float> test(void(*func)()){
    auto start = std::chrono::steady_clock::now();
    double start_k = get_kernel_time_seconds();
    func();
    double end_k = get_kernel_time_seconds();
    auto end = std::chrono::steady_clock::now();
    float res = (end-start).count()/100000000.0;
    float percent = end_k - start_k;
    file<<res<<" ";
    cout<<percent<<" - "<<res<<"\n";
    return {percent,res};
}

long long bigger_rand() {
    long long hi = rand();
    long long lo = rand();
    return hi * RAND_MAX + lo;
}

void alloc_mass(){
    mass   = (long long*) malloc(sizeof(long long)*maxSize);
    m_copy = (long long*) malloc(sizeof(long long)*maxSize);
}

void init_rand(long long size){
    m_size = size;
    for (long long i=0; i<size; i++){
        mass[i] = bigger_rand();
    }
}

void merge(long long start, long long size){
    long long left = start;
    long long right = start + size/2;
    for (long long i = start; i<start+size; i++){
        if(right<start+size && mass[left]>mass[right] || left>= start + size/2) m_copy[i] = mass[right++];
        else                                                                    m_copy[i] = mass[left++];
    }
    for (long long i = start; i<start+size; i++){
        mass[i] = m_copy[i];
    }
}

void recSort(long long start, long long size){
    if (size < 2) return;
    recSort(start, size/2);
    recSort(start+size/2, size-size/2);
    merge(start, size);
}

void sort_classic(){
    recSort(0, m_size);
}

#define THREADS_SIZE 16
#define MIN_PARAL_SIZE maxSize/THREADS_SIZE

void sort_thread_work(long long start, long long size){
    if (size < 2) return;
    if (size < MIN_PARAL_SIZE) {
        recSort(start , size);
    } else {
        std::thread myThread(sort_thread_work, start , size/2);
        sort_thread_work(start+size/2, size - size/2);
        myThread.join();
    }
    merge(start, size);
}

void sort_thread(){
    sort_thread_work(0, m_size);
}

using FunctionPtr = void(*)(long long, long long);

struct work4pool{
    FunctionPtr ptr;
    long long start, size;
    int ready;
};

vector<vector<work4pool*>> ready_tasks;
bool ended[THREADS_SIZE] = {0};

bool thread_end = true;
std::thread pool_workers[THREADS_SIZE];
int num[THREADS_SIZE] = {0};
std::chrono::steady_clock::time_point *start_spent;
std::chrono::steady_clock::time_point *end_spent;
float diffs[THREADS_SIZE] = {0};
bool count_diff = false;

void pool_work(int id){
    diffs[id] = 0;
    start_spent[id] = std::chrono::steady_clock::now();
    while(thread_end){
        if (ready_tasks[id].size()>num[id]){
            end_spent[id] = std::chrono::steady_clock::now();
            if (count_diff) diffs[id] += (end_spent[id]-start_spent[id]).count()/100000000.0;
            work4pool *work = ready_tasks[id][num[id]++];
            work->ptr(work->start, work->size);
            work->ready = 1;
            start_spent[id] = std::chrono::steady_clock::now();
        }
    }
}

void init_pool(int size){
    ready_tasks.clear();
    thread_end = true;
    count_diff = false;
    start_spent = (std::chrono::steady_clock::time_point*) malloc(sizeof(std::chrono::steady_clock::time_point)*THREADS_SIZE);
    end_spent = (std::chrono::steady_clock::time_point*) malloc(sizeof(std::chrono::steady_clock::time_point)*THREADS_SIZE);
    for (int i=0; i<size; i++){
        ended[i] = 0;
        num[i] = 0;
        std::vector<work4pool*> *v = new std::vector<work4pool*>();
        ready_tasks.push_back(*v);
    }
    for (int i=0; i<size; i++){
        pool_workers[i] = std::thread(pool_work, i);
    }
}

void only_merge(long long start, long long size){
    if (size < 2) return;
    if (size < MIN_PARAL_SIZE/2) return;
    only_merge(start, size/2);
    only_merge(start + size/2, size - size/2);
    merge(start, size);
}

int cur_id = 0;

void sort_pool_work(long long start, long long size){
    if (size == MIN_PARAL_SIZE){
        work4pool *w4p = (work4pool*) malloc(sizeof(work4pool));
        w4p->ptr = recSort;
        w4p->start = start;
        w4p->size = size;
        w4p->ready = 0;
        ready_tasks[cur_id++%THREADS_SIZE].push_back(w4p);
        return;
    }
    sort_pool_work(start, size/2);
    sort_pool_work(start + size/2, size - size/2);
    if (size == m_size){
        int step = 1;
        while(step<THREADS_SIZE){
            bool b = true;
            for(int i=0; i<ready_tasks.size()-step; i+=step){
                for(int j=0; j<ready_tasks[i].size(); j++){
                    if (!(ready_tasks[i][j]->ready && ended[i+step])) {
                        b = false;
                        if(ready_tasks[i][j]->ready && !ended[i+step] && ready_tasks[i+step][j]->ready) {
                            work4pool *w4p = (work4pool*) malloc(sizeof(work4pool));
                            w4p->ptr = merge;
                            w4p->start = ready_tasks[i][j]->start;
                            w4p->size = ready_tasks[i][j]->size + ready_tasks[i+step][j]->size;
                            w4p->ready = 0;
                            ready_tasks[i].push_back(w4p);
                            ended[i+step] = 1;
                        }
                    }
                }
            }
            if (b) step*=2;
        }
        merge(start, size);
    }
}

void sort_pool(){
    count_diff = true;
    sort_pool_work(0, m_size);
    count_diff = false;
    thread_end = false;
    
    for(int i=0; i<THREADS_SIZE; i++){
        pool_workers[i].join();
    }
}

struct work4atomic{
    FunctionPtr ptr;
    long long start, size;
    std::atomic<bool> ready;
};

bool atomic_end = true;

#define ATOMIC_SIZE THREADS_SIZE*2-1

std::thread atomic_workers[ATOMIC_SIZE];
work4atomic *tasks;

void atomic_work(int id){
    while(atomic_end){
        tasks[id].ready.wait(false);
        if(!atomic_end) break;
        tasks[id].ptr(tasks[id].start, tasks[id].size);
        tasks[id].ready.store(false);
        tasks[id].ready.notify_all();
    }
}

void init_waiters(int size){
    atomic_end = true;
    tasks = (work4atomic*) malloc(sizeof(work4atomic) * size);
    for(int i=0; i<size;i++){
        tasks[i].ready.store(false);
        atomic_workers[i] = std::thread(atomic_work, i);
    }
}

void sort_real_work(long long start, long long size){
    if (size < 2) return;
    if (size < MIN_PARAL_SIZE) {
        recSort(start, size);
    } else {
        int id = -1;
        for(int i=0; i<ATOMIC_SIZE;i++){
            if (tasks[i].ready.load() == false) {
                id = i;
                tasks[i].ptr = sort_real_work;
                tasks[i].start = start;
                tasks[i].size = size/2;
                tasks[i].ready.store(true);
                tasks[i].ready.notify_one();
                break;
            } 
        }
        sort_real_work(start+size/2, size - size/2);
        if (id == -1){
            sort_real_work(start, size/2);
        }
        else{
            tasks[id].ready.wait(true);
        }
    }
    merge(start, size);
}

void sort_real(){
    sort_real_work(0, m_size);
    atomic_end = false;
    for(int i=0; i<ATOMIC_SIZE; i++){
        tasks[i].ready.store(true);
        tasks[i].ready.notify_all();
        atomic_workers[i].join();
    }
}

#define times 10

void load_test(void (*func)()){
    float sum = 0.0;
    float percent = 0.0;
    for(int i=0;i<times;i++){
        init_rand(maxSize);
        pair<float,float> r = test(func);
        percent += r.first;
        sum += r.second;
    }
    file<<"\n";
    cout<<"\nkernel = "<<percent;
    cout<<"\nsum = "<<sum;
    cout<<endl;
}

void load_test( void (prepare)(int), void (*func)(), int param, bool diff_b){
    float sum = 0.0;
    float percent = 0.0;
    float prep = 0.0;
    float diff = 0.0;
    for(int i=0;i<times;i++){
        auto start = std::chrono::steady_clock::now();
        prepare(param);
        auto end = std::chrono::steady_clock::now();
        prep += (end-start).count()/10000000.0;
        init_rand(maxSize);
        for(int j=0;j<THREADS_SIZE;j++) diffs[j] = 0.0;
        pair<float,float> r = test(func);
        percent += r.first;
        sum += r.second;
        for(int j=0;j<THREADS_SIZE;j++) diff+=diffs[j];
    }
    file<<"\n";
    cout<<"\nprepare = "<<prep;
    cout<<"\nkernel = "<<percent;
    if (diff_b) cout<<"\ndiff (sum by all threads) = "<<diff;
    cout<<"\nsum = "<<sum;
    cout<<endl;
}

int main(){
    alloc_mass();

    cout << "\nTEST CLASSIC\n\n";
    load_test(sort_classic);

    cout << "\nTEST BASE MULT\n\n";
    load_test(sort_thread);

    cout << "\nTEST POOL\n\n";
    load_test(init_pool, sort_pool, THREADS_SIZE, true);

    cout << "\nTEST ATOMIC\n\n";
    load_test(init_waiters, sort_real, ATOMIC_SIZE, false);

    file.close();
}