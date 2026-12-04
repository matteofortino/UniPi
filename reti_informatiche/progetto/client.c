/**
 * @file client.c
 * @brief MiniStore CLI client supporting put, get, and list operations.
 */
#include "client.h"
#include "common/common.h"
#include "io/io.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define IO_CHUNK_SIZE 4096
#define MAX_PATH_LEN 4096

/**
 * @brief Open a TCP/IPv4 connection to ip:port.
 *
 * @param ip Dotted-quad IPv4 address string.
 * @param port Destination TCP port.
 * @return Connected socket file descriptor, or -1 on failure.
 */
int connect_tcp(const char *ip, uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid IP address: %s\n", ip);
        close(fd);
        return -1;
    }

    if (connect(fd, (struct sockaddr *)&addr, (socklen_t)sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }

    return fd;
}

/**
 * @brief Upload a local file to MiniStore under remote_name.
 *
 * Validates remote_name and local file metadata before contacting the
 * Coordinator, requests a target Storage via PUT, and streams the file
 * directly to that Storage in chunks of at most 4096 bytes.
 *
 * @param coord_port Coordinator TCP port.
 * @param local_file Path to the local file to upload.
 * @param remote_name Desired remote name in MiniStore.
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on error.
 */
int client_put(uint16_t coord_port, const char *local_file, const char *remote_name) {
    if (validate_remote_name(remote_name) != PROTO_OK) {
        fprintf(stderr, "Invalid remote_name: %s\n", remote_name);
        return EXIT_FAILURE;
    }

    int local_fd = open(local_file, O_RDONLY);
    if (local_fd < 0) {
        perror("open");
        return EXIT_FAILURE;
    }

    struct stat st;
    if (fstat(local_fd, &st) < 0) {
        perror("fstat");
        close(local_fd);
        return EXIT_FAILURE;
    }
    if (!S_ISREG(st.st_mode) || st.st_size < 0 || (size_t)st.st_size > MAX_FILE_SIZE) {
        fprintf(stderr, "Invalid local file or size exceeds %u bytes\n", MAX_FILE_SIZE);
        close(local_fd);
        return EXIT_FAILURE;
    }
    size_t file_size = (size_t)st.st_size;

    /* Control plane: ask Coordinator where to store the file */
    int coord_fd = connect_tcp(LOCALHOST, coord_port);
    if (coord_fd < 0) {
        close(local_fd);
        return EXIT_FAILURE;
    }

    char line[MAX_LINE_LENGTH];
    int len = snprintf(line, sizeof(line), "PUT %s %zu\n", remote_name, file_size);
    printf("[Client] -> Coordinator: %s", line);
    if (len < 0 || (size_t)len >= sizeof(line) || send_all(coord_fd, line, (size_t)len) != IO_OK ||
        recv_line(coord_fd, line, sizeof(line)) != IO_OK) {
        fprintf(stderr, "Communication error with Coordinator\n");
        close(coord_fd);
        close(local_fd);
        return EXIT_FAILURE;
    }
    close(coord_fd);
    printf("[Client] <- Coordinator: %s\n", line);

    char *fields[MAX_FIELDS] = {NULL};
    int count = 0;
    if (split_fields(line, fields, &count) != PROTO_OK || count != 4 ||
        strcmp(fields[0], "STORE") != 0) {
        fprintf(stderr, "Coordinator rejected PUT: %s\n", line);
        close(local_fd);
        return EXIT_FAILURE;
    }

    size_t sid = 0;
    uint16_t storage_port = 0;
    if (parse_uint_bounded(fields[1], UINT32_MAX, &sid) < 0 || sid == 0 ||
        parse_port(fields[3], &storage_port) != PROTO_OK) {
        fprintf(stderr, "Malformed STORE response from Coordinator\n");
        close(local_fd);
        return EXIT_FAILURE;
    }
    const char *storage_ip = fields[2];

    /* Data plane: connect directly to assigned Storage */
    int storage_fd = connect_tcp(storage_ip, storage_port);
    if (storage_fd < 0) {
        close(local_fd);
        return EXIT_FAILURE;
    }

    char req[MAX_LINE_LENGTH];
    len = snprintf(req, sizeof(req), "UPLOAD %s %zu\n", remote_name, file_size);
    printf("[Client] -> Storage: %s", req);
    if (len < 0 || (size_t)len >= sizeof(req) || send_all(storage_fd, req, (size_t)len) != IO_OK) {
        fprintf(stderr, "Failed to send UPLOAD header to Storage\n");
        close(storage_fd);
        close(local_fd);
        return EXIT_FAILURE;
    }

    char resp[MAX_LINE_LENGTH] = {0};
    if (recv_line(storage_fd, resp, sizeof(resp)) != IO_OK) {
        fprintf(stderr, "Failed to read READY from Storage\n");
        close(storage_fd);
        close(local_fd);
        return EXIT_FAILURE;
    }
    printf("[Client] <- Storage: %s\n", resp);
    if (strcmp(resp, "READY") != 0) {
        fprintf(stderr, "Storage rejected UPLOAD: %s\n", resp);
        close(storage_fd);
        close(local_fd);
        return EXIT_FAILURE;
    }

    unsigned char buf[IO_CHUNK_SIZE];
    size_t remaining = file_size;
    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buf) ? remaining : sizeof(buf);
        ssize_t r = read(local_fd, buf, chunk);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            perror("read");
            close(storage_fd);
            close(local_fd);
            return EXIT_FAILURE;
        }
        if (r == 0) {
            fprintf(stderr, "Unexpected EOF while reading local file\n");
            close(storage_fd);
            close(local_fd);
            return EXIT_FAILURE;
        }
        if (send_all(storage_fd, buf, (size_t)r) != IO_OK) {
            fprintf(stderr, "Failed while streaming file payload to Storage\n");
            close(storage_fd);
            close(local_fd);
            return EXIT_FAILURE;
        }
        remaining -= (size_t)r;
    }
    close(local_fd);

    if (recv_line(storage_fd, resp, sizeof(resp)) != IO_OK) {
        fprintf(stderr, "No STORED confirmation from Storage\n");
        close(storage_fd);
        return EXIT_FAILURE;
    }
    close(storage_fd);
    printf("[Client] <- Storage: %s\n", resp);

    char *sfields[MAX_FIELDS] = {NULL};
    int scount = 0;
    size_t stored_size = 0;
    if (split_fields(resp, sfields, &scount) != PROTO_OK || scount != 3 ||
        strcmp(sfields[0], "STORED") != 0 || strcmp(sfields[1], remote_name) != 0 ||
        parse_uint_bounded(sfields[2], MAX_FILE_SIZE, &stored_size) < 0 ||
        stored_size != file_size) {
        fprintf(stderr, "Storage failed to finalize upload: %s\n", resp);
        return EXIT_FAILURE;
    }

    printf("STORED %s %zu\n", remote_name, file_size);
    return EXIT_SUCCESS;
}

