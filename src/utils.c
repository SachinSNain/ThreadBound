    /* utils.c
    Small helper functions used throughout the project.
    */

    #include "../include/isp.h"

    /* ----------------------------------------------------------
    Fill buf with the current date/time as a readable string.
    e.g.  "2025-04-30 14:22:05"
    ---------------------------------------------------------- */
    void get_timestamp(char *buf, int size) {
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        strftime(buf, size, "%Y-%m-%d %H:%M:%S", t);
    }

    /* ----------------------------------------------------------
    Remove the trailing newline that fgets() leaves behind.
    ---------------------------------------------------------- */
    void trim_newline(char *str) {
        int len = strlen(str);
        if (len > 0 && str[len - 1] == '\n') {
            str[len - 1] = '\0';
        }
    }
