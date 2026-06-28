# Makefile for ISP Bandwidth Management Server
# Usage:
#   make          -> build server and client
#   make server   -> build only the server
#   make client   -> build only the client
#   make clean    -> remove compiled files
#   make run      -> run the server

CC      = gcc
CFLAGS  = -Wall -Wextra -g -I./include
LDFLAGS = -lpthread

# Source files for the server
SERVER_SRCS = src/server.c \
              src/auth.c \
              src/bandwidth.c \
              src/client_handler.c \
              src/billing_daemon.c \
              src/monitor.c \
              src/logger.c \
              src/utils.c

CLIENT_SRCS = src/client.c

SERVER_BIN  = isp_server
CLIENT_BIN  = isp_client

# Default target: build both
all: $(SERVER_BIN) $(CLIENT_BIN)

$(SERVER_BIN): $(SERVER_SRCS)
	$(CC) $(CFLAGS) -o $(SERVER_BIN) $(SERVER_SRCS) $(LDFLAGS)
	@echo "Server built: ./$(SERVER_BIN)"

$(CLIENT_BIN): $(CLIENT_SRCS)
	$(CC) $(CFLAGS) -o $(CLIENT_BIN) $(CLIENT_SRCS)
	@echo "Client built: ./$(CLIENT_BIN)"

clean:
	rm -f $(SERVER_BIN) $(CLIENT_BIN)
	rm -f logs/*.log
	rm -f data/billing_pipe
	@echo "Cleaned."

# Run the server
run: $(SERVER_BIN)
	./$(SERVER_BIN)

# Create the required directories
dirs:
	mkdir -p logs data

.PHONY: all clean run dirs
