# sockets — Linux sockets for Paper

A Paper library for TCP, UDP, IPv6 and Unix-domain sockets on Linux x86-64.
Everything is implemented as new Paper code in this directory: the only kernel
interface is `inline__asm__` around raw `syscall` instructions, and there is no
C interop at all — no `<C_IMPORT>`, no `<C_LIB>`, no `__C__function`, and no
dependency on `libc`'s socket wrappers.

`sockets/http.paper` is a companion HTTP/1.x client that imports the socket
library. It parses headers, Content-Length and chunked bodies, and works through
the proxy or descriptor-passing APIs.

```
<IMPORT>sockets<IMPORT>

Sockets.Socket s;
s.tcp();
s.connect_any("example.com", 80, 5000);
s.send_all("GET / HTTP/1.0\r\nHost: example.com\r\n\r\n");
print(s.recv(4096));
s.close();
```

## Layout

| Path | Purpose |
|---|---|
| `sockets.paper` | the socket library, import name `sockets` |
| `http.paper` | HTTP/1.x client, import name `http` |
| `build.sh` | compile both libraries into a scratch or system store |
| `test.sh` | build and run every program in `tests/` |
| `tests/` | TCP, UDP, IPv6, Unix, DNS (UDP + TCP + CNAME + search), HTTP, proxy, fd passing, multicast, binary, error paths |
| `examples/http_get.paper` | raw sockets + DNS HTTP request |
| `examples/http_client.paper` | parsed HTTP via the `http` library |
| `examples/echo_server.paper` | sequential TCP echo server |

## Build and test

The default store is `.build/paper-libs`, so nothing ever writes to
`/lib/paper` unless you ask for it.

```sh
./sockets/build.sh                       # sockets.o and http.o
PAPER_LIBDIR=/tmp/libs ./sockets/build.sh
./sockets/test.sh                        # builds, then runs every test

PAPER_LIBDIR=.build/paper-libs ./paper run my_app.paper
```

To install into the compiler's regular store:

```sh
PAPER_LIBDIR=/lib/paper ./sockets/build.sh
```

`PAPER_BIN` overrides the compiler path (defaults to `./paper`). The top-level
`./install.sh` always installs `sockets.o` before `http.o`, because `http`
imports `sockets`.

## Quick start

### TCP server

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>sockets<IMPORT>

function<int> main() {
    Sockets.Socket server;
    if (server.tcp() == false) panic("socket");

    server.set_reuse_address(true);          // restart without TIME_WAIT pain
    if (server.bind("0.0.0.0", 6767) != 0) panic("bind: " + server.error_text());
    if (server.listen(16) != 0) panic("listen: " + server.error_text());

    while (true) {
        Sockets.Socket client = server.accept();
        if (client.valid() == false) continue;
        string request = client.recv(4096);
        client.send_all(request);
        client.close();
    };
    return 0;
};
```

### TCP client, dual stack

`connect_any` tries every AAAA answer first, then every A answer, one
non-blocking connect per address with a slice of the timeout. The socket type
is preserved and the descriptor is reopened when the winning address needs a
different family.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>sockets<IMPORT>

function<int> main() {
    Sockets.Socket client;
    int64 code = client.connect_any("example.com", 80, 5000);
    if (code != 0) panic("connect: " + client.error_text());

    client.send_all("GET / HTTP/1.0\r\nHost: example.com\r\n\r\n");
    while (true) {
        string chunk = client.recv(8192);
        if (chunk == "") break;
        print(chunk);
    };
    client.close();
    return 0;
};
```

### UDP

```paper
Sockets.Socket server;
server.udp();
server.bind("127.0.0.1", 9000);

Sockets.Datagram packet = server.recv_from(4096);
print(packet.address + ":" + packet.port);
server.send_to_bytes(packet.address, packet.port, packet.data);
```

### Unix domain socket

