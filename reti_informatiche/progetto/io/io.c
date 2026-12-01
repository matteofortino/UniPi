/**
 * @file
 * @brief io functions to send and receives entire streams of byte and control messages
 */
#include "io.h"
#include "../common/common.h"
// #include "../handlers/handlers.h"

#include <string.h>
#include <errno.h>
#include <string.h>

/**
 * @brief sends all bytes with a single call
 * @param fd int receipient file descriptor
 * @param data const void * data to send
 * @param len size_t length of data
 * @return IO_OK on success, IO_ERR if send return a value < 0, IO_EOF if the connection close
 * prematurely
 */
IoStatus send_all(int fd, const void *data, size_t len) {
    const unsigned char *p = data;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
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
 * @brief receives exactly len bytes
 * @param fd int sender file descriptor
 * @param data void* pointer to the data
 * @param len size_t bytes to receive
 * @return IO_OK on success, IO_ERR if recv return a value < 0, IO_EOF if the connection close
 * prematurely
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
 * @brief receives a control line, reads one byte a a time until "\n" for a max of 512 bytes
 * @param fd int sender file descriptor
 * @param data char * pointer to the data
 * @param capacity size_t bytes data can contain
 * @return IO_OK on success, IO_BAD_PARAM if data is null or can't contain at least 512 bytes,
 * IO_BAD_CHAR if the character is not ascii printable IO_LINE_TOO_LONG is the messages is longer
 * than 512 bytes, IO_ERR if recv_exact returns a value < 0, IO_EOF is the connection close
 * prematurely
 */
IoStatus recv_line(int fd, char *data, size_t capacity) {
    unsigned char byte;
    int n_char = 0;

    if (data == NULL || capacity < MAX_LINE_LENGTH)
        return IO_BAD_PARAM;

    while (1) {

        int ret = recv_exact(fd, &byte, 1);

        if (ret == IO_EOF)
            return IO_EOF;

        if (ret < 0)
            return IO_ERR;

        if (byte == '\n') {
            data[n_char] = '\0';
            return IO_OK;
        }

        if (byte < 0x20 || byte > 0x7e)
            return IO_BAD_CHAR;

        if (n_char >= MAX_LINE_LENGTH - 1)
            return IO_LINE_TOO_LONG;

        data[n_char++] = (char)byte;
    }
}
/**
 * @brief sends error codes
 * @param fd int recipient file descriptor
 * @param err ProtocolError error to send
 * @return IO_OK on success, != IO_OK on failure, (same as send_all)
 */
IoStatus send_error(int fd, ProtocolError err) {
    const char *err_msg = protocol_error_str(err);

    return send_all(fd, err_msg, strlen(err_msg));
}
