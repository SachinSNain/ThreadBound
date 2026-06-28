/* bandwidth.c
   Implements Weighted Fair Queuing (WFQ) bandwidth allocation.

   How WFQ works here (simplified):
   - Each tier has a weight: Premium=4, Basic=2, Guest=1
   - Available bandwidth is divided proportionally among active users
     weighted by their tier.
   - A throttled user gets half their normal allocation.

   All operations on shared bandwidth variables are protected
   by bandwidth_mutex (Concurrency Control requirement).
*/

#include "../include/isp.h"

/* ----------------------------------------------------------
   role_name()
   Simple helper to convert role integer to a string label.
---------------------------------------------------------- */
const char *role_name(int role) {
    switch (role) {
        case ROLE_ADMIN:   return "ADMIN";
        case ROLE_PREMIUM: return "PREMIUM";
        case ROLE_BASIC:   return "BASIC";
        case ROLE_GUEST:   return "GUEST";
        default:           return "UNKNOWN";
    }
}

/* ----------------------------------------------------------
   allocate_bandwidth()
   Returns the Mbps allocation for this user's role.
   Halves it if the user is throttled.

   Mutex locking ensures two threads cannot both read and
   modify used_bandwidth simultaneously (prevents race condition).
---------------------------------------------------------- */
float allocate_bandwidth(int role, int is_throttled) {
    float allocation = 0.0;

    /* Step 1: determine base allocation from role */
    switch (role) {
        case ROLE_ADMIN:
        case ROLE_PREMIUM: allocation = BW_PREMIUM; break;
        case ROLE_BASIC:   allocation = BW_BASIC;   break;
        case ROLE_GUEST:   allocation = BW_GUEST;   break;
        default:           allocation = BW_GUEST;   break;
    }

    /* Step 2: halve if throttled (heavy usage penalty) */
    if (is_throttled) {
        allocation = allocation / 2.0;
    }

    /* Step 3: lock the mutex before touching shared variable */
    pthread_mutex_lock(&bandwidth_mutex);

    /* Step 4: check if enough bandwidth is available in the pool */
    if (used_bandwidth + allocation > total_bandwidth_pool) {
        /* Not enough bandwidth — give whatever is left */
        allocation = total_bandwidth_pool - used_bandwidth;
        if (allocation < 0.0) allocation = 0.0;
    }

    /* Step 5: deduct from the shared pool */
    used_bandwidth += allocation;

    /* Step 6: unlock — other threads can now access the pool */
    pthread_mutex_unlock(&bandwidth_mutex);

    return allocation;
}

/* ----------------------------------------------------------
   release_bandwidth()
   Called when a client disconnects. Adds their allocation
   back to the shared pool. Also mutex-protected.
---------------------------------------------------------- */
void release_bandwidth(float amount) {
    pthread_mutex_lock(&bandwidth_mutex);

    used_bandwidth -= amount;
    if (used_bandwidth < 0.0) {
        used_bandwidth = 0.0;   /* safety clamp */
    }

    pthread_mutex_unlock(&bandwidth_mutex);
}

/* ----------------------------------------------------------
   check_throttle()
   Checks if a user has exceeded the throttle threshold.
   Updates user->is_throttled and saves to disk if changed.
   Returns 1 if user is now throttled, 0 otherwise.
---------------------------------------------------------- */
int check_throttle(User *u) {
    /* Admin has no cap */
    if (u->role == ROLE_ADMIN) {
        return 0;
    }

    int cap = 0;
    if (u->role == ROLE_PREMIUM) cap = CAP_PREMIUM;
    else if (u->role == ROLE_BASIC) cap = CAP_BASIC;
    else if (u->role == ROLE_GUEST) cap = CAP_GUEST;

    /* 0 means unlimited — no throttle */
    if (cap == 0) {
        return 0;
    }

    /* Calculate the threshold: 80% of the cap */
    float threshold = (cap * THROTTLE_PERCENT) / 100.0;

    if (u->usage_mb >= threshold && !u->is_throttled) {
        u->is_throttled = 1;
        save_user(u);
        return 1;
    }

    return u->is_throttled;
}
