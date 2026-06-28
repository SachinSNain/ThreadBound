/* monitor.c
   A background thread that prints server statistics every 10 seconds.
   This provides the "real-time usage monitoring" feature.

   Runs as a separate pthread alongside all client threads.
*/

#include "../include/isp.h"

/* ----------------------------------------------------------
   monitor_thread()
   Wakes up every 10 seconds and prints:
   - Current bandwidth pool usage
   - How many connection slots are available (from semaphore)
   - Timestamp
---------------------------------------------------------- */
void *monitor_thread(void *arg) {
    (void)arg;  /* unused parameter */

    printf("[Monitor] Real-time monitor started.\n");

    while (1) {
        sleep(10);

        char timestamp[64];
        get_timestamp(timestamp, sizeof(timestamp));

        /* Read bandwidth usage — lock mutex for consistent read */
        pthread_mutex_lock(&bandwidth_mutex);
        float used  = used_bandwidth;
        float total = total_bandwidth_pool;
        pthread_mutex_unlock(&bandwidth_mutex);

        /* sem_getvalue gives us current semaphore count = free slots */
        int free_slots = 0;
        sem_getvalue(&connection_sem, &free_slots);
        int active_clients = MAX_CLIENTS - free_slots;

        printf("\n[Monitor %s]\n"
               "  Bandwidth : %.2f / %.2f Mbps used (%.1f%%)\n"
               "  Clients   : %d active / %d max\n",
               timestamp,
               used, total,
               (total > 0) ? (used / total * 100.0) : 0.0,
               active_clients, MAX_CLIENTS);
    }

    return NULL;
}
