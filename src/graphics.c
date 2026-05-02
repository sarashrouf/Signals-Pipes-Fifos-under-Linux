#include <GL/glut.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <math.h>

#define TEAM_A 0
#define TEAM_B 1
#define TEAMS_COUNT 2

#define FIFO_PATH "/tmp/furnishing_fifo"
#define MAX_QUEUE 2048
#define FIFO_BUFFER_SIZE 4096

typedef struct {
    int teamA_members;
    int teamB_members;
    int pieces_count;
    int wins_required;
    int min_delay_ms;
    int max_delay_ms;
    int delay_increase_ms;
    int tiredness_increment_ms;
    int max_tired_delay_ms;
} Config;

typedef struct {
    int round;
    int team;
    char team_char;
    int serial;
    int from_member;
    int to_member;
    int placed_count;
    int base_delay_ms;
    int tiredness_ms;
    int effective_delay_ms;
    char direction[16];
    char status[24];
    char message[128];
} VisualEvent;

typedef struct {
    VisualEvent items[MAX_QUEUE];
    int head;
    int tail;
} EventQueue;

typedef struct {
    EventQueue queue;
    VisualEvent active;
    int has_active;
    float progress;
    float duration;
    int active_serial;
    int active_member;
    int placed_count;
    int last_base_delay_ms;
    int last_tiredness_ms;
    int last_effective_delay_ms;
    char state[64];
    char detail[128];
    int flash_status;
    float flash_time;
} TeamVisual;

static Config config = {4, 4, 10, 2, 100, 500, 20, 20, 2000};
static int fifo_fd = -1;
static char fifo_pending[FIFO_BUFFER_SIZE];
static size_t fifo_pending_len = 0;

static int score_a = 0;
static int score_b = 0;
static int current_round = 1;
static int final_winner = -1;
static int last_scored_round = 0;
static char last_event[256] = "Waiting for simulation messages...";
static TeamVisual teams[TEAMS_COUNT];

static void load_config(const char *filename) {
    FILE *file = fopen(filename, "r");
    if (file == NULL) {
        printf("[VISUAL] Could not open config file. Using default visual values.\n");
        return;
    }

    char line[100];
    char key[50];
    int value;

    while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%49[^=]=%d", key, &value) == 2) {
            if (strcmp(key, "teamA_members") == 0) config.teamA_members = value;
            else if (strcmp(key, "teamB_members") == 0) config.teamB_members = value;
            else if (strcmp(key, "pieces_count") == 0) config.pieces_count = value;
            else if (strcmp(key, "wins_required") == 0) config.wins_required = value;
            else if (strcmp(key, "min_delay_ms") == 0) config.min_delay_ms = value;
            else if (strcmp(key, "max_delay_ms") == 0) config.max_delay_ms = value;
            else if (strcmp(key, "delay_increase_ms") == 0) {
                config.delay_increase_ms = value;
                config.tiredness_increment_ms = value;
            }
            else if (strcmp(key, "tiredness_increment_ms") == 0) {
                config.tiredness_increment_ms = value;
                config.delay_increase_ms = value;
            }
            else if (strcmp(key, "max_tired_delay_ms") == 0) config.max_tired_delay_ms = value;
        }
    }

    fclose(file);
}

static int team_members(int team) {
    return team == TEAM_A ? config.teamA_members : config.teamB_members;
}

static float member_x(int team, int member) {
    int members = team_members(team);
    if (members < 2) {
        return 20.0f;
    }

    if (member < 0) {
        member = 0;
    }
    if (member >= members) {
        member = members - 1;
    }

    return 20.0f + (58.0f * (float)member) / (float)(members - 1);
}

static float team_y(int team) {
    return team == TEAM_A ? 63.0f : 34.0f;
}

static void set_team_color(int team) {
    if (team == TEAM_A) {
        glColor3f(0.12f, 0.36f, 0.78f);
    } else {
        glColor3f(0.72f, 0.18f, 0.18f);
    }
}

static void draw_text(float x, float y, const char *text) {
    glRasterPos2f(x, y);
    for (int i = 0; text[i] != '\0'; i++) {
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_18, text[i]);
    }
}

