/* auth.c
   Handles user authentication and user file management.

   File format (data/users.txt) — one user per line:
     username:password:role:usage_mb:is_throttled
   Example:
     admin:admin123:0:0.00:0
     alice:pass1:1:512.50:0
*/

#include "../include/isp.h"

/* ----------------------------------------------------------
   load_user()
   Reads users.txt and finds the record matching 'username'.
   Uses file_mutex + fcntl read lock for safe concurrent access.
   Returns 1 if found, 0 if not found.
---------------------------------------------------------- */
int load_user(const char *username, User *out_user) {
    pthread_mutex_lock(&file_mutex);

    FILE *fp = fopen(USERS_FILE, "r");
    if (!fp) {
        pthread_mutex_unlock(&file_mutex);
        return 0;
    }

    /* Acquire a shared (read) lock so writers must wait */
    int fd = fileno(fp);
    struct flock fl;
    fl.l_type   = F_RDLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    fcntl(fd, F_SETLKW, &fl);

    char line[256];
    int found = 0;

    while (fgets(line, sizeof(line), fp)) {
        trim_newline(line);

        /* parse the colon-separated record */
        char uname[MAX_NAME_LEN], upass[MAX_PASS_LEN];
        int  role, throttled;
        float usage;

        int n = sscanf(line, "%31[^:]:%31[^:]:%d:%f:%d",
                       uname, upass, &role, &usage, &throttled);
        if (n != 5) continue;

        if (strcmp(uname, username) == 0) {
            strncpy(out_user->username,  uname,    MAX_NAME_LEN - 1);
            strncpy(out_user->password,  upass,    MAX_PASS_LEN - 1);
            out_user->role         = role;
            out_user->usage_mb     = usage;
            out_user->is_throttled = throttled;
            found = 1;
            break;
        }
    }

    /* release read lock, close, release mutex */
    fl.l_type = F_UNLCK;
    fcntl(fd, F_SETLK, &fl);
    fclose(fp);
    pthread_mutex_unlock(&file_mutex);

    return found;
}

/* ----------------------------------------------------------
   save_user()
   Rewrites users.txt, updating the record for u->username.
   Uses file_mutex + exclusive write lock.
   This is an "in-place update" approach:
     1. Read all lines into memory.
     2. Replace the matching line.
     3. Write everything back.
---------------------------------------------------------- */
int save_user(User *u) {
    pthread_mutex_lock(&file_mutex);

    /* --- read all lines --- */
    FILE *fp = fopen(USERS_FILE, "r");
    if (!fp) {
        pthread_mutex_unlock(&file_mutex);
        return 0;
    }

    /* Exclusive lock while reading so no one else writes */
    int fd = fileno(fp);
    struct flock fl;
    fl.l_type   = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start  = 0;
    fl.l_len    = 0;
    fcntl(fd, F_SETLKW, &fl);

    char lines[100][256];
    int  count = 0;

    while (count < 100 && fgets(lines[count], 256, fp)) {
        count++;
    }

    fl.l_type = F_UNLCK;
    fcntl(fd, F_SETLK, &fl);
    fclose(fp);

    /* --- update the matching line in memory --- */
    int updated = 0;
    for (int i = 0; i < count; i++) {
        char uname[MAX_NAME_LEN];
        /* read just the username to find the right line */
        sscanf(lines[i], "%31[^:]", uname);
        if (strcmp(uname, u->username) == 0) {
            snprintf(lines[i], 256, "%s:%s:%d:%.2f:%d\n",
                     u->username, u->password,
                     u->role, u->usage_mb, u->is_throttled);
            updated = 1;
            break;
        }
    }

    /* if user not found, append as new user */
    if (!updated && count < 100) {
        snprintf(lines[count], 256, "%s:%s:%d:%.2f:%d\n",
                 u->username, u->password,
                 u->role, u->usage_mb, u->is_throttled);
        count++;
    }

    /* --- write all lines back to the file --- */
    fp = fopen(USERS_FILE, "w");
    if (!fp) {
        pthread_mutex_unlock(&file_mutex);
        return 0;
    }

    fd = fileno(fp);
    fl.l_type = F_WRLCK;
    fcntl(fd, F_SETLKW, &fl);

    for (int i = 0; i < count; i++) {
        fputs(lines[i], fp);
    }

    fl.l_type = F_UNLCK;
    fcntl(fd, F_SETLK, &fl);
    fclose(fp);

    pthread_mutex_unlock(&file_mutex);
    return 1;
}

/* ----------------------------------------------------------
   authenticate()
   Checks username and password, fills out_user on success.
   Returns 1 on success, 0 on failure.
---------------------------------------------------------- */
int authenticate(const char *username, const char *password, User *out_user) {
    if (!load_user(username, out_user)) {
        return 0;   /* user not found */
    }
    if (strcmp(out_user->password, password) != 0) {
        return 0;   /* wrong password */
    }
    return 1;
}

/* ----------------------------------------------------------
   init_default_users()
   Creates users.txt with some default accounts if it doesn't
   exist yet. This is only called once at server startup.
   Roles: 0=admin, 1=premium, 2=basic, 3=guest
---------------------------------------------------------- */
void init_default_users(void) {
    /* Only create if the file doesn't exist */
    if (access(USERS_FILE, F_OK) == 0) {
        return;
    }

    FILE *fp = fopen(USERS_FILE, "w");
    if (!fp) {
        perror("init_default_users: cannot create users file");
        return;
    }

    /* format: username:password:role:usage_mb:is_throttled */
    fprintf(fp, "admin:admin123:0:0.00:0\n");
    fprintf(fp, "alice:pass1:1:0.00:0\n");     /* premium */
    fprintf(fp, "bob:pass2:1:0.00:0\n");        /* premium */
    fprintf(fp, "carol:pass3:2:0.00:0\n");      /* basic   */
    fprintf(fp, "dave:pass4:2:0.00:0\n");       /* basic   */
    fprintf(fp, "guest:guest:3:0.00:0\n");      /* guest   */

    fclose(fp);
    printf("[Server] Default users created in %s\n", USERS_FILE);
}
