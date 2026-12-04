/**
 * @file storage_handlers.c
 * @brief Storage request handlers for Client UPLOAD and DOWNLOAD operations.
 */
#include "handlers.h"
#include "../io/io.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define IO_CHUNK_SIZE 4096
#define MAX_PATH_LEN 4096

/**
 * @brief Handle a Client UPLOAD request by streaming payload to a .part file.
 *
 * Checks local existence before sending READY, streams exactly req->size bytes
 * in chunks of at most 4096 bytes, atomically renames .part to the final path,
 * notifies the Coordinator with STORED and waits for ACK, then replies STORED
 * to the Client.
 *
 * @param client_fd Connected Client socket file descriptor.
 * @param coordinator_fd Persistent control socket to the Coordinator.
 * @param storage_dir Root directory for stored files.
 * @param req Parsed UPLOAD request containing remote_name and size.
 * @return 1 if Coordinator connection is still alive, 0 if it dropped.
 */
static int handle_upload(int client_fd, int coordinator_fd, const char *storage_dir,
                         const Request *req) {
    char final_path[MAX_PATH_LEN];
    char part_path[MAX_PATH_LEN];

    int n1 = snprintf(final_path, sizeof(final_path), "%s/%s", storage_dir, req->remote_name);
    int n2 = snprintf(part_path, sizeof(part_path), "%s/%s.part", storage_dir, req->remote_name);
    if (n1 < 0 || (size_t)n1 >= sizeof(final_path) || n2 < 0 || (size_t)n2 >= sizeof(part_path)) {
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    /* Check if final file or temporary .part already exists before sending READY */
    if (access(final_path, F_OK) == 0 || access(part_path, F_OK) == 0) {
        printf("[Storage] -> Client: %s", protocol_error_str(PROTO_ERR_FILE_EXISTS));
        send_error(client_fd, PROTO_ERR_FILE_EXISTS);
        return 1;
    }

    int file_fd = open(part_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (file_fd < 0) {
        ProtocolError open_err = (errno == EEXIST) ? PROTO_ERR_FILE_EXISTS : PROTO_ERR_IO;
        printf("[Storage] -> Client: %s", protocol_error_str(open_err));
        send_error(client_fd, open_err);
        return 1;
    }

    printf("[Storage] -> Client: READY\n");
    if (send_all(client_fd, "READY\n", 6) != IO_OK) {
        close(file_fd);
        unlink(part_path);
        return 1;
    }

    /* Stream exactly req->size bytes in <= 4096-byte chunks (0 iterations if empty) */
    unsigned char buf[IO_CHUNK_SIZE];
    size_t remaining = req->size;
    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buf) ? remaining : sizeof(buf);
        if (recv_exact(client_fd, buf, chunk) != IO_OK) {
            close(file_fd);
            unlink(part_path);
            return 1;
        }
        if (write_all_fd(file_fd, buf, chunk) < 0) {
            close(file_fd);
            unlink(part_path);
            send_error(client_fd, PROTO_ERR_IO);
            return 1;
        }
        remaining -= chunk;
    }

    if (close(file_fd) < 0) {
        unlink(part_path);
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    if (rename(part_path, final_path) < 0) {
        unlink(part_path);
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    /* Notify Coordinator with STORED and wait for ACK before confirming to Client */
    char msg[MAX_LINE_LENGTH];
    int len = snprintf(msg, sizeof(msg), "STORED %s %zu\n", req->remote_name, req->size);
    printf("[Storage] -> Coordinator: %s", msg);
    if (len < 0 || (size_t)len >= sizeof(msg) ||
        send_all(coordinator_fd, msg, (size_t)len) != IO_OK) {
        unlink(final_path);
        printf("[Storage] -> Client: %s", protocol_error_str(PROTO_ERR_IO));
        send_error(client_fd, PROTO_ERR_IO);
        return 0;
    }

    char reply[MAX_LINE_LENGTH];
    IoStatus st = recv_line(coordinator_fd, reply, sizeof(reply));
    if (st != IO_OK) {
        unlink(final_path);
        printf("[Storage] -> Client: %s", protocol_error_str(PROTO_ERR_IO));
        send_error(client_fd, PROTO_ERR_IO);
        return 0;
    }
    printf("[Storage] <- Coordinator: %s\n", reply);

    if (strcmp(reply, "ACK") != 0) {
        unlink(final_path);
        printf("[Storage] -> Client: %s", protocol_error_str(PROTO_ERR_IO));
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    printf("[Storage] -> Client: %s", msg);
    send_all(client_fd, msg, (size_t)len);
    return 1;
}

/**
 * @brief Handle a Client DOWNLOAD request by streaming DATA <size> and raw bytes.
 *
 * @param client_fd Connected Client socket file descriptor.
 * @param storage_dir Root directory for stored files.
 * @param req Parsed DOWNLOAD request containing remote_name.
 * @return Always returns 1 (Coordinator connection is not touched during DOWNLOAD).
 */
static int handle_download(int client_fd, const char *storage_dir, const Request *req) {
    char final_path[MAX_PATH_LEN];
    int n = snprintf(final_path, sizeof(final_path), "%s/%s", storage_dir, req->remote_name);
    if (n < 0 || (size_t)n >= sizeof(final_path)) {
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    int file_fd = open(final_path, O_RDONLY);
    if (file_fd < 0) {
        ProtocolError open_err = (errno == ENOENT) ? PROTO_ERR_NOT_FOUND : PROTO_ERR_IO;
        printf("[Storage] -> Client: %s", protocol_error_str(open_err));
        send_error(client_fd, open_err);
        return 1;
    }

    struct stat st;
    if (fstat(file_fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        close(file_fd);
        printf("[Storage] -> Client: %s", protocol_error_str(PROTO_ERR_IO));
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }
    size_t size = (size_t)st.st_size;

    char header[MAX_LINE_LENGTH];
    int hlen = snprintf(header, sizeof(header), "DATA %zu\n", size);
    printf("[Storage] -> Client: %s", header);
    if (hlen < 0 || (size_t)hlen >= sizeof(header) ||
        send_all(client_fd, header, (size_t)hlen) != IO_OK) {
        close(file_fd);
        return 1;
    }

    unsigned char buf[IO_CHUNK_SIZE];
    size_t remaining = size;
    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buf) ? remaining : sizeof(buf);
        ssize_t r = read(file_fd, buf, chunk);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0)
            break;
        if (send_all(client_fd, buf, (size_t)r) != IO_OK)
            break;
        remaining -= (size_t)r;
    }

    close(file_fd);
    return 1;
}

/**
 * @brief Read one control request from a Client and dispatch to UPLOAD or DOWNLOAD.
 *
 * @param client_fd Accepted Client socket file descriptor.
 * @param coordinator_fd Persistent control socket to the Coordinator.
 * @param storage_dir Root directory for stored files.
 * @return 1 if the Coordinator connection is still healthy, 0 if it dropped.
 */
int handle_client(int client_fd, int coordinator_fd, const char *storage_dir) {
    char line[MAX_LINE_LENGTH];
    IoStatus st = recv_line(client_fd, line, sizeof(line));
    if (st != IO_OK) {
        if (st == IO_LINE_TOO_LONG || st == IO_BAD_CHAR) {
            printf("[Storage] -> Client: %s", protocol_error_str(PROTO_ERR_BAD_REQUEST));
            send_error(client_fd, PROTO_ERR_BAD_REQUEST);
        }
        return 1;
    }

    printf("[Storage] <- Client: %s\n", line);

    char *fields[MAX_FIELDS] = {NULL};
    int count = 0;
    ProtocolError err = split_fields(line, fields, &count);
    if (err != PROTO_OK) {
        printf("[Storage] -> Client: %s", protocol_error_str(err));
        send_error(client_fd, err);
        return 1;
    }

    Request req;
    err = parse_request(fields, count, ROLE_STORAGE, &req);
    if (err != PROTO_OK) {
        printf("[Storage] -> Client: %s", protocol_error_str(err));
        send_error(client_fd, err);
        return 1;
    }

    if (req.command == CMD_UPLOAD)
        return handle_upload(client_fd, coordinator_fd, storage_dir, &req);

    if (req.command == CMD_DOWNLOAD)
        return handle_download(client_fd, storage_dir, &req);

    send_error(client_fd, PROTO_ERR_BAD_REQUEST);
    return 1;
}
