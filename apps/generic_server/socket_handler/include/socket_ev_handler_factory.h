#ifndef SOCKET_EV_HANDLER_FACTORY_H
#define SOCKET_EV_HANDLER_FACTORY_H

#include "abstract_config.h"
#include "abstract_errors.h"

#include "socket_const_def.h"

typedef struct sock_ev_handler sock_ev_handler_t;


ALLOC_MEM_FUNC sock_ev_handler_t *sock_ev_handler_create_handler(socket_type_t sock_type);
base_error_t sock_ev_handler_start_worker(sock_ev_handler_t *handler);
base_error_t sock_ev_handler_stop_worker(sock_ev_handler_t * handler);
void sock_ev_handler_destroy(sock_ev_handler_t *handler);

#endif /*SOCKET_EV_HANDLER_FACTORY_H*/