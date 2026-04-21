.PHONY: all test
all: code

code: main.c buddy.c buddy.h utils.h
	gcc -O2 -std=c11 -o code main.c buddy.c

test: code
	./code
