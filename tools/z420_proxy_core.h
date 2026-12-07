#ifndef Z420_PROXY_CORE_H
#define Z420_PROXY_CORE_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define Z420_DEFAULT_HOST            "127.0.0.1"
#define Z420_DEFAULT_PORT            8098
#define Z420_DEFAULT_UPSTREAM_HOST   "127.0.0.1"
#define Z420_DEFAULT_UPSTREAM_PORT   8099
#define Z420_DEFAULT_DEVVAULT_BIN    "/home/tom/.local/bin/devvault"
#define Z420_FALLBACK_DEVVAULT_BIN   "/home/tom/projects/Local knowledge base/bin/devvault"
#define Z420_DEFAULT_MEMORY_INDEX    "/mnt/samsung_storage/devvault/MEMORY_INDEX.md"
#define Z420_DEFAULT_ONTOLOGY        "/home/tom/projects/Local knowledge base/config/z420_ontology.json"
#define Z420_DEFAULT_TECH_DB         "/mnt/samsung_storage/devvault/devvault.db"
#define Z420_DEFAULT_PERSONAL_DB     "/mnt/samsung_storage/devvault/personal_vault.db"
#define Z420_DEFAULT_EMBED_HOST      "127.0.0.1"
#define Z420_DEFAULT_EMBED_PORT      "8088"
#define Z420_DEFAULT_DEVVAULT_ROOT   "/mnt/samsung_storage/devvault"

#define Z420_RULESET_MAX_BYTES       2200
#define Z420_GROUNDING_MAX_BYTES     2600
#define Z420_LRU_SLOTS               64

/* ---- String Builder ---- */

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} StrBuf;

static inline void sb_init(StrBuf* sb) {
    sb->data = NULL;
    sb->len  = 0;
    sb->cap  = 0;
}

static inline void sb_free(StrBuf* sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len  = 0;
    sb->cap  = 0;
}

static inline bool sb_reserve(StrBuf* sb, size_t need_extra) {
    size_t req = sb->len + need_extra + 1;
    if (req <= sb->cap) return true;
    size_t new_cap = sb->cap ? sb->cap : 256;
    while (new_cap < req) {
        if (new_cap > (SIZE_MAX / 2)) return false;
        new_cap *= 2;
    }
    char* p = (char*)realloc(sb->data, new_cap);
    if (!p) return false;
    sb->data = p;
    sb->cap  = new_cap;
    return true;
}

static inline bool sb_append_n(StrBuf* sb, const char* s, size_t n) {
    if (!s || n == 0) {
        if (sb->cap == 0 && !sb_reserve(sb, 0)) return false;
        if (sb->data) sb->data[sb->len] = '\0';
        return true;
    }
    if (!sb_reserve(sb, n)) return false;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

static inline bool sb_append(StrBuf* sb, const char* s) {
    return s ? sb_append_n(sb, s, strlen(s)) : true;
}

static inline bool sb_append_ch(StrBuf* sb, char c) {
    return sb_append_n(sb, &c, 1);
}

static inline bool sb_appendf(StrBuf* sb, const char* fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return false;
    }
    if (!sb_reserve(sb, (size_t)n)) {
        va_end(ap2);
        return false;
    }
    vsnprintf(sb->data + sb->len, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    sb->len += (size_t)n;
    return true;
}

static inline bool sb_append_json_escaped(StrBuf* sb, const char* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
            case '"':  if (!sb_append(sb, "\\\"")) return false; break;
            case '\\': if (!sb_append(sb, "\\\\")) return false; break;
            case '\b': if (!sb_append(sb, "\\b"))  return false; break;
            case '\f': if (!sb_append(sb, "\\f"))  return false; break;
            case '\n': if (!sb_append(sb, "\\n"))  return false; break;
            case '\r': if (!sb_append(sb, "\\r"))  return false; break;
            case '\t': if (!sb_append(sb, "\\t"))  return false; break;
            default:
                if (c < 0x20) {
                    if (!sb_appendf(sb, "\\u%04x", (unsigned)c)) return false;
                } else {
                    if (!sb_append_ch(sb, (char)c)) return false;
                }
                break;
        }
    }
    return true;
}

static inline char* xstrdup(const char* s) {
    if (!s) return NULL;
    size_t n = strlen(s);
    char* p  = (char*)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

static inline double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

/* ---- Case-insensitive ASCII helpers ---- */

static inline bool contains_ci_n(const char* hay, size_t hlen, const char* needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    if (hlen < nlen) return false;
    for (size_t i = 0; i + nlen <= hlen; ++i) {
        size_t j = 0;
        while (j < nlen && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) {
            ++j;
        }
        if (j == nlen) return true;
    }
    return false;
}

/* ---- Minimal RFC-8259 JSON Slice Navigator ---- */

static inline const char* json_skip_ws(const char* p, const char* end) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    return p;
}

static inline const char* json_skip_string(const char* p, const char* end) {
    if (p >= end || *p != '"') return NULL;
    ++p;
    while (p < end) {
        char c = *p++;
        if (c == '"') return p;
        if (c == '\\') {
            if (p >= end) return NULL;
            ++p;
        }
    }
    return NULL;
}

static inline const char* json_skip_value(const char* p, const char* end) {
    p = json_skip_ws(p, end);
    if (p >= end) return NULL;
    if (*p == '"') return json_skip_string(p, end);
    if (*p == '{' || *p == '[') {
        char open  = *p;
        char close = (open == '{') ? '}' : ']';
        int  depth = 1;
        ++p;
        while (p < end && depth > 0) {
            if (*p == '"') {
                p = json_skip_string(p, end);
                if (!p) return NULL;
            } else if (*p == open) {
                ++depth;
                ++p;
            } else if (*p == close) {
                --depth;
                ++p;
            } else {
                ++p;
            }
        }
        return (depth == 0) ? p : NULL;
    }
    while (p < end) {
        char c = *p;
        if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\t' || c == '\r' || c == '\n') break;
        ++p;
    }
    return p;
}

static inline int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static inline bool sb_append_utf8_cp(StrBuf* sb, uint32_t cp) {
    if (cp <= 0x7F) {
        return sb_append_ch(sb, (char)cp);
    } else if (cp <= 0x7FF) {
        char b[2] = {(char)(0xC0 | (cp >> 6)), (char)(0x80 | (cp & 0x3F))};
        return sb_append_n(sb, b, 2);
    } else if (cp <= 0xFFFF) {
        char b[3] = {(char)(0xE0 | (cp >> 12)), (char)(0x80 | ((cp >> 6) & 0x3F)), (char)(0x80 | (cp & 0x3F))};
        return sb_append_n(sb, b, 3);
    } else {
        char b[4] = {
            (char)(0xF0 | (cp >> 18)),
            (char)(0x80 | ((cp >> 12) & 0x3F)),
            (char)(0x80 | ((cp >> 6) & 0x3F)),
            (char)(0x80 | (cp & 0x3F)),
        };
        return sb_append_n(sb, b, 4);
    }
}

static inline bool json_decode_string(const char* vs, const char* ve, StrBuf* out) {
    if (!vs || !ve || ve - vs < 2 || *vs != '"' || *(ve - 1) != '"') return false;
    const char* p   = vs + 1;
    const char* end = ve - 1;
    while (p < end) {
        char c = *p++;
        if (c != '\\') {
            if (!sb_append_ch(out, c)) return false;
            continue;
        }
        if (p >= end) return false;
        char e = *p++;
        switch (e) {
            case '"':  if (!sb_append_ch(out, '"'))  return false; break;
            case '\\': if (!sb_append_ch(out, '\\')) return false; break;
            case '/':  if (!sb_append_ch(out, '/'))  return false; break;
            case 'b':  if (!sb_append_ch(out, '\b')) return false; break;
            case 'f':  if (!sb_append_ch(out, '\f')) return false; break;
            case 'n':  if (!sb_append_ch(out, '\n')) return false; break;
            case 'r':  if (!sb_append_ch(out, '\r')) return false; break;
            case 't':  if (!sb_append_ch(out, '\t')) return false; break;
            case 'u': {
                if (end - p < 4) return false;
                uint32_t u1 = 0;
                for (int i = 0; i < 4; ++i) {
                    int hv = hex_val(p[i]);
                    if (hv < 0) return false;
                    u1 = (u1 << 4) | (uint32_t)hv;
                }
                p += 4;
                if (u1 >= 0xD800 && u1 <= 0xDBFF && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                    uint32_t u2 = 0;
                    bool     ok = true;
                    for (int i = 0; i < 4; ++i) {
                        int hv = hex_val(p[2 + i]);
                        if (hv < 0) { ok = false; break; }
                        u2 = (u2 << 4) | (uint32_t)hv;
                    }
                    if (ok && u2 >= 0xDC00 && u2 <= 0xDFFF) {
                        p += 6;
                        u1 = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                    }
                }
                if (!sb_append_utf8_cp(out, u1)) return false;
                break;
            }
            default:
                if (!sb_append_ch(out, e)) return false;
                break;
        }
    }
    if (out->len == 0 && !sb_append_n(out, "", 0)) return false;
    return true;
}

