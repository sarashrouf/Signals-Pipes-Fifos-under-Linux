````md
# Home Furnishing Simulation using Processes, Pipes & Signals

## Project Overview

This project simulates a competitive home furnishing game between two teams using Linux system programming concepts including:

- Processes (`fork`)
- Pipes (forward & backward communication)
- Signals (`SIGTERM`)
- Configuration files
- Inter-process synchronization

Each team works in parallel to furnish its house by sending furniture pieces through a chain of team members (processes).  
The first team to correctly place all furniture pieces in order wins the round.



## How the System Works

### Team Structure

Each team consists of multiple processes:

- **Source Member (First Process):**
  - Randomly selects furniture pieces
  - Sends pieces through the team pipeline
  - Tracks placed pieces
  - Retries failed pieces

- **Middle Members:**
  - Forward pieces to the next member
  - Return results backward

- **Sink Member (Last Process):**
  - Validates furniture order
  - Accepts only the expected piece
  - Returns SUCCESS / FAILED

---

## Flow of Furniture Pieces

```txt
Source → Member → Member → ... → Sink
  ↑                              ↓
  ← ← ← ← Backward Result ← ← ← ←
````

---

## Furniture Placement Logic

* Furniture pieces are numbered from `1 → N`
* Sink expects pieces in ascending order
* If the correct piece arrives:

  * `SUCCESS`
  * Piece is placed permanently
* If incorrect:

  * `FAILED`
  * Piece is returned to source for retry

---

## Fatigue & Delay System

To simulate realistic team performance:

* Each member has a delay before acting
* Delay increases gradually using fatigue
* Configurable parameters:

  * `min_delay_ms`
  * `max_delay_ms`
  * `delay_increase_ms`

This creates dynamic race conditions between teams.

---

## Round Logic

* Both teams compete simultaneously
* Team processes run in parallel
* First team to complete all furniture placement wins
* Winner is sent to the parent process using a result pipe
* Losing team is terminated using `SIGTERM`

---

## Game Logic

* Game runs across multiple rounds
* Score updates after each round
* Full reset occurs:

  * Furniture returned
  * Sink expected piece reset
* Game ends when one team reaches:

```txt
wins_required
```

---

## Process Communication
### FIFO Communication

* Used FIFO (`/tmp/furnishing_fifo`) to send external event messages
* Reports:
  * Round winners
  * Final winner
* Enables external monitoring of the system
### Pipes Used

### Forward Pipes:

* Pass furniture from source → sink

### Backward Pipes:

* Return SUCCESS / FAILED from sink → source

---

## Signal Handling

### Signals Used

* `SIGTERM` → clean process termination
* `SIGUSR1` → start of a new round
* `SIGUSR2` → round reset synchronization

Used for:

* Clean process shutdown
* Stopping losing team after round ends
* Preventing orphan processes

---

## Safety Features Implemented

### Safe IPC Functions

Custom wrappers:

* `safe_read()`
* `safe_write()`

Purpose:

* Prevent partial reads/writes
* Improve IPC reliability

---

### Pipe Cleanup

* Unused pipe ends are closed in each process
* Prevents:

  * Deadlocks
  * Resource leaks
  * Hanging reads

---

## Project Structure

```txt
furnishing_project/
│
├── src/
│   ├── main.c
│   ├── team.c
│   └── ipc.c
│
├── include/
│   ├── common.h
│   ├── team.h
│   └── ipc.h
│
├── config/
│   └── config.txt
│
└── README.md
```

---

## Configuration File Example

```txt
team_size=4
pieces_count=10
wins_required=2
min_delay_ms=100
max_delay_ms=500
delay_increase_ms=50
```

---

## How to Compile & Run

```bash
gcc src/main.c src/team.c src/ipc.c -o furnishing
./furnishing config/config.txt
```

---

## Features Implemented So Far

### Core System

* Configuration file parsing
* Multi-process team creation
* Team A vs Team B parallel execution
* Forward & backward pipes
* Source logic
* Middle member forwarding
* Sink validation logic
* Multi-round competition
* Score tracking
* Final winner detection

---

### IPC & Stability Improvements

* `safe_read()` / `safe_write()`
* Pipe descriptor cleanup
* Deadlock prevention
* SIGTERM clean termination
* Fatigue delay system
* Stable round reset
* Full debugging and execution testing

---

## Contributors Progress

### Sara's Work

* Core architecture
* Config parsing
* Main round manager
* Initial team structure
* Base competition system

### Additional System Improvements

* IPC safety layer
* Team synchronization improvements
* Pipe cleanup
* Signal handling enhancements
* Runtime stability fixes
* Multi-round execution debugging

---

## Current Status

### Completed:

* Full simulation logic
* Stable multi-round execution
* Process synchronization
* Safe communication
* Configurable gameplay

### Potential Future Enhancements:

* FIFO integration (optional)
* OpenGL visualization
* Advanced signal types (`SIGUSR1`, `SIGUSR2`)
* Performance analytics

---

## Educational Concepts Covered

This project demonstrates:

* Linux Process Management
* Inter-Process Communication (IPC)
* Pipes
* Signals
* Synchronization
* Resource Management
* Parallel Competition Simulation
---
### Donia's Work (IPC, Signals & FIFO)

* Implemented a complete IPC abstraction layer in `ipc.c` and `ipc.h`
* Added safe communication functions:
  * `safe_read()`
  * `safe_write()`
* Implemented FIFO support:
  * `create_fifo()`
  * `open_fifo_read()`
  * `open_fifo_write()`
  * `remove_fifo()`
* Integrated FIFO with the main process to send:
  * Round winners
  * Final winner
* Implemented signal handling system:
  * `SIGUSR1` → start round
  * `SIGUSR2` → reset round
  * `SIGTERM` → clean termination
* Added signal handlers and flags for synchronization
* Added pipe helper functions:
  * `create_pipe()`
  * `close_pipe()`
* Improved modularity by separating IPC logic from team logic
* Verified FIFO output using `/tmp/furnishing_fifo`
```

```
