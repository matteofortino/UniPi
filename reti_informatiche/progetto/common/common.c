/**
 * @file common.c
 * @brief Shared protocol parsing and validation helpers.
 */
#include "common.h"

#include <string.h>

/**
 * @brief Validate a remote file name against protocol rules.
 *
 * Allowed characters: [A-Za-z0-9._-], length 1..64.
 * Disallowed: ".", any substring "..", and suffix ".part".
 *
 * @param remote_name Null-terminated remote file name to validate.
 * @return PROTO_OK if valid, PROTO_ERR_INVALID_NAME otherwise.
 */
ProtocolError validate_remote_name(const char *remote_name) {
    if (remote_name == NULL)
        return PROTO_ERR_INVALID_NAME;

    size_t length = strlen(remote_name);
    if (length < 1 || length > MAX_NAME_LENGTH)
        return PROTO_ERR_INVALID_NAME;

    if (strcmp(remote_name, ".") == 0 || strstr(remote_name, "..") != NULL)
        return PROTO_ERR_INVALID_NAME;

    if (length >= 5 && strcmp(remote_name + length - 5, ".part") == 0)
        return PROTO_ERR_INVALID_NAME;

    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)remote_name[i];
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                 c == '.' || c == '_' || c == '-';
        if (!ok)
            return PROTO_ERR_INVALID_NAME;
    }

    return PROTO_OK;
}

/**
 * @brief Split a control line in-place into space-separated fields.
 *
 * @param line Null-terminated line buffer (modified in place).
 * @param fields Output array of pointers to each field (size at least MAX_FIELDS).
 * @param count_out Output pointer receiving the number of parsed fields.
 * @return PROTO_OK on success, PROTO_ERR_BAD_REQUEST if malformed or too many fields.
 */
ProtocolError split_fields(char *line, char **fields, int *count_out) {
    if (line == NULL || fields == NULL || count_out == NULL)
        return PROTO_ERR_BAD_REQUEST;

    if (*line == '\0')
        return PROTO_ERR_BAD_REQUEST;

    char *field_start = line;
    size_t count = 0;

    for (char *p = line;; p++) {
        if (*p != '\0' && *p != ' ') {
            unsigned char c = (unsigned char)*p;
            if (c < 0x21 || c > 0x7e)
                return PROTO_ERR_BAD_REQUEST;
            continue;
        }

        if (p == field_start || count >= MAX_FIELDS)
            return PROTO_ERR_BAD_REQUEST;

        fields[count++] = field_start;

        if (*p == '\0')
            break;

        *p = '\0';
        field_start = p + 1;
    }

    *count_out = (int)count;
    return PROTO_OK;
}

/**
 * @brief Return the wire-format error line corresponding to a protocol error code.
 *
 * @param err ProtocolError code to convert.
 * @return Null-terminated error string ending with '\n', or "" for PROTO_OK/unknown.
 */
const char *protocol_error_str(ProtocolError err) {
    switch (err) {
    case PROTO_ERR_BAD_REQUEST:
        return "ERR BAD_REQUEST\n";
    case PROTO_ERR_INVALID_NAME:
        return "ERR INVALID_NAME\n";
    case PROTO_ERR_INVALID_SIZE:
        return "ERR INVALID_SIZE\n";
    case PROTO_ERR_INVALID_PORT:
        return "ERR INVALID_PORT\n";
    case PROTO_ERR_NO_STORAGE:
        return "ERR NO_STORAGE\n";
    case PROTO_ERR_FILE_EXISTS:
        return "ERR FILE_EXISTS\n";
    case PROTO_ERR_NOT_FOUND:
        return "ERR NOT_FOUND\n";
    case PROTO_ERR_IO:
        return "ERR IO\n";
    case PROTO_OK:
    default:
        return "";
    }
}

/**
 * @brief Parse an unsigned decimal ASCII integer bounded by a maximum value.
 *
 * @param s Null-terminated decimal string containing only digits '0'-'9'.
 * @param max_val Maximum allowed value (inclusive).
 * @param out Output pointer receiving the parsed integer on success.
 * @return 0 on success, -1 if empty, non-digit, or exceeding max_val.
 */
int parse_uint_bounded(const char *s, size_t max_val, size_t *out) {
    if (s == NULL || *s == '\0' || out == NULL)
        return -1;

    size_t val = 0;
    for (const char *p = s; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        size_t digit = (size_t)(*p - '0');
        if (digit > max_val || val > (max_val - digit) / 10)
            return -1;
        val = val * 10 + digit;
    }

    *out = val;
    return 0;
}

/**
 * @brief Parse and validate a TCP port number in the range 1..65535.
 *
 * @param s Null-terminated decimal string representing the port.
 * @param out Output pointer receiving the parsed port number on success.
 * @return PROTO_OK on success, PROTO_ERR_INVALID_PORT otherwise.
 */
