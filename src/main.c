#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h> // for fork, pipe, read, write, close
#include <sys/wait.h> // for wait
#include <signal.h> // for signal handling
#include <errno.h>

#include "../include/common.h"
#include "../include/team.h"
#include "../include/ipc.h"




/*************************************************************************** */

void load_config(const char *filename, Config *config) {
    *config = (Config) {
        .teamA_members = 4,
        .teamB_members = 4,
        .pieces_count = 10,
        .wins_required = 2,
        .min_delay_ms = 100,
        .max_delay_ms = 500,
        .delay_increase_ms = 20,
        .tiredness_increment_ms = 20,
        .max_tired_delay_ms = 2000
    };

    FILE *file = fopen(filename, "r"); // open the config file for reading

    if (file == NULL) {
        perror("Error opening config file");
        exit(1);
    }

    char line[100]; // Stores each line from the config file
    char key[50]; // Stores the key before '='
    int value; // Stores the value after '='
    int found_tiredness_increment = 0;
    int found_max_tired_delay = 0;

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
            else if (strcmp(key, "delay_increase_ms") == 0) {
                config->delay_increase_ms = value;
                if (!found_tiredness_increment) {
                    config->tiredness_increment_ms = value;
                }
            }
            else if (strcmp(key, "tiredness_increment_ms") == 0) {
                config->tiredness_increment_ms = value;
                config->delay_increase_ms = value;
                found_tiredness_increment = 1;
            }
            else if (strcmp(key, "max_tired_delay_ms") == 0) {
                config->max_tired_delay_ms = value;
                found_max_tired_delay = 1;
            }
        }
    }

    fclose(file);

    if (!found_tiredness_increment) {
        printf("[CONFIG] tiredness_increment_ms not found. Using %d ms.\n",
               config->tiredness_increment_ms);
    }

    if (!found_max_tired_delay) {
        printf("[CONFIG] max_tired_delay_ms not found. Using %d ms.\n",
               config->max_tired_delay_ms);
    }
}

void validate_config(const Config *config) {
    if (config->teamA_members < 2 || config->teamA_members > MAX_TEAM_MEMBERS) {
        fprintf(stderr, "Invalid teamA_members. Use a value from 2 to %d.\n", MAX_TEAM_MEMBERS);
        exit(1);
    }

    if (config->teamB_members < 2 || config->teamB_members > MAX_TEAM_MEMBERS) {
        fprintf(stderr, "Invalid teamB_members. Use a value from 2 to %d.\n", MAX_TEAM_MEMBERS);
        exit(1);
    }

    if (config->pieces_count < 1 || config->pieces_count > MAX_PIECES) {
        fprintf(stderr, "Invalid pieces_count. Use a value from 1 to %d.\n", MAX_PIECES);
        exit(1);
    }

    if (config->wins_required < 1) {
        fprintf(stderr, "Invalid wins_required. Use a value of at least 1.\n");
        exit(1);
    }

    if (config->min_delay_ms < 0) {
        fprintf(stderr, "Invalid min_delay_ms. Use a non-negative value.\n");
        exit(1);
    }

    if (config->max_delay_ms < config->min_delay_ms) {
        fprintf(stderr, "Invalid max_delay_ms. It must be greater than or equal to min_delay_ms.\n");
        exit(1);
    }

    if (config->tiredness_increment_ms < 0) {
        fprintf(stderr, "Invalid tiredness_increment_ms. Use a non-negative value.\n");
        exit(1);
    }

    if (config->max_tired_delay_ms < config->max_delay_ms) {
        fprintf(stderr, "Invalid max_tired_delay_ms. It must be greater than or equal to max_delay_ms.\n");
        exit(1);
    }
}

static void wait_for_children(void) {
    while (1) {
        pid_t waited = wait(NULL);
        if (waited > 0) {
            continue;
        }

        if (waited == -1 && errno == EINTR) {
            continue;
        }

        break;
    }
}


