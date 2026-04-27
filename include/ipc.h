#ifndef IPC_H
#define IPC_H

#include <stddef.h>
#include <signal.h>

/* Safe read/write */
int safe_write(int fd, const void *data, size_t size);
int safe_read(int fd, void *data, size_t size);

/* Signal flags */
extern volatile sig_atomic_t terminate_flag;
extern volatile sig_atomic_t start_flag;
extern volatile sig_atomic_t reset_flag;

/* Signal functions */
void setup_signal_handlers(void);
void signal_handler(int sig);

/* FIFO functions */
int create_fifo(const char *fifo_path);
int open_fifo_read(const char *fifo_path);
int open_fifo_write(const char *fifo_path);
int remove_fifo(const char *fifo_path);
/* Pipe helpers */
int create_pipe(int pipe_fd[2]);
void close_fd(int fd);
void close_pipe(int pipe_fd[2]);
#endif