```paper
Sockets.unlink("/tmp/app.sock");

Sockets.Socket server;
server.unix_stream();
server.bind_unix("/tmp/app.sock");
server.listen(8);

Sockets.Socket client;
client.unix_stream();
client.connect_unix("/tmp/app.sock");
```

A leading `@` selects the Linux abstract namespace:
`server.bind_unix("@my-app")`.

### Socketpair and descriptor passing

```paper
Sockets.SocketPair pair = Sockets.unix_pair();
pair.first.send_all("hello");
print(pair.second.recv(16));

// SCM_RIGHTS: pass one descriptor and receive it with credentials.
pair.second.enable_credentials();            // before the peer sends
pair.first.send_fd("fd", some_socket.fd());
Sockets.ReceivedMessage message = pair.second.recv_fds(64);
Sockets.Socket adopted;
adopted.attach(message.fds[0], Sockets.AF_UNIX, Sockets.SOCK_STREAM);
```

### Multicast

```paper
Sockets.Socket group;
group.udp();
group.set_reuse_address(true);
group.bind("0.0.0.0", 9000);
group.join_multicast4("239.255.42.42", "127.0.0.1");

Sockets.Datagram packet = group.recv_from(2048);
```

### Proxies

```paper
// SOCKS5, no authentication.
client.tcp();
client.connect_socks5("proxy.local", 1080, "example.com", 80, "", "");

// SOCKS5, username/password.
client.connect_socks5("proxy.local", 1080, "example.com", 80, "user", "pass");

// HTTP CONNECT tunnel.
client.tcp();
client.connect_http_proxy("proxy.local", 8080, "example.com", 443,
                          "Basic dXNlcjpwYXNz");
```

`socks5_handshake` and `http_proxy_handshake` run the same negotiation on a
socket that is already connected, for proxy chains and tests.

### HTTP

```paper
<IMPORT>Maps<IMPORT>
<IMPORT>http<IMPORT>

Http.Response response = Http.get("example.com", "/");
print(response.status + " " + response.reason);
print(response.headers.get("content-type"));
print(response.body.length());
```

`Http.request_on(socket, method, host, path, headers)` sends a request over an
already-connected socket (including a proxy tunnel); `Http.get_at(host, port,
path)` picks a non-standard port. Responses with Content-Length, chunked
transfer encoding, or EOF framing are supported, with binary-safe bodies.

## API

### `Sockets.Socket`

A `Socket` is an 8-byte struct handle. It owns one descriptor; call `close()`
when done. Copying the handle shares the same descriptor (Paper has no GC).

