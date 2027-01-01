CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -O2
LDLIBS = -lrt

produce: produce.c consumer.c consumer.h
	$(CC) $(CFLAGS) produce.c consumer.c -o produce $(LDLIBS)

clean:
	rm -f produce

.PHONY: clean
