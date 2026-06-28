/* logger.c
   Writes to log files safely using:
     1. pthread_mutex  — prevents two threads writing at the same time
     2. fcntl file lock — advisory lock so external tools also see a lock
*/

#include "../include/isp.h"

/* ----------------------------------------------------------
   lock_file / unlock_file
   These use fcntl() advisory locks (POSIX file locking).
   F_WRLCK = exclusive write lock.
   F_UNLCK = release the lock.
   This satisfies the "File Locking" requirement.
---------------------------------------------------------- */
static void lock_file(int fd) {
    struct flock fl;
    fl.l_type   = F_WRLCK;   /* exclusive write lock */
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;          /* lock the whole file  */
    fcntl(fd, F_SETLKW, &fl); /* F_SETLKW = block until lock is available */
}

static void unlock_file(int fd) {
    struct flock fl;
    fl.l_type   = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    fcntl(fd, F_SETLK, &fl);
}

/* ----------------------------------------------------------
   log_usage()
   Appends one line to logs/usage.log.
   Uses both pthread_mutex (in-process safety) and
   fcntl file lock (cross-process safety).
---------------------------------------------------------- */
void log_usage(const char *username, int role, float mb_used, float bw_allocated) {
    char timestamp[64];
    get_timestamp(timestamp, sizeof(timestamp));

    /* Step 1: acquire mutex so our own threads don't interleave */
    pthread_mutex_lock(&log_mutex);

    /* Step 2: open the log file in append mode */
    int fd = open(USAGE_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        perror("log_usage: open failed");
        pthread_mutex_unlock(&log_mutex);
        return;
    }

    /* Step 3: advisory file lock so billing daemon also sees the lock */
    lock_file(fd);

    /* Step 4: write the log entry */
    dprintf(fd, "[%s] USER=%-15s ROLE=%-8s USED=%.2f MB  BW=%.2f Mbps\n",
            timestamp, username, role_name(role), mb_used, bw_allocated);

    /* Step 5: release file lock, close, release mutex */
    unlock_file(fd);
    close(fd);
    pthread_mutex_unlock(&log_mutex);
}

/* ----------------------------------------------------------
   log_billing()
   Appends one line to logs/billing.log.
   Same locking pattern as log_usage().
---------------------------------------------------------- */
void log_billing(const char *username, int role, float mb_used) {
    char timestamp[64];
    get_timestamp(timestamp, sizeof(timestamp));

    pthread_mutex_lock(&log_mutex);

    int fd = open(BILLING_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) {
        perror("log_billing: open failed");
        pthread_mutex_unlock(&log_mutex);
        return;
    }

    lock_file(fd);

    /* Simple billing calculation for display */
    float rate = 0.0;
    if (role == ROLE_PREMIUM) rate = 0.005;   /* $0.005 per MB */
    else if (role == ROLE_BASIC) rate = 0.008;
    else if (role == ROLE_GUEST) rate = 0.015;

    float bill = mb_used * rate;

    dprintf(fd, "[%s] USER=%-15s ROLE=%-8s DATA=%.2f MB  BILL=$%.4f\n",
            timestamp, username, role_name(role), mb_used, bill);

    unlock_file(fd);
    close(fd);
    pthread_mutex_unlock(&log_mutex);
}
