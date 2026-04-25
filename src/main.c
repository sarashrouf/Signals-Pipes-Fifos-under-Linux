#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h> // for fork, pipe, read, write, close
#include <sys/wait.h> // for wait
#include <signal.h> // for signal handling

#include "../include/common.h"


// This function is called when a process receives SIGTERM.It allows the process to exit cleanly instead of stopping suddenly.

void handle_sigterm(int sig) {
    printf("Process %d received SIGTERM. Cleaning up and exiting...\n", getpid());
    exit(0);
}

/*************************************************************************** */

void load_config(const char *filename, Config *config) {
    FILE *file = fopen(filename, "r"); // open the config file for reading

    if (file == NULL) {
        perror("Error opening config file");
        exit(1);
    }

    char line[100]; // Stores each line from the config file
    char key[50]; // Stores the key before '='
    int value; // Stores the value after '='

    // Read the config file line by line 
    while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%49[^=]=%d", key, &value) == 2) {
            // Match the key and store the value in the correct config field.
            if (strcmp(key, "teamA_members") == 0) config->teamA_members = value;
            else if (strcmp(key, "teamB_members") == 0) config->teamB_members = value;
            else if (strcmp(key, "pieces_count") == 0) config->pieces_count = value;
            else if (strcmp(key, "wins_required") == 0) config->wins_required = value;
            else if (strcmp(key, "min_delay_ms") == 0) config->min_delay_ms = value;
            else if (strcmp(key, "max_delay_ms") == 0) config->max_delay_ms = value;
            else if (strcmp(key, "delay_increase_ms") == 0) config->delay_increase_ms = value;
        }
    }

    fclose(file);
}
/*************************************************************************** */

// Creates all members of one team as child processes.
// Each member communicates with the next/previous member using pipes.

/************************************************************************** */
void create_team_with_pipes(int team_id, int members_count, int pieces_count, int result_fd) {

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
    for (int i = 0; i < members_count; i++) {
        pid_t pid = fork();

        if (pid < 0) {
            perror("fork failed");
            exit(1);
        }

        // Child process: this represents one team member.
        if (pid == 0) {
            char team_name = team_id == TEAM_A ? 'A' : 'B';
            Message msg;

            // Register clean termination handler.
            signal(SIGTERM, handle_sigterm);

            // Use process ID as random seed so each process gets different random values.
            srand(getpid());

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
                    write(forward[0][1], &msg, sizeof(msg));

                    // Wait for the result coming back from the sink through backward pipes.
                    read(backward[0][0], &msg, sizeof(msg));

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
                write(forward[0][1], &msg, sizeof(msg));

                printf("Team %c finished all pieces!\n", team_name);

                // Notify the round manager that this team finished first.
                write(result_fd, &team_id, sizeof(team_id));
            }

             // ================= SINK =================
            else if (i == members_count - 1) {
                int expected_piece = 1;

                while (1) {
                    // Receive a piece from the previous member.
                    read(forward[i - 1][0], &msg, sizeof(msg));

                    // Stop when a STOP message is received.
                    if (msg.type == MSG_STOP) {
                        break;
                    }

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
                    write(backward[i - 1][1], &msg, sizeof(msg));
                }
            }

            // ================= MIDDLE MEMBERS =================
            else {
                while (1) {
                    // Receive a piece from the previous member.
                    read(forward[i - 1][0], &msg, sizeof(msg));

                    // If STOP message arrives, forward it and exit.
                    if (msg.type == MSG_STOP) {
                        write(forward[i][1], &msg, sizeof(msg));
                        break;
                    }

                    printf("Team %c - Member %d passed piece %d forward\n",
                           team_name, i, msg.piece_id);

                    // Pass the piece to the next member.
                    write(forward[i][1], &msg, sizeof(msg));

                    // Wait for the result coming back from the next member.
                    read(backward[i][0], &msg, sizeof(msg));

                    printf("Team %c - Member %d passed result back for piece %d\n",
                           team_name, i, msg.piece_id);

                    // Pass the result back to the previous member.
                    write(backward[i - 1][1], &msg, sizeof(msg));
                }
            }

            // End this member process.
            exit(0);
        }
    }
}
/******************************************************************************************/
// Runs one complete round.
// It starts Team A and Team B at the same time and returns the winning team.
/*************************************************************************************** */
int run_round(Config config, int round_number) {


// Pipe used by teams to tell the parent who finished first.
    int result_pipe[2];
    if (pipe(result_pipe) == -1) {
        perror("result pipe failed");
        exit(1);
    }


    printf("\n================ ROUND %d ================\n", round_number);

    pid_t teamA_manager = fork();//// Create a manager process for Team A.

    if (teamA_manager == 0) {
        signal(SIGTERM, handle_sigterm);
        close(result_pipe[0]);//// Team manager writes to result_pipe, so it closes the read end.
        // Create all Team A member processes
        create_team_with_pipes(TEAM_A, config.teamA_members, config.pieces_count, result_pipe[1]);  
            // Wait for Team A members to finish.
        for (int i = 0; i < config.teamA_members; i++) {
            wait(NULL);
        }

        exit(0);
    }

    // Create a manager process for Team B.
    pid_t teamB_manager = fork();

    if (teamB_manager == 0) {
        signal(SIGTERM, handle_sigterm);
        close(result_pipe[0]);
        create_team_with_pipes(TEAM_B, config.teamB_members, config.pieces_count, result_pipe[1]);

        for (int i = 0; i < config.teamB_members; i++) {
            wait(NULL);
        }

        exit(0);
    }

    close(result_pipe[1]);

    int winner;
    read(result_pipe[0], &winner, sizeof(winner));

    printf("\n Round %d winner: Team %c\n",
           round_number,
           winner == TEAM_A ? 'A' : 'B');

    // stop remaining processes of both teams for this round
    kill(teamA_manager, SIGTERM);
    kill(teamB_manager, SIGTERM);

    while (wait(NULL) > 0);

    return winner;
}
/************************************************************************** */

// Prints reset information before each new round.
void reset_round_state(int round_number) {
    printf("\nResetting state for Round %d...\n", round_number);
    printf("All furniture pieces returned to source.\n");
    printf("Expected piece reset to 1.\n");
}

/********************************************************************************************* */
// The program must receive the config file path as an argument.
int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s config/config.txt\n", argv[0]);
        return 1;
    }

    Config config;
    load_config(argv[1], &config);// Load simulation settings from the config file.

    int teamA_wins = 0;
    int teamB_wins = 0;
    int round = 1;

    // Keep running rounds until one team reaches wins_required.
    while (teamA_wins < config.wins_required &&
           teamB_wins < config.wins_required) {

        reset_round_state(round);// Reset round state before starting a new round.

        int winner = run_round(config, round);// Run one round and get the winner.

        // Update score.
        if (winner == TEAM_A) {
            teamA_wins++;
        } else {
            teamB_wins++;
        }

        printf("Score: Team A = %d | Team B = %d\n",
               teamA_wins, teamB_wins);

        round++;
    }

    printf("\n====================================\n");

    if (teamA_wins == config.wins_required) {
        printf(" Final Winner: Team A\n");
    } else {
        printf(" Final Winner: Team B\n");
    }

    printf("====================================\n");

    return 0;
}