#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h> // for fork, pipe, read, write, close
#include <sys/wait.h> // for wait
#include <signal.h> // for signal handling

#include "../include/common.h"
#include "../include/team.h"
#include "../include/ipc.h"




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
        create_team_with_pipes(TEAM_A, config.teamA_members, config, result_pipe[1]);  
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
        create_team_with_pipes(TEAM_B, config.teamB_members, config, result_pipe[1]);

        for (int i = 0; i < config.teamB_members; i++) {
            wait(NULL);
        }

        exit(0);
    }

    close(result_pipe[1]);

    int winner;
    safe_read(result_pipe[0], &winner, sizeof(winner));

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
     setup_signal_handlers(); 
    if (argc != 2) {
        printf("Usage: %s config/config.txt\n", argv[0]);
        return 1;
    }

    const char *fifo_path = "/tmp/furnishing_fifo";
    create_fifo(fifo_path);

    int fifo_fd = open_fifo_write(fifo_path);

    Config config;
    load_config(argv[1], &config);

    int teamA_wins = 0;
    int teamB_wins = 0;
    int round = 1;

   while (teamA_wins < config.wins_required &&
       teamB_wins < config.wins_required) {

    start_flag = 0;
    kill(getpid(), SIGUSR1);
    while (!start_flag);

    reset_round_state(round);

   int winner = run_round(config, round);

/* 🔥 SEND ROUND WINNER TO FIFO */
if (fifo_fd != -1) {
    char round_msg[100];

    if (winner == TEAM_A) {
        snprintf(round_msg, sizeof(round_msg),
                 "Round %d Winner: Team A\n", round);
    } else {
        snprintf(round_msg, sizeof(round_msg),
                 "Round %d Winner: Team B\n", round);
    }

    safe_write(fifo_fd, round_msg, strlen(round_msg));
}

    reset_flag = 0;
    kill(getpid(), SIGUSR2);
    while (!reset_flag);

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

    char final_winner;

if (teamA_wins == config.wins_required) {
    final_winner = 'A';
    printf(" Final Winner: Team A\n");
} else {
    final_winner = 'B';
    printf(" Final Winner: Team B\n");
}

if (fifo_fd != -1) {
    char msg[100];
    snprintf(msg, sizeof(msg), "Final Winner: Team %c\n", final_winner);
    safe_write(fifo_fd, msg, strlen(msg));
    printf("FIFO message sent: Final Winner Team %c\n", final_winner);
}
    printf("====================================\n");

    if (fifo_fd != -1) {
        close(fifo_fd);
    }

    remove_fifo(fifo_path);

    return 0;
}