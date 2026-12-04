/**
 * @file storage.c
 * @brief MiniStore Storage server: registers with Coordinator and serves UPLOAD/DOWNLOAD.
 */
#include "storage.h"
#include "common/common.h"
#include "io/io.h"
#include "handlers/handlers.h"

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/**
 * @brief Entry point for the Storage process.
 *
 * Validates CLI arguments and storage directory, binds the data listening socket,
 * registers with the Coordinator over a persistent TCP connection, and then
 * enters a select() loop monitoring both incoming Client connections and
 * Coordinator liveness.
 *
 * @param argc Argument count (must be 4).
 * @param argv `<coordinator_port> <storage_port> <storage_directory>`.
 * @return EXIT_FAILURE on error or Coordinator disconnect.
 */
int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (argc != 4) {
        fprintf(stderr, "Usage: %s <coordinator_port> <storage_port> <storage_directory>\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    uint16_t coordinator_port = 0;
    if (parse_port(argv[1], &coordinator_port) != PROTO_OK) {
        fprintf(stderr, "<coordinator_port> must be a valid port (1-65535)\n");
        return EXIT_FAILURE;
    }

    uint16_t storage_port = 0;
    if (parse_port(argv[2], &storage_port) != PROTO_OK) {
        fprintf(stderr, "<storage_port> must be a valid port (1-65535)\n");
        return EXIT_FAILURE;
    }

    const char *storage_dir = argv[3];
    if (!directory_exists(storage_dir)) {
        fprintf(stderr, "Directory %s does not exist or is not a directory\n", storage_dir);
        return EXIT_FAILURE;
    }

    /* Create and bind listening socket before registering with Coordinator */
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int opt = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in storage_addr;
    memset(&storage_addr, 0, sizeof(storage_addr));
    storage_addr.sin_family = AF_INET;
    storage_addr.sin_port = htons(storage_port);
    if (inet_pton(AF_INET, LOCALHOST, &storage_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind address\n");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    if (bind(listen_fd, (struct sockaddr *)&storage_addr, sizeof(storage_addr)) < 0) {
        perror("bind");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    if (listen(listen_fd, 16) < 0) {
        perror("listen");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    /* Open persistent control connection to Coordinator */
    int coordinator_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (coordinator_fd < 0) {
        perror("socket");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in coordinator_addr;
    memset(&coordinator_addr, 0, sizeof(coordinator_addr));
    coordinator_addr.sin_family = AF_INET;
    coordinator_addr.sin_port = htons(coordinator_port);
    if (inet_pton(AF_INET, LOCALHOST, &coordinator_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid Coordinator address\n");
        close(coordinator_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }

    if (connect(coordinator_fd, (struct sockaddr *)&coordinator_addr,
                (socklen_t)sizeof(coordinator_addr)) < 0) {
        perror("connect");
        close(coordinator_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }

    /* Register with Coordinator and wait for REGISTERED <storage_id> */
    char msg[MAX_LINE_LENGTH];
    int msg_len = snprintf(msg, sizeof(msg), "REGISTER %u\n", storage_port);
    printf("[Storage] -> Coordinator: %s", msg);
    if (msg_len < 0 || (size_t)msg_len >= sizeof(msg) ||
        send_all(coordinator_fd, msg, (size_t)msg_len) != IO_OK ||
        recv_line(coordinator_fd, msg, sizeof(msg)) != IO_OK) {
        fprintf(stderr, "Registration with Coordinator failed\n");
        close(coordinator_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }
    printf("[Storage] <- Coordinator: %s\n", msg);

    char *fields[MAX_FIELDS] = {NULL};
    int count = 0;
    size_t assigned_id = 0;
    if (split_fields(msg, fields, &count) != PROTO_OK || count != 2 ||
        strcmp("REGISTERED", fields[0]) != 0 ||
        parse_uint_bounded(fields[1], UINT32_MAX, &assigned_id) < 0 || assigned_id == 0) {
        fprintf(stderr, "Coordinator rejected registration\n");
        close(coordinator_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }
    printf("[Storage %zu] Ready on %s:%u (dir: %s)\n", assigned_id, LOCALHOST, storage_port,
           storage_dir);

    /* Iterative data loop monitoring both listen_fd and coordinator_fd */
    while (1) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(listen_fd, &readfds);
        FD_SET(coordinator_fd, &readfds);

        int max_fd = coordinator_fd > listen_fd ? coordinator_fd : listen_fd;
        int ready = select(max_fd + 1, &readfds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            perror("select");
            break;
        }

        if (FD_ISSET(coordinator_fd, &readfds)) {
            char probe;
            ssize_t n = recv(coordinator_fd, &probe, 1, MSG_PEEK);
            if (n < 0 && errno == EINTR)
                continue;
            /* Coordinator never sends unsolicited messages: EOF, error, or unexpected data */
            fprintf(stderr, "Lost connection to Coordinator\n");
            close(coordinator_fd);
            close(listen_fd);
            return EXIT_FAILURE;
        }

        if (FD_ISSET(listen_fd, &readfds)) {
            int client_fd = accept(listen_fd, NULL, NULL);
            if (client_fd < 0) {
                if (errno == EINTR)
                    continue;
                perror("accept");
                continue;
            }

            int coord_ok = handle_client(client_fd, coordinator_fd, storage_dir);
            close(client_fd);

            if (!coord_ok) {
                fprintf(stderr, "Lost connection to Coordinator during transfer\n");
                close(coordinator_fd);
                close(listen_fd);
                return EXIT_FAILURE;
            }
        }
    }

    close(coordinator_fd);
    close(listen_fd);
    return EXIT_FAILURE;
}

/**
 * @brief Check whether path exists and is a directory.
 *
 * @param path Filesystem path to inspect.
 * @return 1 if path is an existing directory, 0 otherwise.
 */
int directory_exists(const char *path) {
    struct stat sb;
    if (path != NULL && stat(path, &sb) == 0 && S_ISDIR(sb.st_mode))
        return 1;
    return 0;
}
