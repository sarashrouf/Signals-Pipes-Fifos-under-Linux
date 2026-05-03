#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdarg.h>
#include <string.h>
#ifdef _OPENMP
#include <omp.h>
#endif
#include "../include/common.h"
#include "../include/team.h"
#include "../include/ipc.h"

typedef struct {
    int base_ms;
    int tiredness_ms;
    int effective_ms;
} DelayInfo;

static void send_event(int event_fd, const char *format, ...) {
    if (event_fd == -1) {
        return;
    }

    char message[256];
    va_list args;
    va_start(args, format);
    int written = vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    if (written <= 0) {
        return;
    }

    size_t length = (written < (int)sizeof(message)) ? (size_t)written : sizeof(message) - 1;
    safe_write(event_fd, message, length);
}

static void send_visual_event(
    int event_fd,
    int round_number,
    char team_name,
    int serial_number,
    int from_member,
    int to_member,
    const char *direction,
    const char *status,
    int placed_count,
    DelayInfo delay,
    const char *message
) {
    send_event(event_fd,
               "VIS|%d|%c|%d|%d|%d|%s|%s|%d|%d|%d|%d|%s\n",
               round_number,
               team_name,
               serial_number,
               from_member,
               to_member,
               direction,
               status,
               placed_count,
               delay.base_ms,
               delay.tiredness_ms,
               delay.effective_ms,
               message);
}

static DelayInfo no_delay_info(void) {
    DelayInfo delay = {-1, -1, -1};
    return delay;
}

static DelayInfo apply_member_delay(
    Config config,
    int *tiredness_ms,
    int team_id,
    int member_index,
    const char *direction,
    int serial_number
) {
    DelayInfo delay;
    char team_name = team_id == TEAM_A ? 'A' : 'B';

    delay.base_ms = config.min_delay_ms +
                    rand() % (config.max_delay_ms - config.min_delay_ms + 1);
    delay.tiredness_ms = *tiredness_ms;
    delay.effective_ms = delay.base_ms + delay.tiredness_ms;

    if (delay.effective_ms > config.max_tired_delay_ms) {
        delay.effective_ms = config.max_tired_delay_ms;
    }

    printf("[Team %c pid=%d] member %d %s serial %d: base_delay=%dms, tiredness=%dms, effective_delay=%dms\n",
           team_name,
           getpid(),
           member_index,
           direction,
           serial_number,
           delay.base_ms,
           delay.tiredness_ms,
           delay.effective_ms);

    usleep((useconds_t)delay.effective_ms * 1000);
    *tiredness_ms += config.tiredness_increment_ms;

    return delay;
}

static void shuffle_serial_numbers(int serial_numbers[], int pieces_count) {
    for (int i = 1; i <= pieces_count; i++) {
        serial_numbers[i] = i;
    }

    for (int i = pieces_count; i > 1; i--) {
        int j = (rand() % i) + 1;
        int temp = serial_numbers[i];
        serial_numbers[i] = serial_numbers[j];
        serial_numbers[j] = temp;
    }
}

// This function is called when a process receives SIGTERM.It allows the process to exit cleanly instead of stopping suddenly.

static pid_t member_pids_global[100];
static int member_count_global = 0;
void handle_sigterm(int sig) {
    (void)sig;
    printf("Process %d received SIGTERM. Cleaning up and exiting...\n", getpid());

    for (int i = 0; i < member_count_global; i++) {
        if (member_pids_global[i] > 0) {
            kill(member_pids_global[i], SIGTERM);
        }
    }

    exit(0);
}

// Closes all pipe ends that this specific team member does not use.
// This prevents deadlocks, resource leaks, and accidental extra open descriptors.

static void close_unused_pipes(
    int member_index,
    int members_count,
    int forward[][2],
    int backward[][2]
) {
    for (int j = 0; j < members_count - 1; j++) {

        // forward[j]: member j writes, member j+1 reads
        if (member_index != j) {
            close(forward[j][1]);
        }
        if (member_index != j + 1) {
            close(forward[j][0]);
        }

        // backward[j]: member j+1 writes, member j reads
        if (member_index != j + 1) {
            close(backward[j][1]);
        }
        if (member_index != j) {
            close(backward[j][0]);
        }
    }
}

/*************************************************************************** */

// Creates all members of one team as child processes.
// Each member communicates with the next/previous member using pipes.

/************************************************************************** */