ProtocolError parse_port(const char *s, uint16_t *out) {
    size_t val = 0;
    if (out == NULL || parse_uint_bounded(s, 65535, &val) < 0 || val == 0)
        return PROTO_ERR_INVALID_PORT;
    *out = (uint16_t)val;
    return PROTO_OK;
}

/**
 * @brief Parse and validate a file size in the range 0..MAX_FILE_SIZE.
 *
 * @param s Null-terminated decimal string representing the file size in bytes.
 * @param out Output pointer receiving the parsed size on success.
 * @return PROTO_OK on success, PROTO_ERR_INVALID_SIZE otherwise.
 */
static ProtocolError parse_size(const char *s, size_t *out) {
    size_t val = 0;
    if (parse_uint_bounded(s, MAX_FILE_SIZE, &val) < 0)
        return PROTO_ERR_INVALID_SIZE;
    *out = val;
    return PROTO_OK;
}

/**
 * @brief Map a command keyword string to its Command enum value.
 *
 * @param cmd Null-terminated command token (first field of a control line).
 * @return Corresponding Command value, or CMD_UNKNOWN if unrecognized.
 */
static Command parse_command(const char *cmd) {
    if (strcmp(cmd, "REGISTER") == 0)
        return CMD_REGISTER;
    if (strcmp(cmd, "STORED") == 0)
        return CMD_STORED;
    if (strcmp(cmd, "PUT") == 0)
        return CMD_PUT;
    if (strcmp(cmd, "GET") == 0)
        return CMD_GET;
    if (strcmp(cmd, "LIST") == 0)
        return CMD_LIST;
    if (strcmp(cmd, "UPLOAD") == 0)
        return CMD_UPLOAD;
    if (strcmp(cmd, "DOWNLOAD") == 0)
        return CMD_DOWNLOAD;
    return CMD_UNKNOWN;
}

/**
 * @brief Check whether a command is permitted for the given endpoint role.
 *
 * @param cmd Parsed command identifier.
 * @param role Connection role on the receiving server.
 * @return 1 if allowed, 0 otherwise.
 */
static int command_allowed_for_role(Command cmd, EndpointRole role) {
    switch (role) {
    case ROLE_COORDINATOR_NEW:
        return cmd == CMD_REGISTER || cmd == CMD_PUT || cmd == CMD_GET || cmd == CMD_LIST;
    case ROLE_COORDINATOR_STORAGE:
        return cmd == CMD_STORED;
    case ROLE_STORAGE:
        return cmd == CMD_UPLOAD || cmd == CMD_DOWNLOAD;
    default:
        return 0;
    }
}

/**
 * @brief Parse and validate tokenized control-line fields into a Request struct.
 *
 * Enforces endpoint role eligibility before argument checks so commands
 * belonging to another entity always produce ERR BAD_REQUEST.
 *
 * @param fields Array of null-terminated field strings produced by split_fields().
 * @param count Number of fields in the array.
 * @param role Endpoint role restricting valid commands on this connection.
 * @param out Output pointer to the Request structure to populate.
 * @return PROTO_OK on success, or the first applicable ProtocolError code.
 */
ProtocolError parse_request(char **fields, int count, EndpointRole role, Request *out) {
    if (fields == NULL || out == NULL || count <= 0)
        return PROTO_ERR_BAD_REQUEST;

    memset(out, 0, sizeof(*out));
    out->command = parse_command(fields[0]);

    if (!command_allowed_for_role(out->command, role))
        return PROTO_ERR_BAD_REQUEST;

    switch (out->command) {
    case CMD_REGISTER:
        if (count != 2)
            return PROTO_ERR_BAD_REQUEST;
        return parse_port(fields[1], &out->storage_port);

    case CMD_STORED:
    case CMD_PUT:
    case CMD_UPLOAD: {
        if (count != 3)
            return PROTO_ERR_BAD_REQUEST;
        ProtocolError err = validate_remote_name(fields[1]);
        if (err != PROTO_OK)
            return err;
        err = parse_size(fields[2], &out->size);
        if (err != PROTO_OK)
            return err;
        strcpy(out->remote_name, fields[1]);
        return PROTO_OK;
    }

    case CMD_GET:
    case CMD_DOWNLOAD: {
        if (count != 2)
            return PROTO_ERR_BAD_REQUEST;
        ProtocolError err = validate_remote_name(fields[1]);
        if (err != PROTO_OK)
            return err;
        strcpy(out->remote_name, fields[1]);
        return PROTO_OK;
    }

    case CMD_LIST:
        if (count != 1)
            return PROTO_ERR_BAD_REQUEST;
        return PROTO_OK;

    case CMD_UNKNOWN:
    default:
        return PROTO_ERR_BAD_REQUEST;
    }
}
