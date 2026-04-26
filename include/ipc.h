#ifndef IPC_H
#define IPC_H

#include <stddef.h>

int safe_write(int fd, const void *data, size_t size);
int safe_read(int fd, void *data, size_t size);

#endif