static void draw_centered_text(float y, const char *text) {
    int width = glutBitmapLength(GLUT_BITMAP_HELVETICA_18, (const unsigned char *)text);
    float x = 50.0f - ((float)width / 2.0f) / 10.0f;
    if (x < 2.0f) {
        x = 2.0f;
    }
    draw_text(x, y, text);
}

static void draw_small_text(float x, float y, const char *text) {
    glRasterPos2f(x, y);
    for (int i = 0; text[i] != '\0'; i++) {
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_12, text[i]);
    }
}

static void draw_rectangle(float x1, float y1, float x2, float y2) {
    glBegin(GL_QUADS);
    glVertex2f(x1, y1);
    glVertex2f(x2, y1);
    glVertex2f(x2, y2);
    glVertex2f(x1, y2);
    glEnd();
}

static void draw_outline_rectangle(float x1, float y1, float x2, float y2) {
    glBegin(GL_LINE_LOOP);
    glVertex2f(x1, y1);
    glVertex2f(x2, y1);
    glVertex2f(x2, y2);
    glVertex2f(x1, y2);
    glEnd();
}

static void draw_circle(float cx, float cy, float radius) {
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    for (int i = 0; i <= 44; i++) {
        float angle = 2.0f * 3.1415926f * (float)i / 44.0f;
        glVertex2f(cx + cosf(angle) * radius, cy + sinf(angle) * radius);
    }
    glEnd();
}

static void draw_triangle(float x1, float y1, float x2, float y2, float x3, float y3) {
    glBegin(GL_TRIANGLES);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glVertex2f(x3, y3);
    glEnd();
}

static void draw_line(float x1, float y1, float x2, float y2) {
    glBegin(GL_LINES);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glEnd();
}

static void draw_check(float cx, float cy) {
    glLineWidth(3.0f);
    glBegin(GL_LINES);
    glVertex2f(cx - 2.0f, cy);
    glVertex2f(cx - 0.6f, cy - 1.6f);
    glVertex2f(cx - 0.6f, cy - 1.6f);
    glVertex2f(cx + 2.2f, cy + 2.0f);
    glEnd();
    glLineWidth(1.0f);
}

static void draw_x_mark(float cx, float cy) {
    glLineWidth(3.0f);
    draw_line(cx - 2.0f, cy - 2.0f, cx + 2.0f, cy + 2.0f);
    draw_line(cx - 2.0f, cy + 2.0f, cx + 2.0f, cy - 2.0f);
    glLineWidth(1.0f);
}

static void draw_progress_bar(float x, float y, float width, float height, int placed, int total, int team) {
    float ratio = 0.0f;
    if (total > 0) {
        ratio = (float)placed / (float)total;
        if (ratio > 1.0f) ratio = 1.0f;
    }

    glColor3f(0.82f, 0.84f, 0.86f);
    draw_rectangle(x, y, x + width, y + height);
    set_team_color(team);
    draw_rectangle(x, y, x + width * ratio, y + height);
    glColor3f(0.12f, 0.12f, 0.12f);
    draw_outline_rectangle(x, y, x + width, y + height);
}

static void draw_furniture(float x, float y, int team, const char *status, int serial) {
    if (strcmp(status, "ACCEPTED") == 0) {
        glColor3f(0.10f, 0.62f, 0.22f);
    } else if (strcmp(status, "REJECTED") == 0 ||
               strcmp(status, "RETURNED_TO_SOURCE") == 0 ||
               strcmp(status, "RETURNING") == 0) {
        glColor3f(0.80f, 0.12f, 0.10f);
    } else if (strcmp(status, "MOVING") == 0) {
        glColor3f(0.95f, 0.58f, 0.12f);
    } else {
        set_team_color(team);
    }

    draw_rectangle(x - 1.8f, y - 1.3f, x + 1.8f, y + 1.3f);
    draw_rectangle(x - 1.3f, y - 2.5f, x - 0.6f, y - 1.3f);
    draw_rectangle(x + 0.6f, y - 2.5f, x + 1.3f, y - 1.3f);

    glColor3f(0.06f, 0.06f, 0.06f);
    draw_outline_rectangle(x - 1.8f, y - 1.3f, x + 1.8f, y + 1.3f);

    if (serial >= 0) {
        char label[16];
        snprintf(label, sizeof(label), "%d", serial);
        draw_small_text(x - 1.2f, y - 0.45f, label);
    }
}

