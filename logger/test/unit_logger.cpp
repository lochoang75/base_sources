#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include "unit_helper.h"
#include "blogger.h"
#include "blogger_server.h"
#include "file_log_client.h"
#include "stdout_log_client.h"
#include "syslog_log_client.h"
#include "systemd_log_client.h"

// ---- Replaced system functions: no test writes to the real system log ----
static std::string log_path;
static bool fopen_fails;
static int syslog_calls, journal_calls;

extern "C" {
FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    (void)path; // FileLogger always uses /tmp/base_log.txt
    return fopen_fails ? nullptr : __real_fopen(log_path.c_str(), mode);
}
void __wrap_sync(void)
{
}
void __wrap_syslog(int, const char *, ...)
{
    syslog_calls++;
}
void __wrap___syslog_chk(int, int, const char *, ...)
{
    syslog_calls++;
}
int __wrap_sd_journal_send_with_location(const char *, const char *, const char *, const char *, ...)
{
    journal_calls++;
    return 0;
}
}

static std::string read_log_file()
{
    std::string content;
    char buffer[8192];
    FILE *fp = __real_fopen(log_path.c_str(), "r");
    if (fp != nullptr)
    {
        content.assign(buffer, fread(buffer, 1, sizeof(buffer), fp));
        fclose(fp);
    }
    return content;
}

// Run fn and return what it printed to stdout
template <typename Function>
static std::string capture_stdout(Function fn)
{
    char buffer[16384];
    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    FILE *file = tmpfile();
    dup2(fileno(file), STDOUT_FILENO);
    fn();
    fflush(stdout);
    dup2(saved, STDOUT_FILENO);
    close(saved);
    rewind(file);
    std::string text(buffer, fread(buffer, 1, sizeof(buffer), file));
    fclose(file);
    return text;
}

static int setup(void **)
{
    char path[] = "/tmp/unit_logger_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0)
    {
        return -1;
    }
    close(fd);
    log_path = path;
    fopen_fails = false;
    syslog_calls = journal_calls = 0;
    return 0;
}

static int teardown(void **)
{
    unlink(log_path.c_str());
    return 0;
}

struct FakeClient : public ILoggerAdapter {
    explicit FakeClient(int *deleted_count): deleted(deleted_count) {}
    ~FakeClient() { (*deleted)++; }
    void PrintLog(const LoggerData *data) const override
    {
        calls++;
        last = std::to_string(data->level) + data->msg + std::to_string(data->endline);
    }
    int *deleted;
    mutable int calls = 0;
    mutable std::string last;
};

// ---- LoggerServer ----
static void test_server_sends_to_every_client(void **)
{
    int deleted = 0;
    {
        LoggerServer server;
        FakeClient *a = new FakeClient(&deleted);
        FakeClient *b = new FakeClient(&deleted);
        assert_int_equal(server.AddLogClient(a), kSUCCESS);
        assert_int_equal(server.AddLogClient(b), kSUCCESS);
        server.SendLogToAllChannel(LOG_ERR, "text", 1);
        assert_string_equal(a->last.c_str(), "3text1");
        assert_string_equal(b->last.c_str(), "3text1");
    }
    assert_int_equal(deleted, 2);
}

static void test_server_rejects_null_and_duplicates(void **)
{
    int deleted = 0;
    {
        LoggerServer server;
        FakeClient *client = new FakeClient(&deleted);
        assert_int_equal(server.AddLogClient(nullptr), kINVALID_MEM);
        assert_int_equal(server.AddLogClient(client), kSUCCESS);
        assert_int_equal(server.AddLogClient(client), kSUCCESS);
        server.SendLogToAllChannel(LOG_ERR, "text", 1);
        assert_int_equal(client->calls, 1);
    }
    assert_int_equal(deleted, 1);
}

static void test_server_remove_client(void **)
{
    int deleted = 0;
    FakeClient removed(&deleted), unknown(&deleted);
    LoggerServer server;
    server.AddLogClient(&removed);
    server.RemoveLogClient(&unknown);
    server.RemoveLogClient(&removed);
    server.SendLogToAllChannel(LOG_ERR, "text", 1);
    assert_int_equal(removed.calls, 0);
    assert_int_equal(deleted, 0);
}

// ---- Adapters ----
static void test_level_tags(void **)
{
    const char *expected[] = {"EMER", "ALERT", "CRIT", "ERR", "WARN", "NOTI", "INFO", "DBG"};
    for (int level = LOG_EMERG; level <= LOG_DEBUG; level++)
    {
        assert_string_equal(log_adapter::log_adapter_get_level_tag(level), expected[level]);
    }
    assert_string_equal(log_adapter::log_adapter_get_level_tag(LOG_DEBUG + 1), "DBG");
}

static void test_stdout_filters_by_level(void **)
{
    StdLogger logger(LOG_WARNING, "app");
    LoggerData shown = {LOG_WARNING, "shown\n", 1};
    LoggerData hidden = {LOG_NOTICE, "hidden\n", 1};
    std::string text = capture_stdout([&] {
        logger.PrintLog(&shown);
        logger.PrintLog(&hidden);
    });
    assert_string_equal(text.c_str(), "[WARN] shown\n");
}

