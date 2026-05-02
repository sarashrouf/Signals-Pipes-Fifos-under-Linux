#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h>
#include <errno.h>
#include <stdio.h>
#include "../include/ipc.h"

/* Global signal flags */
volatile sig_atomic_t terminate_flag = 0;
volatile sig_atomic_t start_flag = 0;
volatile sig_atomic_t reset_flag = 0;

/* Writes exactly size bytes to a file descriptor. */
int safe_write(int fd, const void *data, size_t size) {
    const char *buffer = (const char *)data;
    size_t total_written = 0;

    while (total_written < size) {
        ssize_t written = write(fd, buffer + total_written, size - total_written);

        if (written < 0) {
            if (errno == EINTR) {
                if (terminate_flag) {
                    return -1;
                }
                continue;
            }

            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EPIPE) {
                return -1;
            }

            return -1;
        }

        if (written == 0) {
            return -1;
        }

        total_written += written;
    }

    return 0;
}

/* Reads exactly size bytes from a file descriptor. */
int safe_read(int fd, void *data, size_t size) {
    char *buffer = (char *)data;
    size_t total_read = 0;

    while (total_read < size) {
        ssize_t bytes_read = read(fd, buffer + total_read, size - total_read);

        if (bytes_read < 0) {
            if (errno == EINTR) {
                if (terminate_flag) {
                    return -1;
                }
                continue;
            }

            return -1;
        }

        if (bytes_read == 0) {
            return -1;
        }

        total_read += bytes_read;
    }

    return 0;
}

/* Creates a named FIFO if it does not already exist. */
int create_fifo(const char *fifo_path) {
    if (mkfifo(fifo_path, 0666) == -1) {
        if (errno != EEXIST) {
            perror("mkfifo failed");
            return -1;
        }
    }

    return 0;
}

/* Opens FIFO for reading. */
int open_fifo_read(const char *fifo_path) {
    int fd = open(fifo_path, O_RDONLY);
    if (fd == -1) {
        perror("open FIFO read failed");
    }
    return fd;
}

/* Opens FIFO for writing without blocking the program. */
int open_fifo_write(const char *fifo_path) {
    int fd = open(fifo_path, O_WRONLY | O_NONBLOCK);

    if (fd == -1) {
        if (errno == ENXIO) {
            printf("[INFO] No FIFO reader connected. Continuing without FIFO monitor.\n");
        } else {
            perror("open FIFO write failed");
        }
    }

    return fd;
}

/* Removes FIFO from filesystem. */
int remove_fifo(const char *fifo_path) {
    if (unlink(fifo_path) == -1) {
        if (errno != ENOENT) {
            perror("unlink FIFO failed");
            return -1;
        }
    }

    return 0;
}

/* Creates an unnamed pipe. */
int create_pipe(int pipe_fd[2]) {
    if (pipe(pipe_fd) == -1) {
        perror("pipe creation failed");
        return -1;
    }

    return 0;
}

/* Closes one file descriptor safely. */
void close_fd(int fd) {
    if (fd >= 0) {
        close(fd);
    }
}

/* Closes both ends of a pipe. */
void close_pipe(int pipe_fd[2]) {
    close_fd(pipe_fd[0]);
    close_fd(pipe_fd[1]);
}

/* Handles project signals. */
void signal_handler(int sig) {
    if (sig == SIGTERM) {
        terminate_flag = 1;
    } 
    else if (sig == SIGUSR1) {
        start_flag = 1;
    } 
    else if (sig == SIGUSR2) {
        reset_flag = 1;
    }
}

/* Registers signal handlers. */
void setup_signal_handlers(void) {
    struct sigaction sa;

    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGUSR1, &sa, NULL);
    sigaction(SIGUSR2, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}