static void draw_house(float x, float y, int team, int placed, int flash_status, float flash_time) {
    (void)team;

    glColor3f(0.93f, 0.95f, 0.97f);
    draw_rectangle(x - 5.0f, y - 4.8f, x + 5.0f, y + 4.8f);

    glColor3f(0.74f, 0.20f, 0.18f);
    draw_triangle(x - 6.0f, y + 4.8f, x + 6.0f, y + 4.8f, x, y + 10.5f);

    glColor3f(0.20f, 0.32f, 0.45f);
    draw_rectangle(x - 1.4f, y - 4.8f, x + 1.4f, y - 0.8f);
    draw_outline_rectangle(x - 5.0f, y - 4.8f, x + 5.0f, y + 4.8f);

    int visible_blocks = placed < 10 ? placed : 10;
    for (int i = 0; i < visible_blocks; i++) {
        float bx = x - 4.2f + (float)(i % 5) * 1.7f;
        float by = y - 3.8f + (float)(i / 5) * 1.4f;
        glColor3f(0.18f, 0.65f, 0.32f);
        draw_rectangle(bx, by, bx + 1.2f, by + 0.8f);
    }

    if (flash_time > 0.0f && flash_status == 1) {
        glColor3f(0.0f, 0.62f, 0.18f);
        draw_check(x, y + 12.0f);
    } else if (flash_time > 0.0f && flash_status == 2) {
        glColor3f(0.86f, 0.10f, 0.08f);
        draw_x_mark(x, y + 12.0f);
    }
}

static void draw_pile(float x, float y, int team) {
    set_team_color(team);
    draw_rectangle(x - 3.8f, y - 3.8f, x + 0.2f, y - 1.2f);
    draw_rectangle(x - 1.2f, y - 2.0f, x + 2.8f, y + 0.8f);
    glColor3f(0.20f, 0.20f, 0.20f);
    draw_outline_rectangle(x - 3.8f, y - 3.8f, x + 0.2f, y - 1.2f);
    draw_outline_rectangle(x - 1.2f, y - 2.0f, x + 2.8f, y + 0.8f);
    draw_small_text(x - 4.0f, y - 6.3f, "Pile");
}

static int queue_empty(const EventQueue *queue) {
    return queue->head == queue->tail;
}

static void enqueue_event(int team, const VisualEvent *event) {
    EventQueue *queue = &teams[team].queue;
    int next = (queue->tail + 1) % MAX_QUEUE;

    if (next == queue->head) {
        queue->head = (queue->head + 1) % MAX_QUEUE;
    }

    queue->items[queue->tail] = *event;
    queue->tail = next;
}

static int dequeue_event(int team, VisualEvent *event) {
    EventQueue *queue = &teams[team].queue;
    if (queue_empty(queue)) {
        return 0;
    }

    *event = queue->items[queue->head];
    queue->head = (queue->head + 1) % MAX_QUEUE;
    return 1;
}

static float event_duration(const VisualEvent *event) {
    if (strcmp(event->status, "ACCEPTED") == 0 ||
        strcmp(event->status, "REJECTED") == 0 ||
        strcmp(event->status, "ROUND_WIN") == 0 ||
        strcmp(event->status, "GAME_WIN") == 0) {
        return 0.55f;
    }

    return 0.34f;
}

