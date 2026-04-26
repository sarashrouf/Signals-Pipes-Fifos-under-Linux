#include <unistd.h>
#include "../include/ipc.h"

// Writes exactly size bytes to a file descriptor.
// Returns 0 on success, -1 on failure.
int safe_write(int fd, const void *data, size_t size) {
    const char *buffer = (const char *)data;
    size_t total_written = 0;

    while (total_written < size) {
        ssize_t written = write(fd, buffer + total_written, size - total_written);

        if (written <= 0) {
            return -1;
        }

        total_written += written;
    }

    return 0;
}

// Reads exactly size bytes from a file descriptor.
// Returns 0 on success, -1 on failure or closed pipe.
int safe_read(int fd, void *data, size_t size) {
    char *buffer = (char *)data;
    size_t total_read = 0;

    while (total_read < size) {
        ssize_t bytes_read = read(fd, buffer + total_read, size - total_read);

        if (bytes_read <= 0) {
            return -1;
        }

        total_read += bytes_read;
    }

    return 0;
}