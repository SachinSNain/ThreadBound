/* client_handler.c
   Each client connection runs in its own thread.
   Thread is created in server.c with pthread_create().

   This module handles:
   - Login / authentication
   - Menu commands (request bandwidth, check usage, etc.)
   - Role-based access control (admin commands vs. regular user)
   - Releasing resources when client disconnects

   Concurrency notes:
   - Multiple clients run simultaneously in different threads
   - Shared data (bandwidth pool, users file) is protected by mutexes
   - Semaphore in server.c limits total concurrent connections
*/

#include "../include/isp.h"

/* ----------------------------------------------------------
   send_msg() / recv_msg()
   Simple wrappers around send()/recv() for string messages.
---------------------------------------------------------- */
static void send_msg(int fd, const char *msg) {
    send(fd, msg, strlen(msg), 0);
}

static int recv_msg(int fd, char *buf, int size) {
    memset(buf, 0, size);
    int n = recv(fd, buf, size - 1, 0);
    if (n > 0) {
        trim_newline(buf);
        /* also strip '\r' for telnet clients */
        int len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\r') buf[len - 1] = '\0';
    }
    return n;
}

/* ----------------------------------------------------------
   do_login()
   Prompts client for username and password.
   Returns 1 on success, 0 on failure.
   Three attempts are allowed.
---------------------------------------------------------- */
static int do_login(ClientInfo *ci) {
    char username[MAX_NAME_LEN];
    char password[MAX_PASS_LEN];

    for (int attempt = 1; attempt <= 3; attempt++) {
        send_msg(ci->socket_fd, "Username: ");
        if (recv_msg(ci->socket_fd, username, sizeof(username)) <= 0) return 0;

        send_msg(ci->socket_fd, "Password: ");
        if (recv_msg(ci->socket_fd, password, sizeof(password)) <= 0) return 0;

        if (authenticate(username, password, &ci->user)) {
            ci->is_logged_in = 1;

            char welcome[256];
            snprintf(welcome, sizeof(welcome),
                     "\n=== Welcome, %s! Your role: %s ===\n",
                     ci->user.username, role_name(ci->user.role));
            send_msg(ci->socket_fd, welcome);
            return 1;
        } else {
            char err[64];
            snprintf(err, sizeof(err),
                     "Invalid credentials. Attempt %d/3.\n", attempt);
            send_msg(ci->socket_fd, err);
        }
    }
    return 0;
}

/* ----------------------------------------------------------
   show_menu()
   Sends the command menu to the client.
   Admin sees extra commands (list users, reset usage).
---------------------------------------------------------- */
static void show_menu(ClientInfo *ci) {
    send_msg(ci->socket_fd,
        "\n--- ISP Bandwidth Manager Menu ---\n"
        "1. Request Bandwidth\n"
        "2. Check My Usage\n"
        "3. Show Server Status\n");

    /* Admin-only options */
    if (ci->user.role == ROLE_ADMIN) {
        send_msg(ci->socket_fd,
            "4. [ADMIN] List All Users\n"
            "5. [ADMIN] Reset User Usage\n");
    }

    send_msg(ci->socket_fd,
        "0. Logout\n"
        "Choice: ");
}

