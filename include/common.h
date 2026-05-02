#ifndef COMMON_H
#define COMMON_H
/* 
 This file contains definitions common to all project files
 Any constant or struct we need in more than one file should be placed here.
*/

// Team A is represented by 0, Team B by 1
#define TEAM_A 0 
#define TEAM_B 1

// Directions for piece movement
#define FORWARD 1 // from source to destination (Sink)
#define BACKWARD -1 // from destination back to source

#define FAILED 0 // indicates the piece is not in the correct order
#define SUCCESS 1 // indicates the piece is in the correct order

// Message types for communication between processes
#define MSG_PIECE 1 // indicates a message about a piece being moved
#define MSG_STOP 2 // indicates a message to stop the process (end of round)

#define MAX_TEAM_MEMBERS 100
#define MAX_PIECES 100000


typedef struct {
    int teamA_members; // number of members in Team A
    int teamB_members; // number of members in Team B
    int pieces_count; // total number of pieces to be moved
    int wins_required; // number of wins required to win the game
    int min_delay_ms; // minimum delay in milliseconds for processing a piece
    int max_delay_ms; // maximum delay in milliseconds for processing a piece
    int delay_increase_ms; // Increase in fatigue over time
    int tiredness_increment_ms; // fatigue added after each member handles furniture
    int max_tired_delay_ms; // cap for delay after tiredness is added
} Config;



/*
    Message:
    هذا الـ struct يمثل الرسالة التي تنتقل بين الـ processes عبر pipes.
    الرسالة ممكن تكون قطعة أثاث أو أمر توقف.
*/


typedef struct {
    int type;       // MSG_PIECE or MSG_STOP
    int piece_id; // serial number assigned to the furniture piece
    int physical_id; // physical piece selected from the pile
    int direction; // FORWARD or BACKWARD
    int team_id; // number of the team (TEAM_A or TEAM_B)
    int round; // current round number
    int status;     // SUCCESS or FAILED
} Message;

#endif
