/**
 * @file coordinator_handlers.c
 * @brief Coordinator request handlers for REGISTER, STORED, PUT, GET, and LIST.
 */
#include "handlers.h"
#include "../io/io.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Find the first free slot in the active Storage table.
 *
 * Caller must hold state_mutex.
 *
 * @return Index of the first free slot, or -1 if the table is full.
 */
int find_storage_slot(void) {
    for (int i = 0; i < MAX_STORAGES; i++) {
        if (!storage[i].valid)
            return i;
    }
    return -1;
}

/**
 * @brief Find the Storage table index corresponding to a socket file descriptor.
 *
 * Caller must hold state_mutex.
 *
 * @param fd Persistent Storage socket file descriptor.
 * @return Index in storage[], or -1 if not found.
 */
int get_storage_slot_by_fd(int fd) {
    for (int i = 0; i < MAX_STORAGES; i++) {
        if (storage[i].valid && storage[i].fd == fd)
            return i;
    }
    return -1;
}

/**
 * @brief Deregister the Storage owning fd and remove all files hosted on it.
 *
 * Safe to call on Client descriptors (no-op if fd is not a registered Storage).
 *
 * @param fd Socket file descriptor being closed.
 */
void clear_storage(int fd) {
    pthread_mutex_lock(&state_mutex);
    int slot = get_storage_slot_by_fd(fd);
    if (slot < 0) {
        pthread_mutex_unlock(&state_mutex);
        return;
    }

    uint32_t sid = storage[slot].id;
    storage[slot].port = 0;
    storage[slot].valid = 0;
    storage[slot].id = 0;
    storage[slot].fd = -1;

    for (int i = 0; i < MAX_FILES; i++) {
        if (files[i].valid && files[i].storage_id == sid) {
            files[i].valid = 0;
        }
    }

    pthread_mutex_unlock(&state_mutex);
    printf("[Coordinator fd=%d] Storage %u disconnected\n", fd, sid);
}

/**
 * @brief Find the first free slot in the file metadata index.
 *
 * Caller must hold state_mutex.
 *
 * @return Index of the first free slot, or -1 if the index is full.
 */
int find_file_slot(void) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files[i].valid)
            return i;
    }
    return -1;
}

/**
 * @brief Check whether a remote_name is currently present in the file index.
 *
 * Caller must hold state_mutex.
 *
 * @param remote_name Null-terminated remote file name.
 * @return 1 if present, 0 otherwise.
 */
static int find_file(const char *remote_name) {
    if (remote_name == NULL)
        return 0;
    for (int i = 0; i < MAX_FILES; i++) {
        if (files[i].valid && strcmp(remote_name, files[i].remote_name) == 0)
            return 1;
    }
    return 0;
}

/**
 * @brief Register a new Storage server and send back REGISTERED <storage_id>.
 *
 * Assigns a strictly increasing storage_id starting at 1 (never reused).
 *
 * @param fd Persistent Storage socket file descriptor.
 * @param port Listening TCP port advertised by the Storage.
 * @param out_id Output pointer receiving the assigned storage_id on success.
 * @return PROTO_OK on success, PROTO_ERR_IO if table full or send fails.
 */
ProtocolError handle_register(int fd, uint16_t port, uint32_t *out_id) {
    pthread_mutex_lock(&state_mutex);

    int slot = find_storage_slot();
    if (slot < 0) {
        pthread_mutex_unlock(&state_mutex);
        send_error(fd, PROTO_ERR_IO);
        return PROTO_ERR_IO;
    }

    uint32_t id = storage_id++;
    storage[slot].valid = 1;
    storage[slot].id = id;
    storage[slot].port = port;
    storage[slot].fd = fd;
    pthread_mutex_unlock(&state_mutex);

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "REGISTERED %u\n", id);
    printf("[Coordinator fd=%d] -> %s", fd, resp);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        clear_storage(fd);
        return PROTO_ERR_IO;
    }

    *out_id = id;
    return PROTO_OK;
}