static inline bool json_find_key(
    const char* obj_s, const char* obj_e,
    const char* key,
    const char** out_vs, const char** out_ve
) {
    const char* p = json_skip_ws(obj_s, obj_e);
    if (p >= obj_e || *p != '{') return false;
    ++p;
    size_t klen = strlen(key);
    while (p < obj_e) {
        p = json_skip_ws(p, obj_e);
        if (p >= obj_e || *p == '}') return false;
        if (*p == ',') { ++p; continue; }
        if (*p != '"') return false;
        const char* ks = p;
        const char* ke = json_skip_string(ks, obj_e);
        if (!ke) return false;

        StrBuf kbuf;
        sb_init(&kbuf);
        bool match = false;
        if (json_decode_string(ks, ke, &kbuf)) {
            if (kbuf.len == klen && memcmp(kbuf.data, key, klen) == 0) match = true;
        }
        sb_free(&kbuf);

        p = json_skip_ws(ke, obj_e);
        if (p >= obj_e || *p != ':') return false;
        ++p;
        p = json_skip_ws(p, obj_e);
        const char* vs = p;
        const char* ve = json_skip_value(vs, obj_e);
        if (!ve) return false;
        if (match) {
            if (out_vs) *out_vs = vs;
            if (out_ve) *out_ve = ve;
            return true;
        }
        p = ve;
    }
    return false;
}

static inline bool json_read_bool(const char* vs, const char* ve, bool fallback) {
    if (!vs || !ve) return fallback;
    size_t n = (size_t)(ve - vs);
    if (n == 4 && memcmp(vs, "true", 4) == 0) return true;
    if (n == 5 && memcmp(vs, "false", 5) == 0) return false;
    return fallback;
}

static inline bool json_extract_message_text(const char* vs, const char* ve, StrBuf* out) {
    if (!vs || !ve || vs >= ve) return false;
    if (*vs == '"') return json_decode_string(vs, ve, out);
    if (*vs != '[') return false;
    const char* p = vs + 1;
    while (p < ve) {
        p = json_skip_ws(p, ve);
        if (p >= ve || *p == ']') break;
        if (*p == ',') { ++p; continue; }
        const char* es = p;
        const char* ee = json_skip_value(es, ve);
        if (!ee) break;
        if (*es == '{') {
            const char *ts = NULL, *te = NULL, *xs = NULL, *xe = NULL;
            bool is_text = true;
            if (json_find_key(es, ee, "type", &ts, &te)) {
                StrBuf tbuf;
                sb_init(&tbuf);
                if (json_decode_string(ts, te, &tbuf)) {
                    is_text = (strcmp(tbuf.data, "text") == 0 || strcmp(tbuf.data, "input_text") == 0);
                }
                sb_free(&tbuf);
            }
            if (is_text && json_find_key(es, ee, "text", &xs, &xe) && *xs == '"') {
                if (out->len > 0) sb_append_ch(out, '\n');
                json_decode_string(xs, xe, out);
            }
        }
        p = ee;
    }
    return true;
}

/* ---- Configuration & Modes ---- */

typedef enum {
    Z_MODE_OFF = 0,
    Z_MODE_ON  = 1,
    Z_MODE_AUTO = 2
} ZToggleMode;

typedef struct {
    char        host[64];
    int         port;
    char        upstream_host[64];
    int         upstream_port;
    char        devvault_bin[512];
    char        fallback_devvault_bin[512];
    char        memory_index_path[512];
    char        ontology_path[512];
    char        tech_db_path[512];
    char        personal_db_path[512];
    ZToggleMode rules_mode;
    ZToggleMode rag_mode;
    bool        vault_tech;
    bool        vault_personal;
    int         top_k;
    ZToggleMode ontology_gate;
    ZToggleMode syntax_gate;
    char        agent_role[32];
    int         max_repairs;
    bool        verbose;
} ZProxyConfig;

static inline void zproxy_config_init(ZProxyConfig* cfg) {
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->host, sizeof(cfg->host), "%s", Z420_DEFAULT_HOST);
    cfg->port = Z420_DEFAULT_PORT;
    snprintf(cfg->upstream_host, sizeof(cfg->upstream_host), "%s", Z420_DEFAULT_UPSTREAM_HOST);
    cfg->upstream_port = Z420_DEFAULT_UPSTREAM_PORT;
    snprintf(cfg->devvault_bin, sizeof(cfg->devvault_bin), "%s", Z420_DEFAULT_DEVVAULT_BIN);
    snprintf(cfg->fallback_devvault_bin, sizeof(cfg->fallback_devvault_bin), "%s", Z420_FALLBACK_DEVVAULT_BIN);
    snprintf(cfg->memory_index_path, sizeof(cfg->memory_index_path), "%s", Z420_DEFAULT_MEMORY_INDEX);
    snprintf(cfg->ontology_path, sizeof(cfg->ontology_path), "%s", Z420_DEFAULT_ONTOLOGY);
    snprintf(cfg->tech_db_path, sizeof(cfg->tech_db_path), "%s", Z420_DEFAULT_TECH_DB);
    snprintf(cfg->personal_db_path, sizeof(cfg->personal_db_path), "%s", Z420_DEFAULT_PERSONAL_DB);
    cfg->rules_mode    = Z_MODE_ON;
    cfg->rag_mode      = Z_MODE_AUTO;
    cfg->vault_tech    = true;
    cfg->vault_personal = false;
    cfg->top_k         = 4;
    cfg->ontology_gate = Z_MODE_ON;
    cfg->syntax_gate   = Z_MODE_ON;
    snprintf(cfg->agent_role, sizeof(cfg->agent_role), "orchestrator");
    cfg->max_repairs   = 1;
    cfg->verbose       = false;
}

static inline const char* zproxy_resolve_devvault(const ZProxyConfig* cfg) {
    if (cfg->devvault_bin[0] && access(cfg->devvault_bin, X_OK) == 0) return cfg->devvault_bin;
    if (cfg->fallback_devvault_bin[0] && access(cfg->fallback_devvault_bin, X_OK) == 0) return cfg->fallback_devvault_bin;
    return NULL;
}

/* ---- Subprocess Execution (Injection-Safe fork + execvp + poll Timeout) ---- */

static inline int run_exec_timeout(
    const char* const argv[],
    const char* const extra_env[],
    const char*       stdin_data,
    size_t            stdin_len,
    int               timeout_ms,
    size_t            max_out_bytes,
    StrBuf*           out_buf,
    bool*             out_timed_out
) {
    if (out_timed_out) *out_timed_out = false;
    int in_pipe[2]  = {-1, -1};
    int out_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0) return -1;
    if (stdin_data && stdin_len > 0) {
        if (pipe(in_pipe) != 0) {
            close(out_pipe[0]);
            close(out_pipe[1]);
            return -1;
        }
    }

    pid_t pid = fork();
    if (pid < 0) {
        if (in_pipe[0] >= 0) { close(in_pipe[0]); close(in_pipe[1]); }
        close(out_pipe[0]);
        close(out_pipe[1]);
        return -1;
    }

    if (pid == 0) {
        if (in_pipe[0] >= 0) {
            dup2(in_pipe[0], STDIN_FILENO);
            close(in_pipe[0]);
            close(in_pipe[1]);
        } else {
            int devnull = open("/dev/null", O_RDONLY);
            if (devnull >= 0) {
                dup2(devnull, STDIN_FILENO);
                close(devnull);
            }
        }
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(out_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);

        if (extra_env) {
            for (size_t i = 0; extra_env[i]; i += 2) {
                if (extra_env[i + 1]) setenv(extra_env[i], extra_env[i + 1], 1);
            }
        }
        execvp(argv[0], (char* const*)argv);
        _exit(127);
    }

    if (in_pipe[0] >= 0) {
        close(in_pipe[0]);
        size_t sent = 0;
        while (sent < stdin_len) {
            ssize_t w = write(in_pipe[1], stdin_data + sent, stdin_len - sent);
            if (w <= 0) {
                if (errno == EINTR) continue;
                break;
            }
            sent += (size_t)w;
        }
        close(in_pipe[1]);
    }
    close(out_pipe[1]);

    int fl = fcntl(out_pipe[0], F_GETFL, 0);
    if (fl >= 0) fcntl(out_pipe[0], F_SETFL, fl | O_NONBLOCK);

    double deadline = now_ms() + (double)(timeout_ms > 0 ? timeout_ms : 4000);
    char   tmp[4096];
    bool   timed_out = false;

    for (;;) {
        double rem = deadline - now_ms();
        if (rem <= 0.0) {
            timed_out = true;
            break;
        }
        struct pollfd pfd = {out_pipe[0], POLLIN, 0};
        int pr = poll(&pfd, 1, (int)ceil(rem));
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            timed_out = true;
            break;
        }
        if (pfd.revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t r = read(out_pipe[0], tmp, sizeof(tmp));
            if (r > 0) {
                if (out_buf && out_buf->len < max_out_bytes) {
                    size_t take = (size_t)r;
                    if (out_buf->len + take > max_out_bytes) take = max_out_bytes - out_buf->len;
                    sb_append_n(out_buf, tmp, take);
                }
            } else if (r == 0) {
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                break;
            }
        }
    }
    close(out_pipe[0]);

    if (timed_out) {
        kill(pid, SIGKILL);
        if (out_timed_out) *out_timed_out = true;
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (timed_out) return -2;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

/* ---- Prefix-Cached Z420 Layer-4 Reality & Ontology Rule-Set Cache ---- */

typedef struct {
    pthread_mutex_t mu;
    bool            initialized;
    time_t          mem_mtime;
    off_t           mem_size;
    time_t          ont_mtime;
    off_t           ont_size;
    StrBuf          cached_block;
    int             rule_count;
} ZRulesetCache;

static inline void zruleset_cache_init(ZRulesetCache* rc) {
    pthread_mutex_init(&rc->mu, NULL);
    rc->initialized = true;
    rc->mem_mtime   = 0;
    rc->mem_size    = -1;
    rc->ont_mtime   = 0;
    rc->ont_size    = -1;
    sb_init(&rc->cached_block);
    rc->rule_count  = 0;
}

static inline void zruleset_cache_free(ZRulesetCache* rc) {
    if (rc->initialized) {
        pthread_mutex_destroy(&rc->mu);
        rc->initialized = false;
    }
    sb_free(&rc->cached_block);
}

static inline bool read_entire_file(const char* path, StrBuf* out, size_t max_bytes) {
    if (!path || !path[0]) return false;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    char buf[4096];
    bool ok = true;
    while (out->len < max_bytes) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            size_t take = (size_t)n;
            if (out->len + take > max_bytes) take = max_bytes - out->len;
            if (!sb_append_n(out, buf, take)) { ok = false; break; }
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            ok = false;
            break;
        }
    }
    close(fd);
    return ok;
}

