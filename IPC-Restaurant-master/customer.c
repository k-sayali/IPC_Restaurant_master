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

// Guest dining process
static void handle_guest_visit(int guest_id, int arrival_time, int party_size) {
    int waiter_id, waiter_sem, guest_sem;
    guest_sem = get_guest_semaphore(guest_id);

    // Wait until arrival time
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    if (restaurant_memory[CURRENT_TIME_OFFSET] < arrival_time) {
        release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        simulate_time_passage(restaurant_memory, semaphore_set_id, 
                            arrival_time - restaurant_memory[CURRENT_TIME_OFFSET]);
        acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    }

    // Check if restaurant is still open
    if (restaurant_memory[CURRENT_TIME_OFFSET] >= CLOSING_TIME) {
        display_time(arrival_time);
        printf("Guest %d: Restaurant closed, leaving\n", guest_id);
        fflush(stdout);
        release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        exit(0);
    }

    // Check for available tables
    if (restaurant_memory[TABLE_COUNT_OFFSET] <= 0) {
        display_time(arrival_time);
        printf("Guest %d: No tables available, leaving\n", guest_id);
        fflush(stdout);
        release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
        exit(0);
    }

    // Get assigned waiter and table
    restaurant_memory[TABLE_COUNT_OFFSET]--;
    waiter_id = restaurant_memory[WAITER_ROTATION_OFFSET];
    restaurant_memory[WAITER_ROTATION_OFFSET] = (waiter_id + 1) % STAFF_WAITERS;
    waiter_sem = get_waiter_semaphore(waiter_id);

    display_time(arrival_time);
    printf("Guest %d: Seated (Party of %d)\n", guest_id, party_size);
    fflush(stdout);

    // Add to waiter's queue
    enqueue_waiter_order(restaurant_memory, waiter_id, guest_id, party_size);
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);

    // Signal waiter and wait for order to be taken
    release_lock(semaphore_set_id, waiter_sem);
    acquire_lock(semaphore_set_id, guest_sem);

    // Order placed
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    int current_time = restaurant_memory[CURRENT_TIME_OFFSET];
    display_time(current_time);
    printf("\tGuest %d: Order placed with Waiter %s\n", 
           guest_id, get_waiter_id(waiter_id));
    fflush(stdout);
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);

    // Wait for food
    acquire_lock(semaphore_set_id, guest_sem);

    // Food received
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    current_time = restaurant_memory[CURRENT_TIME_OFFSET];
    int wait_duration = current_time - arrival_time;
    display_time(current_time);
    printf("\t\tGuest %d: Food received [Wait time: %d min]\n", 
           guest_id, wait_duration);
    fflush(stdout);
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);

    // Eat meal
    simulate_time_passage(restaurant_memory, semaphore_set_id, MEAL_DURATION);

    // Finish and leave
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    current_time = restaurant_memory[CURRENT_TIME_OFFSET];
    restaurant_memory[TABLE_COUNT_OFFSET]++;
    display_time(current_time);
    printf("\t\tGuest %d: Finished dining, departing\n", guest_id);
    fflush(stdout);
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);

    exit(0);
}

int main(void) {
    key_t key;
    pid_t pid;
    FILE *guest_data;
    int guest_id, arrival_time, party_size;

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

    // Initialize time if needed
    acquire_lock(semaphore_set_id, SEM_GLOBAL_LOCK);
    if (restaurant_memory[CURRENT_TIME_OFFSET] == 0) {
        restaurant_memory[CURRENT_TIME_OFFSET] = 0;
    }
    release_lock(semaphore_set_id, SEM_GLOBAL_LOCK);

    // Read guest data
    if ((guest_data = fopen("customers.txt", "r")) == NULL) {
        perror("Failed to open guest data file");
        cleanup_resources();
        exit(1);
    }

    // Process each guest
    while (fscanf(guest_data, "%d %d %d", &guest_id, &arrival_time, &party_size) == 3) {
        if (guest_id == -1) break;

        // Validate party size
        if (party_size < 1 || party_size > MAX_PARTY_SIZE) {
            printf("Invalid party size %d for guest %d - skipping\n", 
                   party_size, guest_id);
            fflush(stdout);
            continue;
        }

        // Wait until guest arrival time
        if (arrival_time > restaurant_memory[CURRENT_TIME_OFFSET]) {
            simulate_time_passage(restaurant_memory, semaphore_set_id,
                                arrival_time - restaurant_memory[CURRENT_TIME_OFFSET]);
        }

        // Create guest process
        pid = fork();
        if (pid < 0) {
            perror("Failed to create guest process");
            break;
        } else if (pid == 0) {
            handle_guest_visit(guest_id, arrival_time, party_size);
            exit(0);
        }
    }

    fclose(guest_data);

    // Wait for all guests to finish
    while (wait(NULL) > 0);

    cleanup_resources();
    return 0;
}
