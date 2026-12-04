/**
 * @file common.h
 * @brief Shared protocol constants, types, and parsing/validation helpers.
 */
#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>
#include <stdint.h>

#define LOCALHOST "127.0.0.1"
#define MAX_LINE_LENGTH 512
#define MAX_FIELDS 6
#define MAX_NAME_LENGTH 64
#define MAX_FILE_SIZE (10u * 1024u * 1024u) /* 10 485 760 bytes */

/**
 * @brief Status codes returned by low-level socket and file I/O helpers.
 */
typedef enum {
    IO_OK = 0,             /**< Operation completed successfully. */
    IO_EOF = -1,           /**< Peer closed the connection. */
    IO_ERR = -2,           /**< Underlying send/recv/write error. */
    IO_LINE_TOO_LONG = -3, /**< Control line reached 512 bytes without '\n'. */
    IO_BAD_CHAR = -4,      /**< Control line contained a non-printable or non-ASCII byte. */
    IO_BAD_PARAM = -5      /**< Invalid buffer or capacity argument. */
} IoStatus;

/**
 * @brief Application-level protocol error codes.
 */
typedef enum {
    PROTO_OK = 0,           /**< No error. */
    PROTO_ERR_BAD_REQUEST,  /**< "ERR BAD_REQUEST\n" */
    PROTO_ERR_INVALID_NAME, /**< "ERR INVALID_NAME\n" */
    PROTO_ERR_INVALID_SIZE, /**< "ERR INVALID_SIZE\n" */
    PROTO_ERR_INVALID_PORT, /**< "ERR INVALID_PORT\n" */
    PROTO_ERR_NO_STORAGE,   /**< "ERR NO_STORAGE\n" */
    PROTO_ERR_FILE_EXISTS,  /**< "ERR FILE_EXISTS\n" */
    PROTO_ERR_NOT_FOUND,    /**< "ERR NOT_FOUND\n" */
    PROTO_ERR_IO            /**< "ERR IO\n" */
} ProtocolError;

/**
 * @brief Supported MiniStore control commands.
 */
typedef enum {
    CMD_UNKNOWN = -1, /**< Unrecognized command. */
    CMD_REGISTER,     /**< REGISTER <storage_port> */
    CMD_STORED,       /**< STORED <remote_name> <size> */
    CMD_PUT,          /**< PUT <remote_name> <size> */
    CMD_GET,          /**< GET <remote_name> */
    CMD_LIST,         /**< LIST */
    CMD_UPLOAD,       /**< UPLOAD <remote_name> <size> */
    CMD_DOWNLOAD      /**< DOWNLOAD <remote_name> */
} Command;

/**
 * @brief Connection context used to enforce which commands are legal on a socket.
 */
typedef enum {
    ROLE_COORDINATOR_NEW,     /**< First line on Coordinator: REGISTER, PUT, GET, or LIST. */
    ROLE_COORDINATOR_STORAGE, /**< Registered Storage connection on Coordinator: STORED only. */
    ROLE_STORAGE              /**< Client connection on Storage: UPLOAD or DOWNLOAD. */
} EndpointRole;

/**
 * @brief Parsed representation of a validated control request.
 */
typedef struct {
    char remote_name[MAX_NAME_LENGTH + 1]; /**< Validated remote file name (when applicable). */
    uint16_t storage_port;                 /**< Validated TCP port for REGISTER. */
    size_t size;                           /**< Validated file size in bytes. */
    Command command;                       /**< Parsed command identifier. */
} Request;

/**
 * @brief Split a control line in-place into space-separated fields.
 *
 * Rejects empty lines, leading/trailing/multiple spaces, non-printable ASCII
 * characters, and lines exceeding MAX_FIELDS tokens.
 *
 * @param line Null-terminated line buffer (modified in place).
 * @param fields Output array of pointers to each token (size at least MAX_FIELDS).
 * @param count_out Output pointer receiving the number of parsed fields.
 * @return PROTO_OK on success, PROTO_ERR_BAD_REQUEST otherwise.
 */
ProtocolError split_fields(char *line, char **fields, int *count_out);

/**
 * @brief Validate a remote file name against protocol rules.
 *
 * @param remote_name Null-terminated remote file name.
 * @return PROTO_OK if valid, PROTO_ERR_INVALID_NAME otherwise.
 */
ProtocolError validate_remote_name(const char *remote_name);

/**
 * @brief Convert a ProtocolError value to its wire-format error line.
 *
 * @param err ProtocolError code.
 * @return Null-terminated string ending with '\n', or "" for PROTO_OK.
 */
const char *protocol_error_str(ProtocolError err);

/**
 * @brief Parse an unsigned decimal ASCII integer strictly within [0, max_val].
 *
 * Accepts only ASCII digits '0'-'9' with no sign or whitespace.
 *
 * @param s Null-terminated decimal string.
 * @param max_val Maximum allowed value (inclusive).
 * @param out Output pointer receiving the parsed integer on success.
 * @return 0 on success, -1 on invalid format or overflow.
 */
int parse_uint_bounded(const char *s, size_t max_val, size_t *out);

/**
 * @brief Parse and validate a TCP port in the range 1..65535.
 *
 * @param s Null-terminated decimal string.
 * @param out Output pointer receiving the parsed port on success.
 * @return PROTO_OK on success, PROTO_ERR_INVALID_PORT otherwise.
 */
ProtocolError parse_port(const char *s, uint16_t *out);

/**
 * @brief Parse and validate tokenized fields for a given endpoint role.
 *
 * Checks command eligibility for the endpoint role first (returning
 * PROTO_ERR_BAD_REQUEST if disallowed), then field count, remote name,
 * and numeric arguments in the protocol-mandated error precedence order.
 *
 * @param fields Array of null-terminated field strings from split_fields().
 * @param count Number of tokens in fields.
 * @param role Connection role restricting which commands are accepted.
 * @param out Output Request structure populated on success.
 * @return PROTO_OK on success, or the first applicable ProtocolError.
 */
ProtocolError parse_request(char **fields, int count, EndpointRole role, Request *out);

#endif
