// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// zelium-launch (docs/startup-boost.md): hands a launch to the Zelium that
// already runs for its user data directory, through the process singleton's
// socket, as ProcessSingleton::NotifyOtherProcess()
// (chrome/browser/process_singleton_posix.cc) does from inside the browser
// binary, without loading the browser: a few milliseconds where the browser
// binary takes a few hundred to get that far. Anything it doesn't handle
// exactly as the browser would, and anything that goes wrong, ends in execv()
// of the browser with the arguments as they came, which then does what it
// always does.
//
//   zelium-launch <browser binary> [browser arguments...]
//
// C and libc only, so that it starts in a millisecond.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifdef UNSAFE_BUFFERS_BUILD
// C has no spans: the buffers here are plain arrays, with every length checked
// by hand.
#pragma allow_unsafe_buffers
#endif

// The default user data directory's name, as
// chrome::GetDefaultUserDataDirectory() in Helium's
// chrome/common/chrome_paths_linux.cc makes it: "net.imput.helium" +
// GetChannelSuffixForDataDir(), which is ".dev" unless OFFICIAL_BUILD.
#if defined(OFFICIAL_BUILD)
#define DATA_DIR_BASENAME "net.imput.helium"
#else
#define DATA_DIR_BASENAME "net.imput.helium.dev"
#endif

// process_singleton_posix.cc: kMaxMessageLength, kTimeoutInSeconds, and the
// longest reply, max(kACKToken, kShutdownToken).
enum {
  kMaxMessageLength = 32 * 1024,
  kTimeoutMs = 20 * 1000,
  kMaxReplyLength = 8,
};

// The switches a launch may carry through here: those of desktop entries,
// xdg-open, the launcher of scripts/pack and scripts/zelium-gui. The browser
// handles any other switch, and every switch it acts on before the process
// singleton (--version, --help, --type, --headless, --pack-extension,
// --remote-debugging-port, ...), itself.
static const char* const kForwardableSwitches[] = {
    "user-data-dir",
    "profile-directory",
    "new-window",
    "incognito",
    "xdg-activation-token",
    "desktop-startup-id",
    "zelium-quit",
    "no-startup-window",
    "disable-accelerated-video-decode",
    "disable-accelerated-video-encode",
    "ozone-platform",
    "no-sandbox",
    "test-type",
    "no-first-run",
    "no-default-browser-check",
};

// The browser and its arguments, as zelium-launch got them.
static char** g_browser_argv;

// Starts the browser in this process's place, with the arguments unchanged.
static _Noreturn void RunBrowser(void) {
  execv(g_browser_argv[0], g_browser_argv);
  fprintf(stderr, "zelium-launch: cannot run %s: %s\n", g_browser_argv[0],
          strerror(errno));
  _exit(127);
}

// base::kWhitespaceASCII.
static int IsAsciiWhitespace(char c) {
  return c == ' ' || (c >= '\t' && c <= '\r');
}

// An argument as base::CommandLine reads it on POSIX: with ASCII whitespace
// trimmed from both ends.
struct Arg {
  const char* data;
  size_t length;
};

static struct Arg Trim(const char* arg) {
  size_t length = strlen(arg);
  while (length && IsAsciiWhitespace(arg[0])) {
    arg++;
    length--;
  }
  while (length && IsAsciiWhitespace(arg[length - 1])) {
    length--;
  }
  struct Arg result = {arg, length};
  return result;
}

static int Equals(struct Arg arg, const char* string) {
  return arg.length == strlen(string) && !memcmp(arg.data, string, arg.length);
}

static int IsForwardable(const char* key, size_t length) {
  for (size_t i = 0;
       i < sizeof(kForwardableSwitches) / sizeof(kForwardableSwitches[0]);
       i++) {
    if (strlen(kForwardableSwitches[i]) == length &&
        !memcmp(kForwardableSwitches[i], key, length)) {
      return 1;
    }
  }
  return 0;
}

static int IsAscii(const char* string) {
  for (; *string; string++) {
    if ((unsigned char)*string >= 0x80) {
      return 0;
    }
  }
  return 1;
}

// readlink() into a NUL-terminated `out`. False when `path` is no symbolic
// link, or its target is empty or doesn't fit.
static int ReadLink(const char* path, char* out, size_t size) {
  ssize_t length = readlink(path, out, size - 1);
  if (length <= 0 || (size_t)length >= size - 1) {
    return 0;
  }
  out[length] = '\0';
  return 1;
}

// ConnectSocket()'s CheckCookie(): `path` links to `cookie`.
static int CheckCookie(const char* path, const char* cookie) {
  char target[PATH_MAX];
  return ReadLink(path, target, sizeof(target)) && !strcmp(target, cookie);
}

// Writes `a`, `b` and `c` one after the other into `out`. False when they don't
// fit.
static int Join(char* out,
                size_t size,
                const char* a,
                const char* b,
                const char* c) {
  const char* parts[] = {a, b, c};
  size_t used = 0;
  for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
    size_t length = strlen(parts[i]);
    if (length >= size - used) {
      return 0;
    }
    memcpy(out + used, parts[i], length);
    used += length;
  }
  out[used] = '\0';
  return 1;
}

