/* z420_devvault_proxy.c - Pure C11 DevVault v3.3 Grounding + Ontology/Syntax Proxy (:8098 -> :8099).
 *
 * Keeps raw bin/sfnx on :8099 untouched for race benchmarks while grounding day-to-day chat requests
 * on :8098 with:
 *   1. Prefix-cached [Z420 REALITY & RULESET] (MEMORY_INDEX.md + z420_ontology.json, mtime-cached).
 *   2. Auto-triggered parallel DevVault 3.3 search + mistake-check (+ personal_vault.db).
 *   3. Post-generation DevVault ontology-eval (OG-01..OG-23) + static Python/C/C++ syntax gate
 *      with single-round self-repair (non-streaming /v1/chat/completions).
 */
#define _POSIX_C_SOURCE 200809L

#include "z420_proxy_core.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>

typedef struct {
    ZProxyConfig  cfg;
    ZRulesetCache rules_cache;
    ZRagCache     rag_cache;
    volatile sig_atomic_t stop;
    int           listen_fd;
} ZProxyState;

static ZProxyState g_state;

static void on_signal(int sig) {
    (void)sig;
    g_state.stop = 1;
    if (g_state.listen_fd >= 0) close(g_state.listen_fd);
    g_state.listen_fd = -1;
}

/* ---- Socket I/O Helpers ---- */