static void test_syslog_and_journal_filter_by_level(void **)
{
    LoggerData shown = {LOG_ERR, "shown", 1};
    LoggerData hidden = {LOG_INFO, "hidden", 1};
    LoggerData no_text = {LOG_ERR, nullptr, 1};
    {
        SyslogLogger logger(LOG_ERR, "app");
        logger.PrintLog(&shown);
        logger.PrintLog(&hidden);
    }
    assert_int_equal(syslog_calls, 1);
    {
        SystemdLogger logger(LOG_ERR, "app");
        logger.PrintLog(&shown);
        logger.PrintLog(&hidden);
        logger.PrintLog(&no_text);
    }
    assert_int_equal(journal_calls, 2);
}

static void test_file_filters_by_level(void **)
{
    {
        FileLogger logger(LOG_ERR, "app");
        LoggerData shown = {LOG_ERR, "shown\n", 1};
        LoggerData hidden = {LOG_INFO, "hidden\n", 1};
        logger.PrintLog(&shown);
        logger.PrintLog(&hidden);
    }
    assert_string_equal(read_log_file().c_str(), "[ERR] shown\n");
}

// A crash must not lose the last messages
static void test_file_is_written_immediately(void **)
{
    FileLogger logger(LOG_ERR, "app");
    LoggerData data = {LOG_ERR, "now\n", 1};
    logger.PrintLog(&data);
    assert_string_equal(read_log_file().c_str(), "[ERR] now\n");
}

static void test_file_long_message_is_cut(void **)
{
    std::string message(LOG_BUFFER_SIZE + 500, 'x');
    {
        FileLogger logger(LOG_ERR, "app");
        LoggerData data = {LOG_ERR, message.c_str(), 1};
        logger.PrintLog(&data);
    }
    std::string content = read_log_file();
    assert_true(content.size() < LOG_BUFFER_SIZE);
    assert_true(content.find('\0') == std::string::npos);
}

static void test_file_open_failure(void **)
{
    fopen_fails = true;
    FileLogger logger(LOG_ERR, "app");
    LoggerData data = {LOG_ERR, "text", 1};
    logger.PrintLog(&data);
    assert_string_equal(read_log_file().c_str(), "");
}

// ---- C interface. The logger is global, so every test uses its own process ----
static bool print_through_c_api(void)
{
    std::string text = capture_stdout([] {
        blog_init(LOG_INFO, "app");
        BLOG(LOG_INFO, "value %d", 7);
        BLOG(LOG_DEBUG, "hidden");
        BLOG_NOLF(LOG_ERR, "raw %s", "text");
    });
    blog_deinit();
    return text.find("[INFO] unit_logger.cpp:") == 0 && text.find("value 7\n") != std::string::npos &&
           text.find("hidden") == std::string::npos && text.find("[ERR] raw text") != std::string::npos;
}

static void test_c_api_prints(void **)
{
    assert_int_equal(ut_run_in_child(print_through_c_api), 0);
}

static bool init_twice(void)
{
    std::string text = capture_stdout([] {
        blog_init(LOG_INFO, "app");
        blog_init(LOG_INFO, "app");
        blog_print(LOG_INFO, "once\n");
    });
    return text == "[INFO] once\n";
}

static void test_second_init_does_not_duplicate_output(void **)
{
    assert_int_equal(ut_run_in_child(init_twice), 0);
}

static bool print_before_init(void)
{
    blog_print(LOG_INFO, "early\n");
    return true;
}

static void test_print_before_init_is_safe(void **)
{
    assert_int_equal(ut_run_in_child(print_before_init), 0);
}

static bool deinit_twice(void)
{
    blog_init(LOG_INFO, "app");
    blog_deinit();
    blog_deinit();
    return true;
}

static void test_deinit_twice_is_safe(void **)
{
    assert_int_equal(ut_run_in_child(deinit_twice), 0);
}

static bool init_after_deinit(void)
{
    blog_init(LOG_INFO, "app");
    blog_deinit();
    std::string text = capture_stdout([] {
        blog_init(LOG_INFO, "app");
        blog_print(LOG_INFO, "again\n");
    });
    return text == "[INFO] again\n";
}

static void test_init_after_deinit(void **)
{
    assert_int_equal(ut_run_in_child(init_after_deinit), 0);
}

#define LOG_TEST(name) cmocka_unit_test_setup_teardown(name, setup, teardown)
int main()
{
    const struct CMUnitTest tests[] = {
        LOG_TEST(test_server_sends_to_every_client),
        LOG_TEST(test_server_rejects_null_and_duplicates),
        LOG_TEST(test_server_remove_client),
        LOG_TEST(test_level_tags),
        LOG_TEST(test_stdout_filters_by_level),
        LOG_TEST(test_syslog_and_journal_filter_by_level),
        LOG_TEST(test_file_filters_by_level),
        LOG_TEST(test_file_is_written_immediately),
        LOG_TEST(test_file_long_message_is_cut),
        LOG_TEST(test_file_open_failure),
        LOG_TEST(test_c_api_prints),
        LOG_TEST(test_second_init_does_not_duplicate_output),
        LOG_TEST(test_print_before_init_is_safe),
        LOG_TEST(test_deinit_twice_is_safe),
        LOG_TEST(test_init_after_deinit),
    };
    return cmocka_run_group_tests(tests, nullptr, nullptr);
}
