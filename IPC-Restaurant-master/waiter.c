#include "barfoobar.h"

// Global variables for IPC
static int shared_memory_id;
static int semaphore_set_id;
static int *restaurant_memory;

// Cleanup function
static void cleanup_resources(void) {
    if (restaurant_memory) {
        shmdt(restaurant_memory);
    }
}

// Time display function
static void display_time(int minutes) {
    int hour = RESTAURANT_OPEN_HOUR + (minutes / MINUTES_PER_HOUR);
    int min = minutes % MINUTES_PER_HOUR;
    printf("[%02d:%02d %s] ", 
           (hour > 12 ? hour - 12 : hour),
           min,
           (hour >= 12 ? "pm" : "am"));
    fflush(stdout);
}

// Main waiter service routine
static void run_waiter_service(int waiter_id) {
    int guest_id, party_size;
    int waiter_sem = get_waiter_semaphore(waiter_id);
    int waiter_region = get_waiter_memory_region(waiter_id);
    
    // Announce ready for service
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    display_time(restaurant_memory[CURRENT_TIME_OFFSET]);
    printf("Waiter %s: Ready for service\n", get_waiter_id(waiter_id));
    fflush(stdout);
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    
    while (1) {
        // Check closing time
        acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        if (restaurant_memory[CURRENT_TIME_OFFSET] >= CLOSING_TIME) {
            display_time(restaurant_memory[CURRENT_TIME_OFFSET]);
            printf("Waiter %s: End of shift\n", get_waiter_id(waiter_id));
            fflush(stdout);
            
            // Signal kitchen before leaving
            for (int i = 0; i < STAFF_COOKS; i++) {
                release_lock(semaphore_set_id, SEM_KITCHEN);
            }
            
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            cleanup_resources();
            exit(0);
        }
        release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        
        // Wait for work
        acquire_lock(semaphore_set_id, waiter_sem);
        
        acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        int current_time = restaurant_memory[CURRENT_TIME_OFFSET];
        
        // Recheck closing time after wait
        if (current_time >= CLOSING_TIME) {
            display_time(current_time);
            printf("Waiter %s: End of shift\n", get_waiter_id(waiter_id));
            fflush(stdout);

            // Signal kitchen before leaving
            for (int i = 0; i < STAFF_COOKS; i++) {
                release_lock(semaphore_set_id, SEM_KITCHEN);
            }

            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            cleanup_resources();
            exit(0);
        }
        
        // Check for food ready to serve
        if (restaurant_memory[waiter_region + READY_FLAG] > 0) {
            guest_id = restaurant_memory[waiter_region + READY_FLAG];
            restaurant_memory[waiter_region + READY_FLAG] = 0;
            
            display_time(current_time);
            printf("Waiter %s: Serving Guest %d\n",
                   get_waiter_id(waiter_id), guest_id);
            fflush(stdout);
            
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            release_lock(semaphore_set_id, get_guest_semaphore(guest_id));
        }
        // Check for new orders to take
        else if (restaurant_memory[waiter_region + ORDER_COUNT] > 0) {
            if (dequeue_waiter_order(restaurant_memory, waiter_id, &guest_id, &party_size) == -1) {
                release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
                continue;
            }
            
            display_time(current_time);
            printf("Waiter %s: Taking order from Guest %d (Party: %d)\n",
                   get_waiter_id(waiter_id), guest_id, party_size);
            fflush(stdout);
            
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            
            // Time to take order
            simulate_time_passage(restaurant_memory, semaphore_set_id, SERVICE_TIME);
            
            acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            current_time = restaurant_memory[CURRENT_TIME_OFFSET];
            
            // Submit order to kitchen
            enqueue_kitchen_order(restaurant_memory, waiter_id, guest_id, party_size);
            
            // Final closing time check
            if (current_time >= CLOSING_TIME) {
                display_time(current_time);
                printf("Waiter %s: End of shift\n", get_waiter_id(waiter_id));
                fflush(stdout);
                
                // Signal kitchen before leaving
                for (int i = 0; i < STAFF_COOKS; i++) {
                    release_lock(semaphore_set_id, SEM_KITCHEN);
                }
                
                release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
                cleanup_resources();
                exit(0);
            }
            
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
            
            // Notify kitchen and guest
            release_lock(semaphore_set_id, SEM_KITCHEN);
            release_lock(semaphore_set_id, get_guest_semaphore(guest_id));
        } else {
            release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        }
    }
}

int main(void) {
    key_t key;
    pid_t pid;
    
    // Setup IPC
    if ((key = ftok(".", 'R')) == -1) {
        perror("Failed to generate IPC key");
        exit(1);
    }
    
    if ((shared_memory_id = shmget(key, TOTAL_MEMORY * sizeof(int), 0666)) == -1) {
        perror("Failed to access shared memory");
        exit(1);
    }
    
    if ((restaurant_memory = (int *)shmat(shared_memory_id, NULL, 0)) == (int *)-1) {
        perror("Failed to attach shared memory");
        exit(1);
    }
    
    if ((semaphore_set_id = semget(key, SEM_GUEST_START + MAX_GUEST_COUNT, 0666)) == -1) {
        perror("Failed to access semaphores");
        cleanup_resources();
        exit(1);
    }
    
    printf("Waiter service initialized\n");
    fflush(stdout);
    
    // Start waiter processes
    for (int i = 0; i < STAFF_WAITERS; i++) {
        pid = fork();
        if (pid < 0) {
            perror("Failed to create waiter process");
            exit(1);
        } else if (pid == 0) {
            run_waiter_service(i);
            exit(0);
        }
    }
    
    // Wait for all waiters to finish
    while (wait(NULL) > 0);
    
    printf("Waiter service completed\n");
    fflush(stdout);
    
    cleanup_resources();
    return 0;
}