static bool send_all(int fd, const void* buf, size_t len) {
    const char* p = (const char*)buf;
    size_t sent   = 0;
    while (sent < len) {
        ssize_t w = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
        if (w > 0) {
            sent += (size_t)w;
        } else if (w < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

static int connect_tcp(const char* host, int port, int timeout_ms) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    struct timeval tv;
    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void send_simple_json(int cfd, const char* status_line, const char* json_body) {
    size_t blen = json_body ? strlen(json_body) : 0;
    StrBuf resp;
    sb_init(&resp);
    sb_appendf(&resp,
               "HTTP/1.1 %s\r\n"
               "Content-Type: application/json\r\n"
               "Content-Length: %zu\r\n"
               "Connection: close\r\n"
               "\r\n",
               status_line, blen);
    if (blen > 0) sb_append_n(&resp, json_body, blen);
    send_all(cfd, resp.data, resp.len);
    sb_free(&resp);
}

/* ---- HTTP Header & Chunked-Body Parsing ---- */

typedef struct {
    char   method[16];
    char   target[512];
    char   hdr_rules[32];
    char   hdr_rag[32];
    char   hdr_vaults[64];
    char   hdr_topk[16];
    char   hdr_ont[32];
    char   hdr_syn[32];
    char   hdr_role[32];
    char   hdr_auth[256];
    char   hdr_xapi[256];
    long   content_length;
    bool   is_chunked;
    StrBuf raw_headers;
} HttpReqMeta;

static void http_req_meta_init(HttpReqMeta* m) {
    memset(m, 0, sizeof(*m));
    m->content_length = -1;
    sb_init(&m->raw_headers);
}

static void http_req_meta_free(HttpReqMeta* m) {
    sb_free(&m->raw_headers);
}

static void copy_trimmed_header_val(const char* v, size_t len, char* dst, size_t cap) {
    while (len > 0 && (*v == ' ' || *v == '\t')) { ++v; --len; }
    while (len > 0 && (v[len - 1] == ' ' || v[len - 1] == '\t' || v[len - 1] == '\r')) --len;
    if (len >= cap) len = cap - 1;
    memcpy(dst, v, len);
    dst[len] = '\0';
}

static bool decode_chunked_stream(int fd, StrBuf* preread, StrBuf* out) {
    StrBuf wire;
    sb_init(&wire);
    if (preread && preread->len > 0) sb_append_n(&wire, preread->data, preread->len);
    size_t pos = 0;

    for (;;) {
        const char* nl = NULL;
        for (;;) {
            if (pos < wire.len) {
                nl = memchr(wire.data + pos, '\n', wire.len - pos);
                if (nl) break;
            }
            char tmp[4096];
            ssize_t n = recv(fd, tmp, sizeof(tmp), 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { sb_free(&wire); return false; }
            sb_append_n(&wire, tmp, (size_t)n);
        }
        size_t line_len = (size_t)(nl - (wire.data + pos));
        char sz_buf[64];
        size_t cpy = line_len < sizeof(sz_buf) - 1 ? line_len : sizeof(sz_buf) - 1;
        memcpy(sz_buf, wire.data + pos, cpy);
        sz_buf[cpy] = '\0';
        char* semi = strchr(sz_buf, ';');
        if (semi) *semi = '\0';
        char* endptr = NULL;
        unsigned long chunk_sz = strtoul(sz_buf, &endptr, 16);
        if (endptr == sz_buf) { sb_free(&wire); return false; }
        pos += line_len + 1;

        if (chunk_sz == 0) {
            sb_free(&wire);
            return true;
        }
        if (chunk_sz > 32U * 1024U * 1024U) { sb_free(&wire); return false; }
        size_t need = pos + (size_t)chunk_sz + 2;
        while (wire.len < need) {
            char tmp[4096];
            ssize_t n = recv(fd, tmp, sizeof(tmp), 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { sb_free(&wire); return false; }
            sb_append_n(&wire, tmp, (size_t)n);
        }
        sb_append_n(out, wire.data + pos, (size_t)chunk_sz);
        pos += (size_t)chunk_sz;
        if (pos + 2 <= wire.len && wire.data[pos] == '\r' && wire.data[pos + 1] == '\n') {
            pos += 2;
        } else if (pos + 1 <= wire.len && wire.data[pos] == '\n') {
            pos += 1;
        }
        if (pos > 65536) {
            memmove(wire.data, wire.data + pos, wire.len - pos);
            wire.len -= pos;
            pos = 0;
        }
    }
}

static bool read_http_request(int cfd, HttpReqMeta* meta, StrBuf* body_out) {
    StrBuf head;
    sb_init(&head);
    char buf[4096];
    const char* hdr_end = NULL;

    while (!hdr_end && head.len < 65536) {
        ssize_t n = recv(cfd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { sb_free(&head); return false; }
        sb_append_n(&head, buf, (size_t)n);
        for (size_t i = 0; i + 4 <= head.len; ++i) {
            if (memcmp(head.data + i, "\r\n\r\n", 4) == 0) {
                hdr_end = head.data + i;
                break;
            }
        }
    }
    if (!hdr_end) { sb_free(&head); return false; }

    size_t hdr_len   = (size_t)(hdr_end - head.data);
    size_t extra_off = hdr_len + 4;
    sb_append_n(&meta->raw_headers, head.data, hdr_len);

    /* Parse request line */
    const char* line_end = memchr(head.data, '\n', hdr_len);
    size_t rlen = line_end ? (size_t)(line_end - head.data) : hdr_len;
    if (rlen > 0 && head.data[rlen - 1] == '\r') --rlen;
    const char* sp1 = memchr(head.data, ' ', rlen);
    const char* sp2 = sp1 ? memchr(sp1 + 1, ' ', (size_t)((head.data + rlen) - (sp1 + 1))) : NULL;
    if (!sp1) { sb_free(&head); return false; }

    size_t mlen = (size_t)(sp1 - head.data);
    if (mlen >= sizeof(meta->method)) mlen = sizeof(meta->method) - 1;
    memcpy(meta->method, head.data, mlen);
    meta->method[mlen] = '\0';

    size_t tlen = sp2 ? (size_t)(sp2 - (sp1 + 1)) : (size_t)((head.data + rlen) - (sp1 + 1));
    if (tlen >= sizeof(meta->target)) tlen = sizeof(meta->target) - 1;
    memcpy(meta->target, sp1 + 1, tlen);
    meta->target[tlen] = '\0';

    /* Parse headers */
    const char* cur = line_end ? (line_end + 1) : (head.data + hdr_len);
    while (cur < head.data + hdr_len) {
        const char* nl  = memchr(cur, '\n', (size_t)((head.data + hdr_len) - cur));
        size_t      len = nl ? (size_t)(nl - cur) : (size_t)((head.data + hdr_len) - cur);
        const char* col = memchr(cur, ':', len);
        if (col) {
            size_t      klen = (size_t)(col - cur);
            const char* v    = col + 1;
            size_t      vlen = len - klen - 1;
            if (klen == 14 && strncasecmp(cur, "Content-Length", 14) == 0) {
                char tmp[32];
                copy_trimmed_header_val(v, vlen, tmp, sizeof(tmp));
                meta->content_length = strtol(tmp, NULL, 10);
            } else if (klen == 17 && strncasecmp(cur, "Transfer-Encoding", 17) == 0) {
                if (contains_ci_n(v, vlen, "chunked")) meta->is_chunked = true;
            } else if (klen == 16 && strncasecmp(cur, "X-DevVault-Rules", 16) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_rules, sizeof(meta->hdr_rules));
            } else if (klen == 14 && strncasecmp(cur, "X-DevVault-Rag", 14) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_rag, sizeof(meta->hdr_rag));
            } else if (klen == 17 && strncasecmp(cur, "X-DevVault-Vaults", 17) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_vaults, sizeof(meta->hdr_vaults));
            } else if (klen == 16 && strncasecmp(cur, "X-DevVault-Top-K", 16) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_topk, sizeof(meta->hdr_topk));
            } else if (klen == 24 && strncasecmp(cur, "X-DevVault-Ontology-Gate", 24) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_ont, sizeof(meta->hdr_ont));
            } else if (klen == 22 && strncasecmp(cur, "X-DevVault-Syntax-Gate", 22) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_syn, sizeof(meta->hdr_syn));
            } else if (klen == 12 && strncasecmp(cur, "X-Agent-Role", 12) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_role, sizeof(meta->hdr_role));
            } else if (klen == 13 && strncasecmp(cur, "Authorization", 13) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_auth, sizeof(meta->hdr_auth));
            } else if (klen == 9 && strncasecmp(cur, "x-api-key", 9) == 0) {
                copy_trimmed_header_val(v, vlen, meta->hdr_xapi, sizeof(meta->hdr_xapi));
            }
        }
        cur = nl ? (nl + 1) : (head.data + hdr_len);
    }

    StrBuf rem;
    sb_init(&rem);
    if (head.len > extra_off) sb_append_n(&rem, head.data + extra_off, head.len - extra_off);
    sb_free(&head);

    if (meta->is_chunked) {
        bool ok = decode_chunked_stream(cfd, &rem, body_out);
        sb_free(&rem);
        return ok;
    }

    if (meta->content_length > 0) {
        if (meta->content_length > 16L * 1024L * 1024L) { sb_free(&rem); return false; }
        sb_append_n(body_out, rem.data, rem.len);
        sb_free(&rem);
        while ((long)body_out->len < meta->content_length) {
            ssize_t n = recv(cfd, buf, sizeof(buf), 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            size_t need = (size_t)(meta->content_length - (long)body_out->len);
            size_t take = (size_t)n < need ? (size_t)n : need;
            sb_append_n(body_out, buf, take);
        }
    } else {
        sb_free(&rem);
    }
    return true;
}

