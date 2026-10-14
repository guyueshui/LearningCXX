#include "config_read.h"
#include "str_utils.h"

#include <yaml-cpp/exceptions.h>
#include <yaml-cpp/node/parse.h>
#include <yaml-cpp/yaml.h>

#include <array>
#include <asio/error_code.hpp>
#include <asio/ip/address.hpp>
#include <charconv>
#include <cstring>
#include <string>

using std::string;

namespace {

/// Parse a decimal port in `1..65535` without ever wrapping around.
bool ParsePort(const string& text, string& out) {
  if (text.empty() || text.size() > 5) {
    return false;
  }
  unsigned value = 0;
  const auto* first = text.data();
  const auto* last = first + text.size();
  auto [ptr, ec] = std::from_chars(first, last, value);
  if (ec != std::errc{} || ptr != last || value == 0 || value > 65535) {
    return false;
  }
  out = std::to_string(value);
  return true;
}

bool ParseLogLevel(const string& raw, yychi::LogLevel& out) {
  string l = raw;
  utils::ToLowerI(l);
  if (l.rfind("trace", 0) == 0) {
    out = yychi::LogLevel::TRACE;
  } else if (l.rfind("debug", 0) == 0) {
    out = yychi::LogLevel::DEBUG;
  } else if (l.rfind("info", 0) == 0) {
    out = yychi::LogLevel::INFO;
  } else if (l.rfind("warn", 0) == 0) {
    out = yychi::LogLevel::WARN;
  } else if (l.rfind("error", 0) == 0) {
    out = yychi::LogLevel::ERROR;
  } else if (l.rfind("fatal", 0) == 0) {
    out = yychi::LogLevel::FATAL;
  } else if (l.rfind("off", 0) == 0) {
    out = yychi::LogLevel::OFF;
  } else {
    return false;
  }
  return true;
}

}  // namespace

bool Address::FromHostPort(const string& hp) {
  if (hp.empty()) {
    return false;
  }

  string h;
  string p;

  if (hp.front() == '[') {
    // [v6-literal]:port
    const auto close = hp.find(']');
    if (close == string::npos || close + 1 >= hp.size() || hp[close + 1] != ':') {
      return false;
    }
    h = hp.substr(1, close - 1);
    p = hp.substr(close + 2);
    if (h.empty() || h.find(':') == string::npos) {
      return false;  // `[::1]`-like but without a colon is not an IPv6 literal
    }
  } else {
    const auto colon = hp.rfind(':');
    if (colon == string::npos) {
      return false;
    }
    h = hp.substr(0, colon);
    p = hp.substr(colon + 1);
    // A bare `:80` (empty host) is rejected; an unbracketed IPv6 address
    // contains extra colons and would be ambiguous, so require brackets there.
    if (h.empty() || h.find(':') != string::npos) {
      return false;
    }
  }

  string normalized_port;
  if (!ParsePort(p, normalized_port)) {
    return false;
  }

  host = std::move(h);
  port = std::move(normalized_port);
  return true;
}

string Address::ToHostPort() const {
  if (host.find(':') != string::npos) {
    return '[' + host + "]:" + port;
  }
  return host + ':' + port;
}

////////////////////////////////////////////////////////////////////////////////

