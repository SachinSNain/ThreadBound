/* billing_daemon.c
   The billing daemon is a separate process created with fork().
   It communicates with the main server using a NAMED PIPE (FIFO).

   IPC mechanism used: Named Pipe (mkfifo)
   This satisfies the "Inter-Process Communication" requirement.

   Flow:
     Main server  -->  writes BillingMessage  -->  named pipe
     Billing daemon  <--  reads BillingMessage  <--  named pipe
     Billing daemon writes to billing.log

   The daemon runs in an infinite loop reading from the pipe.
*/

#include "../include/isp.h"

/* ----------------------------------------------------------
   billing_daemon_process()
   This function runs in the child process after fork().
   It opens the named pipe for reading and logs billing info.
---------------------------------------------------------- */
static void billing_daemon_process(void) {
    printf("[Billing Daemon] Started (PID=%d)\n", getpid());

    /* Open the named pipe in read mode.
       O_RDONLY will block here until the write end is opened. */
    int pipe_fd = open(PIPE_FILE, O_RDONLY);
    if (pipe_fd < 0) {
        perror("[Billing Daemon] Failed to open pipe");
        exit(1);
    }

    printf("[Billing Daemon] Pipe connected. Waiting for billing messages...\n");

    BillingMessage msg;

    /* Keep reading messages until the write end is closed */
    while (1) {
        int bytes = read(pipe_fd, &msg, sizeof(BillingMessage));

        if (bytes == 0) {
            /* Write end closed — server shut down */
            printf("[Billing Daemon] Pipe closed. Exiting.\n");
            break;
        }

        if (bytes < 0) {
            if (errno == EINTR) continue;  /* interrupted by signal, retry */
            perror("[Billing Daemon] read error");
            break;
        }

        if (bytes == sizeof(BillingMessage)) {
            /* Got a complete message — log it */
            log_billing(msg.username, msg.role, msg.mb_used);

            printf("[Billing Daemon] Billed user '%s' (Role=%s, Data=%.2f MB)\n",
                   msg.username, role_name(msg.role), msg.mb_used);
        }
    }

    close(pipe_fd);
    exit(0);
}

/* ----------------------------------------------------------
   start_billing_daemon()
   Creates the named pipe, then forks a child process that
   runs the billing daemon.
   Called once at server startup.
---------------------------------------------------------- */

/* This is the write-end file descriptor used by the main process */
static int billing_pipe_fd = -1;

void start_billing_daemon(void) {
    /* Create the named pipe (FIFO) if it doesn't exist */
    if (access(PIPE_FILE, F_OK) != 0) {
        if (mkfifo(PIPE_FILE, 0666) < 0) {
            perror("start_billing_daemon: mkfifo failed");
            return;
        }
    }

    /* Fork a child process for the billing daemon */
    pid_t pid = fork();

    if (pid < 0) {
        perror("start_billing_daemon: fork failed");
        return;
    }

    if (pid == 0) {
        /* === CHILD PROCESS: run the billing daemon === */
        billing_daemon_process();
        /* billing_daemon_process() calls exit(), never returns */
    }

    /* === PARENT PROCESS: open pipe for writing ===
       Open after fork so child opens read-end first to avoid deadlock.
       Small sleep to give child time to open read end. */
    usleep(100000);  /* 100 ms */

    billing_pipe_fd = open(PIPE_FILE, O_WRONLY);
    if (billing_pipe_fd < 0) {
        perror("start_billing_daemon: cannot open pipe for writing");
        return;
    }

    printf("[Server] Billing daemon started (child PID=%d)\n", pid);
}

/* ----------------------------------------------------------
   send_billing_message()
   Sends a BillingMessage struct through the named pipe
   to the billing daemon process.
   Called from client_handler after each session.
---------------------------------------------------------- */
void send_billing_message(User *u, float mb_used) {
    if (billing_pipe_fd < 0) {
        return;  /* pipe not ready */
    }

    BillingMessage msg;
    strncpy(msg.username, u->username, MAX_NAME_LEN - 1);
    msg.role      = u->role;
    msg.mb_used   = mb_used;
    msg.timestamp = time(NULL);

    /* Write is atomic for small structs smaller than PIPE_BUF */
    write(billing_pipe_fd, &msg, sizeof(BillingMessage));
}