typedef struct {
    int    status_code;
    StrBuf status_line;
    StrBuf content_type;
    bool   is_chunked;
    long   content_length;
    StrBuf body;
} UpstreamResp;

static void upstream_resp_init(UpstreamResp* r) {
    r->status_code    = 0;
    r->is_chunked     = false;
    r->content_length = -1;
    sb_init(&r->status_line);
    sb_init(&r->content_type);
    sb_init(&r->body);
}

static void upstream_resp_free(UpstreamResp* r) {
    sb_free(&r->status_line);
    sb_free(&r->content_type);
    sb_free(&r->body);
}

static bool upstream_post_json(
    const ZProxyConfig* cfg,
    const HttpReqMeta*  req_meta,
    const char*         path,
    const char*         json_body,
    size_t              json_len,
    UpstreamResp*       out
) {
    int ufd = connect_tcp(cfg->upstream_host, cfg->upstream_port, 600000);
    if (ufd < 0) return false;

    StrBuf req;
    sb_init(&req);
    sb_appendf(&req,
               "POST %s HTTP/1.1\r\n"
               "Host: %s:%d\r\n"
               "Content-Type: application/json\r\n"
               "Content-Length: %zu\r\n"
               "Connection: close\r\n",
               path, cfg->upstream_host, cfg->upstream_port, json_len);
    if (req_meta && req_meta->hdr_auth[0]) sb_appendf(&req, "Authorization: %s\r\n", req_meta->hdr_auth);
    if (req_meta && req_meta->hdr_xapi[0]) sb_appendf(&req, "x-api-key: %s\r\n", req_meta->hdr_xapi);
    sb_append(&req, "\r\n");

    bool ok = send_all(ufd, req.data, req.len) && send_all(ufd, json_body, json_len);
    sb_free(&req);
    if (!ok) { close(ufd); return false; }

    StrBuf wire;
    sb_init(&wire);
    char buf[8192];
    const char* hdr_end = NULL;

    while (!hdr_end && wire.len < 65536) {
        ssize_t n = recv(ufd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        sb_append_n(&wire, buf, (size_t)n);
        for (size_t i = 0; i + 4 <= wire.len; ++i) {
            if (memcmp(wire.data + i, "\r\n\r\n", 4) == 0) {
                hdr_end = wire.data + i;
                break;
            }
        }
    }
    if (!hdr_end) { sb_free(&wire); close(ufd); return false; }

    size_t hdr_len   = (size_t)(hdr_end - wire.data);
    size_t extra_off = hdr_len + 4;
    const char* lnl  = memchr(wire.data, '\n', hdr_len);
    size_t slen = lnl ? (size_t)(lnl - wire.data) : hdr_len;
    if (slen > 0 && wire.data[slen - 1] == '\r') --slen;
    sb_append_n(&out->status_line, wire.data, slen);
    const char* sp = memchr(out->status_line.data, ' ', out->status_line.len);
    if (sp) out->status_code = atoi(sp + 1);

    const char* cur = lnl ? (lnl + 1) : (wire.data + hdr_len);
    while (cur < wire.data + hdr_len) {
        const char* nl  = memchr(cur, '\n', (size_t)((wire.data + hdr_len) - cur));
        size_t      len = nl ? (size_t)(nl - cur) : (size_t)((wire.data + hdr_len) - cur);
        const char* col = memchr(cur, ':', len);
        if (col) {
            size_t      klen = (size_t)(col - cur);
            const char* v    = col + 1;
            size_t      vlen = len - klen - 1;
            if (klen == 14 && strncasecmp(cur, "Content-Length", 14) == 0) {
                char tmp[32];
                copy_trimmed_header_val(v, vlen, tmp, sizeof(tmp));
                out->content_length = strtol(tmp, NULL, 10);
            } else if (klen == 12 && strncasecmp(cur, "Content-Type", 12) == 0) {
                char tmp[128];
                copy_trimmed_header_val(v, vlen, tmp, sizeof(tmp));
                sb_append(&out->content_type, tmp);
            } else if (klen == 17 && strncasecmp(cur, "Transfer-Encoding", 17) == 0) {
                if (contains_ci_n(v, vlen, "chunked")) out->is_chunked = true;
            }
        }
        cur = nl ? (nl + 1) : (wire.data + hdr_len);
    }

    StrBuf rem;
    sb_init(&rem);
    if (wire.len > extra_off) sb_append_n(&rem, wire.data + extra_off, wire.len - extra_off);
    sb_free(&wire);

    if (out->is_chunked) {
        bool cok = decode_chunked_stream(ufd, &rem, &out->body);
        sb_free(&rem);
        close(ufd);
        return cok;
    }

    sb_append_n(&out->body, rem.data, rem.len);
    sb_free(&rem);
    for (;;) {
        if (out->content_length >= 0 && (long)out->body.len >= out->content_length) break;
        ssize_t n = recv(ufd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        sb_append_n(&out->body, buf, (size_t)n);
    }
    close(ufd);
    return true;
}

static void relay_streaming_chat(
    int                 cfd,
    const ZProxyConfig* cfg,
    const HttpReqMeta*  req_meta,
    const char*         json_body,
    size_t              json_len,
    const char*         x_rules,
    const char*         x_rag,
    const char*         x_cites,
    double              rag_ms
) {
    int ufd = connect_tcp(cfg->upstream_host, cfg->upstream_port, 600000);
    if (ufd < 0) {
        send_simple_json(cfd, "502 Bad Gateway",
                         "{\"error\":{\"message\":\"Upstream sfnx race server unreachable\"}}");
        return;
    }

    StrBuf req;
    sb_init(&req);
    sb_appendf(&req,
               "POST %s HTTP/1.1\r\n"
               "Host: %s:%d\r\n"
               "Content-Type: application/json\r\n"
               "Content-Length: %zu\r\n"
               "Connection: close\r\n",
               req_meta->target, cfg->upstream_host, cfg->upstream_port, json_len);
    if (req_meta->hdr_auth[0]) sb_appendf(&req, "Authorization: %s\r\n", req_meta->hdr_auth);
    if (req_meta->hdr_xapi[0]) sb_appendf(&req, "x-api-key: %s\r\n", req_meta->hdr_xapi);
    sb_append(&req, "\r\n");

    bool sent_ok = send_all(ufd, req.data, req.len) && send_all(ufd, json_body, json_len);
    sb_free(&req);
    if (!sent_ok) {
        close(ufd);
        send_simple_json(cfd, "502 Bad Gateway", "{\"error\":{\"message\":\"Failed sending to upstream\"}}");
        return;
    }

    StrBuf wire;
    sb_init(&wire);
    char buf[8192];
    const char* hdr_end = NULL;
    while (!hdr_end && wire.len < 65536) {
        ssize_t n = recv(ufd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        sb_append_n(&wire, buf, (size_t)n);
        for (size_t i = 0; i + 4 <= wire.len; ++i) {
            if (memcmp(wire.data + i, "\r\n\r\n", 4) == 0) { hdr_end = wire.data + i; break; }
        }
    }
    if (!hdr_end) {
        sb_free(&wire);
        close(ufd);
        send_simple_json(cfd, "502 Bad Gateway", "{\"error\":{\"message\":\"Invalid upstream response\"}}");
        return;
    }

    size_t hdr_len = (size_t)(hdr_end - wire.data);
    StrBuf out_hdr;
    sb_init(&out_hdr);
    sb_append_n(&out_hdr, wire.data, hdr_len);
    sb_appendf(&out_hdr,
               "\r\nX-DevVault-Rules: %s"
               "\r\nX-DevVault-Rag: %s"
               "\r\nX-DevVault-Citations: %s"
               "\r\nX-DevVault-Rag-Ms: %.1f"
               "\r\nX-DevVault-Ontology: skipped-stream"
               "\r\nX-DevVault-Syntax: skipped-stream"
               "\r\nX-DevVault-Repaired: false"
               "\r\n\r\n",
               x_rules, x_rag, x_cites[0] ? x_cites : "none", rag_ms);

    bool ok = send_all(cfd, out_hdr.data, out_hdr.len);
    sb_free(&out_hdr);
    if (ok && wire.len > hdr_len + 4) {
        ok = send_all(cfd, wire.data + hdr_len + 4, wire.len - (hdr_len + 4));
    }
    sb_free(&wire);

    while (ok) {
        ssize_t n = recv(ufd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        ok = send_all(cfd, buf, (size_t)n);
    }
    close(ufd);
}

static void tunnel_transparent(int cfd, const ZProxyConfig* cfg, const HttpReqMeta* meta, const StrBuf* body) {
    int ufd = connect_tcp(cfg->upstream_host, cfg->upstream_port, 600000);
    if (ufd < 0) {
        send_simple_json(cfd, "502 Bad Gateway",
                         "{\"error\":{\"message\":\"Upstream sfnx race server unreachable\"}}");
        return;
    }

    StrBuf req;
    sb_init(&req);
    const char* cur = meta->raw_headers.data;
    const char* end = cur + meta->raw_headers.len;
    const char* nl0 = memchr(cur, '\n', (size_t)(end - cur));
    size_t      l0  = nl0 ? (size_t)(nl0 - cur) : (size_t)(end - cur);
    sb_append_n(&req, cur, l0);
    if (l0 == 0 || cur[l0 - 1] != '\n') sb_append_ch(&req, '\n');

    cur = nl0 ? (nl0 + 1) : end;
    while (cur < end) {
        const char* nl   = memchr(cur, '\n', (size_t)(end - cur));
        size_t      llen = nl ? (size_t)(nl - cur) : (size_t)(end - cur);
        if (strncasecmp(cur, "Connection:", 11) != 0 &&
            strncasecmp(cur, "Transfer-Encoding:", 18) != 0 &&
            strncasecmp(cur, "Content-Length:", 15) != 0) {
            sb_append_n(&req, cur, llen);
            if (llen == 0 || cur[llen - 1] != '\n') sb_append_ch(&req, '\n');
        }
        cur = nl ? (nl + 1) : end;
    }
    if (body && body->len > 0) sb_appendf(&req, "Content-Length: %zu\r\n", body->len);
    sb_append(&req, "Connection: close\r\n\r\n");

    bool ok = send_all(ufd, req.data, req.len);
    sb_free(&req);
    if (ok && body && body->len > 0) ok = send_all(ufd, body->data, body->len);

    char buf[8192];
    while (ok) {
        ssize_t n = recv(ufd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        ok = send_all(cfd, buf, (size_t)n);
    }
    close(ufd);
}

/* ---- Request Dispatch ---- */

static ZToggleMode parse_toggle_hdr(const char* val, ZToggleMode fallback) {
    if (!val || !val[0]) return fallback;
    if (strcasecmp(val, "on") == 0 || strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0) return Z_MODE_ON;
    if (strcasecmp(val, "off") == 0 || strcasecmp(val, "false") == 0 || strcmp(val, "0") == 0) return Z_MODE_OFF;
    if (strcasecmp(val, "auto") == 0) return Z_MODE_AUTO;
    return fallback;
}

static void handle_client_connection(int cfd) {
    int nodelay = 1;
    setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    HttpReqMeta meta;
    http_req_meta_init(&meta);
    StrBuf body;
    sb_init(&body);

    if (!read_http_request(cfd, &meta, &body)) {
        http_req_meta_free(&meta);
        sb_free(&body);
        close(cfd);
        return;
    }

    if (strcmp(meta.method, "GET") == 0 &&
        (strcmp(meta.target, "/health") == 0 || strcmp(meta.target, "/v1/proxy/status") == 0)) {
        StrBuf rb, status;
        sb_init(&rb);
        sb_init(&status);
        int  rule_cnt = 0;
        bool rc_hit   = false;
        zruleset_cache_get(&g_state.rules_cache, &g_state.cfg, &rb, &rule_cnt, &rc_hit);

        pthread_mutex_lock(&g_state.rag_cache.mu);
        uint64_t lru_hits   = g_state.rag_cache.hits;
        uint64_t lru_misses = g_state.rag_cache.misses;
        pthread_mutex_unlock(&g_state.rag_cache.mu);

        const char* db_bin = zproxy_resolve_devvault(&g_state.cfg);
        sb_appendf(&status,
                   "{\"status\":\"ok\",\"role\":\"day-to-day\",\"port\":%d,\"upstream\":\"%s:%d\","
                   "\"ruleset_bytes\":%zu,\"ontology_rule_count\":%d,\"devvault_bin\":\"%s\","
                   "\"rag_lru_hits\":%llu,\"rag_lru_misses\":%llu}",
                   g_state.cfg.port, g_state.cfg.upstream_host, g_state.cfg.upstream_port,
                   rb.len, rule_cnt, db_bin ? db_bin : "missing",
                   (unsigned long long)lru_hits, (unsigned long long)lru_misses);
        send_simple_json(cfd, "200 OK", status.data);
        sb_free(&rb);
        sb_free(&status);
        http_req_meta_free(&meta);
        sb_free(&body);
        close(cfd);
        return;
    }

    bool is_chat = (strcmp(meta.method, "POST") == 0 &&
                    (strcmp(meta.target, "/v1/chat/completions") == 0 ||
                     strcmp(meta.target, "/chat/completions") == 0));

    if (!is_chat) {
        tunnel_transparent(cfd, &g_state.cfg, &meta, &body);
        http_req_meta_free(&meta);
        sb_free(&body);
        close(cfd);
        return;
    }

    /* Per-request overrides */
    ZToggleMode rules_m = parse_toggle_hdr(meta.hdr_rules, g_state.cfg.rules_mode);
    ZToggleMode rag_m   = parse_toggle_hdr(meta.hdr_rag, g_state.cfg.rag_mode);
    ZToggleMode ont_m   = parse_toggle_hdr(meta.hdr_ont, g_state.cfg.ontology_gate);
    ZToggleMode syn_m   = parse_toggle_hdr(meta.hdr_syn, g_state.cfg.syntax_gate);

    bool use_tech = g_state.cfg.vault_tech;
    bool use_pers = g_state.cfg.vault_personal;
    if (meta.hdr_vaults[0]) {
        use_tech = contains_ci_n(meta.hdr_vaults, strlen(meta.hdr_vaults), "tech") ||
                   contains_ci_n(meta.hdr_vaults, strlen(meta.hdr_vaults), "all");
        use_pers = contains_ci_n(meta.hdr_vaults, strlen(meta.hdr_vaults), "personal") ||
                   contains_ci_n(meta.hdr_vaults, strlen(meta.hdr_vaults), "all");
    }
    int top_k = meta.hdr_topk[0] ? atoi(meta.hdr_topk) : g_state.cfg.top_k;
    if (top_k < 1 || top_k > 10) top_k = g_state.cfg.top_k;
    const char* role = meta.hdr_role[0] ? meta.hdr_role : g_state.cfg.agent_role;

    /* Extract last user prompt safely */
    StrBuf dummy_out, last_user;
    sb_init(&dummy_out);
    sb_init(&last_user);
    bool is_stream = false;
    bool parsed_ok = rewrite_chat_json(body.data, body.len, NULL, NULL, &dummy_out, &last_user, &is_stream);
    sb_free(&dummy_out);
    if (!parsed_ok) {
        send_simple_json(cfd, "400 Bad Request",
                         "{\"error\":{\"message\":\"Expected JSON object with 'messages' array\"}}");
        sb_free(&last_user);
        http_req_meta_free(&meta);
        sb_free(&body);
        close(cfd);
        return;
    }

    StrBuf ruleset_blk;
    sb_init(&ruleset_blk);
    bool rc_hit = false;
    if (rules_m != Z_MODE_OFF) {
        zruleset_cache_get(&g_state.rules_cache, &g_state.cfg, &ruleset_blk, NULL, &rc_hit);
    }

    ZRagOutcome rag_out;
    zrag_outcome_init(&rag_out);
    zproxy_run_rag(&g_state.rag_cache, &g_state.cfg, last_user.data ? last_user.data : "",
                   rag_m, use_tech, use_pers, top_k, &rag_out);

    StrBuf rewritten;
    sb_init(&rewritten);
    rewrite_chat_json(body.data, body.len,
                      ruleset_blk.len ? ruleset_blk.data : NULL,
                      rag_out.grounding.len ? rag_out.grounding.data : NULL,
                      &rewritten, NULL, NULL);

    const char* x_rules = (rules_m == Z_MODE_OFF) ? "off" : (ruleset_blk.len ? "on" : "empty");
    const char* x_rag   = (rag_m == Z_MODE_OFF) ? "off"
                          : (!rag_out.triggered ? "skipped" : (rag_out.cache_hit ? "cache-hit" : "hit"));
    const char* x_cites = rag_out.citations.len ? rag_out.citations.data : "none";

    if (is_stream) {
        relay_streaming_chat(cfd, &g_state.cfg, &meta, rewritten.data, rewritten.len,
                             x_rules, x_rag, x_cites, rag_out.latency_ms);
        sb_free(&rewritten);
        sb_free(&ruleset_blk);
        zrag_outcome_free(&rag_out);
        sb_free(&last_user);
        http_req_meta_free(&meta);
        sb_free(&body);
        close(cfd);
        return;
    }

    UpstreamResp uresp;
    upstream_resp_init(&uresp);
    if (!upstream_post_json(&g_state.cfg, &meta, meta.target, rewritten.data, rewritten.len, &uresp)) {
        send_simple_json(cfd, "502 Bad Gateway",
                         "{\"error\":{\"message\":\"Upstream sfnx race server unreachable\"}}");
        upstream_resp_free(&uresp);
        sb_free(&rewritten);
        sb_free(&ruleset_blk);
        zrag_outcome_free(&rag_out);
        sb_free(&last_user);
        http_req_meta_free(&meta);
        sb_free(&body);
        close(cfd);
        return;
    }

    ZGateOutcome gate;
    zgate_outcome_init(&gate);
    bool do_ont = (ont_m != Z_MODE_OFF);
    bool do_syn = (syn_m != Z_MODE_OFF);
    bool repaired = false;

    if (uresp.status_code == 200 && (do_ont || do_syn)) {
        evaluate_response_gates(&g_state.cfg, role, do_ont, do_syn, uresp.body.data, uresp.body.len, &gate);
        if ((strcmp(gate.ontology_status, "deny") == 0 || strcmp(gate.syntax_status, "fail") == 0) &&
            g_state.cfg.max_repairs > 0 && gate.first_error.len > 0) {
            StrBuf rep_req;
            sb_init(&rep_req);
            build_repair_request_json(rewritten.data, rewritten.len,
                                      last_user.data ? last_user.data : "",
                                      gate.failed_lang,
                                      gate.failed_code.data ? gate.failed_code.data : "",
                                      gate.first_error.data, &rep_req);
            UpstreamResp rep_resp;
            upstream_resp_init(&rep_resp);
            if (upstream_post_json(&g_state.cfg, &meta, meta.target, rep_req.data, rep_req.len, &rep_resp) &&
                rep_resp.status_code == 200) {
                ZGateOutcome rep_gate;
                zgate_outcome_init(&rep_gate);
                evaluate_response_gates(&g_state.cfg, role, do_ont, do_syn,
                                        rep_resp.body.data, rep_resp.body.len, &rep_gate);
                upstream_resp_free(&uresp);
                uresp = rep_resp;
                zgate_outcome_free(&gate);
                gate = rep_gate;
                repaired = true;
            } else {
                upstream_resp_free(&rep_resp);
            }
            sb_free(&rep_req);
        }
    }

    StrBuf final_http;
    sb_init(&final_http);
    const char* sline = uresp.status_line.len ? uresp.status_line.data : "HTTP/1.1 200 OK";
    const char* ctype = uresp.content_type.len ? uresp.content_type.data : "application/json";
    sb_appendf(&final_http,
               "%s\r\n"
               "Content-Type: %s\r\n"
               "Content-Length: %zu\r\n"
               "X-DevVault-Rules: %s\r\n"
               "X-DevVault-Rag: %s\r\n"
               "X-DevVault-Citations: %s\r\n"
               "X-DevVault-Rag-Ms: %.1f\r\n"
               "X-DevVault-Ontology: %s\r\n"
               "X-DevVault-Syntax: %s\r\n"
               "X-DevVault-Repaired: %s\r\n"
               "Connection: close\r\n\r\n",
               sline, ctype, uresp.body.len,
               x_rules, x_rag, x_cites, rag_out.latency_ms,
               gate.ontology_status, gate.syntax_status,
               repaired ? "true" : "false");
    if (uresp.body.len > 0) sb_append_n(&final_http, uresp.body.data, uresp.body.len);
    send_all(cfd, final_http.data, final_http.len);

    sb_free(&final_http);
    zgate_outcome_free(&gate);
    upstream_resp_free(&uresp);
    sb_free(&rewritten);
    sb_free(&ruleset_blk);
    zrag_outcome_free(&rag_out);
    sb_free(&last_user);
    http_req_meta_free(&meta);
    sb_free(&body);
    close(cfd);
}

static void* client_thread(void* arg) {
    int cfd = *(int*)arg;
    free(arg);
    handle_client_connection(cfd);
    return NULL;
}

static void print_usage(const char* argv0) {
    fprintf(stderr,
            "Usage: %s [options]\n"
            "  --host HOST              Bind host (default %s)\n"
            "  --port PORT              Bind port (default %d)\n"
            "  --upstream-host HOST     Upstream sfnx host (default %s)\n"
            "  --upstream-port PORT     Upstream sfnx race port (default %d)\n"
            "  --devvault-bin PATH      DevVault CLI path\n"
            "  --memory-index PATH      MEMORY_INDEX.md path\n"
            "  --ontology PATH          z420_ontology.json path\n"
            "  --tech-db PATH           devvault.db path\n"
            "  --personal-db PATH       personal_vault.db path\n"
            "  --rules on|off           Prefix-cached Z420 ruleset (default on)\n"
            "  --rag auto|on|off        Parallel DevVault recall (default auto)\n"
            "  --vaults tech|personal   Comma-separated vaults (default tech)\n"
            "  --top-k N                Search top_k 1..10 (default 4)\n"
            "  --ontology-gate on|off   DevVault ontology-eval gate (default on)\n"
            "  --syntax-gate on|off     Static AST/gcc/g++ syntax gate (default on)\n"
            "  --agent-role ROLE        orchestrator|worker (default orchestrator)\n"
            "  --max-repairs N          Max repair rounds (default 1)\n"
            "  --verbose                Log startup/status details\n",
            argv0, Z420_DEFAULT_HOST, Z420_DEFAULT_PORT,
            Z420_DEFAULT_UPSTREAM_HOST, Z420_DEFAULT_UPSTREAM_PORT);
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    zproxy_config_init(&g_state.cfg);
    g_state.stop      = 0;
    g_state.listen_fd = -1;

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { print_usage(argv[0]); return 0; }
        if (!strcmp(a, "--verbose")) { g_state.cfg.verbose = true; continue; }
        if (i + 1 >= argc) { fprintf(stderr, "Missing value for %s\n", a); return 2; }
        const char* v = argv[++i];
        if (!strcmp(a, "--host")) snprintf(g_state.cfg.host, sizeof(g_state.cfg.host), "%s", v);
        else if (!strcmp(a, "--port")) g_state.cfg.port = atoi(v);
        else if (!strcmp(a, "--upstream-host")) snprintf(g_state.cfg.upstream_host, sizeof(g_state.cfg.upstream_host), "%s", v);
        else if (!strcmp(a, "--upstream-port")) g_state.cfg.upstream_port = atoi(v);
        else if (!strcmp(a, "--devvault-bin")) snprintf(g_state.cfg.devvault_bin, sizeof(g_state.cfg.devvault_bin), "%s", v);
        else if (!strcmp(a, "--memory-index")) snprintf(g_state.cfg.memory_index_path, sizeof(g_state.cfg.memory_index_path), "%s", v);
        else if (!strcmp(a, "--ontology")) snprintf(g_state.cfg.ontology_path, sizeof(g_state.cfg.ontology_path), "%s", v);
        else if (!strcmp(a, "--tech-db")) snprintf(g_state.cfg.tech_db_path, sizeof(g_state.cfg.tech_db_path), "%s", v);
        else if (!strcmp(a, "--personal-db")) snprintf(g_state.cfg.personal_db_path, sizeof(g_state.cfg.personal_db_path), "%s", v);
        else if (!strcmp(a, "--rules")) g_state.cfg.rules_mode = parse_toggle_hdr(v, Z_MODE_ON);
        else if (!strcmp(a, "--rag"))   g_state.cfg.rag_mode   = parse_toggle_hdr(v, Z_MODE_AUTO);
        else if (!strcmp(a, "--vaults")) {
            g_state.cfg.vault_tech     = contains_ci_n(v, strlen(v), "tech") || contains_ci_n(v, strlen(v), "all");
            g_state.cfg.vault_personal = contains_ci_n(v, strlen(v), "personal") || contains_ci_n(v, strlen(v), "all");
        }
        else if (!strcmp(a, "--top-k")) g_state.cfg.top_k = atoi(v);
        else if (!strcmp(a, "--ontology-gate")) g_state.cfg.ontology_gate = parse_toggle_hdr(v, Z_MODE_ON);
        else if (!strcmp(a, "--syntax-gate"))   g_state.cfg.syntax_gate   = parse_toggle_hdr(v, Z_MODE_ON);
        else if (!strcmp(a, "--agent-role"))    snprintf(g_state.cfg.agent_role, sizeof(g_state.cfg.agent_role), "%s", v);
        else if (!strcmp(a, "--max-repairs"))   g_state.cfg.max_repairs = atoi(v);
        else { fprintf(stderr, "Unknown option: %s\n", a); return 2; }
    }

    zruleset_cache_init(&g_state.rules_cache);
    zrag_cache_init(&g_state.rag_cache);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) { perror("socket"); return 1; }
    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)g_state.cfg.port);
    if (inet_pton(AF_INET, g_state.cfg.host, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind host: %s\n", g_state.cfg.host);
        close(sfd);
        return 1;
    }
    if (bind(sfd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        perror("bind");
        close(sfd);
        return 1;
    }
    if (listen(sfd, 64) != 0) {
        perror("listen");
        close(sfd);
        return 1;
    }
    g_state.listen_fd = sfd;

    StrBuf warmup;
    sb_init(&warmup);
    int  rule_cnt = 0;
    bool hit      = false;
    zruleset_cache_get(&g_state.rules_cache, &g_state.cfg, &warmup, &rule_cnt, &hit);
    fprintf(stdout,
            "[z420_devvault_proxy] Listening on http://%s:%d -> upstream http://%s:%d "
            "(rules=%zuB/%d rules, rag=%d, ont_gate=%d, syn_gate=%d, role=%s)\n",
            g_state.cfg.host, g_state.cfg.port,
            g_state.cfg.upstream_host, g_state.cfg.upstream_port,
            warmup.len, rule_cnt, (int)g_state.cfg.rag_mode,
            (int)g_state.cfg.ontology_gate, (int)g_state.cfg.syntax_gate,
            g_state.cfg.agent_role);
    fflush(stdout);
    sb_free(&warmup);

    while (!g_state.stop) {
        struct sockaddr_in cli;
        socklen_t clen = sizeof(cli);
        int cfd = accept(sfd, (struct sockaddr*)&cli, &clen);
        if (cfd < 0) {
            if (errno == EINTR && !g_state.stop) continue;
            break;
        }
        int* pfd = (int*)malloc(sizeof(int));
        if (!pfd) { close(cfd); continue; }
        *pfd = cfd;
        pthread_t tid;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&tid, &attr, client_thread, pfd) != 0) {
            free(pfd);
            close(cfd);
        }
        pthread_attr_destroy(&attr);
    }

    zruleset_cache_free(&g_state.rules_cache);
    zrag_cache_free(&g_state.rag_cache);
    return 0;
}
