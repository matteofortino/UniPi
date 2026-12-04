/**
 * @file client.h
 * @brief MiniStore CLI client declarations.
 */
#ifndef CLIENT_H
#define CLIENT_H

#include <stdint.h>

/**
 * @brief Open a TCP/IPv4 connection to ip:port.
 *
 * @param ip Dotted-quad IPv4 address string (e.g., "127.0.0.1").
 * @param port Destination TCP port in host byte order.
 * @return Connected socket file descriptor, or -1 on error.
 */
int connect_tcp(const char *ip, uint16_t port);

/**
 * @brief Upload local_file to MiniStore under remote_name.
 *
 * @param coord_port Coordinator TCP port.
 * @param local_file Path to the local source file.
 * @param remote_name Target remote file name in MiniStore.
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on any error.
 */
int client_put(uint16_t coord_port, const char *local_file, const char *remote_name);

/**
 * @brief Download remote_name from MiniStore into local_file.
 *
 * @param coord_port Coordinator TCP port.
 * @param remote_name Remote file name to retrieve.
 * @param local_file Destination local file path.
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on any error.
 */
int client_get(uint16_t coord_port, const char *remote_name, const char *local_file);

/**
 * @brief Query the Coordinator for the list of available files and print them.
 *
 * @param coord_port Coordinator TCP port.
 * @return EXIT_SUCCESS on success, EXIT_FAILURE on any error.
 */
int client_list(uint16_t coord_port);

#endif