/**
 * @brief Download remote_name from MiniStore and atomically write it to local_file.
 *
 * Validates remote_name locally, queries the Coordinator via GET, connects to
 * the indicated Storage, verifies that DATA size matches FOUND size, streams
 * bytes into `<local_file>.part`, and renames to `local_file` on completion.
 *
 * @param coord_port Coordinator TCP port.
 * @param remote_name Remote file name to download.
 * @param local_file Destination local path (overwritten if it already exists).
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on error.
 */
int client_get(uint16_t coord_port, const char *remote_name, const char *local_file) {
    if (validate_remote_name(remote_name) != PROTO_OK) {
        fprintf(stderr, "Invalid remote_name: %s\n", remote_name);
        return EXIT_FAILURE;
    }

    if (local_file == NULL || local_file[0] == '\0') {
        fprintf(stderr, "Invalid local_file path\n");
        return EXIT_FAILURE;
    }

    char part_path[MAX_PATH_LEN];
    int plen = snprintf(part_path, sizeof(part_path), "%s.part", local_file);
    if (plen < 0 || (size_t)plen >= sizeof(part_path)) {
        fprintf(stderr, "Destination path too long\n");
        return EXIT_FAILURE;
    }

    /* Control plane: locate file on Coordinator */
    int coord_fd = connect_tcp(LOCALHOST, coord_port);
    if (coord_fd < 0)
        return EXIT_FAILURE;

    char line[MAX_LINE_LENGTH];
    int len = snprintf(line, sizeof(line), "GET %s\n", remote_name);
    printf("[Client] -> Coordinator: %s", line);
    if (len < 0 || (size_t)len >= sizeof(line) || send_all(coord_fd, line, (size_t)len) != IO_OK ||
        recv_line(coord_fd, line, sizeof(line)) != IO_OK) {
        fprintf(stderr, "Communication error with Coordinator\n");
        close(coord_fd);
        return EXIT_FAILURE;
    }
    close(coord_fd);
    printf("[Client] <- Coordinator: %s\n", line);

    char *fields[MAX_FIELDS] = {NULL};
    int count = 0;
    if (split_fields(line, fields, &count) != PROTO_OK || count != 5 ||
        strcmp(fields[0], "FOUND") != 0) {
        fprintf(stderr, "Coordinator rejected GET: %s\n", line);
        return EXIT_FAILURE;
    }

    size_t sid = 0;
    uint16_t storage_port = 0;
    size_t expected_size = 0;
    if (parse_uint_bounded(fields[1], UINT32_MAX, &sid) < 0 || sid == 0 ||
        parse_port(fields[3], &storage_port) != PROTO_OK ||
        parse_uint_bounded(fields[4], MAX_FILE_SIZE, &expected_size) < 0) {
        fprintf(stderr, "Malformed FOUND response from Coordinator\n");
        return EXIT_FAILURE;
    }
    const char *storage_ip = fields[2];

    /* Data plane: connect directly to Storage and download */
    int storage_fd = connect_tcp(storage_ip, storage_port);
    if (storage_fd < 0)
        return EXIT_FAILURE;

    char req[MAX_LINE_LENGTH];
    len = snprintf(req, sizeof(req), "DOWNLOAD %s\n", remote_name);
    printf("[Client] -> Storage: %s", req);
    if (len < 0 || (size_t)len >= sizeof(req) || send_all(storage_fd, req, (size_t)len) != IO_OK) {
        fprintf(stderr, "Failed to send DOWNLOAD header to Storage\n");
        close(storage_fd);
        return EXIT_FAILURE;
    }

    char resp[MAX_LINE_LENGTH];
    if (recv_line(storage_fd, resp, sizeof(resp)) != IO_OK) {
        fprintf(stderr, "Failed to read DATA header from Storage\n");
        close(storage_fd);
        return EXIT_FAILURE;
    }
    printf("[Client] <- Storage: %s\n", resp);

    char *dfields[MAX_FIELDS] = {NULL};
    int dcount = 0;
    size_t announced_size = 0;
    if (split_fields(resp, dfields, &dcount) != PROTO_OK || dcount != 2 ||
        strcmp(dfields[0], "DATA") != 0 ||
        parse_uint_bounded(dfields[1], MAX_FILE_SIZE, &announced_size) < 0) {
        fprintf(stderr, "Storage rejected DOWNLOAD: %s\n", resp);
        close(storage_fd);
        return EXIT_FAILURE;
    }

    if (announced_size != expected_size) {
        fprintf(stderr, "Size mismatch: Coordinator=%zu, Storage=%zu\n", expected_size,
                announced_size);
        close(storage_fd);
        return EXIT_FAILURE;
    }

    int part_fd = open(part_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (part_fd < 0) {
        perror("open");
        close(storage_fd);
        return EXIT_FAILURE;
    }

    unsigned char buf[IO_CHUNK_SIZE];
    size_t remaining = expected_size;
    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buf) ? remaining : sizeof(buf);
        if (recv_exact(storage_fd, buf, chunk) != IO_OK) {
            fprintf(stderr, "Premature disconnect during DOWNLOAD\n");
            close(part_fd);
            unlink(part_path);
            close(storage_fd);
            return EXIT_FAILURE;
        }
        if (write_all_fd(part_fd, buf, chunk) < 0) {
            perror("write");
            close(part_fd);
            unlink(part_path);
            close(storage_fd);
            return EXIT_FAILURE;
        }
        remaining -= chunk;
    }
    close(storage_fd);

    if (close(part_fd) < 0) {
        perror("close");
        unlink(part_path);
        return EXIT_FAILURE;
    }
    if (rename(part_path, local_file) < 0) {
        perror("rename");
        unlink(part_path);
        return EXIT_FAILURE;
    }

    printf("DOWNLOADED %s %zu\n", remote_name, expected_size);
    return EXIT_SUCCESS;
}

