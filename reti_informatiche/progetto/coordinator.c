/**
 * @file coordinator.c
 * @brief MiniStore Coordinator server: manages Storage registration and file metadata index.
 */
#include "coordinator.h"
#include "common/common.h"
#include "io/io.h"
#include "handlers/handlers.h"

#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

pthread_mutex_t state_mutex;
Storage storage[MAX_STORAGES];
uint32_t storage_id = 1;
File files[MAX_FILES];

/**
 * @brief Entry point for the Coordinator process.
 *
 * Parses `<coordinator_port>`, opens a TCP/IPv4 listening socket on 127.0.0.1,
 * and spawns a detached worker thread for each incoming connection.
 *
 * @param argc Argument count (must be 2).
 * @param argv Argument vector (`argv[1]` is `<coordinator_port>`).
 * @return EXIT_FAILURE on startup error (otherwise runs until SIGINT/SIGTERM).
 */
int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (argc != 2) {
        fprintf(stderr, "Usage: %s <coordinator_port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    uint16_t coordinator_port = 0;
    if (parse_port(argv[1], &coordinator_port) != PROTO_OK) {
        fprintf(stderr, "<coordinator_port> must be a valid port (1-65535)\n");
        return EXIT_FAILURE;
    }

    int coordinator_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (coordinator_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int opt = 1;
    if (setsockopt(coordinator_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(coordinator_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in coordinator_addr;
    memset(&coordinator_addr, 0, sizeof(coordinator_addr));
    coordinator_addr.sin_family = AF_INET;
    coordinator_addr.sin_port = htons(coordinator_port);
    if (inet_pton(AF_INET, LOCALHOST, &coordinator_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind address\n");
        close(coordinator_fd);
        return EXIT_FAILURE;
    }

    if (bind(coordinator_fd, (struct sockaddr *)&coordinator_addr,
             (socklen_t)sizeof(coordinator_addr)) < 0) {
        perror("bind");
        close(coordinator_fd);
        return EXIT_FAILURE;
    }

    if (listen(coordinator_fd, 100) < 0) {
        perror("listen");
        close(coordinator_fd);
        return EXIT_FAILURE;
    }

    if (pthread_mutex_init(&state_mutex, NULL) != 0) {
        fprintf(stderr, "pthread_mutex_init failed\n");
        close(coordinator_fd);
        return EXIT_FAILURE;
    }
    initialize_storage(storage);
    printf("[Coordinator] Listening on %s:%u\n", LOCALHOST, coordinator_port);

    while (1) {
        int fd = accept(coordinator_fd, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            continue;
        }

        int *pfd = malloc(sizeof(int));
        if (pfd == NULL) {
            close(fd);
            continue;
        }
        *pfd = fd;

        pthread_t tid;
        if (pthread_create(&tid, NULL, worker, pfd) != 0) {
            close(fd);
            free(pfd);
            continue;
        }
        pthread_detach(tid);
    }

    close(coordinator_fd);
    return EXIT_SUCCESS;
}

/**
 * @brief Initialize all slots of the active Storage table to empty.
 *
 * @param storage_table Array of MAX_STORAGES Storage entries.
 */
void initialize_storage(Storage *storage_table) {
    for (int i = 0; i < MAX_STORAGES; i++) {
        storage_table[i].valid = 0;
        storage_table[i].id = 0;
        storage_table[i].port = 0;
        storage_table[i].fd = -1;
    }
}

/**
 * @brief Worker thread handling one TCP connection to the Coordinator.
 *
 * Reads control lines outside the shared mutex so slow peers never block
 * other Clients or Storage disconnect detection.
 *
 * @param arg Heap-allocated int* containing the accepted socket descriptor.
 * @return NULL (exits via pthread_exit).
 */
void *worker(void *arg) {
    uint32_t my_id = 0;
    int generic_fd = *(int *)arg;
    free(arg);

    while (1) {
        char line[MAX_LINE_LENGTH];
        IoStatus io_ret = recv_line(generic_fd, line, MAX_LINE_LENGTH);

        if (io_ret != IO_OK) {
            if (io_ret == IO_LINE_TOO_LONG || io_ret == IO_BAD_CHAR) {
                printf("[Coordinator fd=%d] -> %s", generic_fd,
                       protocol_error_str(PROTO_ERR_BAD_REQUEST));
                send_error(generic_fd, PROTO_ERR_BAD_REQUEST);
            }
            clear_storage(generic_fd);
            break;
        }

        printf("[Coordinator fd=%d] <- %s\n", generic_fd, line);

        char *fields[MAX_FIELDS] = {NULL};
        int count = 0;
        ProtocolError err = split_fields(line, fields, &count);
        if (err != PROTO_OK) {
            printf("[Coordinator fd=%d] -> %s", generic_fd, protocol_error_str(err));
            send_error(generic_fd, err);
            clear_storage(generic_fd);
            break;
        }

        EndpointRole role = (my_id == 0) ? ROLE_COORDINATOR_NEW : ROLE_COORDINATOR_STORAGE;
        Request request;
        err = parse_request(fields, count, role, &request);
        if (err != PROTO_OK) {
            printf("[Coordinator fd=%d] -> %s", generic_fd, protocol_error_str(err));
            send_error(generic_fd, err);
            clear_storage(generic_fd);
            break;
        }

        if (request.command == CMD_REGISTER) {
            ProtocolError reg_ret = handle_register(generic_fd, request.storage_port, &my_id);
            if (reg_ret != PROTO_OK) {
                clear_storage(generic_fd);
                break;
            }
        } else if (request.command == CMD_STORED) {
            ProtocolError stored_ret =
                handle_stored(generic_fd, my_id, request.size, request.remote_name);
            if (stored_ret != PROTO_OK) {
                if (stored_ret == PROTO_ERR_FILE_EXISTS)
                    continue;
                clear_storage(generic_fd);
                break;
            }
        } else if (request.command == CMD_PUT) {
            handle_put(generic_fd, request.remote_name);
            break;
        } else if (request.command == CMD_GET) {
            handle_get(generic_fd, request.remote_name);
            break;
        } else if (request.command == CMD_LIST) {
            handle_list(generic_fd);
            break;
        } else {
            send_error(generic_fd, PROTO_ERR_BAD_REQUEST);
            clear_storage(generic_fd);
            break;
        }
    }

    close(generic_fd);
    pthread_exit(NULL);
}
