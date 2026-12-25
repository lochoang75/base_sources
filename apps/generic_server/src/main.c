#include <blogger.h>
#include <signal_handler.h>

int main(int argc __attribute_maybe_unused__, char *argv[])
{
    blog_init(LOG_DEBUG, argv[0]);
    BLOG(LOG_INFO, "App start");
    BLOG(LOG_DEBUG, "Setup signal handler ...");
    signal_handler_init();
    BLOG(LOG_DEBUG, "Parse user config for server ...");
    // Parse user config in predefine server
    BLOG(LOG_DEBUG, "Init scheduler ....");
    // Init main scheduler for app
    BLOG(LOG_DEBUG, "Start all worker thread ....");
    // Start server worker thread pool
    BLOG(LOG_DEBUG, "Start server event loop ....");
    // Start server event loop
    BLOG(LOG_INFO, "Exit .... ");
    BLOG_EXIT();
    return 0;
}