// Appends `length` bytes and the NUL that ends them, as the delimiter of the
// message's tokens.
static int Append(char* message,
                  size_t* used,
                  const char* data,
                  size_t length) {
  if (length + 1 > (size_t)kMaxMessageLength - *used) {
    return 0;
  }
  memcpy(message + *used, data, length);
  *used += length;
  message[(*used)++] = '\0';
  return 1;
}

static int AppendString(char* message, size_t* used, const char* string) {
  return Append(message, used, string, strlen(string));
}

static long long NowMs(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: zelium-launch <browser binary> [arguments...]\n");
    return 2;
  }
  g_browser_argv = argv + 1;
  const char* disable = getenv("ZELIUM_LAUNCH_DISABLE");
  if (disable && *disable && strcmp(disable, "0") != 0) {
    RunBrowser();
  }

  // The switches as base::CommandLine sees them: "--" ends them, "--" or "-"
  // starts one unless nothing follows it, and the last --user-data-dir wins.
  // A switch takes a value after "=" only: in "--user-data-dir /path", the
  // directory is the default one and "/path" a URL.
  int terminator = -1;
  int has_user_data_dir = 0;
  char user_data_dir[PATH_MAX];
  for (int i = 2; i < argc; i++) {
    struct Arg arg = Trim(argv[i]);
    if (Equals(arg, "--")) {
      terminator = i;
      break;
    }
    size_t prefix = 0;
    if (arg.length >= 2 && arg.data[0] == '-' && arg.data[1] == '-') {
      prefix = 2;
    } else if (arg.length >= 1 && arg.data[0] == '-') {
      prefix = 1;
    }
    if (!prefix || prefix == arg.length) {
      continue;  // A URL or a file.
    }
    const char* key = arg.data + prefix;
    const char* equals = memchr(key, '=', arg.length - prefix);
    size_t key_length = equals ? (size_t)(equals - key) : arg.length - prefix;
    if (!IsForwardable(key, key_length)) {
      RunBrowser();
    }
    if (Equals((struct Arg){key, key_length}, "user-data-dir")) {
      size_t value_length = equals ? arg.length - prefix - key_length - 1 : 0;
      if (value_length >= sizeof(user_data_dir)) {
        RunBrowser();
      }
      memcpy(user_data_dir, equals ? equals + 1 : "", value_length);
      user_data_dir[value_length] = '\0';
      has_user_data_dir = value_length > 0;
    }
  }

  // InitializeUserDataDir() in chrome/app/chrome_main_delegate.cc: the switch,
  // else $CHROME_USER_DATA_DIR, else the default directory. The browser skips
  // the variables that aren't UTF-8, and HELIUM_CONFIG_HOME set but empty
  // makes a relative directory: those, and paths beyond ASCII, are left to it.
  char directory[PATH_MAX];
  const char* chrome_user_data_dir = getenv("CHROME_USER_DATA_DIR");
  const char* helium_config_home = getenv("HELIUM_CONFIG_HOME");
  const char* xdg_config_home = getenv("XDG_CONFIG_HOME");
  const char* home = getenv("HOME");
  if (has_user_data_dir) {
    memcpy(directory, user_data_dir, strlen(user_data_dir) + 1);
  } else if (chrome_user_data_dir && *chrome_user_data_dir) {
    if (!IsAscii(chrome_user_data_dir) ||
        !Join(directory, sizeof(directory), chrome_user_data_dir, "", "")) {
      RunBrowser();
    }
  } else if (helium_config_home) {
    // GetDefaultUserDataDirectory() takes it whenever it is set.
    if (!*helium_config_home || !IsAscii(helium_config_home) ||
        !Join(directory, sizeof(directory), helium_config_home,
              "/" DATA_DIR_BASENAME, "")) {
      RunBrowser();
    }
  } else if (xdg_config_home && *xdg_config_home) {
    // base::nix::GetXDGDirectory(): the variable, else $HOME/.config.
    if (!Join(directory, sizeof(directory), xdg_config_home,
              "/" DATA_DIR_BASENAME, "")) {
      RunBrowser();
    }
  } else if (home && *home) {
    if (!Join(directory, sizeof(directory), home, "/.config/" DATA_DIR_BASENAME,
              "")) {
      RunBrowser();
    }
  } else {
    RunBrowser();
  }
  // base::PathService::OverrideAndCreateIfNeeded() resolves the directory with
  // realpath(); one that doesn't exist has no browser.
  char resolved[PATH_MAX];
  if (!realpath(directory, resolved)) {
    RunBrowser();
  }

  // ConnectSocket(): SingletonSocket links to <socket dir>/SingletonSocket, and
  // <socket dir>/SingletonCookie names the cookie that
  // <user data dir>/SingletonCookie does, before connect() and after.
  char socket_link[PATH_MAX], cookie_link[PATH_MAX];
  char socket_path[PATH_MAX], cookie[PATH_MAX], remote_cookie[PATH_MAX];
  if (!Join(socket_link, sizeof(socket_link), resolved, "/SingletonSocket",
            "") ||
      !Join(cookie_link, sizeof(cookie_link), resolved, "/SingletonCookie",
            "") ||
      !ReadLink(socket_link, socket_path, sizeof(socket_path)) ||
      !ReadLink(cookie_link, cookie, sizeof(cookie))) {
    RunBrowser();
  }
  const char* slash = strrchr(socket_path, '/');
  if (!slash) {
    RunBrowser();
  }
  // FilePath::DirName() of the socket's path.
  char socket_dir[PATH_MAX];
  size_t socket_dir_length = (size_t)(slash - socket_path);
  memcpy(socket_dir, socket_path, socket_dir_length);
  socket_dir[socket_dir_length] = '\0';
  if (!Join(remote_cookie, sizeof(remote_cookie), socket_dir,
            "/SingletonCookie", "") ||
      !CheckCookie(remote_cookie, cookie)) {
    RunBrowser();
  }
  struct sockaddr_un address;
  memset(&address, 0, sizeof(address));
  address.sun_family = AF_UNIX;
  size_t socket_path_length = strlen(socket_path);
  if (socket_path_length >= sizeof(address.sun_path)) {
    RunBrowser();
  }
  memcpy(address.sun_path, socket_path, socket_path_length + 1);
  socklen_t address_length =
      (socklen_t)(offsetof(struct sockaddr_un, sun_path) + socket_path_length +
                  1);
  // "START\0<current dir>\0<argv[0]>\0...\0<argv[n]>", with no delimiter after
  // the last token. Build it before connect() so an oversized command line
  // falls back cleanly without sending an empty connection to the browser.
  // base::nix::ScopedXdgActivationTokenInjector adds the launch's activation
  // token to the browser's switches, so it does here, as a switch: before the
  // "--" that ends them.
  static char message[kMaxMessageLength];
  size_t used = 0;
  char current_dir[PATH_MAX];
  const char* token = getenv("XDG_ACTIVATION_TOKEN");
  if (!token || !*token) {
    token = getenv("DESKTOP_STARTUP_ID");
  }
  char token_switch[kMaxMessageLength];
  token_switch[0] = '\0';
  if (token && *token &&
      !Join(token_switch, sizeof(token_switch),
            "--xdg-activation-token=", token, "")) {
    RunBrowser();
  }
  int ok = getcwd(current_dir, sizeof(current_dir)) &&
           AppendString(message, &used, "START") &&
           AppendString(message, &used, current_dir);
  for (int i = 1; ok && i < argc; i++) {
    if (i == terminator && *token_switch) {
      ok = AppendString(message, &used, token_switch);
    }
    ok = ok && AppendString(message, &used, argv[i]);
  }
  if (ok && terminator < 0 && *token_switch) {
    ok = AppendString(message, &used, token_switch);
  }
  if (!ok) {
    RunBrowser();
  }
  used--;  // The last token's delimiter.

  // Non-blocking, as SetupSocketOnly() makes it: a browser that doesn't
  // accept is left to the browser binary, which knows what to do with it.
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0) {
    RunBrowser();
  }
  int result;
  do {
    result = connect(fd, (const struct sockaddr*)&address, address_length);
  } while (result != 0 && errno == EINTR);
  // A stale socket of a browser that crashed refuses the connection.
  if (result != 0 || !CheckCookie(remote_cookie, cookie)) {
    close(fd);
    RunBrowser();
  }

  // One send(): the browser parses what its first read finds.
  ssize_t sent;
  do {
    sent = send(fd, message, used, MSG_NOSIGNAL);
  } while (sent < 0 && errno == EINTR);
  if (sent != (ssize_t)used) {
    close(fd);
    RunBrowser();
  }
  shutdown(fd, SHUT_WR);

  // "ACK" once the browser has taken the command line, "SHUTDOWN" from one on
  // its way out, either followed by the end of the stream. Whatever else comes,
  // or nothing in 20 seconds, is left to the browser binary.
  char reply[kMaxReplyLength];
  size_t received = 0;
  const long long deadline = NowMs() + kTimeoutMs;
  while (received < sizeof(reply)) {
    long long remaining = deadline - NowMs();
    if (remaining <= 0) {
      break;
    }
    struct pollfd poll_fd = {.fd = fd, .events = POLLIN};
    int ready = poll(&poll_fd, 1, (int)remaining);
    if (ready < 0 && errno == EINTR) {
      continue;
    }
    if (ready <= 0) {
      break;
    }
    ssize_t length = read(fd, reply + received, sizeof(reply) - received);
    if (length < 0 && (errno == EINTR || errno == EAGAIN)) {
      continue;
    }
    if (length <= 0) {
      break;
    }
    received += (size_t)length;
  }
  close(fd);
  if (received != 3 || memcmp(reply, "ACK", 3)) {
    RunBrowser();
  }
  // What the browser binary prints when it hands its launch over
  // (IDS_USED_EXISTING_BROWSER), and its exit code then.
  fputs("Opening in existing browser session.\n", stdout);
  return 0;
}