static inline int build_ruleset_block_unlocked(const ZProxyConfig* cfg, StrBuf* out) {
    StrBuf mem_txt, ont_txt;
    sb_init(&mem_txt);
    sb_init(&ont_txt);
    read_entire_file(cfg->memory_index_path, &mem_txt, 65536);
    read_entire_file(cfg->ontology_path, &ont_txt, 262144);

    StrBuf body;
    sb_init(&body);
    sb_append(&body, "[Z420 REALITY & RULESET]\n");
    sb_append(&body,
              "Strict HP Z420 runtime invariants and active DevVault OG rules below. "
              "Obey all hardware, quant, engine, storage, and sampler constraints.\n");

    if (mem_txt.len > 0) {
        const char* hdr = strstr(mem_txt.data, "## Hardware & Compiler Invariants");
        if (hdr) {
            const char* line = strchr(hdr, '\n');
            if (line) ++line;
            while (line && *line) {
                if (line[0] == '#' && line[1] == '#') break;
                const char* nl  = strchr(line, '\n');
                size_t      len = nl ? (size_t)(nl - line) : strlen(line);
                if (len > 0 && line[0] == '-' && body.len + len + 40 < Z420_RULESET_MAX_BYTES) {
                    sb_append_n(&body, line, len);
                    sb_append_ch(&body, '\n');
                }
                line = nl ? (nl + 1) : NULL;
            }
        }
    }

    int rule_count = 0;
    if (ont_txt.len > 0) {
        const char *rs = NULL, *re = NULL;
        if (json_find_key(ont_txt.data, ont_txt.data + ont_txt.len, "rules", &rs, &re) && *rs == '[') {
            sb_append(&body, "Active Ontology Rules:\n");
            const char* p = rs + 1;
            while (p < re) {
                p = json_skip_ws(p, re);
                if (p >= re || *p == ']') break;
                if (*p == ',') { ++p; continue; }
                const char* es = p;
                const char* ee = json_skip_value(es, re);
                if (!ee) break;
                if (*es == '{') {
                    const char *vs = NULL, *ve = NULL;
                    StrBuf rid, enf, subj, obj, reason;
                    sb_init(&rid); sb_init(&enf); sb_init(&subj); sb_init(&obj); sb_init(&reason);
                    if (json_find_key(es, ee, "id", &vs, &ve)) json_decode_string(vs, ve, &rid);
                    if (json_find_key(es, ee, "enforcement", &vs, &ve)) json_decode_string(vs, ve, &enf);
                    if (json_find_key(es, ee, "subject", &vs, &ve)) json_decode_string(vs, ve, &subj);
                    if (json_find_key(es, ee, "reason", &vs, &ve)) json_decode_string(vs, ve, &reason);

                    if (rid.len > 0 && strcmp(enf.data ? enf.data : "", "shadow") != 0) {
                        const char* desc = reason.data ? reason.data : (subj.data ? subj.data : "");
                        size_t dlen = strlen(desc);
                        if (dlen > 110) dlen = 110;
                        StrBuf line_buf;
                        sb_init(&line_buf);
                        sb_appendf(&line_buf, "- %s (%s): %.*s\n",
                                   rid.data, enf.len ? enf.data : "warn", (int)dlen, desc);
                        if (body.len + line_buf.len + 26 <= Z420_RULESET_MAX_BYTES) {
                            sb_append_n(&body, line_buf.data, line_buf.len);
                            ++rule_count;
                        }
                        sb_free(&line_buf);
                    }
                    sb_free(&rid); sb_free(&enf); sb_free(&subj); sb_free(&obj); sb_free(&reason);
                }
                p = ee;
            }
        }
    }

    sb_append(&body, "[/Z420 REALITY & RULESET]");
    if (body.len > 0) sb_append_n(out, body.data, body.len);
    sb_free(&body);
    sb_free(&mem_txt);
    sb_free(&ont_txt);
    return rule_count;
}

static inline void zruleset_cache_get(
    ZRulesetCache*      rc,
    const ZProxyConfig* cfg,
    StrBuf*             out_block,
    int*                out_rule_count,
    bool*               out_cache_hit
) {
    struct stat st_mem, st_ont;
    time_t m_t = 0; off_t m_s = -1;
    time_t o_t = 0; off_t o_s = -1;
    if (stat(cfg->memory_index_path, &st_mem) == 0) { m_t = st_mem.st_mtime; m_s = st_mem.st_size; }
    if (stat(cfg->ontology_path, &st_ont) == 0)     { o_t = st_ont.st_mtime; o_s = st_ont.st_size; }

    pthread_mutex_lock(&rc->mu);
    bool hit = (rc->cached_block.len > 0 &&
                rc->mem_mtime == m_t && rc->mem_size == m_s &&
                rc->ont_mtime == o_t && rc->ont_size == o_s);
    if (!hit) {
        rc->cached_block.len = 0;
        rc->rule_count       = build_ruleset_block_unlocked(cfg, &rc->cached_block);
        rc->mem_mtime        = m_t;
        rc->mem_size         = m_s;
        rc->ont_mtime        = o_t;
        rc->ont_size         = o_s;
    }
    if (out_block && rc->cached_block.len > 0) {
        sb_append_n(out_block, rc->cached_block.data, rc->cached_block.len);
    }
    if (out_rule_count) *out_rule_count = rc->rule_count;
    if (out_cache_hit)  *out_cache_hit  = hit;
    pthread_mutex_unlock(&rc->mu);
}

/* ---- Smart RAG Auto-Trigger, Query Extractor & Parser ---- */

static inline bool is_stopword(const char* tok, size_t len) {
    static const char* const SW[] = {
        "the", "and", "for", "are", "you", "how", "what", "this", "that", "with",
        "from", "have", "will", "when", "some", "more", "into", "your", "bob", "flint",
        "hey", "doing", "today", "ready", "added", "get", "its", "about", "tell",
        "check", "show", "did", "were", "can", "was", "has", "had", "not", "but",
        "all", "any", "out", "our", "they", "them", "their", "there", "here", "just",
        "like", "work", "working", "going", "want", "need", "know", "think", "using",
        "make", "made", "yes", "okay", "sure", "thanks", "thank", "please", "could",
        "would", "should", "does", "use", "run", "running", "also", "then", "than",
        NULL
    };
    for (int i = 0; SW[i]; ++i) {
        if (strlen(SW[i]) == len && strncasecmp(tok, SW[i], len) == 0) return true;
    }
    return false;
}

static inline bool is_trivial_prompt_c(const char* s, size_t len) {
    while (len > 0 && isspace((unsigned char)*s)) { ++s; --len; }
    while (len > 0 && isspace((unsigned char)s[len - 1])) --len;
    if (len < 18) return true;
    int words = 0;
    bool in_w = false;
    for (size_t i = 0; i < len; ++i) {
        if (isspace((unsigned char)s[i])) in_w = false;
        else if (!in_w) { in_w = true; ++words; }
    }
    return words < 3;
}

static inline bool should_trigger_rag(const char* prompt, ZToggleMode mode) {
    if (!prompt || mode == Z_MODE_OFF) return false;
    size_t len = strlen(prompt);
    if (mode == Z_MODE_ON) {
        while (len > 0 && isspace((unsigned char)*prompt)) { ++prompt; --len; }
        return len >= 3;
    }
    if (is_trivial_prompt_c(prompt, len)) return false;

    static const char* const CUES[] = {
        "z420", "devvault", "quadro", "p6000", "gp102", "sm_61", "xeon", "e5-2697",
        "ivy bridge", "ivybridge", "nvme", "9100 pro", "850 evo", "ex950", "polystrata",
        "strata-poly", "ik_llama", "sfnx", "dflash", "ornith", "mistake", "ontology",
        "og-", "guardrail", "personal vault", "personal_vault", "edac", "fanctl",
        "/mnt/", "gdrive", "z420-stage-model", "q8_0", "q4_k", "q6_k", "q5_k",
        "q3_k", "iq4_xs", "avx1", "avx2", "fma", "dp4a", "750w", "bar1", "cuda",
        "qwen4", "qwen3.8", "slot 2", "slot 5", "slot 4", "8tb", "8 tb", "20tb",
        NULL
    };
    for (int i = 0; CUES[i]; ++i) {
        if (contains_ci_n(prompt, len, CUES[i])) return true;
    }
    return false;
}