static void begin_event(int team, const VisualEvent *event) {
    TeamVisual *visual = &teams[team];

    visual->active = *event;
    visual->has_active = 1;
    visual->progress = 0.0f;
    visual->duration = event_duration(event);

    if (event->serial >= 0) {
        visual->active_serial = event->serial;
    }
    if (event->from_member >= 0) {
        visual->active_member = event->from_member;
    }
    if (event->placed_count >= 0) {
        visual->placed_count = event->placed_count;
    }
    visual->last_base_delay_ms = event->base_delay_ms;
    visual->last_tiredness_ms = event->tiredness_ms;
    visual->last_effective_delay_ms = event->effective_delay_ms;

    if (strcmp(event->status, "MOVING") == 0 &&
        strcmp(event->direction, "FORWARD") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Moving Forward");
    } else if (strcmp(event->status, "MOVING") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Returning");
    } else if (strcmp(event->status, "ACCEPTED") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Accepted");
        visual->flash_status = 1;
        visual->flash_time = 0.9f;
    } else if (strcmp(event->status, "REJECTED") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Rejected");
        visual->flash_status = 2;
        visual->flash_time = 0.9f;
    } else if (strcmp(event->status, "RETURNED_TO_SOURCE") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Returning");
    } else if (strcmp(event->status, "ROUND_WIN") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Round Winner");
    } else if (strcmp(event->status, "GAME_WIN") == 0) {
        snprintf(visual->state, sizeof(visual->state), "Game Winner");
    } else {
        snprintf(visual->state, sizeof(visual->state), "Waiting");
    }

    snprintf(visual->detail, sizeof(visual->detail), "%s", event->message);
}

static void finish_event(int team) {
    TeamVisual *visual = &teams[team];
    VisualEvent *event = &visual->active;

    if (strcmp(event->status, "ACCEPTED") == 0) {
        visual->active_serial = -1;
        visual->active_member = -1;
    } else if (strcmp(event->status, "RETURNED_TO_SOURCE") == 0) {
        visual->active_serial = -1;
        visual->active_member = 0;
        snprintf(visual->state, sizeof(visual->state), "Waiting");
        snprintf(visual->detail, sizeof(visual->detail), "Piece returned to pile");
    } else if (event->serial >= 0) {
        visual->active_serial = event->serial;
        visual->active_member = event->to_member;
        snprintf(visual->state, sizeof(visual->state), "Waiting");

        if (event->effective_delay_ms >= 0) {
            snprintf(visual->detail, sizeof(visual->detail),
                     "Member %d is tired / waiting, delay = %d ms",
                     visual->active_member,
                     event->effective_delay_ms);
        }
    }

    visual->has_active = 0;
}

static void update_animations(float dt) {
    for (int team = 0; team < TEAMS_COUNT; team++) {
        TeamVisual *visual = &teams[team];

        if (visual->flash_time > 0.0f) {
            visual->flash_time -= dt;
            if (visual->flash_time <= 0.0f) {
                visual->flash_time = 0.0f;
                visual->flash_status = 0;
            }
        }

        if (!visual->has_active) {
            VisualEvent next_event;
            if (dequeue_event(team, &next_event)) {
                begin_event(team, &next_event);
            }
        }

        if (visual->has_active) {
            visual->progress += dt / visual->duration;
            if (visual->progress >= 1.0f) {
                visual->progress = 1.0f;
                finish_event(team);
            }
        }
    }
}

static void score_round_once(int round_number, int team) {
    if (round_number > last_scored_round) {
        if (team == TEAM_A) {
            score_a++;
        } else {
            score_b++;
        }
        last_scored_round = round_number;
    }
}

static void apply_immediate_event(const VisualEvent *event) {
    TeamVisual *visual = &teams[event->team];

    current_round = event->round;
    if (event->effective_delay_ms >= 0) {
        snprintf(last_event, sizeof(last_event),
                 "Team %c: %s | member %d %s delay=%dms tiredness=%dms",
                 event->team_char,
                 event->message,
                 event->from_member,
                 event->direction,
                 event->effective_delay_ms,
                 event->tiredness_ms);
    } else {
        snprintf(last_event, sizeof(last_event), "Team %c: %s",
                 event->team_char, event->message);
    }

    if (strcmp(event->status, "WAITING") == 0) {
        visual->queue.head = 0;
        visual->queue.tail = 0;
        visual->has_active = 0;
        visual->active_serial = -1;
        visual->active_member = -1;
        visual->placed_count = 0;
        visual->last_base_delay_ms = -1;
        visual->last_tiredness_ms = -1;
        visual->last_effective_delay_ms = -1;
        visual->flash_status = 0;
        visual->flash_time = 0.0f;
        snprintf(visual->state, sizeof(visual->state), "Waiting");
        snprintf(visual->detail, sizeof(visual->detail), "%s", event->message);
        return;
    }

    if (strcmp(event->status, "ROUND_WIN") == 0) {
        score_round_once(event->round, event->team);
        current_round = event->round + 1;
        visual->placed_count = config.pieces_count;
        snprintf(visual->state, sizeof(visual->state), "Round Winner");
        snprintf(visual->detail, sizeof(visual->detail), "%s", event->message);
        return;
    }

    if (strcmp(event->status, "GAME_WIN") == 0) {
        final_winner = event->team;
        snprintf(visual->state, sizeof(visual->state), "Game Winner");
        snprintf(visual->detail, sizeof(visual->detail), "%s", event->message);
    }
}

