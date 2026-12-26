#include "epollfd_mon.h"

#include <stdlib.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <errno.h>


#include "linked_list.h"
#include "blogger.h"

#include "fdmon_action.h"
#include "event_fd_handler.h"

#define EPOLL_MAX_EVENTS 1024
#define EPOLL_EVFD_NAME     "EPOLL_MAIN_EVFD"
static const uint64_t kWakeUpMainThread = 133;

struct epoll_event_handler {
    int fd;
    struct epoll_event event;
    struct list_node node;
    struct mon_request_info info[0];
};

typedef enum epoll_mon_op {
    eEPOLL_OP_ADD = 0,
    eEPOLL_OP_DEL,
    eEPOLL_OP_CLOSE,
} epoll_mon_op_t;

struct epoll_mon_request {
    epoll_mon_op_t op;
    struct list_node node;
    union
    {
        void *ptr;
        int fd;
    } data;
};

struct epoll_fd_mon {
    struct scheduler_action action;
    struct list_node handler_list;
    struct list_node request_list;
    event_fd_handler_t *evfd_handler;
    int epoll_fd;
    int poll_timeout;
    bool is_terminated;
    bool is_exception;
    bool is_running;
    struct epoll_event events[EPOLL_MAX_EVENTS];
};

static int wakeup_the_main_thread(struct epoll_fd_mon *mon)
{
    return event_fd_trigger_new_event(mon->evfd_handler, kWakeUpMainThread);
}

static struct epoll_mon_request *make_epoll_mon_op_request(epoll_mon_op_t type)
{
    struct epoll_mon_request *request = malloc(sizeof(struct epoll_mon_request));
    if (request == NULL)
    {
        BLOG(LOG_ERR, "Failed to allocate memory for request");
        return NULL;
    }
    memset(request, 0, sizeof(struct epoll_mon_request));
    request->op = type;
    list_init(&request->node);
    return request;
}

static void set_epoll_mon_op_request_data_ptr(struct epoll_mon_request *request, void *data)
{
    request->data.ptr = data;
}

static void set_epoll_mon_op_request_data_fd(struct epoll_mon_request *request, int fd)
{
    request->data.fd = fd;
}

static void epoll_dispatch_handle_add_action(struct epoll_fd_mon *mon, struct epoll_mon_request *request)
{
    struct epoll_event_handler *event_handler = (struct epoll_event_handler *)request->data.ptr;
    if (list_add_tail(&mon->handler_list, &event_handler->node) != kSUCCESS)
    {
        BLOG(LOG_ERR, "Failed to add node to handler list");
    }
}

static void epoll_dispatch_handle_del_action(struct epoll_fd_mon *mon, struct epoll_mon_request *request)
{
    struct epoll_event_handler *event_handler = NULL;

    struct list_node *head = &mon->handler_list;
    struct list_node *item = NULL;
    list_for_each(head, item)
    {
        event_handler = container_of(item, struct epoll_event_handler, node);
        if (event_handler->fd == request->data.fd)
        {
            struct mon_event event = {
                .fd = request->data.fd,
                .file_path = event_handler->info->file_name,
                .file_path_len = event_handler->info->file_name_len,
                .user_data = event_handler->info->user_data
            };
            list_remove(item);
            item = item->prev;
            event_handler->info->handler->close(request->data.fd, &event);
            event_handler->info->handler->on_terminate(mon->action.container, &event);
            BLOG(LOG_INFO, "Handler at fd %d (%p) removed", request->data.fd, event_handler);
            free(event_handler);
            break;
        }
    }
}

static void epoll_dispatch_handle_stop_action(struct epoll_fd_mon *mon __attribute__((unused)), struct epoll_mon_request *request __attribute__((unused)))
{
    return;
}

static void epoll_dispatch_async_request(struct epoll_fd_mon *mon)
{
    struct epoll_mon_request *request = NULL;
    struct list_node *head = &(mon->request_list);
    struct list_node *item = NULL;
    list_for_each(head, item)
    {
        request = container_of(item, struct epoll_mon_request, node);
        switch (request->op)
        {
        case eEPOLL_OP_ADD:
            epoll_dispatch_handle_add_action(mon, request);
            break;
        case eEPOLL_OP_DEL:
            epoll_dispatch_handle_del_action(mon, request);
            break;
        case eEPOLL_OP_CLOSE:
            epoll_dispatch_handle_stop_action(mon, request);
            break;
        default:
            BLOG(LOG_INFO, "Not handle request %d", request->op);
            break;
        }
        list_remove(item);
        item = item->prev;
        free(request);
    }
}

static void epoll_event_fd_wakeup_callback(void *user_data)
{
    struct epoll_fd_mon *mon = (struct epoll_fd_mon*)user_data;
    epoll_dispatch_async_request(mon);
}

