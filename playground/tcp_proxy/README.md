# tcproxy

A small single-binary TCP relay that sniffs the first bytes of each connection,
classifies the protocol, and forwards to the matching backend.

```
client ──connect──> acceptor(s)
                      └─> TcpMuxSession (own strand)
                            ├─ first-packet sniff (<= sniff_max_bytes / sniff_timeout_sec)
                            │     ├─ "SSH-"        -> protocols.ssh
                            │     ├─ TPKT/RDP      -> protocols.rdp
                            │     └─ HTTP request  -> protocols.http (by first path segment)
                            └─ bidirectional forwarding (16 KB buffers, half-close aware)
```

## Build

```bash
cmake --build build --target tcproxy
```

Dependencies: `asio` (standalone), `yaml-cpp`, plus the in-tree `utils` library.

## Usage

```bash
./build/tcproxy -c config.yml          # use a config file
./build/tcproxy -c config.yml -j 4     # 4 io threads (1..16)
./build/tcproxy 127.0.0.1:5566         # CLI listener (overrides config)
./build/tcproxy --help
```

## Configuration

See `config.yml` for a fully commented reference. The interesting knobs:

| Key | Meaning |
|---|---|
| `listen_addr[]` | One or more `host:port` listeners (`[v6]:port` supported). **All** entries are bound. |
| `protocols.ssh` / `protocols.rdp` | Backend for the matched protocol. Empty disables it. |
| `protocols.http[]` | `path` (first URL segment) → `backend` map. |
| `limits.sniff_timeout_sec` | Give up routing when no decision within N seconds. |
| `limits.sniff_max_bytes` | Max bytes buffered while sniffing the first packet. |
| `limits.max_connections` | Global cap on live sessions (`0` = unlimited). |
| `limits.max_conn_per_ip` | Per source IP cap (`0` = unlimited). |
| `limits.idle_timeout_sec` | Close a session idle in both directions for N seconds (`0` = off). |
| `security.allow_cidr[]` | Optional source whitelist (IPv4/IPv6 CIDR). Empty = allow all. |
| `security.log_sensitive` | When false, `Host` / `User-Agent` / URL path are redacted from debug logs. |

Invalid configuration is reported on stderr with a non-zero exit — a bad port
like `0.0.0.0:99999` is rejected rather than silently wrapped around.

## Protocol support matrix

| Protocol | Detection | Notes |
|---|---|---|
| SSH | banner starts with `SSH-` | exact |
| RDP | TPKT + X.224 connection request | heuristic, see `MatchRdp` |
| HTTP/1.x | request line + `\r\n\r\n` | routed by first path segment |
| Other | — | `NeedMoreData` until timeout, then rejected |

**Not supported:** TLS/SNI routing, HTTP/2 (preface `PRI * HTTP/2.0` falls through
to the sniff timeout), arbitrary binary protocols.

## Security

> ⚠️ **This proxy performs no authentication.** Anyone who can reach the listen
> address can reach any backend that the sniffer can select for them — including
> `127.0.0.1` SSH/RDP. Treat it as an internal/VPN-only tool.

- Default listen address is `127.0.0.1`.
- Use `security.allow_cidr` to restrict source addresses.
- Use `limits.max_conn_per_ip` to blunt connection floods.
- `security.log_sensitive: false` (default) keeps request metadata out of logs.

## Known limitations

- The RDP detector is a heuristic and only matches connection requests.
- First packet larger than `sniff_max_bytes` is rejected (`first packet too large`).
- No TLS termination or SNI-based routing.
- Sniffing happens once per connection; routing decisions are not revisited.

## Tests

Unit tests covering the pure helpers (`Address::FromHostPort`, `CidrBlock`,
`Sniff` classification) live in `../unitest/`.
