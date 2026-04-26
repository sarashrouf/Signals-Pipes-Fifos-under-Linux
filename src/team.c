#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

#include "../include/common.h"
#include "../include/team.h"
#include "../include/ipc.h"

static void apply_delay(Config config, int fatigue_level) {
    int min = config.min_delay_ms;
    int max = config.max_delay_ms + (fatigue_level * config.delay_increase_ms);

    int delay_ms = min + rand() % (max - min + 1);

    usleep(delay_ms * 1000);
}

// This function is called when a process receives SIGTERM.It allows the process to exit cleanly instead of stopping suddenly.

static pid_t member_pids_global[100];
static int member_count_global = 0;
void handle_sigterm(int sig) {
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

void create_team_with_pipes(int team_id, int members_count, Config config, int result_fd) {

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
            signal(SIGTERM, handle_sigterm);

            // Use process ID as random seed so each process gets different random values.
            srand(getpid());
            int fatigue_level = 0;
            // Close all unnecessary pipe ends for this specific member process.
            close_unused_pipes(i, members_count, forward, backward);

              // ================= SOURCE =================
            if (i == 0) {

                // placed[piece] = 1 means this piece was successfully placed in the house.
                int placed[pieces_count + 1];

                // Initialize all pieces as not placed.
                for (int p = 0; p <= pieces_count; p++) {
                    placed[p] = 0;
                }

                int completed = 0;       // Number of successfully placed pieces
                int blocked_piece = -1;  // A failed piece that cannot be chosen immediately again

                // Keep trying until all furniture pieces are placed successfully.
                while (completed < pieces_count) {

                    apply_delay(config, fatigue_level);
                    fatigue_level++;
                    int piece;

                    // Select a random piece that is not placed and not temporarily blocked.
                    do {
                        piece = (rand() % pieces_count) + 1;
                    } while (placed[piece] || piece == blocked_piece);

                    // Prepare a message containing the selected piece.
                    msg.type = MSG_PIECE;
                    msg.piece_id = piece;
                    msg.direction = FORWARD;
                    msg.team_id = team_id;
                    msg.round = 1;
                    msg.status = FAILED;

                    printf("Team %c - Source selected piece %d\n", team_name, piece);

                    // Send the piece to member 1.
                    safe_write(forward[0][1], &msg, sizeof(msg));

                    // Wait for the result coming back from the sink through backward pipes.
                    safe_read(backward[0][0], &msg, sizeof(msg));

                    // If the sink accepted the piece, mark it as placed.
                    if (msg.status == SUCCESS) {
                        printf("Team %c - Source got SUCCESS for piece %d\n",
                               team_name, msg.piece_id);

                        placed[msg.piece_id] = 1;
                        completed++;
                        blocked_piece = -1;
                    }

                    // If the sink rejected the piece, block it temporarily.
                    else {
                        printf("Team %c - Source got FAILED for piece %d\n",
                               team_name, msg.piece_id);

                        blocked_piece = msg.piece_id;
                    }
                }

                // After all pieces are placed, send a STOP message to stop other members.
                msg.type = MSG_STOP;
                safe_write(forward[0][1], &msg, sizeof(msg));
                // Close source communication channels after sending STOP.
                close(forward[0][1]);
                close(backward[0][0]);

                printf("Team %c finished all pieces!\n", team_name);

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
                    apply_delay(config, fatigue_level);
                    fatigue_level++;

                    printf("Team %c - Sink received piece %d, expected %d\n",
                           team_name, msg.piece_id, expected_piece);

                    // If the piece is in the correct order, accept it.
                    if (msg.piece_id == expected_piece) {
                        msg.status = SUCCESS;
                        expected_piece++;
                    }

                    // Otherwise, reject it.
                    else {
                        msg.status = FAILED;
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
                    apply_delay(config, fatigue_level);
                    fatigue_level++;

                    printf("Team %c - Member %d passed piece %d forward\n",
                           team_name, i, msg.piece_id);

                    // Pass the piece to the next member.
                    safe_write(forward[i][1], &msg, sizeof(msg));

                    // Wait for the result coming back from the next member.
                    safe_read(backward[i][0], &msg, sizeof(msg));

                    printf("Team %c - Member %d passed result back for piece %d\n",
                           team_name, i, msg.piece_id);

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