/**
 * @file
 * @brief contains handler functions
 */
#include "handlers.h"
#include "../io/io.h"
#include <errno.h>
#include <sys/stat.h>
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>

/**
 * @brief find a free slot in the storage array
 * @param void
 * @return int the index of the first free slot, -1 if the array is full
 */
int find_storage_slot(void) {
    for (int i = 0; i < MAX_STORAGES; i++) {
        if (!storage[i].valid)
            return i;
    }
    return -1;
}

/**
 * @brief returs the index of a storage based on its file descriptor
 * @param fd int storage file descriptor
 * @return int the index of the storage, -1 if it's not found
 */
int get_storage_slot_by_fd(int fd) {
    for (int i = 0; i < MAX_STORAGES; i++) {
        if (storage[i].valid && storage[i].fd == fd)
            return i;
    }
    return -1;
}

/**
 * @brief frees the index in the storage array of the storage with file desctiptor fd
 *        and clears the file associated with that storage
 * @param fd int storage's file descriptor
 * @return void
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

    printf("Storage %u disconnected\n", sid);

    pthread_mutex_unlock(&state_mutex);
}
/**
 * @brief find a free slot to save a file
 * @param void
 * @return the index of the first free slot, -1 if the array is full
 */
int find_file_slot(void) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files[i].valid)
            return i;
    }
    return -1;
}

/**
 * @brief register a new storage
 * @param fd int storage file descriptor
 * @param port uint16_t storage port
 * @param out_id uint32_t* a pointer to storage's id assigned by the coordinator
 * @return ProtocolError PROTO_OK on success, != PROTO_OK on failure
 */
ProtocolError handle_register(int fd, uint16_t port, uint32_t *out_id) {
    pthread_mutex_lock(&state_mutex);

    int slot = find_storage_slot();
    if (slot < 0) {
        pthread_mutex_unlock(&state_mutex);
        const char *err = protocol_error_str(PROTO_ERR_IO);
        send_all(fd, err, strlen(err));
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
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        clear_storage(fd);
        return PROTO_ERR_IO;
    }
    *out_id = id;
    return PROTO_OK;
}
/**
 * @brief find a file by its remote_name
 * @param remote_name const char * file name
 * @return int 1 if the file exists, 0 if the file doesn't exists
 */
int find_file(const char *remote_name) {
    if (remote_name == NULL)
        return 0;
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files[i].valid)
            continue;
        if (strcmp(remote_name, files[i].remote_name) == 0) {
            return 1;
        }
    }
    return 0;
}

/**
 * @brief handles a stored message
 * @param fd int storage file descriptor
 * @param uint32_t sid storage id
 * @param size size_t file size
 * @param remote_name char * file name
 * @return ProtocolError PROTO_OK on success, != PROTO_OK on failure
 */
ProtocolError handle_stored(int fd, uint32_t sid, size_t size, char *remote_name) {
    pthread_mutex_lock(&state_mutex);
    if (sid == 0 || remote_name == NULL) {
        pthread_mutex_unlock(&state_mutex);
        return PROTO_ERR_BAD_REQUEST;
    }
    if (find_file(remote_name) == 1) {
        pthread_mutex_unlock(&state_mutex);
        send_error(fd, PROTO_ERR_FILE_EXISTS);
        return PROTO_ERR_FILE_EXISTS;
    }

    int slot = find_file_slot();
    if (slot < 0) {
        pthread_mutex_unlock(&state_mutex);
        send_error(fd, PROTO_ERR_IO);
        return PROTO_ERR_IO;
    }

    files[slot].valid = 1;
    files[slot].size = size;
    files[slot].storage_id = sid;
    strcpy(files[slot].remote_name, remote_name);

    pthread_mutex_unlock(&state_mutex);

    char resp[] = "ACK\n";
    int len = strlen(resp);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        clear_storage(fd);
        return PROTO_ERR_IO;
    }
    return PROTO_OK;
}
/**
 * @brief send back the id, address, and port of the storage that will contain the file remote_name
 * @param fd int receiver file descriptor
 * @param remote_name const char * pointer to the file name
 * @return ProtocolError PROTO_OK on success, != PROTO_OK on failure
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
        send_error(fd, PROTO_ERR_NO_STORAGE);
        return PROTO_ERR_NO_STORAGE;
    }

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "STORE %u %s %u\n", min_id, LOCALHOST, port);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        // clear_storage(fd);
        return PROTO_ERR_IO;
    }

    return PROTO_OK;
}
/**
 * @brief send back the id, address, and port of the storage containing the file remote_name
 * @param fd int receiver file descriptor
 * @param remote_name const char * pointer to the file name
 * @return ProtocolError PROTO_OK on success, != PROTO_OK on failure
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
    for (int i = 0; i < MAX_STORAGES; i++) {
        if (!storage[i].valid)
            continue;

        for (int j = 0; j < MAX_FILES; j++) {
            if (!files[j].valid)
                continue;

            if (storage[i].id == files[j].storage_id &&
                strcmp(remote_name, files[j].remote_name) == 0) {
                sid = storage[i].id;
                port = storage[i].port;
                size = files[j].size;
                break;
            }
        }
    }

    pthread_mutex_unlock(&state_mutex);
    if (sid == 0 || port == 0) {
        send_error(fd, PROTO_ERR_NOT_FOUND);
        return PROTO_ERR_NOT_FOUND;
    }

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "FOUND %u %s %u %zu\n", sid, LOCALHOST, port, size);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        // clear_storage(fd);
        return PROTO_ERR_IO;
    }
    return PROTO_OK;
}
/**
 * @brief helper to sort the files alphabetically by remote name
 * @param file1 const void * pointer to first file
 * @param file2 const void * pointer to second file
 * @return int, same as strcmp
 */
int cmp_files(const void *file1, const void *file2) {
    const File *a = (const File *)file1;
    const File *b = (const File *)file2;
    return strcmp(a->remote_name, b->remote_name);
}
/**
 * @brief list allt he files
 * @param fd int receiver file descriptor
 * @return ProtocolError PROTO_OK on success, !=PROTO_OK on failure
 */
ProtocolError handle_list(int fd) {
    pthread_mutex_lock(&state_mutex);

    File snapshot[MAX_FILES];
    int count = 0;
    for (int i = 0; i < MAX_FILES; i++) {
        if (!files[i].valid)
            continue;
        snapshot[count] = files[i];
        count++;
    }
    pthread_mutex_unlock(&state_mutex);
    qsort(snapshot, count, sizeof(File), cmp_files);

    char resp[MAX_LINE_LENGTH];
    int len = snprintf(resp, sizeof(resp), "FILES %d\n", count);
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        // clear_storage(fd);
        return PROTO_ERR_IO;
    }
    for (int i = 0; i < count; i++) {

        len = snprintf(resp, sizeof(resp), "FILE %s %zu %u\n", snapshot[i].remote_name,
                       snapshot[i].size, snapshot[i].storage_id);
        if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
            // clear_storage(fd);
            return PROTO_ERR_IO;
        }
    }
    len = snprintf(resp, sizeof(resp), "END\n");
    if (len < 0 || (size_t)len >= sizeof(resp) || send_all(fd, resp, (size_t)len) != IO_OK) {
        // clear_storage(fd);
        return PROTO_ERR_IO;
    }

    return PROTO_OK;
}

//
//
//
//
//
//
//
//