/******************************************************************************************/
// Runs one complete round.
// It starts Team A and Team B at the same time and returns the winning team.
/*************************************************************************************** */
int run_round(Config config, int round_number, int event_fd) {


// Pipe used by teams to tell the parent who finished first.
    int result_pipe[2];
    if (pipe(result_pipe) == -1) {
        perror("result pipe failed");
        exit(1);
    }


    printf("\n================ ROUND %d ================\n", round_number);
    fflush(NULL);

    pid_t teamA_manager = fork();//// Create a manager process for Team A.

    if (teamA_manager == 0) {
        signal(SIGTERM, handle_sigterm);
        close(result_pipe[0]);//// Team manager writes to result_pipe, so it closes the read end.
        // Create all Team A member processes
        create_team_with_pipes(TEAM_A, config.teamA_members, config, round_number, result_pipe[1], event_fd);
            // Wait for Team A members to finish.
        for (int i = 0; i < config.teamA_members; i++) {
            wait(NULL);
        }

        exit(0);
    }

    // Create a manager process for Team B.
    fflush(NULL);
    pid_t teamB_manager = fork();

    if (teamB_manager == 0) {
        signal(SIGTERM, handle_sigterm);
        close(result_pipe[0]);
        create_team_with_pipes(TEAM_B, config.teamB_members, config, round_number, result_pipe[1], event_fd);

        for (int i = 0; i < config.teamB_members; i++) {
            wait(NULL);
        }

        exit(0);
    }

    close(result_pipe[1]);

    int winner;
    if (safe_read(result_pipe[0], &winner, sizeof(winner)) == -1) {
        if (terminate_flag) {
            printf("\nTermination requested. Stopping round %d...\n", round_number);
        } else {
            fprintf(stderr, "Failed to read round winner for round %d.\n", round_number);
        }

        kill(teamA_manager, SIGTERM);
        kill(teamB_manager, SIGTERM);

        wait_for_children();

        close(result_pipe[0]);
        return -1;
    }

    printf("\n Round %d winner: Team %c\n",
           round_number,
           winner == TEAM_A ? 'A' : 'B');

    // stop remaining processes of both teams for this round
    kill(teamA_manager, SIGTERM);
    kill(teamB_manager, SIGTERM);

    wait_for_children();

    close(result_pipe[0]);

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
    setvbuf(stdout, NULL, _IOLBF, 0);
    setup_signal_handlers();

    if (argc != 2) {
        printf("Usage: %s config/config.txt\n", argv[0]);
        return 1;
    }

    Config config;
    load_config(argv[1], &config);
    validate_config(&config);

    const char *fifo_path = "/tmp/furnishing_fifo";
    create_fifo(fifo_path);

    int fifo_fd = open_fifo_write(fifo_path);

    int teamA_wins = 0;
    int teamB_wins = 0;
    int round = 1;

    while (teamA_wins < config.wins_required &&
           teamB_wins < config.wins_required) {

        if (terminate_flag) {
            break;
        }

        start_flag = 0;
        kill(getpid(), SIGUSR1);
        while (!start_flag && !terminate_flag);

        if (terminate_flag) {
            break;
        }

        reset_round_state(round);

        int winner = run_round(config, round, fifo_fd);

        if (terminate_flag || winner == -1) {
            break;
        }

        /* 🔥 SEND ROUND WINNER TO FIFO */
        if (fifo_fd != -1) {
            char round_msg[160];
            char winning_team = winner == TEAM_A ? 'A' : 'B';

            snprintf(round_msg, sizeof(round_msg),
                     "VIS|%d|%c|-1|-1|-1|NONE|ROUND_WIN|%d|-1|-1|-1|Round winner\n",
                     round, winning_team, config.pieces_count);
            safe_write(fifo_fd, round_msg, strlen(round_msg));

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
        while (!reset_flag && !terminate_flag);

        if (terminate_flag) {
            break;
        }

        if (winner == TEAM_A) {
            teamA_wins++;
        } else {
            teamB_wins++;
        }

        printf("Score: Team A = %d | Team B = %d\n",
               teamA_wins, teamB_wins);

        round++;
    }

    if (terminate_flag) {
        printf("\nSimulation terminated before a final winner was reached.\n");
        if (fifo_fd != -1) {
            safe_write(fifo_fd, "Simulation terminated\n", strlen("Simulation terminated\n"));
            close(fifo_fd);
        }
        remove_fifo(fifo_path);
        return 1;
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
        char msg[160];
        snprintf(msg, sizeof(msg),
                 "VIS|%d|%c|-1|-1|-1|NONE|GAME_WIN|%d|-1|-1|-1|Game winner\n",
                 round - 1, final_winner, config.pieces_count);
        safe_write(fifo_fd, msg, strlen(msg));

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