/**
 * @brief Process a STORED notification from a registered Storage and reply ACK.
 *
 * @param fd Persistent Storage socket file descriptor.
 * @param sid ID of the Storage sending the notification.
 * @param size Size of the stored file in bytes.
 * @param remote_name Validated remote file name.
 * @return PROTO_OK on success, PROTO_ERR_FILE_EXISTS if duplicate, or PROTO_ERR_IO.
 */
ProtocolError handle_stored(int fd, uint32_t sid, size_t size, const char *remote_name) {
    pthread_mutex_lock(&state_mutex);
    if (sid == 0 || remote_name == NULL) {
        pthread_mutex_unlock(&state_mutex);
        return PROTO_ERR_BAD_REQUEST;
    }

    if (find_file(remote_name)) {
        pthread_mutex_unlock(&state_mutex);
        printf("[Coordinator fd=%d] -> %s", fd, protocol_error_str(PROTO_ERR_FILE_EXISTS));
        send_error(fd, PROTO_ERR_FILE_EXISTS);
        return PROTO_ERR_FILE_EXISTS;
    }

    int slot = find_file_slot();
    if (slot < 0) {
        pthread_mutex_unlock(&state_mutex);
        printf("[Coordinator fd=%d] -> %s", fd, protocol_error_str(PROTO_ERR_IO));
        send_error(fd, PROTO_ERR_IO);
        return PROTO_ERR_IO;
    }

    files[slot].valid = 1;
    files[slot].size = size;
    files[slot].storage_id = sid;
    strcpy(files[slot].remote_name, remote_name);
    pthread_mutex_unlock(&state_mutex);

    printf("[Coordinator fd=%d] -> ACK\n", fd);
    if (send_all(fd, "ACK\n", 4) != IO_OK) {
        clear_storage(fd);
        return PROTO_ERR_IO;
    }
    return PROTO_OK;
}

/**
 * @brief Handle a Client PUT request by selecting the active Storage with lowest ID.
 *
 * Does not reserve remote_name; the index is updated only upon STORED from Storage.
 *
 * @param fd Client socket file descriptor.
 * @param remote_name Validated remote file name.
 * @return PROTO_OK on success, or PROTO_ERR_FILE_EXISTS / PROTO_ERR_NO_STORAGE / PROTO_ERR_IO.
 */
ProtocolError handle_put(int fd, const char *remote_name) {
    pthread_mutex_lock(&state_mutex);

    if (remote_name == NULL) {
        pthread_mutex_unlock(&state_mutex);
        send_error(fd, PROTO_ERR_BAD_REQUEST);
        return PROTO_ERR_BAD_REQUEST;
    }

    if (find_file(remote_name)) {
        pthread_mutex_unlock(&state_mutex);
        printf("[Coordinator fd=%d] -> %s", fd, protocol_error_str(PROTO_ERR_FILE_EXISTS));
        send_error(fd, PROTO_ERR_FILE_EXISTS);
        return PROTO_ERR_FILE_EXISTS;
    }

    uint32_t min_id = 0;
    uint16_t port = 0;
    for (int i = 0; i < MAX_STORAGES; i++) {
        if (!storage[i].valid)
            continue;
        if (min_id == 0 || storage[i].id < min_id) {
            min_id = storage[i].id;
            port = storage[i].port;
        }
    }

    pthread_mutex_unlock(&state_mutex);

    if (min_id == 0 || port == 0) {
        printf("[Coordinator fd=%d] -> %s", fd, protocol_error_str(PROTO_ERR_NO_STORAGE));
        send_error(fd, PROTO_ERR_NO_STORAGE);
        return PROTO_ERR_NO_STORAGE;
    }

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "STORE %u %s %u\n", min_id, LOCALHOST, port);
    printf("[Coordinator fd=%d] -> %s", fd, resp);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK)
        return PROTO_ERR_IO;

    return PROTO_OK;
}

