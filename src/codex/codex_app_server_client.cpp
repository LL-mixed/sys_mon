#include "codex_app_server_client.hpp"

#include "app_server_protocol.hpp"
#include "codex_response_parser.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <string>
#include <vector>

namespace codex_usage {

namespace {

struct Pipe {
  int read_fd = -1;
  int write_fd = -1;
};

bool createPipe(Pipe& out) {
  int fds[2];
  if (::pipe(fds) != 0) {
    return false;
  }
  out.read_fd = fds[0];
  out.write_fd = fds[1];
  return true;
}

void closeIfExists(int& fd) {
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

void setNonBlocking(int fd) {
  int flags = ::fcntl(fd, F_GETFL, 0);
  if (flags < 0) {
    return;
  }
  ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

std::vector<char> toCStringBuffer(const std::string& s) {
  std::vector<char> buf(s.begin(), s.end());
  buf.push_back('\0');
  return buf;
}

[[noreturn]] void runChild(const std::string& exe, const std::vector<std::string>& args,
                           const std::vector<std::pair<std::string, std::string>>& env,
                           Pipe& stdin_pipe, Pipe& stdout_pipe) {
  ::dup2(stdin_pipe.read_fd, STDIN_FILENO);
  ::dup2(stdout_pipe.write_fd, STDOUT_FILENO);

  const char* debug_stderr = ::getenv("CODEX_USAGE_DEBUG_CHILD");
  int stderr_fd = -1;
  if (debug_stderr != nullptr && debug_stderr[0] != '\0') {
    stderr_fd = ::open(debug_stderr, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  }
  if (stderr_fd < 0) {
    stderr_fd = ::open("/dev/null", O_WRONLY);
  }
  if (stderr_fd >= 0) {
    ::dup2(stderr_fd, STDERR_FILENO);
    ::close(stderr_fd);
  }

  ::close(stdin_pipe.read_fd);
  ::close(stdin_pipe.write_fd);
  ::close(stdout_pipe.read_fd);
  ::close(stdout_pipe.write_fd);

  std::vector<std::vector<char>> argv_storage;
  argv_storage.push_back(toCStringBuffer(exe));
  for (const auto& arg : args) {
    argv_storage.push_back(toCStringBuffer(arg));
  }
  std::vector<char*> argv;
  argv.reserve(argv_storage.size() + 1);
  for (auto& buf : argv_storage) {
    argv.push_back(buf.data());
  }
  argv.push_back(nullptr);

  std::vector<std::vector<char>> env_storage;
  env_storage.reserve(env.size());
  for (const auto& [key, value] : env) {
    env_storage.push_back(toCStringBuffer(key + "=" + value));
  }
  std::vector<char*> envp;
  envp.reserve(env_storage.size() + 1);
  for (auto& buf : env_storage) {
    envp.push_back(buf.data());
  }
  envp.push_back(nullptr);

  ::execve(exe.c_str(), argv.data(), envp.data());
  // execve only returns on failure.
  std::_Exit(127);
}

void reapChild(pid_t pid) {
  for (int i = 0; i < 50; ++i) {
    int status = 0;
    pid_t waited = ::waitpid(pid, &status, WNOHANG);
    if (waited == pid) {
      return;
    }
    if (waited < 0) {
      return;
    }
    ::usleep(10000);
  }
  ::kill(pid, SIGKILL);
  int status = 0;
  ::waitpid(pid, &status, 0);
}

}  // namespace

UsageSnapshot CodexAppServerClient::fetch(const Options& options) const {
  Pipe stdin_pipe;
  Pipe stdout_pipe;
  if (!createPipe(stdin_pipe)) {
    throw CodexClientError("failed to create stdin pipe");
  }
  if (!createPipe(stdout_pipe)) {
    closeIfExists(stdin_pipe.read_fd);
    closeIfExists(stdin_pipe.write_fd);
    throw CodexClientError("failed to create stdout pipe");
  }

  pid_t pid = ::fork();
  if (pid < 0) {
    closeIfExists(stdin_pipe.read_fd);
    closeIfExists(stdin_pipe.write_fd);
    closeIfExists(stdout_pipe.read_fd);
    closeIfExists(stdout_pipe.write_fd);
    throw CodexClientError("fork() failed");
  }

  if (pid == 0) {
    runChild(options.codex_path, {"app-server", "--stdio"}, options.env, stdin_pipe,
             stdout_pipe);
  }

  closeIfExists(stdin_pipe.read_fd);
  closeIfExists(stdout_pipe.write_fd);
  setNonBlocking(stdin_pipe.write_fd);
  setNonBlocking(stdout_pipe.read_fd);

  std::string write_buffer = app_server_protocol::initialize_request();
  std::string read_buffer;

  bool rate_limits_requested = false;
  std::optional<UsageSnapshot> snapshot;
  std::optional<std::string> error;

  auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(options.timeout_seconds);

  auto finishWithError = [&](const std::string& message) {
    if (!error) {
      error = message;
    }
  };

  while (!snapshot && !error) {
    auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      finishWithError("codex handshake timed out after " +
                      std::to_string(options.timeout_seconds) + " seconds");
      break;
    }
    auto remaining_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    if (remaining_ms.count() <= 0) {
      finishWithError("codex handshake timed out");
      break;
    }
    fd_set read_fds;
    fd_set write_fds;
    FD_ZERO(&read_fds);
    FD_ZERO(&write_fds);
    int max_fd = -1;

    FD_SET(stdout_pipe.read_fd, &read_fds);
    max_fd = stdout_pipe.read_fd;

    if (stdin_pipe.write_fd >= 0 && !write_buffer.empty()) {
      FD_SET(stdin_pipe.write_fd, &write_fds);
      if (stdin_pipe.write_fd > max_fd) {
        max_fd = stdin_pipe.write_fd;
      }
    }

    struct timeval tv;
    tv.tv_sec = static_cast<long>(remaining_ms.count()) / 1000;
    tv.tv_usec = (static_cast<long>(remaining_ms.count()) % 1000) * 1000;

    int ready = ::select(max_fd + 1, &read_fds, &write_fds, nullptr, &tv);
    if (ready < 0) {
      if (errno == EINTR) {
        continue;
      }
      finishWithError(std::string("select() failed: ") + std::strerror(errno));
      break;
    }
    if (ready == 0) {
      finishWithError("codex handshake timed out");
      break;
    }

    if (stdin_pipe.write_fd >= 0 && FD_ISSET(stdin_pipe.write_fd, &write_fds) &&
        !write_buffer.empty()) {
      ssize_t written =
          ::write(stdin_pipe.write_fd, write_buffer.data(), write_buffer.size());
      if (written > 0) {
        write_buffer.erase(0, static_cast<size_t>(written));
        // Intentionally keep stdin open until we have a snapshot. Closing it
        // early causes codex to exit before its rate-limit request finishes.
      } else if (written < 0 && errno != EAGAIN && errno != EINTR && errno != EPIPE) {
        finishWithError(std::string("write() to codex failed: ") + std::strerror(errno));
        break;
      }
    }

    if (FD_ISSET(stdout_pipe.read_fd, &read_fds)) {
      char chunk[8192];
      ssize_t bytes = ::read(stdout_pipe.read_fd, chunk, sizeof(chunk));
      if (bytes > 0) {
        read_buffer.append(chunk, static_cast<size_t>(bytes));
        while (true) {
          auto pos = read_buffer.find('\n');
          if (pos == std::string::npos) {
            break;
          }
          std::string line = read_buffer.substr(0, pos);
          read_buffer.erase(0, pos + 1);
          if (line.empty()) {
            continue;
          }

          Envelope envelope;
          try {
            envelope = parse_envelope(line);
          } catch (const ResponseParseError& parse_error) {
            finishWithError(parse_error.what());
            break;
          }
          if (error) {
            break;
          }

          if (envelope.id.has_value() && *envelope.id == app_server_protocol::kInitializeId) {
            if (!rate_limits_requested) {
              rate_limits_requested = true;
              write_buffer += app_server_protocol::initialized_notification();
              write_buffer += app_server_protocol::rate_limits_request();
            }
            continue;
          }

          if (envelope.id.has_value() && *envelope.id == app_server_protocol::kRateLimitsId) {
            try {
              snapshot = build_usage_snapshot(envelope);
            } catch (const ResponseParseError& parse_error) {
              finishWithError(parse_error.what());
            }
            break;
          }
        }
      } else if (bytes == 0) {
        finishWithError("codex stdout closed before rate-limits response arrived");
        break;
      } else if (errno != EAGAIN && errno != EINTR) {
        finishWithError(std::string("read() from codex failed: ") + std::strerror(errno));
        break;
      }
    }
  }

  closeIfExists(stdin_pipe.write_fd);
  closeIfExists(stdout_pipe.read_fd);
  reapChild(pid);

  if (error) {
    if (error->find("timed out") != std::string::npos) {
      throw CodexClientTimeoutError(*error);
    }
    throw CodexClientError(*error);
  }
  if (!snapshot) {
    throw CodexClientError("no rate-limit response received");
  }
  return *snapshot;
}

}  // namespace codex_usage
