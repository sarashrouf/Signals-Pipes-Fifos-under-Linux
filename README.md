# Home Furnishing Simulation using Processes, Pipes & Signals

## Project Overview

This project simulates a competitive home furnishing game between two teams using Linux system programming concepts including:

- Processes (`fork`)
- Pipes for forward and backward communication
- FIFO / named pipe for visualizer events
- Signals (`SIGTERM`, `SIGUSR1`, `SIGUSR2`)
- Configuration files
- Inter-process synchronization
- OpenGL visualization

Each team works in parallel to furnish its house by sending furniture pieces through a chain of team members/processes. The first team to correctly place all furniture pieces in order wins the round.

---

## How the System Works

### Team Structure

Each team consists of multiple members/processes:

- **Source Member (member 0):**
  - Located next to the furniture pile
  - Randomly selects furniture pieces
  - Sends pieces through the team pipeline
  - Tracks placed pieces
  - Handles failed/rejected pieces

- **Middle Members:**
  - Receive furniture from the previous member
  - Pause using delay/fatigue logic
  - Forward furniture to the next member
  - Return rejected pieces backward when needed

- **Sink Member (last member):**
  - Located near the team house
  - Validates the furniture order
  - Accepts only the expected piece
  - Rejects pieces that arrive in the wrong order

---

## Flow of Furniture Pieces

```txt
Source → Member → Member → ... → Sink / House
  ↑                                      ↓
  ← ← ← Rejected piece returns backward ←
```

The furniture piece moves step by step from one member to the next. If the piece is rejected at the sink, it returns in reverse order from member to member until it reaches the source again.

---

## Furniture Placement Logic

- Furniture pieces are numbered from `1` to `N`.
- The sink expects pieces in ascending order.
- If the correct piece arrives:
  - The piece is accepted.
  - It is placed permanently in the house.
  - The expected piece number increases.
- If an incorrect piece arrives:
  - The piece is rejected.
  - It returns backward to the source.
  - The source must not immediately select that same failed piece again until a different piece is successfully placed.

---

## Fatigue & Delay System

To simulate realistic team performance:

- Each member pauses before acting.
- The pause is random and bounded by user-defined values.
- The pause increases gradually as members become tired.

Configurable parameters:

- `min_delay_ms`
- `max_delay_ms`
- `delay_increase_ms`

The general behavior is:

```txt
base_delay = random value between min_delay_ms and max_delay_ms
effective_delay = base_delay + member_tiredness
member_tiredness += delay_increase_ms
```

This creates dynamic race conditions between teams and makes the simulation closer to the project requirements.

---

## Round Logic

- Both teams compete simultaneously.
- Team processes run in parallel.
- The first team to correctly place all furniture pieces wins the round.
- The round winner is sent to the parent process using a result pipe.
- The losing team is terminated using `SIGTERM`.
- The next round starts after resetting the needed round state.

---

## Game Logic

- The game runs across multiple rounds.
- Scores are updated after each round.
- A full reset occurs between rounds:
  - Furniture is returned to the source pile.
  - Sink expected piece is reset.
  - New round state is prepared.
- The game ends when one team reaches:

```txt
wins_required
```

---

## Process Communication

### FIFO Communication

A FIFO named `/tmp/furnishing_fifo` is used to send external event messages to the OpenGL visualizer.

It reports events such as:

- Forward furniture movement
- Rejected furniture movement
- Reverse movement from member to member
- Accepted pieces
- Round winners
- Final winner
- Delay and tiredness information

The FIFO allows the simulation and the visualizer to run as separate processes.

### Pipes Used

#### Forward Pipes

Forward pipes pass furniture from the source toward the sink:

```txt
source/member 0 → member 1 → member 2 → ... → sink
```

#### Backward Pipes

Backward pipes return results or rejected furniture from the sink back toward the source:

```txt
sink → previous member → ... → member 1 → source/member 0
```

---

## Signal Handling

### Signals Used

- `SIGTERM` → clean process termination
- `SIGUSR1` → start of a new round
- `SIGUSR2` → round reset synchronization

Signals are used for:

- Clean process shutdown
- Stopping the losing team after a round ends
- Preventing orphan processes
- Supporting round synchronization

---

## Safety Features Implemented

### Safe IPC Functions

Custom wrappers:

- `safe_read()`
- `safe_write()`

Purpose:

- Prevent partial reads/writes
- Improve IPC reliability
- Make communication between processes safer

### Pipe Cleanup

Unused pipe ends are closed in each process to prevent:

- Deadlocks
- Resource leaks
- Hanging reads

---

## Project Structure

```txt
furnishing_project/
│
├── src/
│   ├── main.c
│   ├── team.c
│   ├── ipc.c
│   └── graphics.c
│
├── include/
│   ├── common.h
│   ├── team.h
│   └── ipc.h
│
├── config/
│   └── config.txt
│
├── Makefile
└── README.md
```

---

## Configuration File Example

```txt
teamA_members=4
teamB_members=4
pieces_count=10
wins_required=2
min_delay_ms=100
max_delay_ms=500
delay_increase_ms=20
```

Notes:

- `teamA_members` and `teamB_members` should normally be the same to match the project description.
- `pieces_count` controls how many furniture pieces each team must place correctly.
- `wins_required` controls how many rounds a team must win to win the whole competition.
- `min_delay_ms` and `max_delay_ms` control the random delay range.
- `delay_increase_ms` controls how much tiredness increases after members handle furniture.

---
## OpenMP Usage

OpenMP was used to parallelize safe initialization/reset loops, such as resetting the `placed` and `blocked` arrays for furniture pieces.

These loops are safe to parallelize because each iteration writes to a different array index, so there is no shared-index conflict.

OpenMP is enabled only for larger inputs using:

```c
#pragma omp parallel for if(pieces_count > 1000)

--- 

## How to Compile & Run

### 1. Compile the project

From the project folder, run:

```bash
make
```

If needed, clean old compiled files first:

```bash
make clean
make
```

### 2. Run with graphics

Open two terminals in the project folder.

#### Terminal 1: Run the OpenGL visualizer

```bash
./furnishing_visual config/config.txt
```

It is better to start the visualizer before starting the simulation so the graphics window can receive FIFO events from the beginning.

#### Terminal 2: Run the simulation

```bash
./furnishing config/config.txt
```

The simulation still runs in the terminal, while the OpenGL window shows the visual monitor for the competition.


### 3. If OpenGL/GLUT libraries are missing

On Ubuntu 24.04, install them using:

```bash
sudo apt update
sudo apt install libgl1-mesa-dev libglu1-mesa-dev libglut-dev mesa-utils
```

---

## OpenGL Visualization

This project includes an OpenGL monitor called `furnishing_visual`.

It reads messages from the FIFO `/tmp/furnishing_fifo` and displays:

- Team A and Team B member chains
- Source pile and house/sink location
- Furniture moving forward from member to member
- Rejected furniture returning backward from member to member
- Accepted/rejected status indicators
- Round number
- Score for both teams
- Pieces placed by each team
- Delay and tiredness information
- Last received FIFO event
- Round winner and final winner

The graphics are intentionally simple, but they are designed to show the project logic clearly.

---

## Features Implemented So Far

### Core System

- Configuration file parsing
- Multi-process team creation
- Team A vs Team B parallel execution
- Forward and backward pipes
- Source member logic
- Middle member forwarding
- Sink validation logic
- Rejected piece return logic
- Multi-round competition
- Score tracking
- Final winner detection

### IPC & Stability Improvements

- `safe_read()` / `safe_write()`
- Pipe descriptor cleanup
- Deadlock prevention
- SIGTERM clean termination
- FIFO event communication
- Non-blocking FIFO writer
- Fatigue delay system
- Stable round reset
- Full debugging and execution testing

---

## Contributors Progress

### Sara's Work

- Core architecture
- Config parsing
- Main round manager
- Initial team structure
- Base competition system

### Donia's Work (IPC, Signals & FIFO)

- Implemented a complete IPC abstraction layer in `ipc.c` and `ipc.h`
- Added safe communication functions:
  - `safe_read()`
  - `safe_write()`
- Implemented FIFO support:
  - `create_fifo()`
  - `open_fifo_read()`
  - `open_fifo_write()`
  - `remove_fifo()`
- Integrated FIFO with the main process to send:
  - Round winners
  - Final winner
- Implemented signal handling system:
  - `SIGUSR1` → start round
  - `SIGUSR2` → reset round
  - `SIGTERM` → clean termination
- Added signal handlers and flags for synchronization
- Added pipe helper functions:
  - `create_pipe()`
  - `close_pipe()`
- Improved modularity by separating IPC logic from team logic
- Verified FIFO output using `/tmp/furnishing_fifo`

### Additional System Improvements

- IPC safety layer
- Team synchronization improvements
- Pipe cleanup
- Signal handling enhancements
- Runtime stability fixes
- Multi-round execution debugging

---

## Notes from Maisam

### Latest Logic Fixes Added

#### 1. FIFO Blocking Fix

The FIFO writer was originally opened using `O_WRONLY`, which can block the whole program if no external FIFO reader is running.

This was fixed by opening the FIFO writer in non-blocking mode:

```c
open(fifo_path, O_WRONLY | O_NONBLOCK);
```

This allows the simulation to continue normally even if no terminal, visualizer, or external process is currently reading from `/tmp/furnishing_fifo`.

#### 2. Failed Furniture Blocking Rule

The project states that if a furniture piece reaches the sink in the wrong order and returns to the source, the source should not select that same piece again until a successful movement of a different piece happens.

The old implementation used only one variable:

```c
blocked_piece
```

This only blocked the most recently failed piece. However, older failed pieces could still be selected again before any successful move, which did not fully match the project rule.

The fix was to replace the single `blocked_piece` variable with an array:

```c
blocked[piece]
```

Now, every failed piece is marked as blocked. After any successful piece placement, all blocked pieces are cleared, allowing them to be selected again.

#### 3. Warning Cleanup

The function:

```c
handle_sigterm(int sig)
```

receives a signal number but does not use it directly. To remove the compiler warning and keep the code clean, this line was added:

```c
(void)sig;
```

### Graphics / Visualizer Work

The OpenGL visualizer was improved to better match the project description.

The visualizer now shows the competition behavior more clearly, including:

- Two teams competing side by side
- Team members displayed in order
- Furniture pieces moving from member to member
- Pieces moving forward from the source member to the sink/house
- Rejected pieces returning backward from the sink to the source
- Accepted and rejected piece status
- House visualization
- Round/game winner information
- Current simulation events and progress

The visualizer receives event messages from the simulation through the FIFO and updates the graphics based on these events.

### Delay and Tiredness Implementation

The project requires each team member to pause for a random amount of time while moving furniture. The delay must be bounded by a user-defined range, and the delay should increase over time because members become tired.

The config file includes values such as:

```txt
min_delay_ms=100
max_delay_ms=500
delay_increase_ms=20
```

The delay behavior works as follows:

1. A random base delay is selected between `min_delay_ms` and `max_delay_ms`.
2. Each member has a tiredness value.
3. The effective delay is calculated using the random delay plus the current tiredness.
4. After a member handles or passes a furniture piece, that member's tiredness increases by `delay_increase_ms`.

This makes the simulation more realistic because members gradually slow down as they continue moving furniture.

### Reverse Movement Logging

Additional log messages were added to make the rejected furniture behavior clearer.

When a piece is rejected and returns backward, the program now prints messages showing the piece moving from member to member in reverse order.

This helps prove that the rejected piece is not simply disappearing or jumping back to the source. It is actually returning step by step through the team members, as required by the project.

Example behavior:

```txt
Team A: rejected piece 4 returning from member 3 to member 2
Team A: rejected piece 4 returning from member 2 to member 1
Team A: rejected piece 4 returning from member 1 to member 0
```

### Summary of Maisam's Added Work

The latest added work includes:

- Improved OpenGL graphics for the furnishing competition
- FIFO-based visualizer communication
- Non-blocking FIFO writer fix
- Delay and tiredness behavior for team members
- Step-by-step reverse movement for rejected furniture pieces
- Better logging for forward movement, rejected movement, return movement, and tiredness
- Correct blocking logic for failed furniture pieces
- Small compiler warning cleanup

---

## Current Status

### Completed

- Full simulation logic
- Stable multi-round execution
- Process synchronization
- Safe communication
- Configurable gameplay
- OpenGL visualization
- FIFO event monitoring
- Tiredness and delay behavior
- Reverse movement logging

### Potential Future Enhancements

- More detailed furniture shapes in OpenGL
- More advanced performance analytics
- Extra visual effects for the final winner

---

## Educational Concepts Covered

This project demonstrates:

- Linux process management
- Inter-process communication (IPC)
- Pipes
- FIFOs / named pipes
- Signals
- Synchronization
- Resource management
- OpenGL visualization
- Parallel competition simulation
