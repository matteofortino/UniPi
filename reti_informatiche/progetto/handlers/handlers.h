/**
 * @file
 * @brief handlers hander file
 */
#ifndef HANDLERS_H
#define HANDLERS_H
#include <stdint.h>
#include "../coordinator.h"

int get_storage_slot_by_fd(int fd);
void clear_storage(int fd);
int find_file_slot(void);
int find_storage_slot(void);
ProtocolError handle_register(int fd, uint16_t port, uint32_t *out_id);
ProtocolError handle_stored(int fd, uint32_t sid, size_t size, char *remote_name);
ProtocolError handle_put(int fd, const char *remote_name);
ProtocolError handle_get(int fd, const char *remote_name);
ProtocolError handle_list(int fd);
int handle_client(int client_fd, int coordinator_fd, const char *storage_dir);
#endif
