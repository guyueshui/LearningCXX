#pragma once

#include "simple_log.h"
#include "str_utils.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

/// A `host:port` pair.
///
/// Accepted forms:
///   * `host:port`      e.g. `127.0.0.1:5566`, `example.com:80`
///   * `[v6]:port`      e.g. `[::1]:5566`, `[::]:80`
///
/// The port is validated to be in `1..65535`; anything else is rejected so that
/// a typo like `99999` can never silently wrap around to a different port.
struct Address {
  std::string host;
  std::string port;

  /// Parse `hp` into `host`/`port`. Returns false and leaves the object
  /// untouched when `hp` is not a valid `host:port` literal.
  bool FromHostPort(const std::string& hp);

  /// Render back to the canonical `host:port` form (IPv6 hosts are bracketed).
  std::string ToHostPort() const;

  bool Empty() const { return host.empty() && port.empty(); }
};

struct ClassifyResult {
  enum class Kind { NeedMoreData, Route, Reject };

  Kind kind = Kind::Reject;
  Address upstream{};
  std::string reason{""};
};

/// A very small IPv4/IPv6 CIDR matcher used by the optional `allow_cidr` ACL.
struct CidrBlock {
  std::vector<uint8_t> network;  // network bytes, 4 (v4) or 16 (v6)
  unsigned prefix_len = 0;
  bool is_v6 = false;

  /// Parse `text` such as `127.0.0.0/8`, `10.0.0.0/8`, `fc00::/7`, `::1/128`.
  /// Returns false on malformed input.
  bool FromString(const std::string& text);

  /// True when `addr` (a textual IP) falls inside this block.
  /// A mismatching address family never matches.
  bool Contains(const std::string& addr) const;
};

struct Config {
  // --- CLI overrides -------------------------------------------------------
  Address cli_local;
  bool has_cli_local = false;

  // --- listen --------------------------------------------------------------
  std::vector<Address> listen_addrs;

  // --- routing -------------------------------------------------------------
  std::string ssh_backend;
  std::string rdp_backend;
  std::unordered_map<std::string, std::string, utils::IgnorecaseHash, utils::IgnorecaseEqual>
      http_backends;

  // --- sniffing ------------------------------------------------------------
  unsigned sniff_timeout_sec = 3;   ///< give up routing when no decision in N seconds
  unsigned sniff_max_bytes = 4096;  ///< max bytes buffered while sniffing

  // --- resource limits / DoS protection ------------------------------------
  unsigned max_connections = 0;   ///< 0 = unlimited
  unsigned max_conn_per_ip = 0;   ///< 0 = unlimited
  unsigned idle_timeout_sec = 0;  ///< 0 = disabled; closes when both directions idle

  // --- security ------------------------------------------------------------
  std::vector<CidrBlock> allow_cidr;  ///< empty = allow all
  bool log_sensitive = false;         ///< when false, Host/UA/path are redacted

  // --- io ------------------------------------------------------------------
  unsigned n_threads = 1;

  // --- log -----------------------------------------------------------------
  yychi::LogLevel log_level = yychi::LogLevel::INFO;
  std::string log_file{};
  unsigned log_max_size = 10240;  // KB
  unsigned log_max_keep = 5;

  /// Reject a peer address against the `allow_cidr` list.
  /// An empty list allows everything.
  bool IsAllowed(const std::string& ip) const;
};

/// Load and validate `filepath` into `c`. On failure a human readable message
/// is written to stderr and false is returned.
bool LoadConfig(const std::string& filepath, Config& c);

/// Configure the global logger from `c`.
void LogInit(const Config& c);