static inline void extract_search_query(const char* prompt, StrBuf* out) {
    if (!prompt) return;
    size_t len = strlen(prompt);
    /* Avoid matching only huge pasted logs: scan first 1500 bytes */
    if (len > 1500) len = 1500;

    char   seen[24][64];
    int    n_seen = 0;
    size_t i      = 0;

    while (i < len && out->len < 220) {
        if (!isalnum((unsigned char)prompt[i])) { ++i; continue; }
        size_t s = i;
        while (i < len && (isalnum((unsigned char)prompt[i]) ||
                           prompt[i] == '_' || prompt[i] == '.' || prompt[i] == '-')) {
            ++i;
        }
        size_t tlen = i - s;
        while (tlen > 0 && (prompt[s + tlen - 1] == '.' || prompt[s + tlen - 1] == '-')) --tlen;
        if (tlen < 2 || tlen >= 60) continue;
        if (is_stopword(prompt + s, tlen)) continue;

        bool dup = false;
        for (int k = 0; k < n_seen; ++k) {
            if (strlen(seen[k]) == tlen && strncasecmp(seen[k], prompt + s, tlen) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;
        if (n_seen < 24) {
            memcpy(seen[n_seen], prompt + s, tlen);
            seen[n_seen][tlen] = '\0';
            ++n_seen;
        }
        if (out->len > 0 && out->len + 1 + tlen > 220) break;
        if (out->len > 0) sb_append_ch(out, ' ');
        sb_append_n(out, prompt + s, tlen);
    }
    if (out->len == 0) sb_append_n(out, "", 0);
}

static inline bool has_substr_n(const char* hay, size_t hlen, const char* needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    if (hlen < nlen) return false;
    for (size_t i = 0; i + nlen <= hlen; ++i) {
        if (memcmp(hay + i, needle, nlen) == 0) return true;
    }
    return false;
}

/* Forward clean check without GNU extension assumptions */
static inline bool block_has_loop_marker(const char* blk, size_t n) {
    static const char* const MARKERS[] = {
        "[Thinking]", "[/Thinking]", "DevVault RAG:",
        "[LOCAL DEVVAULT GROUNDING]", "[Z420 REALITY & RULESET]",
        "[DevVault Pre-Answer Recall]", "<USER_REQUEST>",
        NULL
    };
    for (int i = 0; MARKERS[i]; ++i) {
        if (has_substr_n(blk, n, MARKERS[i])) return true;
    }
    return false;
}

static inline double parse_double_after(const char* s, size_t len, const char* tag, bool* found) {
    *found = false;
    size_t tlen = strlen(tag);
    if (len < tlen) return 0.0;
    for (size_t i = 0; i + tlen <= len; ++i) {
        if (memcmp(s + i, tag, tlen) == 0) {
            char* endptr = NULL;
            double v     = strtod(s + i + tlen, &endptr);
            if (endptr != s + i + tlen) {
                *found = true;
                return v;
            }
        }
    }
    return 0.0;
}

static inline bool parse_int_after(const char* s, size_t len, const char* tag, long* out) {
    size_t tlen = strlen(tag);
    if (len < tlen) return false;
    for (size_t i = 0; i + tlen <= len; ++i) {
        if (memcmp(s + i, tag, tlen) == 0) {
            char* endptr = NULL;
            long v       = strtol(s + i + tlen, &endptr, 10);
            if (endptr != s + i + tlen) {
                *out = v;
                return true;
            }
        }
    }
    return false;
}

/* Parse DevVault 3.3 search stdout: dedupes repeated item_id chunks & preserves role/wiki/citations. */
static inline int parse_devvault_search_stdout(
    const char* raw,
    size_t      raw_len,
    size_t      max_chars,
    StrBuf*     out_body,
    long*       out_ids,
    int         max_ids
) {
    if (!raw || raw_len == 0) return 0;
    const char* p   = raw;
    const char* end = raw + raw_len;
    long        seen_ids[32];
    int         n_seen   = 0;
    int         n_ids    = 0;
    size_t      start_len = out_body->len;

    while (p < end) {
        /* Find block start "[<digits>] " */
        if (*p != '[' || p + 2 >= end || !isdigit((unsigned char)p[1])) {
            const char* nl = memchr(p, '\n', (size_t)(end - p));
            p = nl ? (nl + 1) : end;
            continue;
        }
        const char* blk_s = p;
        const char* sep   = NULL;
        const char* cur   = p;
        while (cur < end) {
            const char* nl   = memchr(cur, '\n', (size_t)(end - cur));
            size_t      llen = nl ? (size_t)(nl - cur) : (size_t)(end - cur);
            if (llen >= 8 && memcmp(cur, "--------", 8) == 0) {
                sep = cur;
                cur = nl ? (nl + 1) : end;
                break;
            }
            cur = nl ? (nl + 1) : end;
        }
        const char* blk_e = sep ? sep : cur;
        p = cur;

        size_t blen = (size_t)(blk_e - blk_s);
        if (block_has_loop_marker(blk_s, blen)) continue;

        long item_id = -1;
        if (!parse_int_after(blk_s, blen, "item_id=", &item_id) || item_id <= 0) continue;

        bool dup = false;
        for (int k = 0; k < n_seen; ++k) {
            if (seen_ids[k] == item_id) { dup = true; break; }
        }
        if (dup) continue;

        bool has_rrf = false, has_cos = false, has_bm = false;
        double rrf = parse_double_after(blk_s, blen, "RRF=", &has_rrf);
        double cos = parse_double_after(blk_s, blen, "AVX1 Cosine=", &has_cos);
        double bm  = parse_double_after(blk_s, blen, "FTS5 BM25=", &has_bm);
        bool is_guardrail = contains_ci_n(blk_s, blen, "role=guardrail") ||
                            contains_ci_n(blk_s, blen, "DevVault_Wiki");

        bool pass = (has_rrf && rrf >= 0.065) ||
                    (has_cos && cos >= 0.55)  ||
                    (has_bm  && bm  >= 50.0)  ||
                    (is_guardrail && cos >= 0.45);
        if (!pass) continue;

        if (n_seen < 32) seen_ids[n_seen++] = item_id;

        /* Header line up to newline */
        const char* hnl  = memchr(blk_s, '\n', blen);
        size_t      hlen = hnl ? (size_t)(hnl - blk_s) : blen;

        /* Extract title between "] " and " (item_id=" */
        const char* t_s = memchr(blk_s, ']', hlen);
        t_s = (t_s && t_s + 2 <= blk_s + hlen) ? (t_s + 2) : blk_s;
        size_t tlen = (size_t)((blk_s + hlen) - t_s);
        const char* paren = memchr(t_s, '(', tlen);
        if (paren && contains_ci_n(paren, (size_t)((t_s + tlen) - paren), "item_id=")) {
            tlen = (size_t)(paren - t_s);
            while (tlen > 0 && t_s[tlen - 1] == ' ') --tlen;
        }

        /* Extract Snippet */
        const char* snip_tag = NULL;
        for (size_t k = 0; k + 8 <= blen; ++k) {
            if (memcmp(blk_s + k, "Snippet:", 8) == 0) {
                snip_tag = blk_s + k + 8;
                break;
            }
        }
        StrBuf snip;
        sb_init(&snip);
        if (snip_tag) {
            const char* s_end = blk_e;
            /* Trim trailing [kb://ptr/...] pointer badge */
            for (const char* q = snip_tag; q + 9 <= s_end; ++q) {
                if (memcmp(q, "[kb://ptr", 9) == 0) { s_end = q; break; }
            }
            while (snip_tag < s_end && isspace((unsigned char)*snip_tag)) ++snip_tag;
            while (s_end > snip_tag && isspace((unsigned char)*(s_end - 1))) --s_end;
            bool prev_sp = false;
            for (const char* q = snip_tag; q < s_end && snip.len < 420; ++q) {
                if (isspace((unsigned char)*q)) {
                    if (!prev_sp) sb_append_ch(&snip, ' ');
                    prev_sp = true;
                } else {
                    sb_append_ch(&snip, *q);
                    prev_sp = false;
                }
            }
        }

        StrBuf entry;
        sb_init(&entry);
        sb_appendf(&entry, "- [item_id=%ld%s] %.*s",
                   item_id,
                   contains_ci_n(blk_s, hlen, "role=guardrail") ? " | guardrail" : "",
                   (int)(tlen > 100 ? 100 : tlen), t_s);
        if (snip.len > 0) sb_appendf(&entry, ": %s", snip.data);
        sb_append_ch(&entry, '\n');

        if (out_body->len - start_len + entry.len > max_chars && n_ids > 0) {
            sb_free(&entry);
            sb_free(&snip);
            break;
        }
        sb_append_n(out_body, entry.data, entry.len);
        if (n_ids < max_ids) out_ids[n_ids++] = item_id;

        sb_free(&entry);
        sb_free(&snip);
    }
    return n_ids;
}

static inline int parse_mistake_check_stdout(const char* raw, size_t raw_len, StrBuf* out_body) {
    if (!raw || raw_len == 0) return 0;
    if (has_substr_n(raw, raw_len, "No matching cataloged mistakes") ||
        has_substr_n(raw, raw_len, "Catalog Matches: 0")) {
        return 0;
    }
    int count = 0;
    const char* p   = raw;
    const char* end = raw + raw_len;
    bool in_block   = false;
    while (p < end) {
        const char* nl   = memchr(p, '\n', (size_t)(end - p));
        size_t      llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (has_substr_n(p, llen, "[Mistake #")) {
            if (count >= 2) break;
            in_block = true;
            ++count;
            size_t take = llen > 180 ? 180 : llen;
            sb_appendf(out_body, "- %.*s\n", (int)take, p);
        } else if (in_block && llen >= 4 && memcmp(p, "----", 4) == 0) {
            in_block = false;
        } else if (in_block && (has_substr_n(p, llen, "Failed / Do Not Repeat") ||
                                has_substr_n(p, llen, "Verified Fix"))) {
            size_t take = llen > 200 ? 200 : llen;
            sb_appendf(out_body, "  %.*s\n", (int)take, p);
        }
        p = nl ? (nl + 1) : end;
    }
    return count;
}

/* ---- Thread-Safe 64-Entry RAG LRU Cache + Parallel Vault Execution ---- */

typedef struct {
    bool     used;
    uint64_t hash;
    time_t   tech_mtime;
    time_t   pers_mtime;
    uint64_t last_use_seq;
    StrBuf   grounding;
    StrBuf   citations;
} ZRagCacheSlot;

typedef struct {
    pthread_mutex_t mu;
    bool            initialized;
    uint64_t        seq;
    uint64_t        hits;
    uint64_t        misses;
    ZRagCacheSlot   slots[Z420_LRU_SLOTS];
} ZRagCache;

static inline void zrag_cache_init(ZRagCache* c) {
    pthread_mutex_init(&c->mu, NULL);
    c->initialized = true;
    c->seq         = 0;
    c->hits        = 0;
    c->misses      = 0;
    for (int i = 0; i < Z420_LRU_SLOTS; ++i) {
        c->slots[i].used = false;
        sb_init(&c->slots[i].grounding);
        sb_init(&c->slots[i].citations);
    }
}

static inline void zrag_cache_free(ZRagCache* c) {
    if (c->initialized) {
        pthread_mutex_destroy(&c->mu);
        c->initialized = false;
    }
    for (int i = 0; i < Z420_LRU_SLOTS; ++i) {
        sb_free(&c->slots[i].grounding);
        sb_free(&c->slots[i].citations);
    }
}

static inline uint64_t fnv1a_64(const void* data, size_t len, uint64_t h) {
    const unsigned char* p = (const unsigned char*)data;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

typedef struct {
    const char* bin;
    const char* cmd;
    const char* query;
    int         top_k;
    const char* db_path;
    StrBuf      out;
    int         rc;
} ZVaultJob;

static inline void* zvault_job_worker(void* arg) {
    ZVaultJob* j = (ZVaultJob*)arg;
    char kbuf[16];
    snprintf(kbuf, sizeof(kbuf), "%d", j->top_k > 0 ? j->top_k : 4);
    const char* argv_search[6]  = {j->bin, "search", j->query, "--top-k", kbuf, NULL};
    const char* argv_mistake[4] = {j->bin, "mistake-check", j->query, NULL};
    const char* const* argv     = (strcmp(j->cmd, "mistake-check") == 0) ? argv_mistake : argv_search;

    const char* env[16];
    int idx = 0;
    env[idx++] = "OMP_NUM_THREADS";       env[idx++] = "2";
    env[idx++] = "GGML_NUM_THREADS";      env[idx++] = "2";
    env[idx++] = "DEVVAULT_ROOT";         env[idx++] = Z420_DEFAULT_DEVVAULT_ROOT;
    env[idx++] = "DEVVAULT_USE_HTTP_EMBED"; env[idx++] = "1";
    env[idx++] = "DEVVAULT_EMBED_HOST";   env[idx++] = Z420_DEFAULT_EMBED_HOST;
    env[idx++] = "DEVVAULT_EMBED_PORT";   env[idx++] = Z420_DEFAULT_EMBED_PORT;
    if (j->db_path && j->db_path[0]) {
        env[idx++] = "DEVVAULT_DB_PATH";
        env[idx++] = j->db_path;
    }
    env[idx] = NULL;

    bool to = false;
    j->rc = run_exec_timeout(argv, env, NULL, 0, 4000, 16384, &j->out, &to);
    return NULL;
}

typedef struct {
    bool   triggered;
    bool   cache_hit;
    double latency_ms;
    StrBuf query;
    StrBuf grounding;
    StrBuf citations;
    int    n_mistakes;
} ZRagOutcome;

static inline void zrag_outcome_init(ZRagOutcome* r) {
    r->triggered  = false;
    r->cache_hit  = false;
    r->latency_ms = 0.0;
    r->n_mistakes = 0;
    sb_init(&r->query);
    sb_init(&r->grounding);
    sb_init(&r->citations);
}

static inline void zrag_outcome_free(ZRagOutcome* r) {
    sb_free(&r->query);
    sb_free(&r->grounding);
    sb_free(&r->citations);
}

static inline void zproxy_run_rag(
    ZRagCache*          cache,
    const ZProxyConfig* cfg,
    const char*         prompt,
    ZToggleMode         rag_mode,
    bool                use_tech,
    bool                use_personal,
    int                 top_k,
    ZRagOutcome*        res
) {
    double t0 = now_ms();
    if (!should_trigger_rag(prompt, rag_mode)) {
        res->latency_ms = now_ms() - t0;
        return;
    }
    bool auto_pers = use_personal || (prompt && contains_ci_n(prompt, strlen(prompt), "personal vault"));
    extract_search_query(prompt, &res->query);
    if (res->query.len < 3) {
        res->latency_ms = now_ms() - t0;
        return;
    }
    const char* bin = zproxy_resolve_devvault(cfg);
    if (!bin) {
        res->latency_ms = now_ms() - t0;
        return;
    }
    res->triggered = true;

    struct stat st_t, st_p;
    time_t mt_t = (stat(cfg->tech_db_path, &st_t) == 0) ? st_t.st_mtime : 0;
    time_t mt_p = (auto_pers && stat(cfg->personal_db_path, &st_p) == 0) ? st_p.st_mtime : 0;

    uint64_t h = 14695981039346656037ULL;
    h = fnv1a_64(res->query.data, res->query.len, h);
    unsigned char flags[4] = {(unsigned char)use_tech, (unsigned char)auto_pers, (unsigned char)top_k, 0};
    h = fnv1a_64(flags, sizeof(flags), h);

    if (cache) {
        pthread_mutex_lock(&cache->mu);
        for (int i = 0; i < Z420_LRU_SLOTS; ++i) {
            ZRagCacheSlot* s = &cache->slots[i];
            if (s->used && s->hash == h && s->tech_mtime == mt_t && s->pers_mtime == mt_p) {
                s->last_use_seq = ++cache->seq;
                ++cache->hits;
                sb_append_n(&res->grounding, s->grounding.data, s->grounding.len);
                sb_append_n(&res->citations, s->citations.data, s->citations.len);
                res->cache_hit  = true;
                res->latency_ms = now_ms() - t0;
                pthread_mutex_unlock(&cache->mu);
                return;
            }
        }
        ++cache->misses;
        pthread_mutex_unlock(&cache->mu);
    }

    ZVaultJob jobs[3];
    pthread_t tids[3];
    int       n_jobs = 0;
    int       tech_idx = -1, mist_idx = -1, pers_idx = -1;

    if (use_tech && access(cfg->tech_db_path, R_OK) == 0) {
        tech_idx = n_jobs++;
        jobs[tech_idx] = (ZVaultJob){bin, "search", res->query.data, top_k, cfg->tech_db_path, {0}, -1};
        sb_init(&jobs[tech_idx].out);
    }
    mist_idx = n_jobs++;
    jobs[mist_idx] = (ZVaultJob){bin, "mistake-check", res->query.data, top_k, cfg->tech_db_path, {0}, -1};
    sb_init(&jobs[mist_idx].out);

    if (auto_pers && access(cfg->personal_db_path, R_OK) == 0) {
        pers_idx = n_jobs++;
        jobs[pers_idx] = (ZVaultJob){bin, "search", res->query.data, top_k, cfg->personal_db_path, {0}, -1};
        sb_init(&jobs[pers_idx].out);
    }

    for (int i = 0; i < n_jobs; ++i) {
        pthread_create(&tids[i], NULL, zvault_job_worker, &jobs[i]);
    }
    for (int i = 0; i < n_jobs; ++i) {
        pthread_join(tids[i], NULL);
    }

    StrBuf tech_body, pers_body, mist_body;
    sb_init(&tech_body); sb_init(&pers_body); sb_init(&mist_body);
    long ids[16];
    int  n_ids = 0;

    if (mist_idx >= 0 && jobs[mist_idx].out.len > 0) {
        res->n_mistakes = parse_mistake_check_stdout(jobs[mist_idx].out.data, jobs[mist_idx].out.len, &mist_body);
    }
    if (tech_idx >= 0 && jobs[tech_idx].out.len > 0) {
        n_ids += parse_devvault_search_stdout(jobs[tech_idx].out.data, jobs[tech_idx].out.len,
                                              1300, &tech_body, ids + n_ids, 16 - n_ids);
    }
    if (pers_idx >= 0 && jobs[pers_idx].out.len > 0) {
        n_ids += parse_devvault_search_stdout(jobs[pers_idx].out.data, jobs[pers_idx].out.len,
                                              800, &pers_body, ids + n_ids, 16 - n_ids);
    }

    for (int i = 0; i < n_jobs; ++i) sb_free(&jobs[i].out);

    /* Deduplicate cited IDs & build header string */
    long uniq_ids[16];
    int  n_uniq = 0;
    for (int i = 0; i < n_ids; ++i) {
        bool dup = false;
        for (int j = 0; j < n_uniq; ++j) if (uniq_ids[j] == ids[i]) { dup = true; break; }
        if (!dup && n_uniq < 16) uniq_ids[n_uniq++] = ids[i];
    }
    for (int i = 0; i < n_uniq; ++i) {
        if (i > 0) sb_append(&res->citations, ",");
        sb_appendf(&res->citations, "item_id=%ld", uniq_ids[i]);
    }

    if (mist_body.len > 0 || tech_body.len > 0 || pers_body.len > 0) {
        sb_append(&res->grounding, "[LOCAL DEVVAULT GROUNDING]\n");
        if (res->citations.len > 0) {
            sb_append(&res->grounding, "Verified citations (cite inline as [item_id=N]): ");
            sb_append_n(&res->grounding, res->citations.data, res->citations.len);
            sb_append_ch(&res->grounding, '\n');
        }
        if (mist_body.len > 0) {
            sb_append(&res->grounding, "Matching Mistake Guardrails (Do NOT Repeat):\n");
            sb_append_n(&res->grounding, mist_body.data, mist_body.len);
        }
        if (tech_body.len > 0) {
            sb_append(&res->grounding, "--- [devvault.db] ---\n");
            sb_append_n(&res->grounding, tech_body.data, tech_body.len);
        }
        if (pers_body.len > 0) {
            sb_append(&res->grounding, "--- [personal_vault.db] ---\n");
            sb_append_n(&res->grounding, pers_body.data, pers_body.len);
        }
        if (res->grounding.len > Z420_GROUNDING_MAX_BYTES - 32) {
            res->grounding.len = Z420_GROUNDING_MAX_BYTES - 32;
            res->grounding.data[res->grounding.len] = '\0';
        }
        if (res->grounding.len > 0 && res->grounding.data[res->grounding.len - 1] != '\n') {
            sb_append_ch(&res->grounding, '\n');
        }
        sb_append(&res->grounding, "[/LOCAL DEVVAULT GROUNDING]");
    }

    sb_free(&tech_body); sb_free(&pers_body); sb_free(&mist_body);

    if (cache) {
        pthread_mutex_lock(&cache->mu);
        int victim = 0;
        for (int i = 0; i < Z420_LRU_SLOTS; ++i) {
            if (!cache->slots[i].used) { victim = i; break; }
            if (cache->slots[i].last_use_seq < cache->slots[victim].last_use_seq) victim = i;
        }
        ZRagCacheSlot* s = &cache->slots[victim];
        s->used         = true;
        s->hash         = h;
        s->tech_mtime   = mt_t;
        s->pers_mtime   = mt_p;
        s->last_use_seq = ++cache->seq;
        s->grounding.len = 0;
        s->citations.len = 0;
        if (res->grounding.len > 0) sb_append_n(&s->grounding, res->grounding.data, res->grounding.len);
        if (res->citations.len > 0) sb_append_n(&s->citations, res->citations.data, res->citations.len);
        pthread_mutex_unlock(&cache->mu);
    }

    res->latency_ms = now_ms() - t0;
}

/* ---- Surgical Chat Request Rewriter (Preserves KV Prefix Cache + Stage 7 Keys) ---- */

typedef struct {
    size_t offset;
    bool   insert_new_system;
    StrBuf replacement;
} ZJsonEdit;

static inline bool rewrite_chat_json(
    const char* raw_json,
    size_t      raw_len,
    const char* ruleset_block,
    const char* rag_block,
    StrBuf*     out_json,
    StrBuf*     out_last_user,
    bool*       out_is_stream
) {
    const char* end = raw_json + raw_len;
    const char* ss = NULL, *se = NULL;
    if (out_is_stream) {
        *out_is_stream = json_find_key(raw_json, end, "stream", &ss, &se) ? json_read_bool(ss, se, false) : false;
    }

    const char* ms = NULL, *me = NULL;
    if (!json_find_key(raw_json, end, "messages", &ms, &me) || *ms != '[') return false;

    const char* first_sys_cs = NULL, *first_sys_ce = NULL;
    const char* last_usr_cs  = NULL, *last_usr_ce  = NULL;
    StrBuf sys_text, usr_text;
    sb_init(&sys_text);
    sb_init(&usr_text);

    const char* p = ms + 1;
    while (p < me) {
        p = json_skip_ws(p, me);
        if (p >= me || *p == ']') break;
        if (*p == ',') { ++p; continue; }
        const char* es = p;
        const char* ee = json_skip_value(es, me);
        if (!ee) break;
        if (*es == '{') {
            const char *rs = NULL, *re = NULL, *cs = NULL, *ce = NULL;
            if (json_find_key(es, ee, "role", &rs, &re) && json_find_key(es, ee, "content", &cs, &ce)) {
                StrBuf role_b;
                sb_init(&role_b);
                if (json_decode_string(rs, re, &role_b)) {
                    if (!first_sys_cs && strcmp(role_b.data, "system") == 0) {
                        first_sys_cs = cs;
                        first_sys_ce = ce;
                        json_extract_message_text(cs, ce, &sys_text);
                    } else if (strcmp(role_b.data, "user") == 0) {
                        last_usr_cs = cs;
                        last_usr_ce = ce;
                        usr_text.len = 0;
                        json_extract_message_text(cs, ce, &usr_text);
                    }
                }
                sb_free(&role_b);
            }
        }
        p = ee;
    }

    if (out_last_user && usr_text.len > 0) sb_append_n(out_last_user, usr_text.data, usr_text.len);

    bool need_rules = ruleset_block && ruleset_block[0] &&
                      (!sys_text.len || !has_substr_n(sys_text.data, sys_text.len, "[Z420 REALITY & RULESET]"));
    bool need_rag   = rag_block && rag_block[0] && last_usr_cs != NULL &&
                      (!usr_text.len || !has_substr_n(usr_text.data, usr_text.len, "[LOCAL DEVVAULT GROUNDING]"));

    ZJsonEdit edits[2];
    int       n_edits = 0;

    if (need_rules) {
        if (!first_sys_cs) {
            const char* arr_in = json_skip_ws(ms + 1, me);
            bool has_elems = (arr_in < me && *arr_in != ']');
            edits[n_edits].offset            = (size_t)((ms + 1) - raw_json);
            edits[n_edits].insert_new_system = true;
            sb_init(&edits[n_edits].replacement);
            sb_append(&edits[n_edits].replacement, "{\"role\":\"system\",\"content\":\"");
            sb_append_json_escaped(&edits[n_edits].replacement, ruleset_block, strlen(ruleset_block));
            sb_append(&edits[n_edits].replacement, has_elems ? "\"}," : "\"}");
            ++n_edits;
        } else if (*first_sys_cs == '"') {
            edits[n_edits].offset            = (size_t)((first_sys_cs + 1) - raw_json);
            edits[n_edits].insert_new_system = false;
            sb_init(&edits[n_edits].replacement);
            sb_append_json_escaped(&edits[n_edits].replacement, ruleset_block, strlen(ruleset_block));
            if (first_sys_ce - first_sys_cs > 2) sb_append(&edits[n_edits].replacement, "\\n\\n");
            ++n_edits;
        } else if (*first_sys_cs == '[') {
            const char* arr_in = json_skip_ws(first_sys_cs + 1, first_sys_ce);
            bool has_elems = (arr_in < first_sys_ce && *arr_in != ']');
            edits[n_edits].offset            = (size_t)((first_sys_cs + 1) - raw_json);
            edits[n_edits].insert_new_system = false;
            sb_init(&edits[n_edits].replacement);
            sb_append(&edits[n_edits].replacement, "{\"type\":\"text\",\"text\":\"");
            sb_append_json_escaped(&edits[n_edits].replacement, ruleset_block, strlen(ruleset_block));
            sb_append(&edits[n_edits].replacement, has_elems ? "\\n\\n\"}," : "\"}");
            ++n_edits;
        }
    }

    if (need_rag) {
        if (*last_usr_cs == '"') {
            edits[n_edits].offset            = (size_t)((last_usr_ce - 1) - raw_json);
            edits[n_edits].insert_new_system = false;
            sb_init(&edits[n_edits].replacement);
            if (last_usr_ce - last_usr_cs > 2) sb_append(&edits[n_edits].replacement, "\\n\\n");
            sb_append_json_escaped(&edits[n_edits].replacement, rag_block, strlen(rag_block));
            ++n_edits;
        } else if (*last_usr_cs == '[') {
            const char* arr_in = json_skip_ws(last_usr_cs + 1, last_usr_ce);
            bool has_elems = (arr_in < last_usr_ce && *arr_in != ']');
            edits[n_edits].offset            = (size_t)((last_usr_ce - 1) - raw_json);
            edits[n_edits].insert_new_system = false;
            sb_init(&edits[n_edits].replacement);
            sb_append(&edits[n_edits].replacement, has_elems ? ",{\"type\":\"text\",\"text\":\"\\n\\n"
                                                             : "{\"type\":\"text\",\"text\":\"");
            sb_append_json_escaped(&edits[n_edits].replacement, rag_block, strlen(rag_block));
            sb_append(&edits[n_edits].replacement, "\"}");
            ++n_edits;
        }
    }

    if (n_edits == 2 && edits[0].offset > edits[1].offset) {
        ZJsonEdit tmp = edits[0];
        edits[0]      = edits[1];
        edits[1]      = tmp;
    }

    size_t pos = 0;
    for (int i = 0; i < n_edits; ++i) {
        if (edits[i].offset > pos) sb_append_n(out_json, raw_json + pos, edits[i].offset - pos);
        sb_append_n(out_json, edits[i].replacement.data, edits[i].replacement.len);
        pos = edits[i].offset;
        sb_free(&edits[i].replacement);
    }
    if (raw_len > pos) sb_append_n(out_json, raw_json + pos, raw_len - pos);

    sb_free(&sys_text);
    sb_free(&usr_text);
    return true;
}

/* ---- Fenced Code Extraction + Ontology Gate + Static Syntax Gate ---- */

typedef struct {
    char   lang[24];
    StrBuf code;
} ZFencedBlock;

static inline int extract_fenced_blocks(const char* text, size_t len, ZFencedBlock* out, int max_blocks) {
    if (!text || len == 0 || max_blocks <= 0) return 0;
    /* Skip reasoning section before </think> so scratchpad code does not fail final-answer gates */
    const char* end        = text + len;
    const char* search_beg = text;
    for (const char* p = text; p + 8 <= end; ++p) {
        if (strncasecmp(p, "</think>", 8) == 0) search_beg = p + 8;
    }

    int count = 0;
    const char* p = search_beg;
    while (p < end && count < max_blocks) {
        if (end - p < 4 || memcmp(p, "```", 3) != 0) {
            ++p;
            continue;
        }
        p += 3;
        const char* lang_s = p;
        while (p < end && *p != '\n' && *p != '\r' && !isspace((unsigned char)*p)) ++p;
        size_t llen = (size_t)(p - lang_s);
        while (p < end && *p != '\n') ++p;
        if (p < end && *p == '\n') ++p;
        const char* body_s = p;
        const char* close  = NULL;
        while (p < end) {
            if ((p == body_s || *(p - 1) == '\n') && (size_t)(end - p) >= 3 && memcmp(p, "```", 3) == 0) {
                close = p;
                p += 3;
                break;
            }
            ++p;
        }
        if (!close) break;

        if (llen > 0 && llen < sizeof(out[count].lang)) {
            for (size_t k = 0; k < llen; ++k) out[count].lang[k] = (char)tolower((unsigned char)lang_s[k]);
            out[count].lang[llen] = '\0';
            sb_init(&out[count].code);
            sb_append_n(&out[count].code, body_s, (size_t)(close - body_s));
            ++count;
        }
    }
    return count;
}

static inline const char* fence_ext_for(const char* lang) {
    if (!strcmp(lang, "py") || !strcmp(lang, "python") || !strcmp(lang, "python3")) return "py";
    if (!strcmp(lang, "c")) return "c";
    if (!strcmp(lang, "cpp") || !strcmp(lang, "c++") || !strcmp(lang, "cxx") || !strcmp(lang, "cc")) return "cpp";
    if (!strcmp(lang, "hpp") || !strcmp(lang, "h++") || !strcmp(lang, "h")) return "hpp";
    if (!strcmp(lang, "cu") || !strcmp(lang, "cuda")) return "cu";
    if (!strcmp(lang, "cuh")) return "cuh";
    if (!strcmp(lang, "makefile") || !strcmp(lang, "mk")) return "Makefile";
    return lang;
}

static inline bool is_shell_fence(const char* lang) {
    return !strcmp(lang, "bash") || !strcmp(lang, "sh") || !strcmp(lang, "shell") || !strcmp(lang, "zsh");
}

static inline bool is_python_fence(const char* lang) {
    return !strcmp(lang, "py") || !strcmp(lang, "python") || !strcmp(lang, "python3");
}

static inline bool is_c_fence(const char* lang) {
    return !strcmp(lang, "c");
}

static inline bool is_cpp_fence(const char* lang) {
    return !strcmp(lang, "cpp") || !strcmp(lang, "c++") || !strcmp(lang, "cxx") ||
           !strcmp(lang, "cc")  || !strcmp(lang, "hpp") || !strcmp(lang, "h++");
}

typedef struct {
    char   ontology_status[32]; /* pass | warn | deny | skipped */
    char   syntax_status[32];   /* pass | fail | skipped */
    StrBuf first_error;
    StrBuf failed_code;
    char   failed_lang[24];
} ZGateOutcome;

static inline void zgate_outcome_init(ZGateOutcome* g) {
    snprintf(g->ontology_status, sizeof(g->ontology_status), "skipped");
    snprintf(g->syntax_status, sizeof(g->syntax_status), "skipped");
    sb_init(&g->first_error);
    sb_init(&g->failed_code);
    g->failed_lang[0] = '\0';
}

static inline void zgate_outcome_free(ZGateOutcome* g) {
    sb_free(&g->first_error);
    sb_free(&g->failed_code);
}

static inline bool run_ontology_gate_on_block(
    const ZProxyConfig* cfg,
    const char*         role,
    const ZFencedBlock* blk,
    StrBuf*             out_diag,
    bool*               out_warn
) {
    const char* bin = zproxy_resolve_devvault(cfg);
    if (!bin) return true;
    bool shell_mode = is_shell_fence(blk->lang);

    StrBuf stdin_json, out;
    sb_init(&stdin_json);
    sb_init(&out);

    if (shell_mode) {
        sb_append(&stdin_json, "{\"toolCall\":{\"name\":\"run_command\",\"args\":{\"CommandLine\":\"");
        sb_append_json_escaped(&stdin_json, blk->code.data ? blk->code.data : "", blk->code.len);
        sb_append(&stdin_json, "\"}}}");
    } else {
        const char* ext  = fence_ext_for(blk->lang);
        bool        is_mk = (strcmp(ext, "Makefile") == 0);
        sb_append(&stdin_json, "{\"toolCall\":{\"name\":\"write_file\",\"args\":{\"Path\":\"");
        sb_append(&stdin_json, is_mk ? "Makefile" : "snippet.");
        if (!is_mk) sb_append(&stdin_json, ext);
        sb_append(&stdin_json, "\",\"Content\":\"");
        sb_append_json_escaped(&stdin_json, blk->code.data ? blk->code.data : "", blk->code.len);
        sb_append(&stdin_json, "\"}}}");
    }

    const char* argv[] = {
        bin, "ontology-eval",
        "--stage", shell_mode ? "pre_cmd" : "pre_edit",
        "--stdin-json", "--no-audit", "--json", NULL
    };
    const char* env[] = {
        "OMP_NUM_THREADS", "2",
        "GGML_NUM_THREADS", "2",
        "DEVVAULT_ROOT", Z420_DEFAULT_DEVVAULT_ROOT,
        "DEVVAULT_AGENT_ROLE", (role && role[0]) ? role : cfg->agent_role,
        NULL
    };
    bool to = false;
    int rc  = run_exec_timeout(argv, env, stdin_json.data, stdin_json.len, 2500, 16384, &out, &to);
    sb_free(&stdin_json);

    const char *ds = NULL, *de = NULL;
    StrBuf dec;
    sb_init(&dec);
    if (out.len > 0 && json_find_key(out.data, out.data + out.len, "decision", &ds, &de)) {
        json_decode_string(ds, de, &dec);
    }

    bool denied = (rc == 2) || (dec.len > 0 && strcmp(dec.data, "deny") == 0);
    if (out_warn && dec.len > 0 &&
        (strcmp(dec.data, "warn") == 0 || strcmp(dec.data, "force_ask") == 0)) {
        *out_warn = true;
    }

    if (denied && out_diag) {
        const char *vs = NULL, *ve = NULL;
        if (out.len > 0 && json_find_key(out.data, out.data + out.len, "violations", &vs, &ve) && *vs == '[') {
            const char* p = json_skip_ws(vs + 1, ve);
            if (p < ve && *p == '{') {
                const char* velem = json_skip_value(p, ve);
                if (velem) {
                    const char *fs = NULL, *fe = NULL;
                    StrBuf rid, rsn, rem;
                    sb_init(&rid); sb_init(&rsn); sb_init(&rem);
                    if (json_find_key(p, velem, "rule_id", &fs, &fe)) json_decode_string(fs, fe, &rid);
                    if (json_find_key(p, velem, "reason", &fs, &fe)) json_decode_string(fs, fe, &rsn);
                    if (json_find_key(p, velem, "remediation", &fs, &fe)) json_decode_string(fs, fe, &rem);
                    sb_appendf(out_diag, "DevVault Ontology Gate [%s]: %s%s%s",
                               rid.len ? rid.data : "OG",
                               rsn.len ? rsn.data : "policy deny",
                               rem.len ? " | Fix: " : "",
                               rem.len ? rem.data : "");
                    sb_free(&rid); sb_free(&rsn); sb_free(&rem);
                }
            }
        }
        if (out_diag->len == 0) sb_append(out_diag, "DevVault Ontology Gate denied snippet.");
    }

    sb_free(&dec);
    sb_free(&out);
    return !denied;
}

static inline bool run_static_syntax_gate_on_block(
    const ZFencedBlock* blk,
    bool*               out_checked,
    StrBuf*             out_diag
) {
    *out_checked = false;
    if (!blk->code.data || blk->code.len == 0) return true;

    const char* py_argv[] = {
        "/usr/bin/python3", "-c",
        "import ast,sys; s=sys.stdin.read(); ast.parse(s,'<solution>'); compile(s,'<solution>','exec')",
        NULL
    };
    const char* c_argv[]   = {
        "gcc", "-std=c11", "-march=ivybridge", "-mavx", "-msse4.2", "-mf16c", "-mno-avx2", "-mno-fma",
        "-fsyntax-only", "-x", "c", "-", NULL
    };
    const char* cpp_argv[] = {
        "g++", "-std=c++17", "-march=ivybridge", "-mavx", "-msse4.2", "-mf16c", "-mno-avx2", "-mno-fma",
        "-fsyntax-only", "-x", "c++", "-", NULL
    };
    const char* const* argv = NULL;

    if (is_python_fence(blk->lang))      argv = py_argv;
    else if (is_c_fence(blk->lang))      argv = c_argv;
    else if (is_cpp_fence(blk->lang))    argv = cpp_argv;
    else return true;

    *out_checked = true;
    StrBuf out;
    sb_init(&out);
    bool to = false;
    int  rc = run_exec_timeout(argv, NULL, blk->code.data, blk->code.len, 4000, 4096, &out, &to);
    if (rc == 0) {
        sb_free(&out);
        return true;
    }
    if (rc == 127 && !to) {
        *out_checked = false;
        sb_free(&out);
        return true;
    }
    if (out_diag) {
        if (to) {
            sb_appendf(out_diag, "Static syntax check timed out for %s fence.", blk->lang);
        } else if (out.len > 0) {
            size_t take = out.len > 1400 ? 1400 : out.len;
            sb_append_n(out_diag, out.data, take);
        } else {
            sb_appendf(out_diag, "Static syntax check failed (exit %d).", rc);
        }
    }
    sb_free(&out);
    return false;
}

static inline void evaluate_response_gates(
    const ZProxyConfig* cfg,
    const char*         role,
    bool                do_ontology,
    bool                do_syntax,
    const char*         resp_json,
    size_t              resp_len,
    ZGateOutcome*       g
) {
    if (!do_ontology && !do_syntax) return;
    if (!resp_json || resp_len == 0) return;

    const char* end = resp_json + resp_len;
    const char *cs = NULL, *ce = NULL;
    if (!json_find_key(resp_json, end, "choices", &cs, &ce) || *cs != '[') return;
    const char* elem_s = json_skip_ws(cs + 1, ce);
    if (elem_s >= ce || *elem_s != '{') return;
    const char* elem_e = json_skip_value(elem_s, ce);
    if (!elem_e) return;

    const char *ms = NULL, *me = NULL, *xs = NULL, *xe = NULL;
    if (!json_find_key(elem_s, elem_e, "message", &ms, &me) || *ms != '{') return;
    if (!json_find_key(ms, me, "content", &xs, &xe) || *xs != '"') return;

    StrBuf content;
    sb_init(&content);
    if (!json_decode_string(xs, xe, &content)) {
        sb_free(&content);
        return;
    }

    ZFencedBlock blocks[8];
    int n_blk = extract_fenced_blocks(content.data, content.len, blocks, 8);
    sb_free(&content);
    if (n_blk == 0) return;

    bool any_ont_checked = false, ont_warn = false, ont_denied = false;
    bool any_syn_checked = false, syn_failed = false;

    for (int i = 0; i < n_blk; ++i) {
        if (do_ontology && !ont_denied) {
            any_ont_checked = true;
            StrBuf diag;
            sb_init(&diag);
            if (!run_ontology_gate_on_block(cfg, role, &blocks[i], &diag, &ont_warn)) {
                ont_denied = true;
                if (g->first_error.len == 0) {
                    sb_append_n(&g->first_error, diag.data, diag.len);
                    sb_append_n(&g->failed_code, blocks[i].code.data, blocks[i].code.len);
                    memcpy(g->failed_lang, blocks[i].lang, sizeof(g->failed_lang));
                }
            }
            sb_free(&diag);
        }
        if (do_syntax && !syn_failed) {
            bool checked = false;
            StrBuf diag;
            sb_init(&diag);
            bool ok = run_static_syntax_gate_on_block(&blocks[i], &checked, &diag);
            if (checked) {
                any_syn_checked = true;
                if (!ok) {
                    syn_failed = true;
                    if (g->first_error.len == 0) {
                        sb_append_n(&g->first_error, diag.data, diag.len);
                        sb_append_n(&g->failed_code, blocks[i].code.data, blocks[i].code.len);
                        memcpy(g->failed_lang, blocks[i].lang, sizeof(g->failed_lang));
                    }
                }
            }
            sb_free(&diag);
        }
    }

    for (int i = 0; i < n_blk; ++i) sb_free(&blocks[i].code);

    if (do_ontology && any_ont_checked) {
        snprintf(g->ontology_status, sizeof(g->ontology_status),
                 ont_denied ? "deny" : (ont_warn ? "warn" : "pass"));
    }
    if (do_syntax && any_syn_checked) {
        snprintf(g->syntax_status, sizeof(g->syntax_status), syn_failed ? "fail" : "pass");
    }
}

static inline bool build_repair_request_json(
    const char* req_json,
    size_t      req_len,
    const char* original_user_prompt,
    const char* broken_lang,
    const char* broken_code,
    const char* raw_error,
    StrBuf*     out_json
) {
    static const char* const PASSTHROUGH[] = {
        "model", "temperature", "think_temperature", "top_p", "top_k", "min_p",
        "presence_penalty", "repetition_penalty", "penalty_last_n", "max_tokens",
        "max_completion_tokens", "seed", "reasoning_effort", "reasoning_budget_tokens",
        "thinking_budget_tokens", "chat_template_kwargs", NULL
    };
    const char* end = req_json + req_len;
    sb_append(out_json, "{");
    bool need_comma = false;

    for (int i = 0; PASSTHROUGH[i]; ++i) {
        const char *vs = NULL, *ve = NULL;
        if (json_find_key(req_json, end, PASSTHROUGH[i], &vs, &ve)) {
            if (need_comma) sb_append_ch(out_json, ',');
            sb_appendf(out_json, "\"%s\":", PASSTHROUGH[i]);
            sb_append_n(out_json, vs, (size_t)(ve - vs));
            need_comma = true;
        }
    }
    if (need_comma) sb_append_ch(out_json, ',');
    sb_append(out_json, "\"stream\":false,\"messages\":[");

    bool sys_added = false;
    const char *ms = NULL, *me = NULL;
    if (json_find_key(req_json, end, "messages", &ms, &me) && *ms == '[') {
        const char* p = ms + 1;
        while (p < me) {
            p = json_skip_ws(p, me);
            if (p >= me || *p == ']') break;
            if (*p == ',') { ++p; continue; }
            const char* es = p;
            const char* ee = json_skip_value(es, me);
            if (!ee) break;
            if (*es == '{') {
                const char *rs = NULL, *re = NULL;
                if (json_find_key(es, ee, "role", &rs, &re)) {
                    StrBuf rb;
                    sb_init(&rb);
                    if (json_decode_string(rs, re, &rb) && strcmp(rb.data, "system") == 0) {
                        sb_append_n(out_json, es, (size_t)(ee - es));
                        sys_added = true;
                        sb_free(&rb);
                        break;
                    }
                    sb_free(&rb);
                }
            }
            p = ee;
        }
    }

    StrBuf repair_prompt;
    sb_init(&repair_prompt);
    sb_append(&repair_prompt, original_user_prompt ? original_user_prompt : "");
    sb_appendf(&repair_prompt, "\n\nPrevious generated code:\n```%s\n%s\n```\n\n",
               (broken_lang && broken_lang[0]) ? broken_lang : "text",
               broken_code ? broken_code : "");
    sb_appendf(&repair_prompt,
               "Verification error (DevVault Ontology / Static Syntax Gate):\n```\n%s\n```\n\n"
               "Fix EVERY violation and syntax error above and return a complete, compliant solution.",
               raw_error ? raw_error : "unknown error");

    if (sys_added) sb_append_ch(out_json, ',');
    sb_append(out_json, "{\"role\":\"user\",\"content\":\"");
    sb_append_json_escaped(out_json, repair_prompt.data, repair_prompt.len);
    sb_append(out_json, "\"}]}");

    sb_free(&repair_prompt);
    return true;
}

#endif /* Z420_PROXY_CORE_H */
