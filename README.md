# OS Lab ISP Server — BT2024201

A multi-process **Internet Service Provider (ISP) Server** simulation built in C, developed as part of the Operating Systems Lab course (BT2024201).

---

## 📌 Features

- **Multi-client server** using `fork()` and POSIX process management
- **Authentication module** — user login/logout with credential validation
- **Bandwidth monitoring** — per-client bandwidth tracking and enforcement
- **Billing daemon** — background daemon process that calculates billing based on usage
- **Logger** — centralized logging of all server events to `logs/usage.log`
- **Monitor** — real-time monitoring of connected clients and their resource usage
- **Client handler** — handles request parsing and response dispatch per client

---

## 📁 Project Structure

```
OS_Lab_ISP_Server/
├── src/
│   ├── server.c          # Main server — accepts connections, forks child processes
│   ├── client.c          # Client program
│   ├── client_handler.c  # Per-client request handler (runs in child process)
│   ├── auth.c            # Authentication logic
│   ├── bandwidth.c       # Bandwidth tracking and limiting
│   ├── billing_daemon.c  # Background billing daemon
│   ├── logger.c          # Logging utility
│   ├── monitor.c         # Real-time client monitor
│   └── utils.c           # Shared utility functions
├── include/
│   └── isp.h             # Shared header — structs, constants, prototypes
├── data/                 # Runtime data (user DB, billing records)
├── logs/                 # Server logs (usage.log)
├── Makefile              # Build system
├── Project_Report.pdf    # Full project report
└── .gitignore
```

---

## 🛠️ Build & Run

### Prerequisites
- GCC compiler
- POSIX-compatible environment (Linux / WSL)

### Build
```bash
make
```

### Run Server
```bash
./server
```

### Run Client (in a separate terminal)
```bash
./client
```

### Run Monitor
```bash
./monitor
```

---

## 📖 OS Concepts Used

| Concept | Where Used |
|---|---|
| `fork()` / `exec()` | Spawning client handler & daemon processes |
| Signals (`SIGCHLD`, `SIGTERM`) | Zombie prevention, graceful shutdown |
| Pipes / Shared Memory | IPC between server and billing daemon |
| File Locking | Concurrent access to user data files |
| Daemon Process | Billing daemon running in background |
| Semaphores | Mutual exclusion on shared resources |

---

## 👤 Author

**Sachin Nain** — BT2024201  
Operating Systems Lab Project