void create_team_with_pipes(
    int team_id,
    int members_count,
    Config config,
    int round_number,
    int result_fd,
    int event_fd
) {

    int pieces_count = config.pieces_count;
    // forward[i] connects member i to member i+1
    int forward[members_count - 1][2];

    // backward[i] connects member i+1 back to member i
    int backward[members_count - 1][2];

    // Create forward and backward pipes between each pair of neighboring members.
    for (int i = 0; i < members_count - 1; i++) {
        if (pipe(forward[i]) == -1 || pipe(backward[i]) == -1) {
            perror("pipe failed");
            exit(1);
        }
    }

    // Create one process for each team member.
    
    member_count_global = members_count;
    for (int i = 0; i < members_count; i++) {
        fflush(NULL);
        pid_t pid = fork();

        if (pid < 0) {
            perror("fork failed");
            exit(1);
        }
        if (pid > 0) {
            member_pids_global[i] = pid;
        }


        // Child process: this represents one team member.
        if (pid == 0) {
            char team_name = team_id == TEAM_A ? 'A' : 'B';
            Message msg;

            // Register clean termination handler.
            member_count_global = 0;
            signal(SIGTERM, handle_sigterm);

            // Use process ID as random seed so each process gets different random values.
            srand((unsigned int)(getpid() ^ (round_number << 8) ^ (team_id << 4)));
            int fatigue_level = 0;
            // Close all unnecessary pipe ends for this specific member process.
            close_unused_pipes(i, members_count, forward, backward);

              // ================= SOURCE =================
            if (i == 0) {

                // placed[piece] = 1 means this piece was successfully placed in the house.
                int placed[pieces_count + 1];
                int serial_numbers[pieces_count + 1];
            // OpenMP is used here to parallelize initialization of the placed array.
            // This is safe because each loop iteration writes to a different index.
                #pragma omp parallel for if(pieces_count > 1000)
                for (int p = 0; p <= pieces_count; p++) {
                    placed[p] = 0;
                }

                shuffle_serial_numbers(serial_numbers, pieces_count);
                printf("Team %c - Round %d serial numbers assigned to furniture pile.\n",
                       team_name, round_number);
                send_visual_event(event_fd, round_number, team_name, -1, 0, 0,
                                  "NONE", "WAITING", 0,
                                  no_delay_info(),
                                  "New serial numbers assigned");

                int completed = 0;
                int blocked[pieces_count + 1];

                /*
                OpenMP is used to reset the blocked array in parallel.
                Each thread updates a separate index, so there is no race condition.
                */
                #pragma omp parallel for if(pieces_count > 1000)
                for (int p = 0; p <= pieces_count; p++) {
                    blocked[p] = 0;
                    }

                // Keep trying until all furniture pieces are placed successfully.
                while (completed < pieces_count) {

                    int physical_piece;
                    int serial_number;

                    // Select a random piece that is not placed and not temporarily blocked.
                    do {
                        physical_piece = (rand() % pieces_count) + 1;
                    } while (placed[physical_piece] || blocked[physical_piece]);

                    serial_number = serial_numbers[physical_piece];

                    // Prepare a message containing the selected piece.
                    msg.type = MSG_PIECE;
                    msg.piece_id = serial_number;
                    msg.physical_id = physical_piece;
                    msg.direction = FORWARD;
                    msg.team_id = team_id;
                    msg.round = round_number;
                    msg.status = FAILED;

                    printf("Team %c - Source selected physical piece %d with serial %d\n",
                           team_name, physical_piece, serial_number);

                    DelayInfo delay = apply_member_delay(config, &fatigue_level, team_id,
                                                         0, "FORWARD", serial_number);
                    send_visual_event(event_fd, round_number, team_name, serial_number, 0, 1,
                                      "FORWARD", "MOVING", completed,
                                      delay,
                                      "Source selected piece");

                    // Send the piece to member 1.
                    safe_write(forward[0][1], &msg, sizeof(msg));

                    // Wait for the result coming back from the sink through backward pipes.
                    safe_read(backward[0][0], &msg, sizeof(msg));

                    if (msg.status == SUCCESS) {
                        printf("Team %c - Source got SUCCESS for physical piece %d with serial %d\n",
                               team_name, msg.physical_id, msg.piece_id);

                        placed[msg.physical_id] = 1;
                        completed++;

                        /*
                           A successful move allows previously failed pieces
                           to be tried again.
                        */
                        #pragma omp parallel for if(pieces_count > 1000)
                        for (int p = 0; p <= pieces_count; p++) {
                            blocked[p] = 0;
                        }
                    } else {
                        printf("Team %c - Source got FAILED for physical piece %d with serial %d\n",
                               team_name, msg.physical_id, msg.piece_id);

                        /*
                           This failed piece should not be selected again
                           until another piece is successfully placed.
                        */
                        blocked[msg.physical_id] = 1;

                        DelayInfo delay = apply_member_delay(config, &fatigue_level, team_id,
                                                             0, "RETURNING", msg.piece_id);
                        send_visual_event(event_fd, round_number, team_name, msg.piece_id, 1, 0,
                                          "RETURNING", "RETURNED_TO_SOURCE", completed,
                                          delay,
                                          "Rejected piece returned to source");
                    }
                }

                // After all pieces are placed, send a STOP message to stop other members.
                msg.type = MSG_STOP;
                safe_write(forward[0][1], &msg, sizeof(msg));
                // Close source communication channels after sending STOP.
                close(forward[0][1]);
                close(backward[0][0]);

                printf("Team %c finished all pieces!\n", team_name);
                send_visual_event(event_fd, round_number, team_name, -1, members_count - 1,
                                  members_count - 1, "NONE", "ROUND_WIN", completed,
                                  no_delay_info(),
                                  "Team finished all furniture");

                // Notify the round manager that this team finished first.
                safe_write(result_fd, &team_id, sizeof(team_id));
            }

             // ================= SINK =================
            else if (i == members_count - 1) {
                int expected_piece = 1;

                while (1) {
                    // Receive a piece from the previous member.
                    safe_read(forward[i - 1][0], &msg, sizeof(msg));

                    // Stop when a STOP message is received.
                    if (msg.type == MSG_STOP) {
                        break;
                    }
                    DelayInfo delay = apply_member_delay(config, &fatigue_level, team_id,
                                                         i, "FORWARD", msg.piece_id);

                    printf("Team %c - Sink received serial %d, expected %d\n",
                           team_name, msg.piece_id, expected_piece);

                    // If the piece is in the correct order, accept it.
                    if (msg.piece_id == expected_piece) {
                        msg.status = SUCCESS;
                        send_visual_event(event_fd, round_number, team_name, msg.piece_id,
                                          members_count - 1, members_count - 1,
                                          "FORWARD", "ACCEPTED", expected_piece,
                                          delay,
                                          "Piece accepted at house");
                        expected_piece++;
                    }

                    // Otherwise, reject it.
                    else {
                        msg.status = FAILED;
                        send_visual_event(event_fd, round_number, team_name, msg.piece_id,
                                          members_count - 1, members_count - 1,
                                          "RETURNING", "REJECTED", expected_piece - 1,
                                          delay,
                                          "Piece rejected at house");
                    }

                    // Send the result back toward the source.
                    msg.direction = BACKWARD;
                    safe_write(backward[i - 1][1], &msg, sizeof(msg));
                }

                // Close sink communication channels before exiting.
                close(forward[i - 1][0]);
                close(backward[i - 1][1]);
            }

            // ================= MIDDLE MEMBERS =================
            else {
                while (1) {
                    // Receive a piece from the previous member.
                    safe_read(forward[i - 1][0], &msg, sizeof(msg));

                    // If STOP message arrives, forward it and exit.
                    if (msg.type == MSG_STOP) {
                        safe_write(forward[i][1], &msg, sizeof(msg));
                        // Close middle member communication channels on STOP.
                        close(forward[i - 1][0]);
                        close(forward[i][1]);
                        close(backward[i][0]);
                        close(backward[i - 1][1]);
                        break;
                    }
                    DelayInfo delay = apply_member_delay(config, &fatigue_level, team_id,
                                                         i, "FORWARD", msg.piece_id);

                    printf("Team %c - Member %d passed serial %d forward\n",
                           team_name, i, msg.piece_id);
                    send_visual_event(event_fd, round_number, team_name, msg.piece_id, i, i + 1,
                                      "FORWARD", "MOVING", -1,
                                      delay,
                                      "Piece passed forward");

                    // Pass the piece to the next member.
                    safe_write(forward[i][1], &msg, sizeof(msg));

                    // Wait for the result coming back from the next member.
                    safe_read(backward[i][0], &msg, sizeof(msg));

                    printf("Team %c - Member %d passed result back for serial %d\n",
                           team_name, i, msg.piece_id);
                    if (msg.status == FAILED) {
                        delay = apply_member_delay(config, &fatigue_level, team_id,
                                                   i, "RETURNING", msg.piece_id);
                        send_visual_event(event_fd, round_number, team_name, msg.piece_id,
                                          i + 1, i, "RETURNING", "MOVING", -1,
                                          delay,
                                          "Rejected piece passed backward");
                    }

                    // Pass the result back to the previous member.
                    safe_write(backward[i - 1][1], &msg, sizeof(msg));
                }
            }

            // End this member process.
            exit(0);
        }
    }

    // Parent team manager closes all pipe ends after creating member processes.
    for (int j = 0; j < members_count - 1; j++) {
        close(forward[j][0]);
        close(forward[j][1]);
        close(backward[j][0]);
        close(backward[j][1]);
    }

    for (int i = 0; i < members_count; i++) {
        wait(NULL);
    }
}