static int parse_visual_event(const char *line, VisualEvent *event) {
    char team_char;
    char direction[16] = "";
    char status[24] = "";
    char message[128] = "";
    int parsed = sscanf(line,
                        "VIS|%d|%c|%d|%d|%d|%15[^|]|%23[^|]|%d|%d|%d|%d|%127[^\n]",
                        &event->round,
                        &team_char,
                        &event->serial,
                        &event->from_member,
                        &event->to_member,
                        direction,
                        status,
                        &event->placed_count,
                        &event->base_delay_ms,
                        &event->tiredness_ms,
                        &event->effective_delay_ms,
                        message);

    if (parsed < 11) {
        parsed = sscanf(line,
                        "VIS|%d|%c|%d|%d|%d|%15[^|]|%23[^|]|%d|%127[^\n]",
                        &event->round,
                        &team_char,
                        &event->serial,
                        &event->from_member,
                        &event->to_member,
                        direction,
                        status,
                        &event->placed_count,
                        message);

        if (parsed < 8) {
            return 0;
        }

        event->base_delay_ms = -1;
        event->tiredness_ms = -1;
        event->effective_delay_ms = -1;
    }

    event->team_char = team_char;
    event->team = team_char == 'A' ? TEAM_A : TEAM_B;
    snprintf(event->direction, sizeof(event->direction), "%s", direction);
    snprintf(event->status, sizeof(event->status), "%s", status);
    if (parsed == 12 || parsed == 9) {
        snprintf(event->message, sizeof(event->message), "%s", message);
    } else {
        snprintf(event->message, sizeof(event->message), "%s", status);
    }

    return event->team == TEAM_A || event->team == TEAM_B;
}

static void parse_fifo_line(const char *line) {
    VisualEvent event;
    char team;
    int round_number;

    if (parse_visual_event(line, &event)) {
        apply_immediate_event(&event);
        if (strcmp(event.status, "WAITING") != 0 &&
            strcmp(event.status, "ROUND_WIN") != 0 &&
            strcmp(event.status, "GAME_WIN") != 0) {
            enqueue_event(event.team, &event);
        }
        return;
    }

    if (sscanf(line, "Round %d Winner: Team %c", &round_number, &team) == 2) {
        int team_id = team == 'A' ? TEAM_A : TEAM_B;
        score_round_once(round_number, team_id);
        current_round = round_number + 1;
        snprintf(last_event, sizeof(last_event), "%s", line);
        return;
    }

    if (sscanf(line, "Final Winner: Team %c", &team) == 1) {
        final_winner = team == 'A' ? TEAM_A : TEAM_B;
        snprintf(last_event, sizeof(last_event), "%s", line);
        return;
    }

    snprintf(last_event, sizeof(last_event), "%s", line);
}

static void process_pending_fifo_lines(void) {
    while (1) {
        char *newline = memchr(fifo_pending, '\n', fifo_pending_len);
        if (newline == NULL) {
            break;
        }

        size_t line_len = (size_t)(newline - fifo_pending);
        char line[512];
        if (line_len >= sizeof(line)) {
            line_len = sizeof(line) - 1;
        }

        memcpy(line, fifo_pending, line_len);
        line[line_len] = '\0';
        parse_fifo_line(line);

        size_t consumed = (size_t)(newline - fifo_pending) + 1;
        memmove(fifo_pending, fifo_pending + consumed, fifo_pending_len - consumed);
        fifo_pending_len -= consumed;
    }
}

