#include "barfoobar.h"

// Global variables for IPC
static int shared_memory_id;
static int semaphore_set_id;
static int *restaurant_memory;

// Cleanup function for graceful exit
static void cleanup_resources(void) {
    if (restaurant_memory) {
        shmdt(restaurant_memory);
    }
}

// Format and display current time
static void display_time(int minutes) {
    int hour = RESTAURANT_OPEN_HOUR + (minutes / MINUTES_PER_HOUR);
    int min = minutes % MINUTES_PER_HOUR;
    printf("[%02d:%02d %s] ", 
           (hour > 12 ? hour - 12 : hour),
           min,
           (hour >= 12 ? "pm" : "am"));
    fflush(stdout);
}

// Main cook process logic
static void run_cook_process(int cook_id) {
    int waiter_id, guest_id, party_size;
    
    // Announce cook ready
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    display_time(restaurant_memory[CURRENT_TIME_OFFSET]);
    printf("Cook %s is ready\n", get_cook_id(cook_id));
    fflush(stdout);
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    
    while (1) {
        acquire_lock(semaphore_set_id, SEM_KITCHEN);
        acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        
        int current_time = restaurant_memory[CURRENT_TIME_OFFSET];
        
        // Check if it's time to close
        if (current_time >= CLOSING_TIME && restaurant_memory[ORDER_QUEUE_SIZE_OFFSET] <= 0) {
            display_time(current_time);
            printf("Cook %s: Finishing shift\n", get_cook_id(cook_id));
            fflush(stdout);
            
            // Signal waiters before leaving
            for (int i = 0; i < STAFF_WAITERS; i++) {
                release_lock(semaphore_set_id, get_waiter_semaphore(i));
            }
            
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            cleanup_resources();
            exit(0);
        }
        
        // Try to get an order
        if (dequeue_kitchen_order(restaurant_memory, &waiter_id, &guest_id, &party_size) == -1) {
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            continue;
        }
        
        // Start preparing order
        display_time(current_time);
        printf("Cook %s: Starting order for Guest %d (Party: %d, Waiter: %s)\n",
               get_cook_id(cook_id), guest_id, party_size, get_waiter_id(waiter_id));
        fflush(stdout);
        
        release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        
        // Simulate cooking time
        simulate_time_passage(restaurant_memory, semaphore_set_id, PREP_TIME_PER_GUEST * party_size);
        
        // Mark order as ready
        acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        current_time = restaurant_memory[CURRENT_TIME_OFFSET];
        
        int waiter_region = get_waiter_memory_region(waiter_id);
        restaurant_memory[waiter_region + READY_FLAG] = guest_id;
        
        display_time(current_time);
        printf("Cook %s: Order ready for Guest %d (Waiter %s)\n",
               get_cook_id(cook_id), guest_id, get_waiter_id(waiter_id));
        fflush(stdout);
        
        release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        release_lock(semaphore_set_id, get_waiter_semaphore(waiter_id));
    }
}

int main(void) {
    key_t key;
    pid_t pid;
    
    // Generate key for IPC
    if ((key = ftok(".", 'R')) == -1) {
        perror("Failed to generate IPC key");
        exit(1);
    }
    
    // Get shared memory
    if ((shared_memory_id = shmget(key, TOTAL_MEMORY * sizeof(int), IPC_CREAT | 0666)) == -1) {
        perror("Failed to get shared memory");
        exit(1);
    }
    
    // Attach shared memory
    if ((restaurant_memory = (int *)shmat(shared_memory_id, NULL, 0)) == (int *)-1) {
        perror("Failed to attach shared memory");
        exit(1);
    }
    
    // Get semaphores
    if ((semaphore_set_id = semget(key, SEM_GUEST_START + MAX_GUEST_COUNT, IPC_CREAT | 0666)) == -1) {
        perror("Failed to get semaphores");
        cleanup_resources();
        exit(1);
    }
    
    // Initialize mutex if needed
    if (semctl(semaphore_set_id, SEM_GLOBAL_LOCK, GETVAL) == 0) {
        semctl(semaphore_set_id, SEM_GLOBAL_LOCK, SETVAL, 1);
    }
    
    // Initialize restaurant state
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    if (restaurant_memory[CURRENT_TIME_OFFSET] == 0 || 
        restaurant_memory[CURRENT_TIME_OFFSET] > CLOSING_TIME) {
        restaurant_memory[CURRENT_TIME_OFFSET] = 0;
        restaurant_memory[TABLE_COUNT_OFFSET] = TOTAL_TABLES;
        restaurant_memory[WAITER_ROTATION_OFFSET] = 0;
        restaurant_memory[ORDER_QUEUE_SIZE_OFFSET] = 0;
    }
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    
    printf("Kitchen initialized. Starting service.\n");
    fflush(stdout);
    
    // Start cook processes
    for (int i = 0; i < STAFF_COOKS; i++) {
        pid = fork();
        if (pid < 0) {
            perror("Failed to create cook process");
            exit(1);
        } else if (pid == 0) {
            run_cook_process(i);
            exit(0);
        }
    }
    
    // Wait for all cooks to finish
    while (wait(NULL) > 0);
    
    printf("Service completed. Cleaning up.\n");
    fflush(stdout);
    
    // Cleanup IPC resources
    shmctl(shared_memory_id, IPC_RMID, NULL);
    semctl(semaphore_set_id, 0, IPC_RMID);
    
    cleanup_resources();
    return 0;
}
