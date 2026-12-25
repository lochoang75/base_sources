#ifndef SOCKET_SERVER_INFO_H
#define SOCKET_SERVER_INFO_H
#include <stdint.h>

#include "socket_const_def.h"
#include "socket_ev_handler_factory.h"

#define SOCKET_SERVER_ADDR_MAX_LEN      (256)

typedef struct socket_ser_init_info {
    char address[SOCKET_SERVER_ADDR_MAX_LEN];
    uint32_t port;
    socket_type_t sock_type;
} socket_ser_init_info_t;

typedef struct socket_ser_info socket_ser_info_t;

ALLOC_MEM_FUNC socket_ser_info *make_socket_server_obj(const socket_ser_init_info_t *init_info);
base_error_t socket_server_start();


#endif /*SOCKET_SERVER_INFO_H*/