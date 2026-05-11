CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11

all: myinit

myinit: main.c
	$(CC) $(CFLAGS) -o myinit main.c

clean:
	rm -f myinit /tmp/myinit.log test.conf test2.conf