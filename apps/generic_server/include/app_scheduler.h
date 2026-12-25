#ifndef APP_SCHEDULER_H
#define APP_SCHEDULER_H

#include "abstract_config.h"
#include "abstract_errors.h"
#include "abstract_fd_mon.h"

ALLOC_MEM_FUNC base_error_t init_app_main_scheduler(void);
base_error_t start_app_main_scheduler(void);
base_error_t stop_app_main_scheduler(void);
void cleanup_app_main_scheduler(void);

#endif /*APP_SCHEDULER_H*/