bool CidrBlock::FromString(const string& text) {
  if (text.empty()) {
    return false;
  }

  const auto slash = text.rfind('/');
  string ip = text;
  string prefix;
  if (slash != string::npos) {
    ip = text.substr(0, slash);
    prefix = text.substr(slash + 1);
    // A trailing '/' with no prefix length is malformed, not "use default".
    if (prefix.empty()) {
      return false;
    }
  }

  asio::error_code ec;
  const auto addr = asio::ip::make_address(ip, ec);
  if (ec) {
    return false;
  }

  is_v6 = addr.is_v6();
  if (is_v6) {
    const auto bytes = addr.to_v6().to_bytes();
    network.assign(bytes.begin(), bytes.end());
    prefix_len = 128;
  } else {
    const auto bytes = addr.to_v4().to_bytes();
    network.assign(bytes.begin(), bytes.end());
    prefix_len = 32;
  }

  if (!prefix.empty()) {
    unsigned p = 0;
    auto [ptr, pec] = std::from_chars(prefix.data(), prefix.data() + prefix.size(), p);
    if (pec != std::errc{} || ptr != prefix.data() + prefix.size()) {
      return false;
    }
    const unsigned max_bits = is_v6 ? 128u : 32u;
    if (p > max_bits) {
      return false;
    }
    prefix_len = p;
  }

  // Zero out the host bits so comparison is done on the network only.
  const unsigned full_bytes = prefix_len / 8;
  const unsigned rest_bits = prefix_len % 8;
  if (rest_bits != 0 && full_bytes < network.size()) {
    network[full_bytes] &= static_cast<uint8_t>(0xFFu << (8 - rest_bits));
  }
  for (unsigned i = full_bytes + (rest_bits ? 1 : 0); i < network.size(); ++i) {
    network[i] = 0;
  }
  return true;
}

bool CidrBlock::Contains(const string& addr_text) const {
  asio::error_code ec;
  const auto addr = asio::ip::make_address(addr_text, ec);
  if (ec || addr.is_v6() != is_v6) {
    return false;
  }

  std::vector<uint8_t> bytes;
  if (is_v6) {
    const auto b = addr.to_v6().to_bytes();
    bytes.assign(b.begin(), b.end());
  } else {
    const auto b = addr.to_v4().to_bytes();
    bytes.assign(b.begin(), b.end());
  }
  if (bytes.size() != network.size()) {
    return false;
  }

  const unsigned full_bytes = prefix_len / 8;
  const unsigned rest_bits = prefix_len % 8;
  if (std::memcmp(bytes.data(), network.data(), full_bytes) != 0) {
    return false;
  }
  if (rest_bits != 0) {
    const uint8_t mask = static_cast<uint8_t>(0xFFu << (8 - rest_bits));
    if ((bytes[full_bytes] & mask) != (network[full_bytes] & mask)) {
      return false;
    }
  }
  return true;
}

bool Config::IsAllowed(const string& ip) const {
  if (allow_cidr.empty()) {
    return true;
  }
  for (const auto& block : allow_cidr) {
    if (block.Contains(ip)) {
      return true;
    }
  }
  return false;
}

////////////////////////////////////////////////////////////////////////////////

namespace {


}  // namespace

