/**
 * @file io.c
 * @brief Low-level TCP stream framing and file descriptor I/O helpers.
 */
#include "io.h"
#include "../common/common.h"

#include <errno.h>
#include <string.h>
#include <unistd.h>

/**
 * @brief Send all len bytes on a TCP socket, looping on short writes and EINTR.
 *
 * @param fd Connected socket file descriptor.
 * @param data Pointer to the buffer to send.
 * @param len Total number of bytes to transmit.
 * @return IO_OK on success, IO_EOF if send returns 0, IO_ERR on error.
 */
IoStatus send_all(int fd, const void *data, size_t len) {
    const unsigned char *p = data;
    size_t sent = 0;
#ifdef MSG_NOSIGNAL
    int flags = MSG_NOSIGNAL;
#else
    int flags = 0;
#endif
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, flags);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return IO_ERR;
        }
        if (n == 0)
            return IO_EOF;
        sent += (size_t)n;
    }
    return IO_OK;
}

/**
 * @brief Receive exactly len bytes from a TCP socket, looping on short reads and EINTR.
 *
 * @param fd Connected socket file descriptor.
 * @param data Pointer to the destination buffer.
 * @param len Exact number of bytes to receive.
 * @return IO_OK on success, IO_EOF if peer closed early, IO_ERR on error.
 */
IoStatus recv_exact(int fd, void *data, size_t len) {
    unsigned char *p = data;
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return IO_ERR;
        }
        if (n == 0)
            return IO_EOF;
        got += (size_t)n;
    }
    return IO_OK;
}

/**
 * @brief Receive a single '\n'-terminated control line of at most 512 bytes (including '\n').
 *
 * Reads one byte at a time so that any binary payload immediately following
 * the newline remains unread in the kernel socket buffer for recv_exact().
 *
 * @param fd Connected socket file descriptor.
 * @param data Destination buffer (at least MAX_LINE_LENGTH bytes).
 * @param capacity Capacity of data in bytes.
 * @return IO_OK on success, IO_BAD_PARAM if invalid buffer, IO_BAD_CHAR on non-printable
 *         or non-ASCII byte (including '\r'), IO_LINE_TOO_LONG if 512 bytes arrive without '\n',
 *         IO_EOF on peer disconnect, or IO_ERR on socket error.
 */
IoStatus recv_line(int fd, char *data, size_t capacity) {
    unsigned char byte;
    size_t n_char = 0;

    if (data == NULL || capacity < MAX_LINE_LENGTH)
        return IO_BAD_PARAM;

    while (1) {
        IoStatus ret = recv_exact(fd, &byte, 1);

        if (ret == IO_EOF)
            return IO_EOF;

        if (ret != IO_OK)
            return IO_ERR;

        if (byte == '\n') {
            data[n_char] = '\0';
            return IO_OK;
        }

        if (n_char >= MAX_LINE_LENGTH - 1)
            return IO_LINE_TOO_LONG;

        if (byte < 0x20 || byte > 0x7e)
            return IO_BAD_CHAR;

        data[n_char++] = (char)byte;
    }
}

/**
 * @brief Send the wire-format protocol error message associated with err.
 *
 * @param fd Connected socket file descriptor.
 * @param err ProtocolError code to send.
 * @return IO_OK on success, or the failure IoStatus from send_all().
 */
IoStatus send_error(int fd, ProtocolError err) {
    const char *err_msg = protocol_error_str(err);
    return send_all(fd, err_msg, strlen(err_msg));
}

/**
 * @brief Write all len bytes to a local file descriptor, handling partial writes and EINTR.
 *
 * @param fd Open local file descriptor.
 * @param buf Source buffer.
 * @param len Number of bytes to write.
 * @return 0 on success, -1 on write error.
 */
int write_all_fd(int fd, const void *buf, size_t len) {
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
