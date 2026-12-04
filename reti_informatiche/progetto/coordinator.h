/**
 * @file coordinator.h
 * @brief Coordinator state definitions and worker thread declarations.
 */
#ifndef COORDINATOR_H
#define COORDINATOR_H

#include "common/common.h"

#include <pthread.h>

#define MAX_STORAGES 100
#define MAX_FILES 1024

/**
 * @brief Represents an active Storage server registered with the Coordinator.
 */
typedef struct {
    int8_t valid;  /**< Non-zero if this slot holds an active Storage. */
    uint32_t id;   /**< Monotonically increasing Storage ID (starting from 1). */
    uint16_t port; /**< Listening TCP port of the Storage server. */
    int fd;        /**< Persistent control socket fd for this Storage. */
} Storage;

/**
 * @brief Represents a file entry stored in the Coordinator metadata index.
 */
typedef struct {
    int8_t valid;                          /**< Non-zero if this index slot is occupied. */
    size_t size;                           /**< File size in bytes. */
    char remote_name[MAX_NAME_LENGTH + 1]; /**< Unique remote file name. */
    uint32_t storage_id;                   /**< ID of the Storage hosting this file. */
} File;

extern pthread_mutex_t state_mutex;
extern Storage storage[MAX_STORAGES];
extern uint32_t storage_id;
extern File files[MAX_FILES];

/**
 * @brief Initialize all slots of the active Storage table to empty.
 *
 * @param storage_table Array of MAX_STORAGES Storage entries.
 */
void initialize_storage(Storage *storage_table);

/**
 * @brief Worker thread entry point serving a single accepted TCP connection.
 *
 * Distinguishes Storage persistent connections (REGISTER + STORED loop) from
 * one-shot Client connections (PUT, GET, LIST) based on the first control line.
 *
 * @param arg Heap-allocated pointer to the accepted socket fd (freed by worker).
 * @return Always returns NULL via pthread_exit().
 */
void *worker(void *arg);

#endif