/**
 * @brief Request the sorted list of available files from the Coordinator and print it.
 *
 * @param coord_port Coordinator TCP port.
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on error.
 */
int client_list(uint16_t coord_port) {
    int coord_fd = connect_tcp(LOCALHOST, coord_port);
    if (coord_fd < 0)
        return EXIT_FAILURE;

    printf("[Client] -> Coordinator: LIST\n");
    if (send_all(coord_fd, "LIST\n", 5) != IO_OK) {
        fprintf(stderr, "Failed to send LIST to Coordinator\n");
        close(coord_fd);
        return EXIT_FAILURE;
    }

    char line[MAX_LINE_LENGTH];
    if (recv_line(coord_fd, line, sizeof(line)) != IO_OK) {
        fprintf(stderr, "Failed to read FILES header from Coordinator\n");
        close(coord_fd);
        return EXIT_FAILURE;
    }
    printf("[Client] <- Coordinator: %s\n", line);

    char *fields[MAX_FIELDS] = {NULL};
    int count = 0;
    size_t n_files = 0;
    if (split_fields(line, fields, &count) != PROTO_OK || count != 2 ||
        strcmp(fields[0], "FILES") != 0 || parse_uint_bounded(fields[1], SIZE_MAX, &n_files) < 0) {
        fprintf(stderr, "Invalid LIST response: %s\n", line);
        close(coord_fd);
        return EXIT_FAILURE;
    }

    for (size_t i = 0; i < n_files; i++) {
        if (recv_line(coord_fd, line, sizeof(line)) != IO_OK) {
            fprintf(stderr, "Premature EOF while reading FILE entries\n");
            close(coord_fd);
            return EXIT_FAILURE;
        }
        if (split_fields(line, fields, &count) != PROTO_OK || count != 4 ||
            strcmp(fields[0], "FILE") != 0) {
            fprintf(stderr, "Malformed FILE entry in LIST response\n");
            close(coord_fd);
            return EXIT_FAILURE;
        }
        printf("%s %s %s\n", fields[1], fields[2], fields[3]);
    }

    if (recv_line(coord_fd, line, sizeof(line)) != IO_OK || strcmp(line, "END") != 0) {
        fprintf(stderr, "Missing END terminator in LIST response\n");
        close(coord_fd);
        return EXIT_FAILURE;
    }
    printf("[Client] <- Coordinator: %s\n", line);

    close(coord_fd);
    return EXIT_SUCCESS;
}

/**
 * @brief Print CLI usage instructions to stderr.
 *
 * @param prog Executable name (argv[0]).
 */
static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage:\n"
            "  %s <coordinator_port> put <local_file> <remote_name>\n"
            "  %s <coordinator_port> get <remote_name> <local_file>\n"
            "  %s <coordinator_port> list\n",
            prog, prog, prog);
}

/**
 * @brief Entry point for the MiniStore CLI client.
 *
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return EXIT_SUCCESS (0) on success, EXIT_FAILURE (non-zero) on error.
 */
int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (argc < 3) {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    uint16_t coord_port = 0;
    if (parse_port(argv[1], &coord_port) != PROTO_OK) {
        fprintf(stderr, "Invalid coordinator port: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    const char *op = argv[2];
    if (strcmp(op, "put") == 0 && argc == 5)
        return client_put(coord_port, argv[3], argv[4]);
    if (strcmp(op, "get") == 0 && argc == 5)
        return client_get(coord_port, argv[3], argv[4]);
    if (strcmp(op, "list") == 0 && argc == 3)
        return client_list(coord_port);

    print_usage(argv[0]);
    return EXIT_FAILURE;
}