static int start_epoll(struct epoll_fd_mon *mon)
{
    struct epoll_event_handler *epoll_ev_handler = NULL;
    struct mon_event mon_event;
    int ntfs = epoll_wait(mon->epoll_fd, mon->events, EPOLL_MAX_EVENTS, mon->poll_timeout);
    if (ntfs == -1)
    {
        if (errno == EINTR)
        {
            return 0;
        }
        BLOG(LOG_ERR, "Error while perform epoll, errno %d, exit", errno);
        return -1;
    }

    if (ntfs == 0)
    {
        return 0;
    }

    for (int i = 0; i < ntfs; i++)
    {
        epoll_ev_handler = (struct epoll_event_handler *)mon->events[i].data.ptr;
        mon_event.fd = epoll_ev_handler->fd;
        mon_event.file_path = epoll_ev_handler->info->file_name;
        mon_event.file_path_len = epoll_ev_handler->info->file_name_len;
        mon_event.user_data = epoll_ev_handler->info->user_data;
        if (mon->events[i].events & EPOLLIN)
        {
            epoll_ev_handler->info->handler->on_read(mon->action.container, &mon_event);
        }

        if (mon->events[i].events & EPOLLOUT)
        {
            epoll_ev_handler->info->handler->on_write(mon->action.container, &mon_event);
        }

        if (mon->events[i].events & (EPOLLERR | EPOLLHUP))
        {
            epoll_ev_handler->info->handler->on_exception(mon->action.container, &mon_event);
        }
    }
    return 0;
}

static int open_fd_for_registered_file(struct epoll_fd_mon *epoll_mon)
{
    struct list_node *head = &epoll_mon->handler_list;
    struct list_node *item = NULL;
    struct epoll_event_handler *epoll_ev_handler = NULL;
    struct mon_event_handler *mon_ev_handler = NULL;
    int fd = -1;
    int ret = 0;
    list_for_each(head, item)
    {
        epoll_ev_handler = container_of(item, struct epoll_event_handler, node);;
        mon_ev_handler = epoll_ev_handler->info->handler;
        if (epoll_ev_handler->fd > 0)
        {
            fd = epoll_ev_handler->fd;
        } else if (epoll_ev_handler->info->fd > 0)
        {
            fd = epoll_ev_handler->info->fd;
            epoll_ev_handler->fd = epoll_ev_handler->info->fd;
        } else
        {
            fd = mon_ev_handler->open(epoll_ev_handler->info->file_name, epoll_ev_handler->info->user_data);
            if (fd < 0)
            {
                BLOG(LOG_WARNING, "Failed to open fd for file %s", epoll_ev_handler->info->file_name);
                continue;
            }
            epoll_ev_handler->fd = fd;
        }
        epoll_ev_handler->event.data.ptr = epoll_ev_handler;
        epoll_ev_handler->event.events = EPOLLERR;
        if (epoll_ev_handler->info->open_mode & eMON_OPEN_MODE_READ)
        {
            epoll_ev_handler->event.events |= EPOLLIN;
        }
        if (epoll_ev_handler->info->open_mode & eMON_OPEN_MODE_WRITE)
        {
            epoll_ev_handler->event.events |= EPOLLOUT;
        }

        ret = epoll_ctl(epoll_mon->epoll_fd, EPOLL_CTL_ADD, fd, &epoll_ev_handler->event);
        if (ret < 0)
        {
            BLOG(LOG_ERR, "Failed to add fd %d to epoll, error %s", fd, strerror(errno));
            close(fd);
            epoll_ev_handler->fd = -1;
        }
    }
    return 0;
}

static int handler_register_epoll_impl(struct scheduler_action *action , struct mon_request_info *info)
{
    int ret = -1;
    struct epoll_fd_mon *epoll_mon = (struct epoll_fd_mon*)action->mon_obj;
    if (epoll_mon->epoll_fd <= 0)
    {
        BLOG(LOG_ERR, "Epoll init failed");
        return ret;
    }
    size_t data_size = sizeof(struct epoll_event_handler) + get_request_info_size(info);
    struct epoll_event_handler *event_handler = malloc(data_size);
    if (event_handler == NULL)
    {
        BLOG(LOG_ERR, "allocate memory for event handler size %d failed", data_size);
        return ret;
    }
    memset(event_handler, 0, data_size);
    copy_request_info(event_handler->info, info);
    struct epoll_mon_request *request = make_epoll_mon_op_request(eEPOLL_OP_ADD);
    if (request == NULL)
    {
        free(event_handler);
        return ret;
    }

    set_epoll_mon_op_request_data_ptr(request, event_handler);
    base_error_t error = list_add_tail(&epoll_mon->request_list, &(request->node));
    if (error != kSUCCESS)
    {
        BLOG(LOG_ERR, "Failed to register handler to pending list");
        free(request);
        free(event_handler);
        return ret;
    }

    if (epoll_mon->is_running)
    {
        if (wakeup_the_main_thread(epoll_mon) < 0)
        {
            BLOG(LOG_INFO, "Failed to wakeup the mainthread, but item already added safe to keep");
        }
    } else
    {
        epoll_dispatch_async_request(epoll_mon);
    }
    return 0;
}

