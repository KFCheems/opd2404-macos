/*
 * gemini_sni_bridge.c — Ultra-lightweight pure-C SNI-to-HTTP-CONNECT bridge (v2)
 * - Zero TLS decryption, zero TUN, single-threaded non-blocking poll() loop
 * - Zero-wakeup idle: poll(-1) when active_conns == 0
 * - On-demand calloc/free per connection (~1 MB idle RSS)
 * - Full TLS 1.3 post-quantum ClientHello support (up to 16384-byte record)
 * - SIGUSR1 zero-overhead live stats dump
 *
 * Usage:
 *   gemini-sni-bridge [-4 127.0.88.1] [-6 fd00::88:1] [-p 443] [-x 127.0.0.1:7890] [-v]
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define MAX_CONNS          128
#define TLS_MAX_RECORD     16384
#define HELLO_MAX          (5 + TLS_MAX_RECORD)
#define BUF_SIZE           16400
#define PROXY_RESP_MAX     4096
#define HANDSHAKE_TIMEOUT  10
#define IDLE_TIMEOUT       300

typedef enum {
    ST_READ_HELLO = 1,
    ST_PROXY_CONNECT,
    ST_PROXY_SEND,
    ST_PROXY_RECV,
    ST_RELAY
} conn_state_t;

typedef struct {
    conn_state_t state;
    int cfd;
    int ufd;
    time_t last_active;
    bool c_eof;
    bool u_eof;
    bool c_shut_wr;
    bool u_shut_wr;
    bool established;

    char sni[256];

    uint8_t c2u[BUF_SIZE];
    size_t c2u_off;
    size_t c2u_len;

    uint8_t u2c[BUF_SIZE];
    size_t u2c_off;
    size_t u2c_len;

    char preq[640];
    size_t preq_off;
    size_t preq_len;

    char presp[PROXY_RESP_MAX];
    size_t presp_len;
} conn_t;

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_dump_stats = 0;
static bool g_verbose = false;
static struct sockaddr_in g_proxy_addr;
static conn_t *g_conns[MAX_CONNS];
static int g_active = 0;
static unsigned long long g_total_ok = 0;
static unsigned long long g_total_err = 0;
static char g_last_sni[256] = "-";

static void handle_sig(int sig) {
    if (sig == SIGUSR1) {
        g_dump_stats = 1;
    } else {
        g_running = 0;
    }
}

static int set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void set_nodelay(int fd) {
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
}

static void close_slot(int idx, bool count_err) {
    conn_t *c = g_conns[idx];
    if (!c) return;
    if (count_err && !c->established) g_total_err++;
    if (c->cfd >= 0) close(c->cfd);
    if (c->ufd >= 0) close(c->ufd);
    free(c);
    g_conns[idx] = NULL;
    if (g_active > 0) g_active--;
}

static bool valid_sni(const char *s, size_t len) {
    if (len == 0 || len > 253) return false;
    bool has_dot = false;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)s[i];
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '.') {
            if (ch == '.') has_dot = true;
        } else {
            return false;
        }
    }
    if (!has_dot) return false;
    if (strncasecmp(s, "localhost", 9) == 0) return false;
    if (strncmp(s, "127.", 4) == 0) return false;
    return true;
}

static int parse_tls_sni(const uint8_t *buf, size_t len, char *out_sni, size_t out_cap) {
    if (len < 5) return 0;
    if (buf[0] != 0x16) return -1;

    size_t rec_len = ((size_t)buf[3] << 8) | buf[4];
    if (rec_len < 4 || rec_len > TLS_MAX_RECORD) return -1;
    if (len < 5 + rec_len) return 0;

    const uint8_t *p = buf + 5;
    const uint8_t *end = p + rec_len;

    if (p + 4 > end) return -1;
    if (p[0] != 0x01) return -1;
    size_t hs_len = ((size_t)p[1] << 16) | ((size_t)p[2] << 8) | p[3];
    p += 4;
    if (p + hs_len > end) return -1;
    end = p + hs_len;

    if (p + 34 > end) return -1;
    p += 34;

    if (p + 1 > end) return -1;
    size_t sid_len = p[0];
    p += 1;
    if (p + sid_len > end) return -1;
    p += sid_len;

    if (p + 2 > end) return -1;
    size_t cs_len = ((size_t)p[0] << 8) | p[1];
    p += 2;
    if (p + cs_len > end) return -1;
    p += cs_len;

    if (p + 1 > end) return -1;
    size_t cm_len = p[0];
    p += 1;
    if (p + cm_len > end) return -1;
    p += cm_len;

    if (p + 2 > end) return -1;
    size_t ext_total = ((size_t)p[0] << 8) | p[1];
    p += 2;
    if (p + ext_total > end) return -1;
    const uint8_t *ext_end = p + ext_total;

    while (p + 4 <= ext_end) {
        uint16_t ext_type = ((uint16_t)p[0] << 8) | p[1];
        uint16_t ext_len  = ((uint16_t)p[2] << 8) | p[3];
        p += 4;
        if (p + ext_len > ext_end) return -1;

        if (ext_type == 0x0000) {
            const uint8_t *s = p;
            const uint8_t *s_end = p + ext_len;
            if (s + 2 > s_end) return -1;
            uint16_t list_len = ((uint16_t)s[0] << 8) | s[1];
            s += 2;
            if (s + list_len > s_end) return -1;
            s_end = s + list_len;

            while (s + 3 <= s_end) {
                uint8_t name_type = s[0];
                uint16_t name_len = ((uint16_t)s[1] << 8) | s[2];
                s += 3;
                if (s + name_len > s_end) return -1;
                if (name_type == 0x00) {
                    if (name_len >= out_cap) return -1;
                    memcpy(out_sni, s, name_len);
                    out_sni[name_len] = '\0';
                    return valid_sni(out_sni, name_len) ? 1 : -1;
                }
                s += name_len;
            }
        }
        p += ext_len;
    }
    return -1;
}

static int make_listener_v4(const char *ip, uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    set_nonblock(fd);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, ip, &sa.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0 || listen(fd, 64) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int make_listener_v6(const char *ip, uint16_t port) {
    int fd = socket(AF_INET6, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof(one));
    set_nonblock(fd);

    struct sockaddr_in6 sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin6_family = AF_INET6;
    sa.sin6_port = htons(port);
    if (inet_pton(AF_INET6, ip, &sa.sin6_addr) != 1) {
        close(fd);
        return -1;
    }
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0 || listen(fd, 64) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void start_proxy_connect(int idx, time_t now) {
    conn_t *c = g_conns[idx];
    int ufd = socket(AF_INET, SOCK_STREAM, 0);
    if (ufd < 0) {
        close_slot(idx, true);
        return;
    }
    set_nonblock(ufd);
    set_nodelay(ufd);

    int rc = connect(ufd, (struct sockaddr *)&g_proxy_addr, sizeof(g_proxy_addr));
    if (rc < 0 && errno != EINPROGRESS) {
        close(ufd);
        close_slot(idx, true);
        return;
    }
    c->ufd = ufd;
    c->last_active = now;
    char host[256];
    snprintf(host, sizeof(host), "%s", c->sni);
    int n = snprintf(c->preq, sizeof(c->preq),
                     "CONNECT %s:443 HTTP/1.1\r\nHost: %s:443\r\nProxy-Connection: Keep-Alive\r\n\r\n",
                     host, host);
    if (n <= 0 || (size_t)n >= sizeof(c->preq)) {
        close_slot(idx, true);
        return;
    }
    c->preq_off = 0;
    c->preq_len = (size_t)n;
    c->state = (rc == 0) ? ST_PROXY_SEND : ST_PROXY_CONNECT;
}

static void accept_from(int lfd, time_t now) {
    for (;;) {
        int cfd = accept(lfd, NULL, NULL);
        if (cfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            break;
        }
        set_nonblock(cfd);
        set_nodelay(cfd);

        int slot = -1;
        for (int i = 0; i < MAX_CONNS; i++) {
            if (!g_conns[i]) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            close(cfd);
            continue;
        }
        conn_t *c = (conn_t *)calloc(1, sizeof(conn_t));
        if (!c) {
            close(cfd);
            continue;
        }
        c->state = ST_READ_HELLO;
        c->cfd = cfd;
        c->ufd = -1;
        c->last_active = now;
        g_conns[slot] = c;
        g_active++;
    }
}

int main(int argc, char **argv) {
    const char *bind_v4 = "127.0.88.1";
    const char *bind_v6 = "fd00::88:1";
    uint16_t listen_port = 443;
    const char *proxy_spec = "127.0.0.1:7890";

    int opt;
    while ((opt = getopt(argc, argv, "4:6:p:x:v")) != -1) {
        switch (opt) {
            case '4': bind_v4 = optarg; break;
            case '6': bind_v6 = optarg; break;
            case 'p': listen_port = (uint16_t)atoi(optarg); break;
            case 'x': proxy_spec = optarg; break;
            case 'v': g_verbose = true; break;
            default:
                fprintf(stderr, "Usage: %s [-4 ip] [-6 ip] [-p port] [-x host:port] [-v]\n", argv[0]);
                return 2;
        }
    }

    char proxy_host[128] = {0};
    const char *colon = strrchr(proxy_spec, ':');
    if (!colon || colon == proxy_spec || (size_t)(colon - proxy_spec) >= sizeof(proxy_host)) {
        fprintf(stderr, "Invalid proxy spec: %s\n", proxy_spec);
        return 2;
    }
    memcpy(proxy_host, proxy_spec, (size_t)(colon - proxy_spec));
    uint16_t proxy_port = (uint16_t)atoi(colon + 1);

    memset(&g_proxy_addr, 0, sizeof(g_proxy_addr));
    g_proxy_addr.sin_family = AF_INET;
    g_proxy_addr.sin_port = htons(proxy_port);
    if (inet_pton(AF_INET, proxy_host, &g_proxy_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid proxy IPv4: %s\n", proxy_host);
        return 2;
    }

    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sig;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGUSR1, &sa, NULL);

    int lfd4 = (bind_v4 && bind_v4[0]) ? make_listener_v4(bind_v4, listen_port) : -1;
    int lfd6 = (bind_v6 && bind_v6[0]) ? make_listener_v6(bind_v6, listen_port) : -1;
    if (lfd4 < 0 && lfd6 < 0) {
        fprintf(stderr, "Failed to bind any listener (v4=%s v6=%s port=%u): %s\n",
                bind_v4 ? bind_v4 : "-", bind_v6 ? bind_v6 : "-", listen_port, strerror(errno));
        return 1;
    }

    fprintf(stderr, "[gemini-sni-bridge v2] listening v4=%s(%s) v6=%s(%s) port=%u -> proxy=%s:%u\n",
            bind_v4 ? bind_v4 : "-", lfd4 >= 0 ? "ok" : "off",
            bind_v6 ? bind_v6 : "-", lfd6 >= 0 ? "ok" : "off",
            listen_port, proxy_host, proxy_port);
    fflush(stderr);

    struct pollfd pfds[2 + MAX_CONNS * 2];
    int pfd_conn[2 + MAX_CONNS * 2];
    int pfd_role[2 + MAX_CONNS * 2];

    while (g_running) {
        if (g_dump_stats) {
            g_dump_stats = 0;
            fprintf(stderr, "[stats] active=%d ok=%llu err=%llu last_sni=%s\n",
                    g_active, g_total_ok, g_total_err, g_last_sni);
            fflush(stderr);
        }

        nfds_t nfds = 0;
        if (lfd4 >= 0) {
            pfds[nfds].fd = lfd4;
            pfds[nfds].events = POLLIN;
            pfd_conn[nfds] = -1;
            pfd_role[nfds] = 0;
            nfds++;
        }
        if (lfd6 >= 0) {
            pfds[nfds].fd = lfd6;
            pfds[nfds].events = POLLIN;
            pfd_conn[nfds] = -1;
            pfd_role[nfds] = 1;
            nfds++;
        }

        if (g_active > 0) {
            for (int i = 0; i < MAX_CONNS; i++) {
                conn_t *c = g_conns[i];
                if (!c) continue;

                short ce = 0, ue = 0;
                switch (c->state) {
                    case ST_READ_HELLO:
                        ce = POLLIN;
                        break;
                    case ST_PROXY_CONNECT:
                    case ST_PROXY_SEND:
                        ue = POLLOUT;
                        break;
                    case ST_PROXY_RECV:
                        ue = POLLIN;
                        break;
                    case ST_RELAY:
                        if (!c->c_eof && c->c2u_len < BUF_SIZE) ce |= POLLIN;
                        if (c->u2c_len > c->u2c_off) ce |= POLLOUT;
                        if (!c->u_eof && c->u2c_len < BUF_SIZE) ue |= POLLIN;
                        if (c->c2u_len > c->c2u_off) ue |= POLLOUT;
                        break;
                }
                if (ce && c->cfd >= 0) {
                    pfds[nfds].fd = c->cfd;
                    pfds[nfds].events = ce;
                    pfd_conn[nfds] = i;
                    pfd_role[nfds] = 2;
                    nfds++;
                }
                if (ue && c->ufd >= 0) {
                    pfds[nfds].fd = c->ufd;
                    pfds[nfds].events = ue;
                    pfd_conn[nfds] = i;
                    pfd_role[nfds] = 3;
                    nfds++;
                }
            }
        }

        /* Zero-wakeup idle: sleep indefinitely when no active connections */
        int ready = poll(pfds, nfds, g_active > 0 ? 1000 : -1);
        time_t now = time(NULL);

        if (ready > 0) {
            for (nfds_t k = 0; k < nfds; k++) {
                short rev = pfds[k].revents;
                if (!rev) continue;

                int role = pfd_role[k];
                if (role == 0 || role == 1) {
                    if (rev & POLLIN) accept_from(pfds[k].fd, now);
                    continue;
                }

                int idx = pfd_conn[k];
                conn_t *c = g_conns[idx];
                if (!c) continue;

                if (rev & (POLLERR | POLLNVAL)) {
                    close_slot(idx, true);
                    continue;
                }

                if (c->state == ST_READ_HELLO && role == 2) {
                    ssize_t n = recv(c->cfd, c->c2u + c->c2u_len, HELLO_MAX - c->c2u_len, 0);
                    if (n <= 0) {
                        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
                        close_slot(idx, true);
                        continue;
                    }
                    c->c2u_len += (size_t)n;
                    c->last_active = now;

                    int pr = parse_tls_sni(c->c2u, c->c2u_len, c->sni, sizeof(c->sni));
                    if (pr == 1) {
                        if (g_verbose) fprintf(stderr, "[bridge] SNI=%s -> CONNECT\n", c->sni);
                        start_proxy_connect(idx, now);
                    } else if (pr < 0 || c->c2u_len >= HELLO_MAX) {
                        if (g_verbose) fprintf(stderr, "[bridge] drop non-TLS/invalid SNI\n");
                        close_slot(idx, true);
                    }
                } else if (c->state == ST_PROXY_CONNECT && role == 3) {
                    int err = 0;
                    socklen_t elen = sizeof(err);
                    if (getsockopt(c->ufd, SOL_SOCKET, SO_ERROR, &err, &elen) < 0 || err != 0) {
                        if (g_verbose) fprintf(stderr, "[bridge] proxy connect failed: %s\n", strerror(err));
                        close_slot(idx, true);
                        continue;
                    }
                    c->state = ST_PROXY_SEND;
                    c->last_active = now;
                } else if (c->state == ST_PROXY_SEND && role == 3) {
                    ssize_t n = send(c->ufd, c->preq + c->preq_off, c->preq_len - c->preq_off, 0);
                    if (n < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
                        close_slot(idx, true);
                        continue;
                    }
                    c->preq_off += (size_t)n;
                    c->last_active = now;
                    if (c->preq_off == c->preq_len) {
                        c->state = ST_PROXY_RECV;
                    }
                } else if (c->state == ST_PROXY_RECV && role == 3) {
                    ssize_t n = recv(c->ufd, c->presp + c->presp_len,
                                     sizeof(c->presp) - 1 - c->presp_len, 0);
                    if (n <= 0) {
                        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
                        close_slot(idx, true);
                        continue;
                    }
                    c->presp_len += (size_t)n;
                    c->presp[c->presp_len] = '\0';
                    c->last_active = now;

                    char *hdr_end = strstr(c->presp, "\r\n\r\n");
                    if (hdr_end) {
                        if (strncmp(c->presp, "HTTP/1.1 200", 12) != 0 &&
                            strncmp(c->presp, "HTTP/1.0 200", 12) != 0) {
                            if (g_verbose) fprintf(stderr, "[bridge] proxy rejected CONNECT for %s\n", c->sni);
                            close_slot(idx, true);
                            continue;
                        }
                        size_t consumed = (size_t)((hdr_end + 4) - c->presp);
                        size_t extra = c->presp_len - consumed;
                        if (extra > 0 && extra <= BUF_SIZE) {
                            memcpy(c->u2c, hdr_end + 4, extra);
                            c->u2c_off = 0;
                            c->u2c_len = extra;
                        }
                        c->state = ST_RELAY;
                        c->established = true;
                        g_total_ok++;
                        snprintf(g_last_sni, sizeof(g_last_sni), "%s", c->sni);
                        if (g_verbose) fprintf(stderr, "[bridge] tunnel established for %s\n", c->sni);
                    } else if (c->presp_len >= sizeof(c->presp) - 1) {
                        close_slot(idx, true);
                    }
                } else if (c->state == ST_RELAY) {
                    if (role == 2) {
                        if ((rev & (POLLIN | POLLHUP)) && !c->c_eof && c->c2u_len < BUF_SIZE) {
                            ssize_t n = recv(c->cfd, c->c2u + c->c2u_len, BUF_SIZE - c->c2u_len, 0);
                            if (n > 0) {
                                c->c2u_len += (size_t)n;
                                c->last_active = now;
                            } else if (n == 0) {
                                c->c_eof = true;
                            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                                close_slot(idx, false);
                                continue;
                            }
                        }
                        if ((rev & POLLOUT) && c->u2c_len > c->u2c_off) {
                            ssize_t n = send(c->cfd, c->u2c + c->u2c_off, c->u2c_len - c->u2c_off, 0);
                            if (n > 0) {
                                c->u2c_off += (size_t)n;
                                c->last_active = now;
                                if (c->u2c_off == c->u2c_len) {
                                    c->u2c_off = 0;
                                    c->u2c_len = 0;
                                }
                            } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                                close_slot(idx, false);
                                continue;
                            }
                        }
                    } else if (role == 3) {
                        if ((rev & (POLLIN | POLLHUP)) && !c->u_eof && c->u2c_len < BUF_SIZE) {
                            ssize_t n = recv(c->ufd, c->u2c + c->u2c_len, BUF_SIZE - c->u2c_len, 0);
                            if (n > 0) {
                                c->u2c_len += (size_t)n;
                                c->last_active = now;
                            } else if (n == 0) {
                                c->u_eof = true;
                            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                                close_slot(idx, false);
                                continue;
                            }
                        }
                        if ((rev & POLLOUT) && c->c2u_len > c->c2u_off) {
                            ssize_t n = send(c->ufd, c->c2u + c->c2u_off, c->c2u_len - c->c2u_off, 0);
                            if (n > 0) {
                                c->c2u_off += (size_t)n;
                                c->last_active = now;
                                if (c->c2u_off == c->c2u_len) {
                                    c->c2u_off = 0;
                                    c->c2u_len = 0;
                                }
                            } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                                close_slot(idx, false);
                                continue;
                            }
                        }
                    }

                    if (c->c_eof && c->c2u_off == c->c2u_len && !c->u_shut_wr) {
                        shutdown(c->ufd, SHUT_WR);
                        c->u_shut_wr = true;
                    }
                    if (c->u_eof && c->u2c_off == c->u2c_len && !c->c_shut_wr) {
                        shutdown(c->cfd, SHUT_WR);
                        c->c_shut_wr = true;
                    }
                    if (c->u_shut_wr && c->c_shut_wr) {
                        close_slot(idx, false);
                    }
                }
            }
        }

        if (g_active > 0) {
            for (int i = 0; i < MAX_CONNS; i++) {
                conn_t *c = g_conns[i];
                if (!c) continue;
                int limit = (c->state == ST_RELAY) ? IDLE_TIMEOUT : HANDSHAKE_TIMEOUT;
                if (now - c->last_active > limit) {
                    close_slot(i, true);
                }
            }
        }
    }

    for (int i = 0; i < MAX_CONNS; i++) close_slot(i, false);
    if (lfd4 >= 0) close(lfd4);
    if (lfd6 >= 0) close(lfd6);
    return 0;
}
