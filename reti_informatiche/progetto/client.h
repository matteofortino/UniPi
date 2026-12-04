/**
 * @file
 * @brief Client declarations for MiniStore.
 */
#ifndef CLIENT_H
#define CLIENT_H

#include <stdint.h>

int connect_tcp(const char *ip, uint16_t port);
int client_put(uint16_t coord_port, const char *local_file, char *remote_name);
int client_get(uint16_t coord_port, char *remote_name, const char *local_file);
int client_list(uint16_t coord_port);

#endif
