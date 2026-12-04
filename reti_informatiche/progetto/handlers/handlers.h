/**
 * @file handlers.h
 * @brief Request handler declarations for Coordinator and Storage servers.
 */
#ifndef HANDLERS_H
#define HANDLERS_H

#include <stdint.h>
#include "../coordinator.h"

/**
 * @brief Find the storage table index associated with a persistent socket fd.
 *
 * Caller must hold state_mutex.
 *
 * @param fd Persistent control socket file descriptor.
 * @return Slot index in [0, MAX_STORAGES - 1], or -1 if not found.
 */
int get_storage_slot_by_fd(int fd);

/**
 * @brief Remove the Storage associated with fd and purge all of its indexed files.
 *
 * @param fd Persistent control socket file descriptor.
 */
void clear_storage(int fd);

/**
 * @brief Find the first free slot in the Coordinator file index.
 *
 * Caller must hold state_mutex.
 *
 * @return Free slot index in [0, MAX_FILES - 1], or -1 if full.
 */
int find_file_slot(void);

/**
 * @brief Find the first free slot in the Coordinator active Storage table.
 *
 * Caller must hold state_mutex.
 *
 * @return Free slot index in [0, MAX_STORAGES - 1], or -1 if full.
 */
int find_storage_slot(void);

/**
 * @brief Handle a Storage REGISTER command and reply with REGISTERED <id>.
 *
 * @param fd Persistent Storage socket file descriptor.
 * @param port Listening TCP port advertised by the Storage.
 * @param out_id Output pointer receiving the newly assigned storage_id.
 * @return PROTO_OK on success, or an error code on failure.
 */
ProtocolError handle_register(int fd, uint16_t port, uint32_t *out_id);

/**
 * @brief Handle a Storage STORED notification, update the index, and reply ACK.
 *
 * @param fd Persistent Storage socket file descriptor.
 * @param sid Storage ID of the sender.
 * @param size Size of the stored file in bytes.
 * @param remote_name Validated remote file name.
 * @return PROTO_OK on success, or an error code on failure.
 */
ProtocolError handle_stored(int fd, uint32_t sid, size_t size, const char *remote_name);

/**
 * @brief Handle a Client PUT command and reply STORE <id> 127.0.0.1 <port>.
 *
 * @param fd Client socket file descriptor.
 * @param remote_name Validated remote file name.
 * @return PROTO_OK on success, or an error code on failure.
 */
ProtocolError handle_put(int fd, const char *remote_name);

/**
 * @brief Handle a Client GET command and reply FOUND <id> 127.0.0.1 <port> <size>.
 *
 * @param fd Client socket file descriptor.
 * @param remote_name Validated remote file name.
 * @return PROTO_OK on success, or an error code on failure.
 */
ProtocolError handle_get(int fd, const char *remote_name);

/**
 * @brief Handle a Client LIST command and send the lexicographically sorted index.
 *
 * @param fd Client socket file descriptor.
 * @return PROTO_OK on success, or PROTO_ERR_IO on failure.
 */
ProtocolError handle_list(int fd);

/**
 * @brief Serve a single Client UPLOAD or DOWNLOAD connection on a Storage server.
 *
 * @param client_fd Accepted Client socket file descriptor.
 * @param coordinator_fd Persistent control socket to the Coordinator.
 * @param storage_dir Local directory where files are stored.
 * @return 1 if the Coordinator connection is still healthy, 0 if it died.
 */
int handle_client(int client_fd, int coordinator_fd, const char *storage_dir);

#endif
