CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -O2
PTHREAD = -pthread
COMMON_SRC = io/io.c common/common.c
COMMON_HEADERS = io/io.h common/common.h

.PHONY: all clean doxy
all: coordinator storage client


coordinator: coordinator.c coordinator.h handlers/coordinator_handlers.c handlers/handlers.h $(COMMON_SRC) $(COMMON_HEADERS)
	$(CC) $(CFLAGS) $(PTHREAD) coordinator.c handlers/coordinator_handlers.c $(COMMON_SRC) -o $@


storage: storage.c storage.h handlers/storage_handlers.c handlers/handlers.h $(COMMON_SRC) $(COMMON_HEADERS)
	$(CC) $(CFLAGS) $(PTHREAD) storage.c handlers/storage_handlers.c $(COMMON_SRC) -o $@

client: client.c  client.h $(COMMON_SRC) $(COMMON_HEADERS)
	$(CC) $(CFLAGS) $(PTHREAD) client.c $(COMMON_SRC) -o $@

doxy:
	doxygen Doxyfile

clean:
	rm -f coordinator storage client
