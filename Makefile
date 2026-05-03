CC=gcc
CFLAGS=-Wall -Wextra -g -Iinclude -fopenmp
CORE_SRC=src/main.c src/team.c src/ipc.c

.PHONY: all clean

all: furnishing furnishing_visual

furnishing: $(CORE_SRC) include/common.h include/team.h include/ipc.h
	$(CC) $(CFLAGS) $(CORE_SRC) -o furnishing

furnishing_visual: src/graphics.c
	$(CC) $(CFLAGS) src/graphics.c -o furnishing_visual -lGL -lGLU -lglut -lm

clean:
	rm -f furnishing furnishing_visual