static void poll_fifo(void) {
    if (fifo_fd == -1) {
        mkfifo(FIFO_PATH, 0666);
        fifo_fd = open(FIFO_PATH, O_RDONLY | O_NONBLOCK);
    }

    if (fifo_fd == -1) {
        return;
    }

    while (1) {
        char buffer[1024];
        ssize_t n = read(fifo_fd, buffer, sizeof(buffer));

        if (n > 0) {
            if (fifo_pending_len + (size_t)n >= sizeof(fifo_pending)) {
                fifo_pending_len = 0;
            }

            memcpy(fifo_pending + fifo_pending_len, buffer, (size_t)n);
            fifo_pending_len += (size_t)n;
            process_pending_fifo_lines();
            continue;
        }

        if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;
        }

        if (n == -1 && errno == EINTR) {
            continue;
        }

        break;
    }
}

static void draw_team_track(int team) {
    int members = team_members(team);
    float y = team_y(team);
    char text[160];
    char delay_text[160];
    char label[24];

    set_team_color(team);
    snprintf(label, sizeof(label), "Team %c", team == TEAM_A ? 'A' : 'B');
    draw_text(4.0f, y + 9.0f, label);

    glColor3f(0.68f, 0.70f, 0.74f);
    glLineWidth(2.0f);
    draw_line(member_x(team, 0), y, member_x(team, members - 1), y);
    glLineWidth(1.0f);

    for (int i = 0; i < members; i++) {
        float x = member_x(team, i);

        if (i == 0) {
            glColor3f(0.34f, 0.52f, 0.82f);
        } else if (i == members - 1) {
            glColor3f(0.24f, 0.64f, 0.34f);
        } else {
            glColor3f(0.93f, 0.68f, 0.22f);
        }

        if (teams[team].active_member == i && teams[team].last_tiredness_ms > 0) {
            float darken = (float)teams[team].last_tiredness_ms /
                           (float)(config.max_tired_delay_ms > 0 ? config.max_tired_delay_ms : 1);
            if (darken > 0.45f) {
                darken = 0.45f;
            }
            glColor3f(0.35f - darken * 0.25f,
                      0.35f - darken * 0.20f,
                      0.35f - darken * 0.15f);
        }

        draw_circle(x, y, 3.0f);
        glColor3f(0.04f, 0.04f, 0.04f);
        snprintf(label, sizeof(label), "%d", i);
        draw_small_text(x - 0.8f, y - 0.5f, label);
    }

    draw_pile(12.0f, y, team);
    draw_house(90.0f, y, team, teams[team].placed_count,
               teams[team].flash_status, teams[team].flash_time);

    draw_progress_bar(18.0f, y - 11.0f, 62.0f, 1.6f,
                      teams[team].placed_count, config.pieces_count, team);

    snprintf(text, sizeof(text),
             "Placed: %d/%d   Active serial: %s   State: %s",
             teams[team].placed_count,
             config.pieces_count,
             teams[team].active_serial >= 0 ? " " : "-",
             teams[team].state);

    if (teams[team].active_serial >= 0) {
        char serial_text[24];
        snprintf(serial_text, sizeof(serial_text), "%d", teams[team].active_serial);
        snprintf(text, sizeof(text),
                 "Placed: %d/%d   Active serial: %s   State: %s",
                 teams[team].placed_count,
                 config.pieces_count,
                 serial_text,
                 teams[team].state);
    }

    glColor3f(0.08f, 0.08f, 0.08f);
    draw_small_text(18.0f, y - 15.0f, text);

    if (teams[team].last_effective_delay_ms >= 0) {
        snprintf(delay_text, sizeof(delay_text),
                 "Member %d delay: base=%dms tiredness=%dms effective=%dms",
                 teams[team].active_member,
                 teams[team].last_base_delay_ms,
                 teams[team].last_tiredness_ms,
                 teams[team].last_effective_delay_ms);
        draw_small_text(18.0f, y - 18.5f, delay_text);
        draw_small_text(18.0f, y - 22.0f, teams[team].detail);
    } else {
        draw_small_text(18.0f, y - 18.5f, teams[team].detail);
    }
}

