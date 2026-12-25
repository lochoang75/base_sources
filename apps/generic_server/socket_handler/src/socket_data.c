#include "socket_data.h"
#include <stdlib.h>
#include <errno.h>

#include "blogger.h"

#define TOTAL_SOCKET_DATA_SIZE(data_size)  (sizeof(struct socket_data) + (data_size))
struct socket_data
{
    int32_t src_addr;
    int32_t dest_addr;
    uint32_t data_size;
    char buffer[0];
};

socket_data_t *socket_data_alloc_empty(const size_t data_size)
{
    socket_data_t *sock_data = malloc(TOTAL_SOCKET_DATA_SIZE(data_size));
    if (sock_data == NULL)
    {
        BLOG(LOG_ERR, "Failed to allocate memory size %u, errno %d", TOTAL_SOCKET_DATA_SIZE(data_size), errno);
        return NULL;
    }
    BLOG(LOG_DEBUG, "Memory allocate at %p", sock_data);
    memset(sock_data, 0, TOTAL_SOCKET_DATA_SIZE(data_size));
    sock_data->data_size = data_size;
    return sock_data;
}

socket_data_t *socket_data_alloc_with_data(const char *data, const size_t size)
{
    socket_data_t *sock_data = socket_data_alloc_empty(size);
    if (sock_data == NULL)
    {
        return NULL;
    }
    memcpy(sock_data->buffer, data, size);
    sock_data->data_size = size;
    return sock_data;
}

base_error_t socket_data_set_src_addr(socket_data_t *data, const int32_t src_addr)
{
    if (data == NULL)
    {
        BLOG(LOG_ERR, "Input memory is NULL");
        return kINVALID_MEM;
    }
    data->src_addr = src_addr;
    return kSUCCESS;
}

base_error_t socket_data_set_dest_addr(socket_data_t *data, const int32_t dest_addr)
{
    if (data == NULL)
    {
        BLOG(LOG_ERR, "Input memory is NULL");
        return kINVALID_MEM;
    }
    data->dest_addr = dest_addr;
    return kSUCCESS;
}

socket_data_t *socket_data_clone_inst(const socket_data_t *base)
{
    if (base == NULL)
    {
        BLOG(LOG_ERR, "Input instance is NULL");
        return NULL;
    }
    socket_data_t *sock_data = socket_data_alloc_with_data(base->buffer, base->data_size);
    if (sock_data == NULL)
    {
        return NULL;
    }
    sock_data->src_addr = base->src_addr;
    sock_data->dest_addr = base->dest_addr;
    return sock_data;
}

base_error_t socket_data_get_data(socket_data_t *data, char *buffer, size_t max_size, size_t *num_read)
{
    if (data == NULL || buffer == NULL || max_size < data->data_size)
    {
        BLOG(LOG_ERR, "Failed to get data, inst (%p), buffer (%p), max_size (%u)",
            data, buffer, max_size);
        return kINVALID_INPUT;
    }
    memcpy(buffer, data->buffer, data->data_size);
    *num_read = data->data_size;
    return kSUCCESS;
}

base_error_t socket_data_ref_data(socket_data_t *data, char **buffer, size_t *num_read)
{
    if (data == NULL)
    {
        BLOG(LOG_ERR, "Failed to ref data, data is NULL");
        return kINVALID_MEM;
    }
    *buffer = data->buffer;
    *num_read = data->data_size;
    return kSUCCESS;
}

base_error_t socket_data_set_data(socket_data_t *data, const char *buffer, const size_t size)
{
    if (data == NULL || buffer == NULL || size > data->data_size)
    {
        BLOG(LOG_ERR, "Failed to set data, data (%p), buffer (%p), size (%u)",
                        data, buffer, size);
        return kINVALID_INPUT;
    }
    memcpy(data->buffer, buffer, size);
    return kSUCCESS;
}

void socket_data_destroy(socket_data_t *data)
{
    free(data);
    BLOG(LOG_DEBUG, "Memory free at %p", data);
}
