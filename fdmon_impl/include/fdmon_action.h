#ifndef FDMON_ACTION_H
#define FDMON_ACTION_H
#include "abstract_event.h"

struct scheduler_action {
    void *mon_obj;
    scheduler_mon_t *container;
    void (*close_action)(struct scheduler_action *action);
    int (*handler_register)(struct scheduler_action *action, struct mon_request_info *handler);
    int (*handler_unregister)(struct scheduler_action *action, int fd);
    int (*start_scheduler)(struct scheduler_action *action);
};

#endif /*FDMON_ACTION_H */