| Method | Returns | Behaviour |
|---|---|---|
| `tcp()`, `tcp6()` | `bool` | create an IPv4 / IPv6 stream socket |
| `udp()`, `udp6()` | `bool` | create an IPv4 / IPv6 datagram socket |
| `unix_stream()`, `unix_dgram()` | `bool` | create an `AF_UNIX` socket |
| `open(domain, type, protocol)` | `bool` | create any socket for the raw UAPI values |
| `valid()` | `bool` | true while a descriptor is attached |
| `fd()` | `int64` | descriptor, or `-1` when closed |
| `family_id()`, `kind_id()` | `int64` | family and socket type recorded by `open`/`attach` |
| `error()` | `int64` | last positive errno, `0` if the last call succeeded |
| `error_text()` | `string` | readable form of `error()` |
| `close()` | `int64` | close and detach; `0` when already closed |
| `attach(fd, family, type)` | `void` | adopt an existing descriptor |
| `connect(host, port)` | `int64` | resolve for the socket family, then connect |
| `connect_any(host, port, timeout_ms)` | `int64` | dual-stack connect across all AAAA/A answers |
| `connect_ipv4(ip, port)` | `int64` | literal IPv4 connect |
| `connect_ipv6(ip, port)` | `int64` | literal IPv6 connect |
| `connect_unix(path)` | `int64` | Unix-domain connect |
| `connect_socks5(proxy_host, proxy_port, target_host, target_port, user, pass)` | `int64` | full SOCKS5 CONNECT |
| `socks5_handshake(target_host, target_port, user, pass)` | `int64` | SOCKS5 on an already-connected socket |
| `connect_http_proxy(proxy_host, proxy_port, target_host, target_port, authorization)` | `int64` | full HTTP CONNECT |
| `http_proxy_handshake(target_host, target_port, authorization)` | `int64` | HTTP CONNECT on an already-connected socket |
| `pending_error()` | `int64` | read and clear `SO_ERROR` |
| `bind(host, port)` | `int64` | resolve + bind; `"*"` means the wildcard address |
| `bind_ipv4(ip, port)`, `bind_ipv6(ip, port)` | `int64` | literal binds |
| `bind_unix(path)` | `int64` | Unix-domain bind |
| `listen(backlog)` | `int64` | mark a stream socket as listening |
| `accept()` | `Socket` | accept and return a new connected socket; check `valid()` |
| `send(string)` | `int64` | one `send`; byte count or `-errno` |
| `send_all(string)` | `int64` | loop until the whole string is written |
| `send_bytes(bytes)` | `int64` | one raw `send` of a binary buffer |
| `send_to(host, port, string)` | `int64` | datagram send |
| `send_to_bytes(host, port, bytes)` | `int64` | binary datagram send |
| `send_fd(string, fd)`, `send_fd_bytes(bytes, fd)` | `int64` | send one descriptor over `AF_UNIX` |
| `send_fds(string, Vector<int64>)`, `send_fds_bytes(bytes, Vector<int64>)` | `int64` | send up to 32 descriptors |
| `recv_fds(max)` | `ReceivedMessage` | receive payload, `SCM_RIGHTS` descriptors and credentials |
| `peer_credentials()` | `Credentials` | `SO_PEERCRED` pid/uid/gid |
| `enable_credentials()` | `bool` | set `SO_PASSCRED` before the peer sends |
| `recv_into(buffer, max)` | `int64` | raw receive; bytes, `0` on EOF, `-errno` |
| `recv(max)` | `string` | receive and NUL-terminate; `""` on EOF/error |
| `recv_bytes(max)` | `bytes` | binary receive; empty on EOF/error |
| `recv_from(max)` | `Datagram` | receive one datagram plus sender address |
| `shutdown(how)` | `int64` | `SHUT_RD`, `SHUT_WR` or `SHUT_RDWR` |
| `shutdown_read/write/both()` | `int64` | named shutdown helpers |
| `set_option(level, name, value)` | `bool` | `setsockopt` with an `int` value |
| `set_option_raw(level, name, value, size)` | `bool` | `setsockopt` with a raw buffer |
| `set_reuse_address(bool)`, `set_reuse_port(bool)` | `bool` | `SO_REUSEADDR` / `SO_REUSEPORT` |
| `set_broadcast(bool)`, `set_keepalive(bool)` | `bool` | `SO_BROADCAST` / `SO_KEEPALIVE` |
| `set_nodelay(bool)` | `bool` | `TCP_NODELAY` |
| `set_timeout(ms)` | `bool` | `SO_RCVTIMEO` + `SO_SNDTIMEO`; `0` disables |
| `set_nonblocking(bool)` | `bool` | `O_NONBLOCK` through `fcntl` |
| `join_multicast4(group, interface)`, `leave_multicast4(...)` | `bool` | IPv4 multicast membership |
| `join_multicast6(group, ifindex)`, `leave_multicast6(...)` | `bool` | IPv6 multicast membership |
| `set_multicast_ttl(ttl)`, `set_multicast_loop(bool)` | `bool` | IPv4 multicast controls |
| `set_multicast_interface(ip)` | `bool` | IPv4 outgoing multicast interface |
| `set_multicast_hops(hops)`, `set_multicast_loop6(bool)` | `bool` | IPv6 multicast controls |
| `set_multicast_interface6(ifindex)` | `bool` | IPv6 outgoing interface index |
| `wait_readable(ms)` | `bool` | `poll` for `POLLIN`; `-1` waits forever |
| `wait_writable(ms)` | `bool` | `poll` for `POLLOUT` |
| `local_address()`, `local_port()` | `string`, `int64` | `getsockname` |
| `peer_address()`, `peer_port()` | `string`, `int64` | `getpeername` |

