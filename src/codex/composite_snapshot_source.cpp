#include "composite_snapshot_source.hpp"

#include "codex_response_parser.hpp"
#include "env_builder.hpp"
#include "reset_credits_client.hpp"

#include <chrono>
#include <exception>
#include <string>
#include <utility>

namespace codex_usage {

CompositeSnapshotSource::CompositeSnapshotSource(CompositeSnapshotSourceOptions options)
    : options_(std::move(options)) {}

SnapshotFetchResult CompositeSnapshotSource::fetch() {
  SnapshotFetchResult result;
  result.fetched_at = std::chrono::system_clock::now();

  CodexAppServerClient::Options options;
  options.codex_path = options_.codex_path;
  options.timeout_seconds = options_.timeout_seconds;
  options.env = env_builder::apply_proxy(env_builder::current_process_env(), options_.proxy);

  CodexAppServerClient client;
  UsageSnapshot snapshot;
  try {
    snapshot = client.fetch(options);
  } catch (const CodexClientTimeoutError& error) {
    result.error = error.what();
    return result;
  } catch (const CodexClientError& error) {
    result.error = error.what();
    return result;
  } catch (const ResponseParseError& error) {
    result.error = error.what();
    return result;
  } catch (const std::exception& error) {
    result.error = error.what();
    return result;
  }

  try {
    auto auth = load_auth_context(options_.auth_path);
    ResetCreditsClient reset_client;
    snapshot.reset_credits =
        reset_client.fetch(auth, options_.proxy, options_.timeout_seconds);
  } catch (const ResetCreditsClientTimeoutError& error) {
    result.warnings.push_back(std::string("banked resets unavailable: ") + error.what());
  } catch (const ResetCreditsClientError& error) {
    result.warnings.push_back(std::string("banked resets unavailable: ") + error.what());
  } catch (const AuthContextError& error) {
    result.warnings.push_back(std::string("banked resets unavailable: ") + error.what());
  } catch (const std::exception& error) {
    result.warnings.push_back(std::string("banked resets unavailable: ") + error.what());
  }

  result.snapshot = snapshot;
  return result;
}

}  // namespace codex_usage
