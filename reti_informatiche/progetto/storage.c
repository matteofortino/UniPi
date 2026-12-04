#include "storage.h"
#include "common/common.h"
#include "io/io.h"
#include "handlers/handlers.h"

#include <errno.h>
#include <stdio.h>
#include <signal.h>
#include <sys/select.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <arpa/inet.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    if (argc != 4) {
        printf("Usage: %s <coordinator_port> <storage_port> <remote_directory>\n", argv[0]);
        return EXIT_FAILURE;
    }

    uint16_t coordinator_port = 0;
    if (parse_port(argv[1], &coordinator_port) != PROTO_OK || coordinator_port < 1024) {
        printf("<coordinator_port> must be a valid port (1024-65535)\n");
        return EXIT_FAILURE;
    }

    uint16_t storage_port = 0;
    if (parse_port(argv[2], &storage_port) != PROTO_OK || storage_port < 1024) {
        printf("<storage_port> must be a valid port (1024-65535)\n");
        return EXIT_FAILURE;
    }
    const char *storage_dir = argv[3];
    if (!directory_exists(storage_dir)) { // directory does not exists
        printf("Directory %s not found\n", argv[3]);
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
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in coordinator_addr;
    memset(&coordinator_addr, 0, sizeof(coordinator_addr));
    coordinator_addr.sin_family = AF_INET;
    coordinator_addr.sin_port = htons(coordinator_port);
    inet_pton(AF_INET, LOCALHOST, &coordinator_addr.sin_addr);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in storage_addr;
    memset(&storage_addr, 0, sizeof(storage_addr));
    storage_addr.sin_family = AF_INET;
    storage_addr.sin_port = htons(storage_port);
    inet_pton(AF_INET, LOCALHOST, &storage_addr.sin_addr);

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

    if (connect(coordinator_fd, (struct sockaddr *)&coordinator_addr,
                (socklen_t)sizeof(coordinator_addr)) < 0) {
        perror("connect");
        return EXIT_FAILURE;
    }

    printf("Storage connesso\n");
    char msg[MAX_LINE_LENGTH];
    snprintf(msg, sizeof(msg), "REGISTER %u\n", storage_port);
    if (send_all(coordinator_fd, msg, strlen(msg)) != IO_OK ||
        recv_line(coordinator_fd, msg, sizeof(msg)) != IO_OK) {
        close(coordinator_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }

    char *fields[MAX_FIELDS] = {0};
    int count = 0;
    if (split_fields(msg, fields, &count) != PROTO_OK || count != 2 ||
        strcmp("REGISTERED", fields[0]) != 0 || atoi(fields[1]) <= 0) {
        close(coordinator_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }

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
            if (n <= 0) {
                fprintf(stderr, "Lost connection to Coordinator\n");
                close(coordinator_fd);
                close(listen_fd);
                return EXIT_FAILURE;
            }
        }

        if (FD_ISSET(listen_fd, &readfds)) {
            int client_fd = accept(listen_fd, NULL, NULL);
            if (client_fd < 0) {
                if (errno == EINTR)
                    continue;
                perror("accept");
                continue;
            }

            // Serve one UPLOAD or DOWNLOAD; return 0 if coordinator_fd died mid-UPLOAD
            int coord_ok = handle_client(client_fd, coordinator_fd, storage_dir);
            close(client_fd);

            if (!coord_ok) {
                close(coordinator_fd);
                close(listen_fd);
                return EXIT_FAILURE;
            }
        }
    }

    close(coordinator_fd);
    close(listen_fd);
    return EXIT_FAILURE;
} // END MAIN
  //
int directory_exists(const char *path) {
    struct stat sb;
    if (stat(path, &sb) == 0 && S_ISDIR(sb.st_mode))
        return 1; // directory exists

    return 0; // doen not exists or it is not a directory
}
