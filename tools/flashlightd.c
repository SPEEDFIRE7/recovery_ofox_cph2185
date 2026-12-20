#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define DEVICE_PATH "/dev/flashlight"
#define SOCKET_PATH "/tmp/flashlightd.sock"
#define OF_FL_DIR "/tmp/of_flashlight"
#define OF_FL_BRIGHTNESS "/tmp/of_flashlight/brightness"
#define OF_FL_MAX_BRIGHTNESS "/tmp/of_flashlight/max_brightness"

#define FLASHLIGHT_MAGIC 'S'
#define FLASHLIGHTIOC_X_SET_DRIVER _IOWR(FLASHLIGHT_MAGIC, 30, int)
#define FLASH_IOC_SET_TIME_OUT_TIME_MS _IOR(FLASHLIGHT_MAGIC, 100, int)
#define FLASH_IOC_SET_DUTY _IOR(FLASHLIGHT_MAGIC, 110, int)
#define FLASH_IOC_SET_ONOFF _IOR(FLASHLIGHT_MAGIC, 115, int)

#define OPEN_MAX_RETRIES 60
#define OPEN_RETRY_US 500000

/* Exact userspace ABI from CPH2185 flashlight.h. */
struct flashlight_user_arg {
    int type_id;
    int ct_id;
    int arg;
};

static volatile sig_atomic_t g_stop = 0;

static void handle_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static int flashlight_ioctl(int fd, unsigned long request, int value)
{
    struct flashlight_user_arg a = {
        /*
         * User IDs are 1-based. The kernel maps (1, 1) to
         * internal type/CT indexes (0, 0).
         */
        .type_id = 1,
        .ct_id = 1,
        .arg = value
    };
    return ioctl(fd, request, &a);
}

static int write_text_file(const char *path, const char *text)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0)
        return -1;
    size_t len = strlen(text);
    ssize_t w = write(fd, text, len);
    int saved_errno = errno;
    close(fd);
    errno = saved_errno;
    return (w == (ssize_t)len) ? 0 : -1;
}

static int read_brightness_file(const char *path, int *out_value)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    char buf[32];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0)
        return -1;
    buf[n] = '\0';

    char *end = NULL;
    errno = 0;
    long val = strtol(buf, &end, 10);
    if (errno != 0 || end == buf)
        return -1;
    *out_value = (val > 0) ? 1 : 0;
    return 0;
}

static int setup_of_bridge_files(void)
{
    if (mkdir(OF_FL_DIR, 0777) < 0 && errno != EEXIST) {
        perror("mkdir " OF_FL_DIR);
        return -1;
    }
    (void)chmod(OF_FL_DIR, 0777);

    if (write_text_file(OF_FL_MAX_BRIGHTNESS, "1\n") < 0) {
        perror("write " OF_FL_MAX_BRIGHTNESS);
        return -1;
    }
    (void)chmod(OF_FL_MAX_BRIGHTNESS, 0644);

    if (write_text_file(OF_FL_BRIGHTNESS, "0\n") < 0) {
        perror("write " OF_FL_BRIGHTNESS);
        return -1;
    }
    (void)chmod(OF_FL_BRIGHTNESS, 0666);
    return 0;
}

static int ensure_device_open(int *dev_fd)
{
    if (*dev_fd >= 0)
        return 0;

    int fd = open(DEVICE_PATH, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;

    if (flashlight_ioctl(fd, FLASHLIGHTIOC_X_SET_DRIVER, 1) < 0) {
        int saved_errno = errno;
        close(fd);
        errno = saved_errno;
        return -1;
    }

    *dev_fd = fd;
    fprintf(stderr, "flashlightd: opened %s\n", DEVICE_PATH);
    return 0;
}

static int set_flashlight_state(int *dev_fd, int *is_on, int enable, int sync_file)
{
    int target = enable ? 1 : 0;
    if (ensure_device_open(dev_fd) < 0) {
        perror("open/init " DEVICE_PATH);
        return -1;
    }

    if (target) {
        if (flashlight_ioctl(*dev_fd, FLASH_IOC_SET_TIME_OUT_TIME_MS, 0) < 0 ||
            flashlight_ioctl(*dev_fd, FLASH_IOC_SET_DUTY, 1) < 0 ||
            flashlight_ioctl(*dev_fd, FLASH_IOC_SET_ONOFF, 1) < 0) {
            perror("flashlight ON ioctl");
            return -1;
        }
    } else {
        if (flashlight_ioctl(*dev_fd, FLASH_IOC_SET_ONOFF, 0) < 0) {
            perror("flashlight OFF ioctl");
            return -1;
        }
    }

    *is_on = target;
    if (sync_file) {
        (void)write_text_file(OF_FL_BRIGHTNESS, target ? "1\n" : "0\n");
        (void)chmod(OF_FL_BRIGHTNESS, 0666);
    }
    return 0;
}

static int send_command(const char *command)
{
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) { perror("socket"); return 1; }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", SOCKET_PATH);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect daemon (start it first: flashlightd daemon)");
        close(fd);
        return 1;
    }

    if (write(fd, command, strlen(command)) < 0) {
        perror("write");
        close(fd);
        return 1;
    }

    char reply[128] = {0};
    ssize_t n = read(fd, reply, sizeof(reply) - 1);
    if (n > 0) printf("%s", reply);
    close(fd);
    return (n > 0 && strncmp(reply, "OK", 2) == 0) ? 0 : 1;
}

