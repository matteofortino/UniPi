/**
 * @file io.h
 * @brief Low-level TCP stream framing and file descriptor I/O helpers.
 */
#ifndef IO_H
#define IO_H

#include <stddef.h>
#include <sys/socket.h>
#include "../common/common.h"

/**
 * @brief Send all len bytes on a TCP socket, handling partial sends and EINTR.
 *
 * @param fd Connected socket file descriptor.
 * @param data Pointer to the source buffer.
 * @param len Number of bytes to send.
 * @return IO_OK on success, IO_EOF if send returns 0, IO_ERR on socket error.
 */
IoStatus send_all(int fd, const void *data, size_t len);

/**
 * @brief Receive exactly len bytes from a TCP socket, handling partial reads and EINTR.
 *
 * @param fd Connected socket file descriptor.
 * @param data Pointer to the destination buffer.
 * @param len Exact number of bytes to receive.
 * @return IO_OK on success, IO_EOF on premature close, IO_ERR on socket error.
 */
IoStatus recv_exact(int fd, void *data, size_t len);

/**
 * @brief Read a single '\n'-terminated ASCII control line (max 512 bytes incl. '\n').
 *
 * @param fd Connected socket file descriptor.
 * @param data Destination buffer (stripped of '\n', null-terminated on IO_OK).
 * @param capacity Size of data buffer (must be at least MAX_LINE_LENGTH).
 * @return IO_OK, IO_EOF, IO_ERR, IO_LINE_TOO_LONG, IO_BAD_CHAR, or IO_BAD_PARAM.
 */
IoStatus recv_line(int fd, char *data, size_t capacity);

/**
 * @brief Send the wire-format error line for a ProtocolError code.
 *
 * @param fd Connected socket file descriptor.
 * @param err ProtocolError code to send.
 * @return IoStatus returned by send_all().
 */
IoStatus send_error(int fd, ProtocolError err);

/**
 * @brief Write all len bytes to a local file descriptor, handling partial writes and EINTR.
 *
 * @param fd Open file descriptor.
 * @param buf Source buffer.
 * @param len Number of bytes to write.
 * @return 0 on success, -1 on error.
 */
int write_all_fd(int fd, const void *buf, size_t len);

#endif
