/**
 * @file storage.h
 * @brief Storage server helper declarations.
 */
#ifndef STORAGE_H
#define STORAGE_H

/**
 * @brief Check whether path exists and refers to a directory.
 *
 * @param path Filesystem path to check.
 * @return 1 if path exists and is a directory, 0 otherwise.
 */
int directory_exists(const char *path);

#endif