`send*` use `MSG_NOSIGNAL`, so a peer that vanished produces `-EPIPE`
instead of killing the process with `SIGPIPE`.

### Structures

```paper
struct Datagram {
    string address;   // sender in presentation form
    int64 port;       // sender port
    int64 length;     // payload length
    int64 family;     // AF_INET / AF_INET6 / AF_UNIX
    bytes data;       // payload with an explicit length
}

struct Credentials {
    int64 pid;
    int64 uid;
    int64 gid;
    int64 error;      // 0 on success, positive errno otherwise
}

struct ReceivedMessage {
    bytes data;
    Vector<int64> fds;
    int64 fd;         // first received descriptor or -1
    int64 pid;
    int64 uid;
    int64 gid;
    int64 flags;      // MSG_* flags from recvmsg
}

struct SocketPair {
    Socket first;
    Socket second;
    int64 error;      // 0 on success, positive errno otherwise
}
```

### Namespace functions

| Function | Returns | Behaviour |
|---|---|---|
| `Sockets.resolve4(host)`, `resolve6(host)` | `string` | first A/AAAA answer |
| `Sockets.resolve(host)` | `string` | A first, then AAAA |
| `Sockets.resolve_all4(host)`, `resolve_all6(host)` | `Vector<string>` | every unique A/AAAA answer |
| `Sockets.resolve_all(host)` | `Vector<string>` | AAAA answers first, then A |
| `Sockets.lookup4_at(server, port, name)`, `lookup6_at(...)` | `string` | query a specific DNS server without search-list processing |
| `Sockets.resolve4_at(server, port, host)`, `resolve6_at(...)` | `string` | query a specific server with search-list processing |
| `Sockets.search_domains()` | `Vector<string>` | `search`/`domain` entries from `/etc/resolv.conf` |
| `Sockets.ndots()` | `int64` | `options ndots:` value (default 1) |
| `Sockets.is_ipv4(text)`, `is_ipv6(text)` | `bool` | literal validation |
| `Sockets.pair(domain, type)` | `SocketPair` | `socketpair(2)` |
| `Sockets.unix_pair()`, `unix_dgram_pair()` | `SocketPair` | Unix stream/datagram pairs |
| `Sockets.unlink(path)` | `int64` | `unlink(2)`, for Unix socket files |
| `Sockets.errno_text(code)` | `string` | readable errno text |

### HTTP library

```paper
struct Http.Response {
    int64 status;
    string reason;
    string version;
    Map<string,string> headers;   // lower-case names
    bytes body;
    int64 error;                  // 0 on success, positive errno or 1002
}

Http.Response Http.get(host, path);            // port 80
Http.Response Http.get_at(host, port, path);
Http.Response Http.request_on(socket, method, host, path, extra_headers);
```

Requests are sent as HTTP/1.0 with `Connection: close`. The parser accepts
Content-Length, chunked transfer encoding and EOF-framed bodies, and keeps the
body binary-safe. Header names are lower-cased; duplicate headers keep the
last value.

### Constants

Address families, socket types, `SOL_SOCKET` options, `SCM_RIGHTS` /
`SCM_CREDENTIALS`, multicast options, `SHUT_*`, `MSG_NOSIGNAL`,
`POLLIN`/`POLLOUT`, and `O_NONBLOCK` are exported under `Sockets.*`, e.g.
`Sockets.AF_INET6`, `Sockets.SO_REUSEADDR`, `Sockets.IP_ADD_MEMBERSHIP`.

