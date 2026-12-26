#ifndef BASE_FD_MON_H
#define BASE_FD_MON_H
#include "abstract_enum.h"
#include "abstract_event.h"

scheduler_mon_t * open_scheduler(const char *name, mon_type_t type);
int register_handler(scheduler_mon_t *scheduler, struct mon_request_info *handler);
int unregister_handler(scheduler_mon_t *scheduler, int fd);
void close_scheduler(scheduler_mon_t *mon);
int start_scheduler(scheduler_mon_t *mon);
#endif /*BASE_FD_MON_H*/