bool LoadConfig(const string& filepath, Config& c) {
  try {
    YAML::Node root = YAML::LoadFile(filepath);

    auto listen_addr = root["listen_addr"];
    if (!listen_addr || !listen_addr.IsSequence()) {
      fprintf(stderr, "listen_addr must be a non-empty sequence\n");
      return false;
    }

    for (auto it = listen_addr.begin(); it != listen_addr.end(); ++it) {
      string hp;
      try {
        hp = it->as<string>();
      } catch (const YAML::Exception&) {
        fprintf(stderr, "listen_addr entries must be strings like \"host:port\"\n");
        return false;
      }
      Address addr;
      if (!addr.FromHostPort(hp)) {
        fprintf(stderr, "invalid listen address: '%s' (expected \"host:port\" or \"[v6]:port\","
                        " port in 1..65535)\n",
                hp.c_str());
        return false;
      }
      c.listen_addrs.push_back(std::move(addr));
    }

    // P0-1: an empty list would make main.cpp call front() on an empty vector.
    if (c.listen_addrs.empty()) {
      fprintf(stderr, "listen_addr must contain at least one address\n");
      return false;
    }

    auto protocols = root["protocols"];
    c.ssh_backend = protocols["ssh"].as<string>("");
    c.rdp_backend = protocols["rdp"].as<string>("");

    // Validate the backend literals eagerly, so a typo fails at startup
    // instead of silently rejecting every connection at runtime.
    auto check_backend = [](const string& value, const char* tag) -> bool {
      if (value.empty()) {
        return true;  // feature disabled
      }
      Address tmp;
      if (!tmp.FromHostPort(value)) {
        fprintf(stderr, "protocols.%s: invalid backend address '%s'\n", tag, value.c_str());
        return false;
      }
      return true;
    };
    if (!check_backend(c.ssh_backend, "ssh") || !check_backend(c.rdp_backend, "rdp")) {
      return false;
    }

    auto http = protocols["http"];
    if (http && http.IsSequence()) {
      for (auto it = http.begin(); it != http.end(); ++it) {
        string path = (*it)["path"].as<string>("");
        string backend = (*it)["backend"].as<string>("");
        if (path.empty() || backend.empty()) {
          fprintf(stderr, "protocols.http: each entry needs both 'path' and 'backend'\n");
          return false;
        }
        Address tmp;
        if (!tmp.FromHostPort(backend)) {
          fprintf(stderr, "protocols.http: invalid backend address '%s'\n", backend.c_str());
          return false;
        }
        // P2-4: replace assert (compiled out under NDEBUG) with a real error.
        auto [_, inserted] = c.http_backends.emplace(std::move(path), std::move(backend));
        if (!inserted) {
          fprintf(stderr, "protocols.http: duplicate path '%s'\n", (*it)["path"].as<string>().c_str());
          return false;
        }
      }
    }

    auto limits = root["limits"];
    if (limits) {
      c.max_connections = limits["max_connections"].as<unsigned>(c.max_connections);
      c.max_conn_per_ip = limits["max_conn_per_ip"].as<unsigned>(c.max_conn_per_ip);
      c.idle_timeout_sec = limits["idle_timeout_sec"].as<unsigned>(c.idle_timeout_sec);
      c.sniff_timeout_sec = limits["sniff_timeout_sec"].as<unsigned>(c.sniff_timeout_sec);
      c.sniff_max_bytes = limits["sniff_max_bytes"].as<unsigned>(c.sniff_max_bytes);
    }

    auto security = root["security"];
    if (security) {
      c.log_sensitive = security["log_sensitive"].as<bool>(c.log_sensitive);
      auto cidrs = security["allow_cidr"];
      if (cidrs && cidrs.IsSequence()) {
        for (auto it = cidrs.begin(); it != cidrs.end(); ++it) {
          const string text = it->as<string>();
          CidrBlock block;
          if (!block.FromString(text)) {
            fprintf(stderr, "security.allow_cidr: invalid CIDR '%s'\n", text.c_str());
            return false;
          }
          c.allow_cidr.push_back(std::move(block));
        }
      }
    }

    auto log = root["log"];
    if (log) {
      auto l = log["level"].as<string>("info");
      if (!ParseLogLevel(l, c.log_level)) {
        fprintf(stderr, "invalid log level: '%s'\n", l.c_str());
        return false;
      }
      c.log_file = log["file"].as<string>("");
      c.log_max_size = log["max_size"].as<unsigned>(c.log_max_size);
      c.log_max_keep = log["max_keep"].as<unsigned>(c.log_max_keep);
    }

  } catch (const YAML::BadFile& e) {
    fprintf(stderr, "open config file failed: %s\n", e.what());
    return false;
  } catch (const YAML::ParserException& e) {
    fprintf(stderr, "parse config file '%s' failed: %s\n", filepath.c_str(), e.what());
    return false;
  } catch (YAML::BadConversion& e) {
    fprintf(stderr, "YAML type conversion failed, file '%s', err '%s'\n", filepath.c_str(),
            e.what());
    return false;
  } catch (std::exception& e) {
    fprintf(stderr, "load config failed, file '%s', err '%s'\n", filepath.c_str(), e.what());
    return false;
  }
  return true;
}

void LogInit(const Config& c) {
  auto& log = yychi::Logger::Inst().GetLogger();
  log.SetLogLevel(c.log_level);
  if (!c.log_file.empty()) {
    log.AddRotateFileSink(c.log_file, 0, c.log_max_size * 1024, c.log_max_keep);
  }
  LOG_INFO0("log level is set to %s", yychi::Logger::LevelText(c.log_level));
}