static void draw_active_piece(int team) {
    TeamVisual *visual = &teams[team];
    if (!visual->has_active) {
        if (visual->active_serial >= 0 && visual->active_member >= 0) {
            float x = member_x(team, visual->active_member);
            float y = team_y(team) + 5.5f;

            if (visual->active_member == team_members(team) - 1 &&
                strcmp(visual->state, "Rejected") == 0) {
                x = 90.0f;
                y = team_y(team) + 6.0f;
            }

            draw_furniture(x, y, team, "WAITING", visual->active_serial);
        }
        return;
    }

    VisualEvent *event = &visual->active;
    if (strcmp(event->status, "ROUND_WIN") == 0 ||
        strcmp(event->status, "GAME_WIN") == 0 ||
        strcmp(event->status, "WAITING") == 0) {
        return;
    }

    float from_x = member_x(team, event->from_member);
    float to_x = member_x(team, event->to_member);
    float y = team_y(team) + 5.5f;
    float t = visual->progress;
    float x = from_x + (to_x - from_x) * t;

    if (strcmp(event->status, "ACCEPTED") == 0 ||
        strcmp(event->status, "REJECTED") == 0) {
        x = 90.0f;
        y = team_y(team) + 6.0f;
    }

    if (strcmp(event->status, "MOVING") == 0 &&
        strcmp(event->direction, "RETURNING") == 0) {
        draw_furniture(x, y, team, "RETURNING", event->serial);
    } else {
        draw_furniture(x, y, team, event->status, event->serial);
    }
}

static void draw_header(void) {
    char text[256];

    glColor3f(0.05f, 0.07f, 0.10f);
    draw_text(24.0f, 94.0f, "Home Furnishing Competition");

    snprintf(text, sizeof(text),
             "Round: %d     Wins required: %d     Score A: %d     Score B: %d",
             current_round, config.wins_required, score_a, score_b);
    draw_small_text(22.0f, 89.5f, text);
}

static void display(void) {
    char text[320];

    glClear(GL_COLOR_BUFFER_BIT);

    draw_header();
    draw_team_track(TEAM_A);
    draw_team_track(TEAM_B);
    draw_active_piece(TEAM_A);
    draw_active_piece(TEAM_B);

    glColor3f(0.08f, 0.08f, 0.08f);
    snprintf(text, sizeof(text), "Last event: %s", last_event);
    draw_small_text(5.0f, 9.5f, text);

    if (final_winner != -1) {
        glColor3f(0.08f, 0.48f, 0.18f);
        snprintf(text, sizeof(text), "FINAL WINNER: TEAM %c", final_winner == TEAM_A ? 'A' : 'B');
        draw_centered_text(3.8f, text);
    }

    glutSwapBuffers();
}

static void timer(int value) {
    (void)value;

    poll_fifo();
    update_animations(0.033f);
    glutPostRedisplay();
    glutTimerFunc(33, timer, 0);
}

static void reshape(int width, int height) {
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluOrtho2D(0.0, 100.0, 0.0, 100.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void init_visual_state(void) {
    for (int team = 0; team < TEAMS_COUNT; team++) {
        teams[team].queue.head = 0;
        teams[team].queue.tail = 0;
        teams[team].has_active = 0;
        teams[team].progress = 0.0f;
        teams[team].duration = 0.34f;
        teams[team].active_serial = -1;
        teams[team].active_member = -1;
        teams[team].placed_count = 0;
        teams[team].last_base_delay_ms = -1;
        teams[team].last_tiredness_ms = -1;
        teams[team].last_effective_delay_ms = -1;
        teams[team].flash_status = 0;
        teams[team].flash_time = 0.0f;
        snprintf(teams[team].state, sizeof(teams[team].state), "Waiting");
        snprintf(teams[team].detail, sizeof(teams[team].detail),
                 "Waiting for Team %c events", team == TEAM_A ? 'A' : 'B');
    }
}

int main(int argc, char **argv) {
    if (argc >= 2) {
        load_config(argv[1]);
    }

    init_visual_state();

    mkfifo(FIFO_PATH, 0666);
    fifo_fd = open(FIFO_PATH, O_RDONLY | O_NONBLOCK);

    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB);
    glutInitWindowSize(1000, 650);
    glutCreateWindow("Furnishing Competition Visualizer");

    glClearColor(0.96f, 0.97f, 0.98f, 1.0f);

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutTimerFunc(33, timer, 0);
    glutMainLoop();

    if (fifo_fd != -1) close(fifo_fd);
    return 0;
}
