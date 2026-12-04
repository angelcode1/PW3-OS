/* Single owner for the foreground Dropbear listener. Control messages are local
 * to root's private /run directory. Never signal a PID read from disk. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <limits.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SSH_CONTROL
#define SSH_CONTROL "/run/pw3-ssh/control"
#define SSH_PREF "/mnt/us/pw3os/SSH_ENABLED"
#define SSH_KEYS "/mnt/us/pw3os/authorized_keys"
#define SSH_KEYFILE "/root/.ssh/authorized_keys"
#define SSH_PID "/run/dropbear.pid"
#define SSH_DAEMON "/usr/sbin/dropbear"
#define SSH_INTERFACE "wlan0"
#endif

enum { OFF, ON, UNAVAILABLE, ERROR, SAVED };
static int ready;
static pid_t child;
/* Each client writes one atomic request and owns a separate reply FIFO. */
struct request { pid_t pid; char op; };
_Static_assert(sizeof(struct request) <= PIPE_BUF, "request must be atomic");
static void reply_path(char *buf, size_t size, pid_t pid) {
    snprintf(buf, size, SSH_CONTROL ".%ld", (long)pid);
}

static int install_keys(void) {
    char buf[4096];
    FILE *in = fopen(SSH_KEYS, "r");
    if (!in) return -1;
    char tmp[] = SSH_KEYFILE ".XXXXXX";
    int fd = mkstemp(tmp);
    FILE *out = fd < 0 ? NULL : fdopen(fd, "w");
    int any = 0, ok = out != NULL;
    while (ok && fgets(buf, sizeof buf, in)) {
        size_t len = strlen(buf);
        if (len >= 2 && buf[len-2] == '\r' && buf[len-1] == '\n')
            strcpy(buf + len - 2, "\n");
        if (strspn(buf, " \r\n\t") < strlen(buf)) any = 1;
        ok = fputs(buf, out) >= 0;
    }
    if (ferror(in)) ok = 0;
    fclose(in);
    if (out && fclose(out)) ok = 0;
    if (!out && fd >= 0) close(fd);
    if (ok && any && !rename(tmp, SSH_KEYFILE)) return 0;
    if (fd >= 0) unlink(tmp);
    return -1;
}

static int running(void) {
    if (!child) return 0;
    pid_t result;
    do { result = waitpid(child, NULL, WNOHANG); } while (result < 0 && errno == EINTR);
    if (result == 0) return 1;
    child = 0;
    return 0;
}

static void stop_listener(void) {
    if (!running()) return;
    /* A direct, unreaped child retains its PID even if it exits here. */
    kill(child, SIGTERM);
    for (int i = 0; i < 50; i++) {
        if (!running()) return;
        usleep(20000);
    }
    kill(child, SIGKILL);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
    child = 0;
}

static int start_listener(void) {
    if (running()) return ON;
    if (install_keys() || (unlink(SSH_PID) && errno != ENOENT)) return ERROR;
    pid_t parent = getpid();
    pid_t pid = fork();
    if (pid < 0) return ERROR;
    if (!pid) {
#ifdef __linux__
        if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent) _exit(126);
#else
        (void)parent;
#endif
        signal(SIGPIPE, SIG_DFL);
        execl(SSH_DAEMON, "dropbear", "-F", "-E", "-R", "-s", "-l", SSH_INTERFACE,
              "-p", "2223", "-P", SSH_PID, (char *)NULL);
        _exit(127);
    }
    child = pid;
    /* Dropbear writes its pidfile after binding. Only wait during startup. */
    for (int i = 0; i < 100 && running(); i++) {
        FILE *f = fopen(SSH_PID, "r");
        long recorded = -1;
        if (f) { if (fscanf(f, "%ld", &recorded) != 1) recorded = -1; fclose(f); }
        if (recorded == child) return ON;
        usleep(20000);
    }
    stop_listener();
    return ERROR;
}

static int command(char op) {
    if (op == 'r') {
        const char *mode = getenv("PW3_NETWORK");
        if (!mode || strcmp(mode, "ssh")) return UNAVAILABLE;
        ready = 1;
        return access(SSH_PREF, F_OK) ? OFF : start_listener();
    }
    if (op == '?') {
        if (running()) return ON;
        if (!access(SSH_PREF, F_OK)) return SAVED;
        return ready ? OFF : UNAVAILABLE;
    }
    if (op == '-') {
        stop_listener();
        return !unlink(SSH_PREF) || errno == ENOENT ? OFF : ERROR;
    }
    if (!ready) return UNAVAILABLE;
    if (op != '+' || start_listener() != ON) return ERROR;
    int fd = open(SSH_PREF, O_CREAT | O_WRONLY | O_NOFOLLOW, 0600);
    if (fd >= 0 && close(fd) == 0) return ON;
    stop_listener();
    return ERROR;
}

static int serve(int notify) {
    if (mkfifo(SSH_CONTROL, 0600)) { perror("SSH control FIFO"); return ERROR; }
    int server = open(SSH_CONTROL, O_RDWR | O_CLOEXEC);
    if (server < 0) return ERROR;
    char started = 1;
    if (write(notify, &started, 1) != 1) return ERROR;
    close(notify);
    signal(SIGPIPE, SIG_IGN);
    for (;;) {
        struct request req;
        ssize_t n = read(server, &req, sizeof req);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) break;
        if (n != sizeof req || req.pid <= 0) continue;
        char path[sizeof SSH_CONTROL + 32];
        reply_path(path, sizeof path, req.pid);
        int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) continue;
        unsigned char reply = command(req.op);
        if (write(fd, &reply, 1) < 0) perror("SSH settings reply");
        close(fd);
    }
    stop_listener();
    return ERROR;
}

int main(int argc, char **argv) {
    if (argc != 2) return ERROR;
    if (!strcmp(argv[1], "serve")) {
        int pipefd[2];
        if (pipe(pipefd)) return ERROR;
        pid_t pid = fork();
        if (pid < 0) return ERROR;
        if (!pid) {
            close(pipefd[0]);
            signal(SIGCHLD, SIG_DFL);
            return serve(pipefd[1]);
        }
        close(pipefd[1]);
        char started;
        return read(pipefd[0], &started, 1) == 1 ? OFF : ERROR;
    }
    char op;
    if (!strcmp(argv[1], "ready")) op = 'r';
    else if (!strcmp(argv[1], "status")) op = '?';
    else if (!strcmp(argv[1], "on")) op = '+';
    else if (!strcmp(argv[1], "off")) op = '-';
    else return ERROR;
    int server = open(SSH_CONTROL, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (server < 0) return UNAVAILABLE;
    struct request req = { .pid = getpid(), .op = op };
    char path[sizeof SSH_CONTROL + 32];
    reply_path(path, sizeof path, req.pid);
    /* An interrupted client may have left this PID's FIFO on disk. */
    if (unlink(path) && errno != ENOENT) return ERROR;
    if (mkfifo(path, 0600)) return ERROR;
    int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    int rc = ERROR;
    signal(SIGPIPE, SIG_IGN);
    if (fd >= 0 && write(server, &req, sizeof req) == sizeof req) {
        struct pollfd reply_fd = { .fd = fd, .events = POLLIN };
        unsigned char reply;
        if (poll(&reply_fd, 1, 5000) > 0 && read(fd, &reply, 1) == 1) rc = reply;
    }
    if (fd >= 0) close(fd);
    unlink(path);
    return rc;
}
