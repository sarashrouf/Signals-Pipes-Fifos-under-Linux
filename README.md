#  Home Furnishing Simulation using Processes, Pipes & Signals

## Project Overview

This project simulates a competition between two teams trying to furnish their houses using Linux inter-process communication techniques.

Each team consists of multiple members (processes) arranged in a pipeline. Furniture pieces are passed from one member to another until they reach the house (sink).

The first team to correctly place all furniture pieces in order wins the round.


---

##  How the System Works

###  Team Structure

Each team has:

- Source member (first process)
- Middle members
- Sink member (last process)

---

### 🔄 Flow of Furniture Pieces
Source → Member → Member → ... → Sink
↑
↓
(Backward result)

--- 


###  Furniture Logic

- Pieces are numbered (1 → N)
- Sink expects pieces in order
- If correct → SUCCESS
- If incorrect → FAILED (sent back)

---

###  Round Logic

- Both teams run in parallel
- First team to complete all pieces wins
- Winner is sent to the parent using a pipe

---

###  Game Logic

- The game runs multiple rounds
- Score is updated after each round
- The game stops when a team reaches `wins_required`

---

##  Project Structure
furnishing_project/
│
├── src/
│ └── main.c
│
├── include/
│ └── common.h
│
├── config/
│ └── config.txt


---

##  How to Run

```bash
gcc src/main.c -o furnishing
./furnishing config/config.txt


👩‍💻 What Has Been Implemented (Sara's Work)
✅ Core Features
Reading configuration file
Creating processes for both teams
Implementing forward & backward pipes
Source behavior (random selection + retry logic)
Sink behavior (order validation)
Middle members forwarding logic
Round system implementation
Winner detection using pipe
Score tracking
Reset between rounds
Clean termination using signals