/* ----------------------------------------------------------
   cmd_request_bandwidth()
   Allocates bandwidth for this user (WFQ), simulates usage,
   then releases bandwidth.
   Asks user how many MB they want to transfer.
---------------------------------------------------------- */
static void cmd_request_bandwidth(ClientInfo *ci) {
    char buf[64];
    send_msg(ci->socket_fd, "Enter MB to transfer (1-500): ");
    if (recv_msg(ci->socket_fd, buf, sizeof(buf)) <= 0) return;

    float requested_mb = atof(buf);
    if (requested_mb <= 0 || requested_mb > 500) {
        send_msg(ci->socket_fd, "Invalid amount.\n");
        return;
    }

    /* Check/update throttle status */
    check_throttle(&ci->user);

    /* Allocate bandwidth via WFQ */
    float bw = allocate_bandwidth(ci->user.role, ci->user.is_throttled);

    if (bw <= 0.0) {
        send_msg(ci->socket_fd, "No bandwidth available right now. Try later.\n");
        return;
    }

    /* Inform client of allocation */
    char info[256];
    snprintf(info, sizeof(info),
             "\nAllocated: %.2f Mbps %s\n"
             "Transferring %.2f MB...\n",
             bw,
             ci->user.is_throttled ? "(THROTTLED - heavy usage)" : "",
             requested_mb);
    send_msg(ci->socket_fd, info);

    /* Simulate transfer time (1 second per 10 MB at allocated speed) */
    /* In a real system this would be actual data transfer */
    sleep(1);

    /* Update usage in the user record */
    ci->user.usage_mb += requested_mb;
    save_user(&ci->user);

    /* Log the usage */
    log_usage(ci->user.username, ci->user.role, requested_mb, bw);

    /* Send billing info via named pipe to billing daemon */
    send_billing_message(&ci->user, requested_mb);

    /* Release bandwidth back to the shared pool */
    release_bandwidth(bw);

    /* Re-check throttle after usage update */
    if (check_throttle(&ci->user)) {
        send_msg(ci->socket_fd,
                 "WARNING: You have exceeded 80% of your data cap. Speed throttled.\n");
    }

    char done[128];
    snprintf(done, sizeof(done),
             "Transfer complete. Total usage this month: %.2f MB\n",
             ci->user.usage_mb);
    send_msg(ci->socket_fd, done);
}

/* ----------------------------------------------------------
   cmd_check_usage()
   Shows the user's current data usage and cap info.
---------------------------------------------------------- */
static void cmd_check_usage(ClientInfo *ci) {
    /* Reload from disk to get latest usage */
    load_user(ci->user.username, &ci->user);

    int cap = 0;
    if (ci->user.role == ROLE_BASIC)  cap = CAP_BASIC;
    if (ci->user.role == ROLE_GUEST)  cap = CAP_GUEST;

    char info[512];
    if (cap == 0) {
        snprintf(info, sizeof(info),
                 "\nUser     : %s\n"
                 "Role     : %s\n"
                 "Usage    : %.2f MB\n"
                 "Cap      : Unlimited\n"
                 "Throttled: %s\n",
                 ci->user.username,
                 role_name(ci->user.role),
                 ci->user.usage_mb,
                 ci->user.is_throttled ? "YES" : "No");
    } else {
        float pct = (ci->user.usage_mb / cap) * 100.0;
        snprintf(info, sizeof(info),
                 "\nUser     : %s\n"
                 "Role     : %s\n"
                 "Usage    : %.2f MB / %d MB (%.1f%%)\n"
                 "Throttled: %s\n",
                 ci->user.username,
                 role_name(ci->user.role),
                 ci->user.usage_mb, cap, pct,
                 ci->user.is_throttled ? "YES (speed halved)" : "No");
    }

    send_msg(ci->socket_fd, info);
}

/* ----------------------------------------------------------
   cmd_server_status()
   Shows global bandwidth pool usage.
   Available to all users.
---------------------------------------------------------- */
static void cmd_server_status(ClientInfo *ci) {
    pthread_mutex_lock(&bandwidth_mutex);
    float used  = used_bandwidth;
    float total = total_bandwidth_pool;
    pthread_mutex_unlock(&bandwidth_mutex);

    char info[256];
    snprintf(info, sizeof(info),
             "\n--- Server Bandwidth Status ---\n"
             "Total Pool : %.2f Mbps\n"
             "In Use     : %.2f Mbps\n"
             "Available  : %.2f Mbps\n",
             total, used, total - used);
    send_msg(ci->socket_fd, info);
}

