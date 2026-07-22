#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "proxy_resolver.hpp"

namespace codex_usage {

class FileChecker {
 public:
  virtual ~FileChecker() = default;
  virtual bool isExecutable(const std::string& path) const = 0;
};

class SystemFileChecker final : public FileChecker {
 public:
  bool isExecutable(const std::string& path) const override;
};

class InMemoryFileChecker final : public FileChecker {
 public:
  void markExecutable(std::string path);
  bool isExecutable(const std::string& path) const override;

 private:
  std::vector<std::string> paths_;
};

class CodexPathResolverError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class CodexPathResolver {
 public:
  CodexPathResolver(const EnvProvider& env, const FileChecker& fs);

  std::string resolve(const std::optional<std::string>& explicit_path) const;

  static std::vector<std::string> default_candidate_paths();

 private:
  const EnvProvider& env_;
  const FileChecker& fs_;
};

}  // namespace codex_usage