static int handler_unregister_epoll_impl(struct scheduler_action *action, int fd)
{
    struct epoll_fd_mon *epoll_mon = (struct epoll_fd_mon*)action->mon_obj;
    int ret = epoll_ctl(epoll_mon->epoll_fd, EPOLL_CTL_DEL, fd, NULL);
    if (ret != 0)
    {
        BLOG(LOG_ERR, "Try remove fd (%d) return %d, errno: %s", fd, ret, strerror(errno));
        return ret;
    }

    struct epoll_mon_request *request = make_epoll_mon_op_request(eEPOLL_OP_DEL);
    if (request == NULL)
    {
        return -1;
    }

    set_epoll_mon_op_request_data_fd(request, fd);
    base_error_t error = list_add_tail(&epoll_mon->request_list, &(request->node));
    if (error != kSUCCESS)
    {
        BLOG(LOG_ERR, "Failed to register handler to pending list");
        free(request);
        return ret;
    }

    if (epoll_mon->is_running)
    {
        if (wakeup_the_main_thread(epoll_mon) < 0)
        {
            BLOG(LOG_INFO, "Failed to wakeup the mainthread, but item already added safe to keep");
        }
    } else
    {
        epoll_dispatch_async_request(epoll_mon);
    }

    return 0;
}

static int start_scheduler_impl(struct scheduler_action *action)
{
    int ret = 0;
    struct epoll_fd_mon *epoll_mon = (struct epoll_fd_mon*)action->mon_obj;
    epoll_mon->is_exception = false;
    epoll_mon->is_running = false;
    do {
        open_fd_for_registered_file(epoll_mon);
        if (start_epoll(epoll_mon) < 0)
        {
            epoll_mon->is_exception = true;
            ret = -1;
            break;
        }
        epoll_mon->is_running = true;
        epoll_mon->is_terminated = false;
    } while (!epoll_mon->is_terminated);
    epoll_mon->is_running = false;
    return ret;
}

static void close_scheduler_impl(struct scheduler_action *action)
{
    struct epoll_fd_mon *epoll_mon = (struct epoll_fd_mon*)action->mon_obj;
    struct list_node *iter = NULL;
    BLOG(LOG_INFO, "Free handler list");
    epoll_mon->is_terminated = true;
    list_for_each(&epoll_mon->handler_list, iter)
    {
        struct epoll_event_handler *handler = container_of(iter, struct epoll_event_handler, node);
        list_remove(iter);
        iter = iter->prev;
        free(handler);
    }
    BLOG(LOG_INFO, "Free fd mon");
    close(epoll_mon->epoll_fd);
    epoll_mon->epoll_fd = -1;
    free(epoll_mon);
}

struct scheduler_action *epollfd_open_mon(void)
{
    struct epoll_fd_mon *epoll_mon = malloc(sizeof(struct epoll_fd_mon));
    if (epoll_mon == NULL)
    {
        BLOG(LOG_ERR, "Failed to allocate memory, size %d", sizeof(struct epoll_fd_mon));
        return NULL;
    }

    memset(epoll_mon, 0, sizeof(struct epoll_fd_mon));

    struct event_fd_handler *evfd_handler = make_new_event_fd_handler(epoll_event_fd_wakeup_callback, epoll_mon);
    if (evfd_handler == NULL) 
    {
        BLOG(LOG_ERR, "Failed to allocate memory, for evfd mon");
        free(epoll_mon);
        return NULL;
    }

    epoll_mon->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_mon->epoll_fd < 0)
    {
        BLOG(LOG_ERR, "Failed to open epoll fd, errno %d", errno);
    }
    epoll_mon->action.mon_obj = epoll_mon;
    epoll_mon->action.handler_register = handler_register_epoll_impl;
    epoll_mon->action.close_action = close_scheduler_impl;
    epoll_mon->action.start_scheduler = start_scheduler_impl;
    epoll_mon->action.handler_unregister = handler_unregister_epoll_impl;
    epoll_mon->poll_timeout = 20;
    epoll_mon->evfd_handler = evfd_handler;
    epoll_mon->is_terminated = true;
    list_init(&epoll_mon->handler_list);
    list_init(&epoll_mon->request_list);
    register_event_fd_to_action(&epoll_mon->action, epoll_mon->evfd_handler);
    return &epoll_mon->action;
}
