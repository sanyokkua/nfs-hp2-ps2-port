// The platform side of running as a game of its own (host.h).
#include "host.h"

#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>


static bool g_windowed;                 // nobody sees stderr: the player gets a message box
static bool g_log_to_file;              // and speed.log has what was written

std::string host_exe_dir()
{
    return "";
}



void host_log_start(bool wanted)
{
    (void)wanted;
}

void host_log_flush()
{
}

void host_log_close()
{
}

void host_fatal(const std::string &msg)
{
    fprintf(stderr, "%s\n", msg.c_str());
    fflush(stderr);
    host_log_flush();
}