/* ----------------------------------------------------------
   cmd_list_users()  [ADMIN ONLY]
   Reads users.txt and sends all user records to admin client.
   Access-controlled: only ROLE_ADMIN can call this.
---------------------------------------------------------- */
static void cmd_list_users(ClientInfo *ci) {
    /* Role-based access check */
    if (ci->user.role != ROLE_ADMIN) {
        send_msg(ci->socket_fd, "ACCESS DENIED: Admin only.\n");
        return;
    }

    send_msg(ci->socket_fd, "\n--- All Users ---\n");

    pthread_mutex_lock(&file_mutex);
    FILE *fp = fopen(USERS_FILE, "r");
    if (!fp) {
        pthread_mutex_unlock(&file_mutex);
        send_msg(ci->socket_fd, "Error reading users file.\n");
        return;
    }

    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        char uname[MAX_NAME_LEN], upass[MAX_PASS_LEN];
        int role, throttled;
        float usage;

        int n = sscanf(line, "%31[^:]:%31[^:]:%d:%f:%d",
                       uname, upass, &role, &usage, &throttled);
        if (n != 5) continue;

        char entry[256];
        snprintf(entry, sizeof(entry),
                 "%-15s | %-8s | Usage: %8.2f MB | Throttled: %s\n",
                 uname, role_name(role), usage,
                 throttled ? "YES" : "No");
        send_msg(ci->socket_fd, entry);
    }

    fclose(fp);
    pthread_mutex_unlock(&file_mutex);
}

/* ----------------------------------------------------------
   cmd_reset_usage()  [ADMIN ONLY]
   Admin can reset a specific user's usage counter to 0.
---------------------------------------------------------- */
static void cmd_reset_usage(ClientInfo *ci) {
    if (ci->user.role != ROLE_ADMIN) {
        send_msg(ci->socket_fd, "ACCESS DENIED: Admin only.\n");
        return;
    }

    char target[MAX_NAME_LEN];
    send_msg(ci->socket_fd, "Enter username to reset: ");
    if (recv_msg(ci->socket_fd, target, sizeof(target)) <= 0) return;

    User u;
    if (!load_user(target, &u)) {
        send_msg(ci->socket_fd, "User not found.\n");
        return;
    }

    u.usage_mb     = 0.0;
    u.is_throttled = 0;
    save_user(&u);

    char msg[128];
    snprintf(msg, sizeof(msg), "Usage reset for user '%s'.\n", target);
    send_msg(ci->socket_fd, msg);
}

/* ----------------------------------------------------------
   handle_client()
   This is the thread function. One thread per client.
   pthread_create() calls this with a (ClientInfo *) argument.
---------------------------------------------------------- */
void *handle_client(void *arg) {
    ClientInfo *ci = (ClientInfo *) arg;

    printf("[Server] Client #%d connected (socket=%d)\n",
           ci->client_id, ci->socket_fd);

    send_msg(ci->socket_fd,
             "=== ISP Bandwidth Management System ===\n"
             "Please login to continue.\n\n");

    /* --- Authentication --- */
    if (!do_login(ci)) {
        send_msg(ci->socket_fd, "Login failed. Connection closed.\n");
        close(ci->socket_fd);
        free(ci);
        /* Release the semaphore slot so another client can connect */
        sem_post(&connection_sem);
        return NULL;
    }

    /* --- Main command loop --- */
    char choice[8];
    int running = 1;

    while (running) {
        show_menu(ci);
        if (recv_msg(ci->socket_fd, choice, sizeof(choice)) <= 0) {
            break;  /* client disconnected */
        }

        int cmd = atoi(choice);

        switch (cmd) {
            case 1: cmd_request_bandwidth(ci); break;
            case 2: cmd_check_usage(ci);       break;
            case 3: cmd_server_status(ci);     break;
            case 4: cmd_list_users(ci);        break;  /* admin only */
            case 5: cmd_reset_usage(ci);       break;  /* admin only */
            case 0:
                send_msg(ci->socket_fd, "Goodbye!\n");
                running = 0;
                break;
            default:
                send_msg(ci->socket_fd, "Unknown command.\n");
                break;
        }
    }

    /* --- Cleanup --- */
    printf("[Server] Client #%d (%s) disconnected.\n",
           ci->client_id, ci->user.username);

    close(ci->socket_fd);
    free(ci);

    /* Release the semaphore so the next waiting client can connect */
    sem_post(&connection_sem);

    return NULL;
}
