#ifndef ISP_H
#define ISP_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h>
#include <time.h>
#include <errno.h>

// SERVER CONFIG
#define SERVER_PORT       8080
#define MAX_CLIENTS       20
#define MAX_NAME_LEN      32
#define MAX_PASS_LEN      32
#define USERS_FILE        "data/users.txt"
#define USAGE_LOG_FILE    "logs/usage.log"
#define BILLING_LOG_FILE  "logs/billing.log"
#define PIPE_FILE         "data/billing_pipe"   

// USER ROLES
#define ROLE_ADMIN        0
#define ROLE_PREMIUM      1
#define ROLE_BASIC        2
#define ROLE_GUEST        3

// BANDWIDTH TIERS
#define BW_PREMIUM        40   
#define BW_BASIC          20    
#define BW_GUEST          5     

// MONTHLY DATA CAP
#define CAP_PREMIUM       0       
#define CAP_BASIC         10240  
#define CAP_GUEST         1024    


#define THROTTLE_PERCENT  80

typedef struct {
    char  username[MAX_NAME_LEN];
    char  password[MAX_PASS_LEN];
    int   role;               
    float usage_mb;          
    int   is_throttled;     
} User;


typedef struct {
    int   socket_fd;          
    int   client_id;          
    User  user;               
    int   is_logged_in;       
} ClientInfo;


typedef struct {
    char  username[MAX_NAME_LEN];
    int   role;
    float mb_used;
    time_t timestamp;
} BillingMessage;


extern float total_bandwidth_pool;      /* total Mbps available */
extern float used_bandwidth;            /* currently allocated  */
extern pthread_mutex_t bandwidth_mutex;

// SEMAPHORE
extern sem_t connection_sem;

// MUTEX DEFINITIONS
extern pthread_mutex_t file_mutex;
extern pthread_mutex_t log_mutex;


/* auth.c */
int  load_user(const char *username, User *out_user);
int  save_user(User *u);
int  authenticate(const char *username, const char *password, User *out_user);
void init_default_users(void);

/* bandwidth.c */
float allocate_bandwidth(int role, int is_throttled);
void  release_bandwidth(float amount);
int   check_throttle(User *u);
const char *role_name(int role);

/* client_handler.c */
void *handle_client(void *arg);

/* billing_daemon.c */
void start_billing_daemon(void);
void send_billing_message(User *u, float mb_used);

/* monitor.c */
void *monitor_thread(void *arg);

/* logger.c */
void log_usage(const char *username, int role, float mb_used, float bw_allocated);
void log_billing(const char *username, int role, float mb_used);

/* utils.c */
void  get_timestamp(char *buf, int size);
void  trim_newline(char *str);

#endif /* ISP_H */