## Error model

Kernel calls return `-errno` (e.g. `-111` for `ECONNREFUSED`); `Socket.error()`
keeps the same value as a positive number and `error_text()` names it. A failed
hostname resolution is `-Sockets.ERR_RESOLVE` (`-1000`), a malformed literal is
`-Sockets.ERR_INVALID` (`-22`), a proxy handshake failure is
`-Sockets.ERR_PROXY` (`-1001`). `0` means success for connect/bind/listen, and
a byte count for send/receive calls.

`recv()` returning `""` is ambiguous by design: check `error()` — `0` means the
peer closed the connection, a non-zero value names the failure. Use
`recv_into()` or `recv_bytes()` when you need the raw return code.
`Http.Response.error` follows the same convention and adds
`Http.ERR_PROTOCOL` (`1002`) for malformed responses.

## Design notes

* **No globals.** All state lives in the `Socket` handle, matching Paper's
  no-global-variable rule and making the library safe to use from multiple
  instances in one process.
* **fd + 1 storage.** Imported field defaults are not applied by consumers, so
  a zeroed `Socket` must mean "closed". The private `handle` field stores
  `descriptor + 1`; `fd()` converts back.
* **Address building in Paper.** `sockaddr_in`, `sockaddr_in6` and `sockaddr_un`
  are assembled byte by byte into zeroed `alloc()` buffers with inline-assembly
  stores, so no C `struct` layouts are involved.
* **DNS without libc.** The resolver reads `/etc/hosts` and `/etc/resolv.conf`
  with raw `open`/`read`/`close`, applies the search list and ndots rule, sends
  A/AAAA queries over a connected UDP socket (1.5 s timeout per server), follows
  CNAME chains with a depth limit, and retries over TCP when a response has the
  TC bit set. `1.1.1.1` and `8.8.8.8` are the fallback when `resolv.conf` has
  no usable nameserver.
* **Control messages.** `send_fds`/`recv_fds` build and parse `msghdr`,
  `iovec` and `cmsghdr` by hand. Credentials are attached by the kernel when
  the receiving `AF_UNIX` socket has `SO_PASSCRED` set *before* the peer sends;
  `enable_credentials()` does that, and `recv_fds()` also enables it for later
  messages.
* **Syscall surface.** `socket(41)`, `connect(42)`, `accept(43)`, `sendto(44)`,
  `recvfrom(45)`, `sendmsg(46)`, `recvmsg(47)`, `shutdown(48)`, `bind(49)`,
  `listen(50)`, `getsockname(51)`, `getpeername(52)`, `socketpair(53)`,
  `setsockopt(54)`, `getsockopt(55)`, `close(3)`, `poll(7)`, `fcntl(72)`,
  `open(2)`, `read(0)`, `unlink(87)`.

## Limitations and scope

* Linux x86-64 only, like the rest of Paper.
* **TLS is not implemented.** A correct pure-Paper TLS 1.3 client needs
  X25519/ECDHE, AEAD, X.509 chain validation and RSA/ECDSA signature
  verification; that is a cryptography library of its own, not a socket wrapper.
  Shipping a "TLS" that skipped certificate authentication would be worse than
  no TLS. Terminate TLS in front of the program or use the HTTP client only on
  trusted networks. `http.paper` is plain HTTP.
* The HTTP client sends HTTP/1.0 and does not follow redirects, manage cookies,
  or decode compressed bodies.
* `sendmsg` is exposed through descriptor passing (`send_fds`/`recv_fds`), not
  as a general arbitrary-iovec/control-block API.
* There is no DNS cache, no DNSSEC validation, and no CNAME loop is possible
  beyond the depth limit (8).
* Sockets are not reference-counted; closing a copied handle closes the
  descriptor for every copy, exactly like POSIX.
