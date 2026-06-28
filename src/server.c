/* server.c
   Main entry point for the ISP Bandwidth Management Server.

   What this file does:
   1. Initializes all shared resources (mutex, semaphore, globals)
   2. Creates the TCP server socket
   3. Starts the billing daemon (child process via fork)
   4. Starts the monitor background thread
   5. Accepts client connections in a loop
   6. Spawns a new thread for each client (pthread_create)

   OS Concepts demonstrated here:
   - Socket Programming  (TCP server socket)
   - Concurrency Control (pthread per client)
   - Semaphore           (connection_sem limits active clients)
   - Mutex               (bandwidth_mutex, file_mutex, log_mutex)
   - Fork / IPC          (billing daemon via named pipe)
*/

#include "../include/isp.h"

/* -------------------------------------------------------
   Global variable definitions (declared extern in isp.h)
------------------------------------------------------- */
float          total_bandwidth_pool = 200.0;   /* 200 Mbps total */
float          used_bandwidth       = 0.0;

pthread_mutex_t bandwidth_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t file_mutex      = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t log_mutex       = PTHREAD_MUTEX_INITIALIZER;

sem_t connection_sem;   /* initialized in main() */

/* -------------------------------------------------------
   signal_handler()
   Catches Ctrl+C (SIGINT) for graceful shutdown message.
------------------------------------------------------- */
static void signal_handler(int sig) {
    (void)sig;
    printf("\n[Server] Shutting down...\n");
    exit(0);
}

/* -------------------------------------------------------
   main()
------------------------------------------------------- */
int main(void) {
    printf("==============================================\n");
    printf("  ISP Bandwidth Management Server\n");
    printf("  Port: %d | Max Clients: %d\n", SERVER_PORT, MAX_CLIENTS);
    printf("  Bandwidth Pool: %.0f Mbps\n", total_bandwidth_pool);
    printf("==============================================\n\n");

    /* Register signal handler for clean shutdown */
    signal(SIGINT, signal_handler);
    /* Ignore SIGPIPE so writing to a closed socket doesn't kill server */
    signal(SIGPIPE, SIG_IGN);

    /* --- Create required directories --- */
    mkdir("logs", 0755);
    mkdir("data", 0755);

    /* --- Initialize default users file --- */
    init_default_users();

    /* --- Initialize semaphore for connection limiting ---
       sem_init(sem, pshared=0, initial_value=MAX_CLIENTS)
       pshared=0 means it's shared between threads (not processes)
       Initial value = MAX_CLIENTS = total available slots          */
    sem_init(&connection_sem, 0, MAX_CLIENTS);

    /* --- Start billing daemon (child process + named pipe IPC) --- */
    start_billing_daemon();

    /* --- Start monitor thread --- */
    pthread_t monitor_tid;
    pthread_create(&monitor_tid, NULL, monitor_thread, NULL);
    pthread_detach(monitor_tid);   /* we don't need to join it */

    /* -------------------------------------------------------
       Create the TCP server socket
       AF_INET      = IPv4
       SOCK_STREAM  = TCP (reliable, connection-oriented)
    ------------------------------------------------------- */
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket() failed");
        exit(1);
    }

    /* Allow reuse of the port immediately after server restart */
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    /* Bind to all interfaces on SERVER_PORT */
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family      = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port        = htons(SERVER_PORT);

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind() failed");
        close(server_fd);
        exit(1);
    }

    /* Start listening — backlog of 10 pending connections */
    if (listen(server_fd, 10) < 0) {
        perror("listen() failed");
        close(server_fd);
        exit(1);
    }

    printf("[Server] Listening on port %d...\n", SERVER_PORT);
    printf("[Server] Connect with:  telnet localhost %d\n\n", SERVER_PORT);

    int client_counter = 0;

    /* -------------------------------------------------------
       Main accept loop — runs forever accepting new clients
    ------------------------------------------------------- */
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);

        /* Accept blocks until a client connects */
        int client_fd = accept(server_fd,
                               (struct sockaddr *)&client_addr,
                               &addr_len);
        if (client_fd < 0) {
            if (errno == EINTR) continue;  /* interrupted, retry */
            perror("accept() failed");
            continue;
        }

        /* --- Semaphore wait: decrement or block if full ---
           sem_trywait returns -1 immediately if no slots.
           We use sem_trywait so we can reject the client politely. */
        if (sem_trywait(&connection_sem) != 0) {
            /* Server is full */
            const char *msg = "Server full. Try again later.\n";
            send(client_fd, msg, strlen(msg), 0);
            close(client_fd);
            printf("[Server] Rejected client — server full.\n");
            continue;
        }

        /* --- Allocate per-client state --- */
        ClientInfo *ci = malloc(sizeof(ClientInfo));
        if (!ci) {
            close(client_fd);
            sem_post(&connection_sem);
            continue;
        }

        memset(ci, 0, sizeof(ClientInfo));
        ci->socket_fd  = client_fd;
        ci->client_id  = ++client_counter;
        ci->is_logged_in = 0;

        printf("[Server] New connection #%d from %s:%d\n",
               ci->client_id,
               inet_ntoa(client_addr.sin_addr),
               ntohs(client_addr.sin_port));

        /* --- Create a new thread to handle this client ---
           pthread_create(thread, attr, function, argument)
           Each client gets its own thread so others aren't blocked. */
        pthread_t tid;
        if (pthread_create(&tid, NULL, handle_client, ci) != 0) {
            perror("pthread_create failed");
            close(client_fd);
            free(ci);
            sem_post(&connection_sem);
            continue;
        }

        /* Detach so thread resources are freed automatically on exit */
        pthread_detach(tid);
    }

    /* Cleanup (not normally reached) */
    close(server_fd);
    sem_destroy(&connection_sem);
    return 0;
}
