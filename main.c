#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>

#define MAX_PROCS 64
#define MAX_LINE  512
#define LOGFILE   "/tmp/myinit.log"

typedef struct {
    char cmd[MAX_LINE];
    char in_file[MAX_LINE];
    char out_file[MAX_LINE];
} Entry;

static Entry  entries[MAX_PROCS];
static pid_t  pids[MAX_PROCS];
static int    nprocs = 0;
static char   config_path[MAX_LINE];
static FILE  *logfp = NULL;

static volatile sig_atomic_t g_reload = 0;

static void handle_hup(int signo) {
    (void)signo;
    g_reload = 1;
}

static void logmsg(const char *msg) {
    time_t t = time(NULL);
    char *ts = ctime(&t);
    ts[strlen(ts) - 1] = '\0';
    fprintf(logfp, "[%s] %s\n", ts, msg);
    fflush(logfp);
}

static int read_config(void) {
    FILE *fp = fopen(config_path, "r");
    if (!fp) {
        logmsg("Ошибка открытия конфига");
        return -1;
    }

    nprocs = 0;
    char line[MAX_LINE];
    while (fgets(line, sizeof(line), fp) && nprocs < MAX_PROCS) {
        line[strcspn(line, "\n")] = '\0';
        if (strlen(line) == 0)
            continue;

        Entry *e = &entries[nprocs];

        char tmp[MAX_LINE];
        strncpy(tmp, line, sizeof(tmp));

        char *last = strrchr(tmp, ' ');
        if (!last) continue;
        strncpy(e->out_file, last + 1, sizeof(e->out_file));
        *last = '\0';

        last = strrchr(tmp, ' ');
        if (!last) continue;
        strncpy(e->in_file, last + 1, sizeof(e->in_file));
        *last = '\0';

        strncpy(e->cmd, tmp, sizeof(e->cmd));

        if (e->in_file[0] != '/' || e->out_file[0] != '/') {
            logmsg("Пути должны быть абсолютными");
            continue;
        }

        nprocs++;
    }

    fclose(fp);
    return nprocs;
}

static pid_t spawn(int i) {
    pid_t pid = fork();
    if (pid < 0) {
        logmsg("fork() не удался");
        return -1;
    }

    if (pid == 0) {
        int fd_in = open(entries[i].in_file, O_RDONLY);
        if (fd_in < 0) fd_in = open("/dev/null", O_RDONLY);
        dup2(fd_in, STDIN_FILENO);
        close(fd_in);

        int fd_out = open(entries[i].out_file,
                          O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd_out < 0) fd_out = open("/dev/null", O_WRONLY);
        dup2(fd_out, STDOUT_FILENO);
        dup2(fd_out, STDERR_FILENO);
        close(fd_out);

        char tmp[MAX_LINE];
        strncpy(tmp, entries[i].cmd, sizeof(tmp));
        char *argv[64];
        int argc = 0;
        char *tok = strtok(tmp, " ");
        while (tok && argc < 63) {
            argv[argc++] = tok;
            tok = strtok(NULL, " ");
        }
        argv[argc] = NULL;

        execv(argv[0], argv);
        perror("execv");
        exit(1);
    }

    char msg[256];
    snprintf(msg, sizeof(msg), "Запущен процесс pid=%d cmd=%s", pid, entries[i].cmd);
    logmsg(msg);
    return pid;
}

static void kill_all(void) {
    for (int i = 0; i < nprocs; i++) {
        if (pids[i] > 0) {
            kill(pids[i], SIGTERM);
            waitpid(pids[i], NULL, 0);
            char msg[64];
            snprintf(msg, sizeof(msg), "Завершён процесс pid=%d", pids[i]);
            logmsg(msg);
            pids[i] = -1;
        }
    }
}

static void daemonize(void) {
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); exit(1); }
    if (pid > 0) exit(0); 

    setsid(); 

    pid = fork();
    if (pid < 0) { perror("fork"); exit(1); }
    if (pid > 0) exit(0);

    chdir("/");

    for (int i = 0; i < 64; i++)
        close(i);

    int devnull = open("/dev/null", O_RDWR);
    dup2(devnull, STDIN_FILENO);
    dup2(devnull, STDOUT_FILENO);
    dup2(devnull, STDERR_FILENO);
    if (devnull > 2) close(devnull);
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Использование: %s <конфиг>\n", argv[0]);
        return 1;
    }

    if (argv[1][0] != '/') {
        fprintf(stderr, "Путь к конфигу должен быть абсолютным\n");
        return 1;
    }
    strncpy(config_path, argv[1], sizeof(config_path));

    daemonize();

    logfp = fopen(LOGFILE, "a");
    if (!logfp) exit(1);

    logmsg("myinit запущен");

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_hup;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGHUP, &sa, NULL);

    signal(SIGCHLD, SIG_DFL);

    if (read_config() <= 0) {
        logmsg("Конфиг пустой или не читается");
        exit(1);
    }

    for (int i = 0; i < nprocs; i++)
        pids[i] = spawn(i);

    while (1) {
        if (g_reload) {
            g_reload = 0;
            logmsg("Получен SIGHUP, перезагружаем конфиг");
            kill_all();
            if (read_config() > 0) {
                for (int i = 0; i < nprocs; i++)
                    pids[i] = spawn(i);
            }
            continue;
        }

        int status;
        pid_t dead = waitpid(-1, &status, WNOHANG);
        if (dead > 0) {
            char msg[256];
            snprintf(msg, sizeof(msg),
                     "Процесс pid=%d завершился со статусом %d", dead, status);
            logmsg(msg);

            for (int i = 0; i < nprocs; i++) {
                if (pids[i] == dead) {
                    pids[i] = spawn(i);
                    break;
                }
            }
        } else {
            usleep(100000);
        }
    }

    return 0;
}