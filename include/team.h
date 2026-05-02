#ifndef TEAM_H
#define TEAM_H

#include "common.h"

void handle_sigterm(int sig);
void create_team_with_pipes(
    int team_id,
    int members_count,
    Config config,
    int round_number,
    int result_fd,
    int event_fd
);

#endif
