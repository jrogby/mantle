#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include <getopt.h>
#include <unistd.h>

#include "Daemon.h"
#include "Factory.h"
#include "Log.h"
#include "Module.h"
#include "OpenCVCompat.h"
#include "MainLoop.h"
#include "Pipeline.h"
#include "Utils.h"
#include "modules/WindowSize.h"
#include "server/Server.h"

using namespace mantle;

#define MANTLE_DAEMON "mantle"
#define MANTLE_GUIDIR "gui/html"

LOG_DECLARE("App");

static volatile std::sig_atomic_t want_quit = 0;
static bool config_detach = false;
static bool config_syslog = false;
static bool config_httpserver = true;
static int config_port = 7500;
static bool test_mode = false;
static std::string config_pipelinefn;
static std::string config_guidir;  // default: <resource root>/gui/html
static std::string config_pidfile = "/var/run/mantle.pid";

static void signal_term(int signal) { want_quit = 1; }

static void usage() {
  printf(
      "Usage: %s [options...]                                              \n"
      "                                                                \n"
      "  -t  --test                  Test mode, stop on the first error\n"
      "  -i  --info <modulename>     Show infos on a module            \n"
      "  -s  --syslog                Send loggings to syslog           \n"
      "  -d  --detach                Detach from console               \n"
      "  -p  --pidfile <filename>    Write PID into this file          \n"
      "  -n  --no_http               No webserver                      \n"
      "  -g  --guidir <filename>     Directory for GUI                 \n"
      "  -l  --pipeline <filename>   Read a pipeline from filename     \n"
      "  -P  --port <port>           HTTP port (default 7500)          \n",
      MANTLE_DAEMON);
}

static void describe(const char *name) {
  Module *module = nullptr;
  module = Factory::getInstance()->create(name);
  if(module == nullptr) {
    LOG(MANTLE_ERROR, "error: unable to found object named <" << name << ">");
    return;
  }
  module->describe();
  delete module;
}

static int parse_options(int *argc, char ***argv) {
  int ch = 0;
  static struct option options[] = {{"info", 1, nullptr, 'i'},    {"pipeline", 1, nullptr, 'l'}, {"syslog", 0, nullptr, 's'},
                                    {"detach", 0, nullptr, 'd'},  {"pidfile", 1, nullptr, 'p'},  {"guidir", 1, nullptr, 'g'},
                                    {"no_http", 0, nullptr, 'n'}, {"test", 0, nullptr, 't'},     {"port", 1, nullptr, 'P'},
                                    {"help", 0, nullptr, 'h'},    {nullptr, 0, nullptr, 0}};
  while(1) {
    int option_index = 0;
    ch = getopt_long(*argc, *argv, "hp:g:l:sdni:tP:", options, &option_index);
    if(ch == -1) break;
    switch(ch) {
      case 's':
        config_syslog = true;
        Log::init(config_syslog);
        break;
      case 'd':
        config_detach = true;
        break;
      case 'p':
        config_pidfile = std::string(optarg);
        break;
      case 'g':
        config_guidir = std::string(optarg);
        break;
      case 'n':
        config_httpserver = false;
        break;
      case 'l':
        config_pipelinefn = std::string(optarg);
        break;
      case 'i':
        Daemon::init();
        describe(optarg);
        return 0; /* leave properly */
      case 't':
        test_mode = true;
        break;
      case 'P':
        config_port = atoi(optarg);
        if(config_port <= 0 || config_port > 65535) {
          printf("invalid port: %s\n", optarg);
          return 1;
        }
        break;
      case 'h':
      case '?':
      default:
        usage();
        return 0;
    }
  }

  (*argc) -= optind;
  (*argv) -= optind;

  return -1; /* no error */
}

// waits until the port is free; false: asked to quit meanwhile
static bool waitForPort(Server &server) {
  while(!server.listen(config_port)) {
    perror("HTTP server");
    LOG(MANTLE_ERROR, "unable to open socket for 127.0.0.1:" << config_port << "... retry in 3s");
    sleep(3);
    if(want_quit) return false;
  }
  LOG(MANTLE_INFO, "Http server running at http://127.0.0.1:" << config_port << "/");
  return true;
}

// runs the pipeline and the web server until asked to quit; returns the exit code
static int run() {
  if(config_pipelinefn.empty() && !config_httpserver) {
    LOG(MANTLE_CRITICAL, "no pipeline or webserver to start !");
    return 1;
  }

  Pipeline pipeline;
  if(!config_pipelinefn.empty()) {
    if(!pipeline.parse(config_pipelinefn)) return 1;
    pipeline.start();
  }

  std::unique_ptr<Server> server;
  if(config_httpserver) {
    server = std::make_unique<Server>(pipeline, config_guidir, [] { want_quit = 1; });
    if(!waitForPort(*server)) return 0;
    server->start();  // its own thread; API handlers still run here (MainLoop)
  }

  while(!want_quit) {
    // waitKey initializes Cocoa (and a dock icon): only pump it while a window is open
    // wait for work: new input for a module, an API call, or 'delay' ms (sources)
    if(imageDisplayWindowCount() > 0) {
      cv::waitKey(MainLoop::woken() ? 1 : g_config_delay);  // pumps the windows
      MainLoop::runPending();
    } else
      MainLoop::runFor(g_config_delay);
    if(pipeline.isStarted()) {
      pipeline.poll();
      while(pipeline.haveError()) {
        LOG(MANTLE_ERROR, "Pipeline error: " << pipeline.getLastError());
        if(test_mode) want_quit = 1;
      }
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  // no Dock icon until an ImageDisplay window is open
  setDockIcon(false);

  signal(SIGPIPE, SIG_IGN);
  signal(SIGTERM, signal_term);
  signal(SIGINT, signal_term);

  Log::init(config_syslog);

  int ret = parse_options(&argc, &argv);
  if(ret >= 0) {
    Daemon::cleanup();
    return ret;
  }

  if(config_guidir.empty()) config_guidir = Utils::resolvePath(MANTLE_GUIDIR);
  LOG(MANTLE_INFO, "resources: " << Utils::resourceRoot() << ", user data: " << Utils::userDir());

  // factory, network...
  Daemon::init();
  if(config_detach && !Daemon::detach(config_pidfile)) return 0;

  ret = run();
  Daemon::cleanup();
  return ret;
}
