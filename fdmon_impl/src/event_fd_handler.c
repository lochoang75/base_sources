#include "event_fd_handler.h"
#include <unistd.h>
#include <sys/eventfd.h>
#include <errno.h>

#include "abstract_event.h"
#include "abstract_fd_mon.h"
#include "blogger.h"

struct event_fd_handler
{
    int fd;
    event_fd_callback_t callback;
    void *user_data;
};

static int event_fd_open(const char *file_name __attribute__((unused)), void *user_data)
{
    struct event_fd_handler *evfd_handler = (struct event_fd_handler *)user_data;
    evfd_handler->fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (evfd_handler->fd < 0)
    {
        BLOG(LOG_ERR, "Failed to open evfd, errno: %d", errno);
    }

    return evfd_handler->fd;
}

static void event_fd_close(int fd, void *user_data)
{
    struct event_fd_handler *evfd_handler = (struct event_fd_handler *)user_data;
    close(fd);
    evfd_handler->fd = -1;
}

static int event_fd_exeception(scheduler_mon_t *scheduler ,  struct mon_event *event)
{
    struct event_fd_handler *evfd_handler = (struct event_fd_handler *)event->user_data;
    BLOG(LOG_ERR, "Unexpected, the eventfd has facing exception ...");
    close(event->fd);
    evfd_handler->fd = -1;
    return unregister_handler(scheduler, event->fd);
}

static int event_fd_read(scheduler_mon_t *scheduler __attribute__((unused)), struct mon_event *event)
{
    uint64_t read_code = 0;
    struct event_fd_handler *evfd_handler = (struct event_fd_handler *)event->user_data;
    int num_read = read(event->fd, &read_code, sizeof(uint64_t));
    evfd_handler->callback(evfd_handler->user_data);
    if (num_read < 0)
    {
        BLOG(LOG_ERR, "Read from evfd return invalid number, errno %d", errno);
        return -1;
    }
    return 0;
}

static int event_fd_write(scheduler_mon_t *scheduler __attribute__((unused)), struct mon_event *event __attribute__((unused)))
{
    return 0;
}

static int event_fd_on_terminated(scheduler_mon_t *scheduler_mon __attribute__((unused)), struct mon_event *event)
{
    struct event_fd_handler *evfd_handler = (struct event_fd_handler *)event->user_data;
    destroy_event_fd_handler(evfd_handler);
    return 0;
}


static struct mon_event_handler event_fd_handler = {
    .open = event_fd_open,
    .close = event_fd_close,
    .on_exception = event_fd_exeception,
    .on_read = event_fd_read,
    .on_write = event_fd_write,
    .on_terminate = event_fd_on_terminated,
};

ALLOC_MEM_FUNC event_fd_handler_t *make_new_event_fd_handler(event_fd_callback_t cb, void *user_data)
{
    if (cb == NULL)
    {
        BLOG(LOG_ERR, "Invalid callback, input is NULL");
        return NULL;
    }

    struct event_fd_handler *evfd_handler =  malloc(sizeof(struct event_fd_handler));
    if (evfd_handler == NULL)
    {
        BLOG(LOG_ERR, "Failed to allocate memory for evfd handler");
        return NULL;
    }
    memset(evfd_handler, 0, sizeof(struct event_fd_handler));
    evfd_handler->fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    evfd_handler->user_data = user_data;
    if (evfd_handler->fd < 0)
    {
        BLOG(LOG_ERR, "Failed to open event fd, errno %d", errno);
        free(evfd_handler);
        return NULL;
    }

    return evfd_handler;
}

int register_event_fd_to_action(struct scheduler_action *action, event_fd_handler_t *handler)
{
    if (action == NULL || handler == NULL)
    {
        BLOG(LOG_ERR, "Failed to reigster event fd to mon, handler (%p), action (%p)", handler, action);
        return -1;
    }

    struct mon_request_info *fd_mon_request = make_request_info("event_fd", &event_fd_handler);
    if (fd_mon_request == NULL)
    {
        BLOG(LOG_ERR, "Failed to allocate memory for new fd handler");
        return -1;
    }
    set_request_open_mode(fd_mon_request, eMON_OPEN_MODE_READ);
    set_request_user_data(fd_mon_request, handler);
    set_request_fd(fd_mon_request, handler->fd);
    return action->handler_register(action, fd_mon_request);
}

int event_fd_trigger_new_event(event_fd_handler_t *handler, uint64_t code)
{
    if (handler->fd < -1)
    {
        BLOG(LOG_ERR, "Event fd is not yet open, return");
        return -1;
    }
    int retry_cnt = 3;
    int ret = 0;
    do {
        ret = write(handler->fd, &code, sizeof(uint64_t));
        if (ret > 0)
        {
            ret = 0;
            break;
        }

        if (ret < 0)
        {
            BLOG(LOG_ERR, "Failed to write to eventfd, error %d", errno);
            break;
        } 

        if (errno == EAGAIN || errno == EWOULDBLOCK)
        {
            usleep(10000);
            continue;
        }
    } while (retry_cnt --);

    return ret;
}

void destroy_event_fd_handler(event_fd_handler_t *handler)
{
    if (handler == NULL)
    {
        return;
    }
    if (handler->fd > 0) 
    {
        close(handler->fd);
    }
    free(handler);
}