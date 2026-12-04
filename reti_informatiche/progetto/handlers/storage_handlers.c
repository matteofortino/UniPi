
#include "handlers.h"
#include "../io/io.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

static int write_all_fd(int fd, const void *buf, size_t len) {
    const unsigned char *p = buf;
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, p + written, len - written);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        written += (size_t)n;
    }
    return 0;
}

// handle_upload(): receive file in 4096-byte chunks -> rename -> notify Coordinator -> reply to
// Client
static int handle_upload(int client_fd, int coordinator_fd, const char *storage_dir,
                         const Request *req) {
    char final_path[4096];
    char part_path[4096];

    int n1 = snprintf(final_path, sizeof(final_path), "%s/%s", storage_dir, req->remote_name);
    int n2 = snprintf(part_path, sizeof(part_path), "%s/%s.part", storage_dir, req->remote_name);
    if (n1 < 0 || (size_t)n1 >= sizeof(final_path) || n2 < 0 || (size_t)n2 >= sizeof(part_path)) {
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    // 1. Check if final file OR .part file already exists (before READY!)
    if (access(final_path, F_OK) == 0 || access(part_path, F_OK) == 0) {
        send_error(client_fd, PROTO_ERR_FILE_EXISTS);
        return 1;
    }

    // 2. Create temporary .part file exclusively
    int file_fd = open(part_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (file_fd < 0) {
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    // 3. Tell the Client we are ready for the raw payload
    if (send_all(client_fd, "READY\n", 6) != IO_OK) {
        close(file_fd);
        unlink(part_path);
        return 1;
    }

    // 4. Stream exactly req->size bytes in chunks of at most 4096 bytes
    //    (If req->size == 0, this loop does 0 iterations -> empty file!)
    unsigned char buf[4096];
    size_t remaining = req->size;
    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buf) ? remaining : sizeof(buf);
        if (recv_exact(client_fd, buf, chunk) != IO_OK) {
            // Client disconnected prematurely -> delete .part, do NOT notify Coordinator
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

    // 5. Close file and atomically rename .part -> final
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

    // 6. Notify Coordinator BEFORE replying to Client
    char msg[MAX_LINE_LENGTH];
    int len = snprintf(msg, sizeof(msg), "STORED %s %zu\n", req->remote_name, req->size);
    if (len < 0 || (size_t)len >= sizeof(msg) ||
        send_all(coordinator_fd, msg, (size_t)len) != IO_OK) {
        unlink(final_path);
        send_error(client_fd, PROTO_ERR_IO);
        return 0; // Coordinator connection is dead -> exit Storage!
    }

    char reply[MAX_LINE_LENGTH];
    IoStatus st = recv_line(coordinator_fd, reply, sizeof(reply));
    if (st != IO_OK) {
        unlink(final_path);
        send_error(client_fd, PROTO_ERR_IO);
        return 0; // Coordinator closed or errored -> exit Storage!
    }
    if (strcmp(reply, "ACK") != 0) {
        // Coordinator refused (e.g., ERR FILE_EXISTS) -> delete file, tell Client ERR IO
        unlink(final_path);
        send_error(client_fd, PROTO_ERR_IO);
        return 1; // Coordinator is still alive
    }

    // 7. Everything succeeded -> send STORED confirmation to Client
    send_all(client_fd, msg, (size_t)len);
    return 1;
}
// handle_download(): open file -> send DATA <size> -> stream in 4096-byte chunks
static int handle_download(int client_fd, const char *storage_dir, const Request *req) {
    char final_path[4096];
    int n = snprintf(final_path, sizeof(final_path), "%s/%s", storage_dir, req->remote_name);
    if (n < 0 || (size_t)n >= sizeof(final_path)) {
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }

    int file_fd = open(final_path, O_RDONLY);
    if (file_fd < 0) {
        send_error(client_fd, (errno == ENOENT) ? PROTO_ERR_NOT_FOUND : PROTO_ERR_IO);
        return 1;
    }

    struct stat st;
    if (fstat(file_fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(file_fd);
        send_error(client_fd, PROTO_ERR_IO);
        return 1;
    }
    size_t size = (size_t)st.st_size;

    char header[MAX_LINE_LENGTH];
    int hlen = snprintf(header, sizeof(header), "DATA %zu\n", size);
    if (hlen < 0 || (size_t)hlen >= sizeof(header) ||
        send_all(client_fd, header, (size_t)hlen) != IO_OK) {
        close(file_fd);
        return 1;
    }

    unsigned char buf[4096];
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
            break; // unexpected EOF
        if (send_all(client_fd, buf, (size_t)r) != IO_OK)
            break;
        remaining -= (size_t)r;
    }

    close(file_fd);
    return 1;
}
// handle_client(): read control line, parse, and dispatch

int handle_client(int client_fd, int coordinator_fd, const char *storage_dir) {
    char line[MAX_LINE_LENGTH];
    IoStatus st = recv_line(client_fd, line, sizeof(line));
    if (st != IO_OK) {
        if (st == IO_LINE_TOO_LONG || st == IO_BAD_CHAR)
            send_error(client_fd, PROTO_ERR_BAD_REQUEST);
        return 1;
    }

    char *fields[MAX_FIELDS] = {NULL};
    int count = 0;
    ProtocolError err = split_fields(line, fields, &count);
    if (err != PROTO_OK) {
        send_error(client_fd, err);
        return 1;
    }

    Request req;
    err = parse_request(fields, count, &req);
    if (err != PROTO_OK) {
        send_error(client_fd, err);
        return 1;
    }

    if (req.command == CMD_UPLOAD) {
        return handle_upload(client_fd, coordinator_fd, storage_dir, &req);
    } else if (req.command == CMD_DOWNLOAD) {
        return handle_download(client_fd, storage_dir, &req);
    } else {
        // Storage only accepts UPLOAD and DOWNLOAD
        send_error(client_fd, PROTO_ERR_BAD_REQUEST);
        return 1;
    }
}