/**
 * @brief Handle a Client GET request and return the hosting Storage endpoint and size.
 *
 * @param fd Client socket file descriptor.
 * @param remote_name Validated remote file name.
 * @return PROTO_OK on success, PROTO_ERR_NOT_FOUND if absent, or PROTO_ERR_IO.
 */
ProtocolError handle_get(int fd, const char *remote_name) {
    pthread_mutex_lock(&state_mutex);

    if (remote_name == NULL) {
        pthread_mutex_unlock(&state_mutex);
        send_error(fd, PROTO_ERR_BAD_REQUEST);
        return PROTO_ERR_BAD_REQUEST;
    }

    uint32_t sid = 0;
    uint16_t port = 0;
    size_t size = 0;

    for (int j = 0; j < MAX_FILES; j++) {
        if (!files[j].valid || strcmp(remote_name, files[j].remote_name) != 0)
            continue;

        for (int i = 0; i < MAX_STORAGES; i++) {
            if (storage[i].valid && storage[i].id == files[j].storage_id) {
                sid = storage[i].id;
                port = storage[i].port;
                size = files[j].size;
                break;
            }
        }
        break;
    }

    pthread_mutex_unlock(&state_mutex);

    if (sid == 0 || port == 0) {
        printf("[Coordinator fd=%d] -> %s", fd, protocol_error_str(PROTO_ERR_NOT_FOUND));
        send_error(fd, PROTO_ERR_NOT_FOUND);
        return PROTO_ERR_NOT_FOUND;
    }

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "FOUND %u %s %u %zu\n", sid, LOCALHOST, port, size);
    printf("[Coordinator fd=%d] -> %s", fd, resp);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK)
        return PROTO_ERR_IO;

    return PROTO_OK;
}

/**
 * @brief Comparator for qsort() ordering File entries byte-by-byte by remote_name.
 *
 * @param file1 Pointer to first File entry.
 * @param file2 Pointer to second File entry.
 * @return Result of strcmp(a->remote_name, b->remote_name).
 */
static int cmp_files(const void *file1, const void *file2) {
    const File *a = (const File *)file1;
    const File *b = (const File *)file2;
    return strcmp(a->remote_name, b->remote_name);
}

/**
 * @brief Handle a Client LIST request by sending all indexed files sorted by remote_name.
 *
 * Copies a snapshot of the index under state_mutex, then sorts and streams
 * the response outside the lock.
 *
 * @param fd Client socket file descriptor.
 * @return PROTO_OK on success, PROTO_ERR_IO on allocation or send error.
 */
ProtocolError handle_list(int fd) {
    File *snapshot = malloc(MAX_FILES * sizeof(File));
    if (snapshot == NULL) {
        send_error(fd, PROTO_ERR_IO);
        return PROTO_ERR_IO;
    }

    pthread_mutex_lock(&state_mutex);
    int count = 0;
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files[i].valid)
            continue;
        snapshot[count++] = files[i];
    }
    pthread_mutex_unlock(&state_mutex);

    if (count > 1)
        qsort(snapshot, (size_t)count, sizeof(File), cmp_files);

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "FILES %d\n", count);
    printf("[Coordinator fd=%d] -> %s", fd, resp);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        free(snapshot);
        return PROTO_ERR_IO;
    }

    for (int i = 0; i < count; i++) {
        len = snprintf(resp, sizeof(resp), "FILE %s %zu %u\n", snapshot[i].remote_name,
                       snapshot[i].size, snapshot[i].storage_id);
        printf("[Coordinator fd=%d] -> %s", fd, resp);
        if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
            free(snapshot);
            return PROTO_ERR_IO;
        }
    }

    free(snapshot);

    printf("[Coordinator fd=%d] -> END\n", fd);
    if (send_all(fd, "END\n", 4) != IO_OK)
        return PROTO_ERR_IO;

    return PROTO_OK;
}