static void drain_inotify(int ifd, int *dev_fd, int *is_on)
{
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    int changed = 0;

    for (;;) {
        ssize_t len = read(ifd, buf, sizeof(buf));
        if (len <= 0)
            break;

        const char *ptr = buf;
        while (ptr < buf + len) {
            const struct inotify_event *ev = (const struct inotify_event *)ptr;
            if (ev->len > 0 && strcmp(ev->name, "brightness") == 0)
                changed = 1;
            ptr += sizeof(struct inotify_event) + ev->len;
        }
    }

    if (!changed)
        return;

    int wanted = 0;
    if (read_brightness_file(OF_FL_BRIGHTNESS, &wanted) < 0)
        return;

    if (wanted != *is_on) {
        if (set_flashlight_state(dev_fd, is_on, wanted, 0) < 0 && wanted) {
            /* Keep UI file consistent if hardware open/ioctl failed. */
            (void)write_text_file(OF_FL_BRIGHTNESS, "0\n");
            (void)chmod(OF_FL_BRIGHTNESS, 0666);
        }
    }
}

static int run_daemon(void)
{
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    (void)setup_of_bridge_files();

    int dev = -1;
    for (int i = 0; i < OPEN_MAX_RETRIES && !g_stop; i++) {
        if (ensure_device_open(&dev) == 0)
            break;
        usleep(OPEN_RETRY_US);
    }
    if (dev < 0) {
        fprintf(stderr, "flashlightd: %s not ready yet; will retry on demand\n", DEVICE_PATH);
    }

    int server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (server < 0) {
        perror("socket");
        if (dev >= 0) close(dev);
        return 1;
    }

    unlink(SOCKET_PATH);
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", SOCKET_PATH);

    if (bind(server, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
        chmod(SOCKET_PATH, 0666) < 0 || listen(server, 4) < 0) {
        perror("bind/chmod/listen");
        close(server);
        unlink(SOCKET_PATH);
        if (dev >= 0) close(dev);
        return 1;
    }

    int ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    int wd = -1;
    if (ifd >= 0) {
        wd = inotify_add_watch(ifd, OF_FL_DIR,
                               IN_CLOSE_WRITE | IN_MODIFY | IN_MOVED_TO | IN_CREATE);
        if (wd < 0)
            perror("inotify_add_watch " OF_FL_DIR);
    } else {
        perror("inotify_init1");
    }

    fprintf(stderr, "flashlightd: ready (socket=%s, bridge=%s)\n",
            SOCKET_PATH, OF_FL_BRIGHTNESS);

    int is_on = 0;
    while (!g_stop) {
        struct pollfd fds[2];
        nfds_t nfds = 0;

        fds[nfds].fd = server;
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        nfds++;

        if (ifd >= 0 && wd >= 0) {
            fds[nfds].fd = ifd;
            fds[nfds].events = POLLIN;
            fds[nfds].revents = 0;
            nfds++;
        }

        int rc = poll(fds, nfds, -1);
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            break;
        }

        if (nfds > 1 && (fds[1].revents & POLLIN)) {
            drain_inotify(ifd, &dev, &is_on);
        }

        if (fds[0].revents & POLLIN) {
            int client = accept4(server, NULL, NULL, SOCK_CLOEXEC);
            if (client < 0) {
                if (errno == EINTR)
                    continue;
                perror("accept");
                break;
            }

            char cmd[32] = {0};
            ssize_t n = read(client, cmd, sizeof(cmd) - 1);
            const char *reply = "OK\n";

            if (n <= 0) {
                reply = "ERR: empty command\n";
            } else if (strncmp(cmd, "on", 2) == 0) {
                if (set_flashlight_state(&dev, &is_on, 1, 1) < 0)
                    reply = "ERR: ON ioctl failed\n";
            } else if (strncmp(cmd, "off", 3) == 0) {
                if (set_flashlight_state(&dev, &is_on, 0, 1) < 0)
                    reply = "ERR: OFF ioctl failed\n";
            } else if (strncmp(cmd, "toggle", 6) == 0) {
                if (set_flashlight_state(&dev, &is_on, !is_on, 1) < 0)
                    reply = "ERR: TOGGLE ioctl failed\n";
            } else if (strncmp(cmd, "status", 6) == 0) {
                reply = is_on ? "OK ON\n" : "OK OFF\n";
            } else if (strncmp(cmd, "stop", 4) == 0) {
                if (dev >= 0)
                    (void)set_flashlight_state(&dev, &is_on, 0, 1);
                g_stop = 1;
            } else {
                reply = "ERR: use on, off, toggle, status, or stop\n";
            }

            (void)write(client, reply, strlen(reply));
            close(client);
        }
    }

    if (dev >= 0) {
        (void)flashlight_ioctl(dev, FLASH_IOC_SET_ONOFF, 0);
        close(dev);
    }
    (void)write_text_file(OF_FL_BRIGHTNESS, "0\n");
    if (ifd >= 0) close(ifd);
    close(server);
    unlink(SOCKET_PATH);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s {daemon|on|off|toggle|status|stop}\n", argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "daemon") == 0) return run_daemon();
    if (strcmp(argv[1], "on") == 0 ||
        strcmp(argv[1], "off") == 0 ||
        strcmp(argv[1], "toggle") == 0 ||
        strcmp(argv[1], "status") == 0 ||
        strcmp(argv[1], "stop") == 0)
        return send_command(argv[1]);
    fprintf(stderr, "Unknown command: %s\n", argv[1]);
    return 2;
}
