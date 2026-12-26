#ifndef EVENT_FD_HANDLER_H
#define EVENT_FD_HANDLER_H
#include <stdint.h>

#include "abstract_config.h"
#include "fdmon_action.h"

typedef struct event_fd_handler event_fd_handler_t;
typedef void (*event_fd_callback_t)(void *user_data);

ALLOC_MEM_FUNC event_fd_handler_t *make_new_event_fd_handler(event_fd_callback_t cb, void *user_data);
int register_event_fd_to_action(struct scheduler_action *action, event_fd_handler_t *handler);
int event_fd_trigger_new_event(event_fd_handler_t *handler, uint64_t code);
void destroy_event_fd_handler(event_fd_handler_t *handler);
#endif /*EVENT_FD_HANDLER_H*/