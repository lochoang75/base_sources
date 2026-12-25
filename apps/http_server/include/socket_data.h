#ifndef SOCKET_DATA_H
#define SOCKET_DATA_H
#include <stdint.h>
#include <stdlib.h>

#include "abstract_config.h"
#include "abstract_errors.h"

typedef struct socket_data socket_data_t;

ALLOC_MEM_FUNC socket_data_t *socket_data_alloc_empty(const size_t data_size);
ALLOC_MEM_FUNC socket_data_t *socket_data_alloc_with_data(const char *data, const size_t size);
base_error_t socket_data_set_src_addr(socket_data_t *data, const int32_t src_addr);
base_error_t socket_data_set_dest_addr(socket_data_t *data, const int32_t dest_addr);
ALLOC_MEM_FUNC socket_data_t *socket_data_clone_inst(const socket_data_t *base);
base_error_t socket_data_set_data(socket_data_t *data, const char *bufffer, const size_t size);
base_error_t socket_data_get_data(socket_data_t *data, char *buffer, size_t max_size, size_t *num_read);
base_error_t socket_data_ref_data(socket_data_t *data, char **buffer, size_t *size);
void socket_data_destroy(socket_data_t *data);

#endif /*SOCKET_DATA_H*/