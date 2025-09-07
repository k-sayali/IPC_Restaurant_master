#ifndef BARFOOBAR_H
#define BARFOOBAR_H

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/wait.h>
#include <time.h>
#include <signal.h>
#include <errno.h>
#include <string.h>

// Restaurant Configuration
#define RESTAURANT_OPEN_HOUR 11
#define RESTAURANT_CLOSE_HOUR 15  // 3 PM
#define MAX_PARTY_SIZE 4
#define TOTAL_TABLES 10
#define MAX_GUEST_COUNT 200

// Time Constants
#define MINUTES_PER_HOUR 60
#define SIMULATION_SCALE 100000  // 100ms per minute
#define SERVICE_TIME 1
#define MEAL_DURATION 30
#define PREP_TIME_PER_GUEST 5

// Staff Configuration
#define STAFF_WAITERS 5
#define STAFF_COOKS 2

// Memory Layout
#define TOTAL_MEMORY 2001
#define CURRENT_TIME_OFFSET 0
#define TABLE_COUNT_OFFSET 1
#define WAITER_ROTATION_OFFSET 2
#define ORDER_QUEUE_SIZE_OFFSET 3
#define SYSTEM_VARS_SIZE 100

// Waiter Memory Regions
#define WAITER_1_REGION 100
#define WAITER_2_REGION 300
#define WAITER_3_REGION 500
#define WAITER_4_REGION 700
#define WAITER_5_REGION 900
#define WAITER_MEMORY_SIZE 200

// Kitchen Memory Region
#define KITCHEN_REGION 1100
#define KITCHEN_MEMORY_SIZE 900

// Queue Management
#define QUEUE_HEAD 0
#define QUEUE_TAIL 1
#define READY_FLAG 2
#define ORDER_COUNT 3
#define QUEUE_DATA_START 4

// Semaphore Configuration
#define SEM_GLOBAL_LOCK 0
#define SEM_KITCHEN 1
#define SEM_WAITER_1 2
#define SEM_WAITER_2 3
#define SEM_WAITER_3 4
#define SEM_WAITER_4 5
#define SEM_WAITER_5 6
#define SEM_GUEST_START 7

// Operating Hours
#define CLOSING_TIME ((RESTAURANT_CLOSE_HOUR - RESTAURANT_OPEN_HOUR) * MINUTES_PER_HOUR)

#ifndef __APPLE__
union semun {
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};
#endif

// Semaphore Operations
static inline int acquire_lock(int semid, int sem_num) {
    struct sembuf op = {sem_num, -1, 0};
    return semop(semid, &op, 1);
}

static inline int release_lock(int semid, int sem_num) {
    struct sembuf op = {sem_num, 1, 0};
    return semop(semid, &op, 1);
}

// Time Management
static inline void update_simulation_time(int *shared_mem, int new_time) {
    if (new_time >= shared_mem[CURRENT_TIME_OFFSET]) {
        shared_mem[CURRENT_TIME_OFFSET] = new_time;
    }
}

static inline void simulate_time_passage(int *shared_mem, int semid, int minutes) {
    int start_time;
    acquire_lock(semid, SEM_GLOBAL_LOCK);
    start_time = shared_mem[CURRENT_TIME_OFFSET];
    release_lock(semid, SEM_GLOBAL_LOCK);
    
    usleep(minutes * SIMULATION_SCALE);
    
    acquire_lock(semid, SEM_GLOBAL_LOCK);
    update_simulation_time(shared_mem, start_time + minutes);
    release_lock(semid, SEM_GLOBAL_LOCK);
}

// Staff Management
static inline int get_waiter_memory_region(int id) {
    switch(id) {
        case 0: return WAITER_1_REGION;
        case 1: return WAITER_2_REGION;
        case 2: return WAITER_3_REGION;
        case 3: return WAITER_4_REGION;
        case 4: return WAITER_5_REGION;
        default: return -1;
    }
}

static inline int get_waiter_semaphore(int id) {
    return SEM_WAITER_1 + id;
}

static inline int get_guest_semaphore(int id) {
    return SEM_GUEST_START + id - 1;
}

// Queue Operations
static inline void enqueue_kitchen_order(int *shared_mem, int waiter_id, int guest_id, int party_size) {
    int tail = shared_mem[KITCHEN_REGION + QUEUE_TAIL];
    int pos = KITCHEN_REGION + QUEUE_DATA_START + (tail * 3);
    
    shared_mem[pos] = waiter_id;
    shared_mem[pos + 1] = guest_id;
    shared_mem[pos + 2] = party_size;
    
    shared_mem[KITCHEN_REGION + QUEUE_TAIL] = (tail + 1) % (KITCHEN_MEMORY_SIZE / 3);
    shared_mem[ORDER_QUEUE_SIZE_OFFSET]++;
}

static inline int dequeue_kitchen_order(int *shared_mem, int *waiter_id, int *guest_id, int *party_size) {
    if (shared_mem[KITCHEN_REGION + QUEUE_HEAD] == shared_mem[KITCHEN_REGION + QUEUE_TAIL]) 
        return -1;
    
    int head = shared_mem[KITCHEN_REGION + QUEUE_HEAD];
    int pos = KITCHEN_REGION + QUEUE_DATA_START + (head * 3);
    
    *waiter_id = shared_mem[pos];
    *guest_id = shared_mem[pos + 1];
    *party_size = shared_mem[pos + 2];
    
    shared_mem[KITCHEN_REGION + QUEUE_HEAD] = (head + 1) % (KITCHEN_MEMORY_SIZE / 3);
    shared_mem[ORDER_QUEUE_SIZE_OFFSET]--;
    
    return 0;
}

static inline void enqueue_waiter_order(int *shared_mem, int waiter_id, int guest_id, int party_size) {
    int region = get_waiter_memory_region(waiter_id);
    int tail = shared_mem[region + QUEUE_TAIL];
    int pos = region + QUEUE_DATA_START + (tail * 2);
    
    shared_mem[pos] = guest_id;
    shared_mem[pos + 1] = party_size;
    
    shared_mem[region + QUEUE_TAIL] = (tail + 1) % ((WAITER_MEMORY_SIZE - QUEUE_DATA_START) / 2);
    shared_mem[region + ORDER_COUNT]++;
}

static inline int dequeue_waiter_order(int *shared_mem, int waiter_id, int *guest_id, int *party_size) {
    int region = get_waiter_memory_region(waiter_id);
    if (shared_mem[region + QUEUE_HEAD] == shared_mem[region + QUEUE_TAIL])
        return -1;
    
    int head = shared_mem[region + QUEUE_HEAD];
    int pos = region + QUEUE_DATA_START + (head * 2);
    
    *guest_id = shared_mem[pos];
    *party_size = shared_mem[pos + 1];
    
    shared_mem[region + QUEUE_HEAD] = (head + 1) % ((WAITER_MEMORY_SIZE - QUEUE_DATA_START) / 2);
    shared_mem[region + ORDER_COUNT]--;
    
    return 0;
}

// Staff Identification
static inline const char* get_waiter_id(int waiter_num) {
    static const char* names[] = {"U", "V", "W", "X", "Y"};
    return (waiter_num >= 0 && waiter_num < STAFF_WAITERS) ? names[waiter_num] : "Unknown";
}

static inline const char* get_cook_id(int cook_num) {
    static const char* names[] = {"C", "D"};
    return (cook_num >= 0 && cook_num < STAFF_COOKS) ? names[cook_num] : "Unknown";
}

#endif /* BARFOOBAR_H */ 