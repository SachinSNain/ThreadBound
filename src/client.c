/* client.c
   A simple TCP client that connects to the ISP server.
   Users can also just use:  telnet localhost 8080

   This client reads from the server and sends keyboard input.
   It demonstrates the client side of the client-server socket model.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define SERVER_PORT 8080
#define BUF_SIZE    1024

int main(int argc, char *argv[]) {
    const char *server_ip = "127.0.0.1";

    /* Optional: pass server IP as argument */
    if (argc >= 2) {
        server_ip = argv[1];
    }

    /* Create TCP socket */
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket() failed");
        exit(1);
    }

    /* Set up server address */
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(SERVER_PORT);

    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid server IP: %s\n", server_ip);
        close(sock);
        exit(1);
    }

    /* Connect to server */
    if (connect(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect() failed");
        close(sock);
        exit(1);
    }

    printf("Connected to ISP server at %s:%d\n", server_ip, SERVER_PORT);
    printf("(Type your input when prompted)\n\n");

    char buf[BUF_SIZE];
    fd_set fds;

    /* Use select() to watch both the socket and stdin simultaneously */
    while (1) {
        FD_ZERO(&fds);
        FD_SET(sock, &fds);    /* watch for data from server */
        FD_SET(STDIN_FILENO, &fds);  /* watch for keyboard input */

        int max_fd = sock + 1;
        int ready  = select(max_fd, &fds, NULL, NULL, NULL);
        if (ready < 0) break;

        /* Data arrived from server — print it */
        if (FD_ISSET(sock, &fds)) {
            int n = recv(sock, buf, BUF_SIZE - 1, 0);
            if (n <= 0) {
                printf("\n[Client] Server closed connection.\n");
                break;
            }
            buf[n] = '\0';
            printf("%s", buf);
            fflush(stdout);
        }

        /* User typed something — send it to server */
        if (FD_ISSET(STDIN_FILENO, &fds)) {
            if (fgets(buf, BUF_SIZE, stdin) == NULL) {
                break;  /* EOF on stdin */
            }
            send(sock, buf, strlen(buf), 0);
        }
    }

    close(sock);
    return 0;
}
