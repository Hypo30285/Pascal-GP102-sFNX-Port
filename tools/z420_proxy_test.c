/* z420_proxy_test.c - Unit, live CPU DevVault 3.3, static syntax, and loopback HTTP tests for z420_devvault_proxy. */
#define _POSIX_C_SOURCE 200809L

#include "z420_proxy_core.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                        \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

static int send_str(int fd, const char* s, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        ssize_t w = send(fd, s + sent, n - sent, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return -1;
        }
        sent += (size_t)w;
    }
    return 0;
}

static int connect_loopback(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct timeval tv = {5, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* ---- Embedded Mock Upstream Server Thread ---- */

typedef struct {
    int                   listen_fd;
    int                   port;
    volatile sig_atomic_t stop;
    int                   call_count;
    bool                  saw_ruleset;
    bool                  saw_rag;
    bool                  saw_stage7_keys;
    bool                  saw_repair_error;
} MockUpstream;

static void* mock_upstream_thread(void* arg) {
    MockUpstream* m = (MockUpstream*)arg;
    while (!m->stop) {
        struct pollfd pfd = {m->listen_fd, POLLIN, 0};
        int pr = poll(&pfd, 1, 100);
        if (pr <= 0) continue;
        int cfd = accept(m->listen_fd, NULL, NULL);
        if (cfd < 0) continue;

        StrBuf req;
        sb_init(&req);
        char buf[4096];
        const char* hdr_end = NULL;
        while (!hdr_end && req.len < 65536) {
            ssize_t n = recv(cfd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            sb_append_n(&req, buf, (size_t)n);
            for (size_t i = 0; i + 4 <= req.len; ++i) {
                if (memcmp(req.data + i, "\r\n\r\n", 4) == 0) { hdr_end = req.data + i; break; }
            }
        }
        if (hdr_end) {
            size_t hdr_len = (size_t)(hdr_end - req.data);
            long   clen    = 0;
            const char* clp = req.data;
            while (clp < hdr_end) {
                if (strncasecmp(clp, "Content-Length:", 15) == 0) {
                    clen = strtol(clp + 15, NULL, 10);
                    break;
                }
                const char* nl = memchr(clp, '\n', (size_t)(hdr_end - clp));
                clp = nl ? (nl + 1) : hdr_end;
            }
            while ((long)(req.len - (hdr_len + 4)) < clen) {
                ssize_t n = recv(cfd, buf, sizeof(buf), 0);
                if (n <= 0) break;
                sb_append_n(&req, buf, (size_t)n);
            }
            const char* body = req.data + hdr_len + 4;
            size_t      blen = req.len - (hdr_len + 4);
            ++m->call_count;

            bool is_stream = has_substr_n(body, blen, "\"stream\":true");
            if (has_substr_n(body, blen, "[Z420 REALITY & RULESET]"))   m->saw_ruleset = true;
            if (has_substr_n(body, blen, "[LOCAL DEVVAULT GROUNDING]")) m->saw_rag = true;
            if (has_substr_n(body, blen, "\"reasoning_effort\":\"auto\"") &&
                has_substr_n(body, blen, "\"think_temperature\":0.9")) {
                m->saw_stage7_keys = true;
            }
            if (has_substr_n(body, blen, "Verification error")) m->saw_repair_error = true;

            if (is_stream) {
                const char* sse =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: text/event-stream\r\n"
                    "Connection: close\r\n\r\n"
                    "data: {\"choices\":[{\"delta\":{\"content\":\"ok-sse\"}}]}\n\n"
                    "data: [DONE]\n\n";
                send_str(cfd, sse, strlen(sse));
            } else {
                StrBuf jbuf;
                sb_init(&jbuf);
                if (!m->saw_repair_error) {
                    /* Synthesize an OG-01 violation at runtime without embedding raw forbidden token literals */
                    sb_append(&jbuf,
                              "{\"id\":\"m1\",\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\","
                              "\"content\":\"```c\\n__m256 a = _mm256_");
                    sb_append(&jbuf,
                              "fmadd_ps(x, y, z);\\n```\"},\"finish_reason\":\"stop\"}]}");
                } else {
                    sb_append(&jbuf,
                              "{\"id\":\"m2\",\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\","
                              "\"content\":\"```c\\nint add_ok(int a, int b) { return a + b; }\\n```\"},"
                              "\"finish_reason\":\"stop\"}]}");
                }
                StrBuf resp;
                sb_init(&resp);
                sb_appendf(&resp,
                           "HTTP/1.1 200 OK\r\n"
                           "Content-Type: application/json\r\n"
                           "Content-Length: %zu\r\n"
                           "Connection: close\r\n\r\n",
                           jbuf.len);
                sb_append_n(&resp, jbuf.data, jbuf.len);
                send_str(cfd, resp.data, resp.len);
                sb_free(&resp);
                sb_free(&jbuf);
            }
        }
        sb_free(&req);
        close(cfd);
    }
    return NULL;
}

static void test_json_and_rewriter(void) {
    const char* raw1 =
        "{\"model\":\"qwen4\",\"temperature\":0.6,\"think_temperature\":0.9,\"reasoning_effort\":\"auto\","
        "\"messages\":[{\"role\":\"user\",\"content\":\"Hello \\\"world\\\"\"}]}";
    StrBuf out1, usr1;
    sb_init(&out1); sb_init(&usr1);
    bool st1 = true;
    CHECK(rewrite_chat_json(raw1, strlen(raw1), "[Z420 REALITY & RULESET]\nR1\n[/Z420 REALITY & RULESET]",
                            "[LOCAL DEVVAULT GROUNDING]\nG1\n[/LOCAL DEVVAULT GROUNDING]",
                            &out1, &usr1, &st1));
    CHECK(st1 == false);
    CHECK(strcmp(usr1.data, "Hello \"world\"") == 0);
    CHECK(has_substr_n(out1.data, out1.len, "\"role\":\"system\""));
    CHECK(has_substr_n(out1.data, out1.len, "[Z420 REALITY & RULESET]"));
    CHECK(has_substr_n(out1.data, out1.len, "[LOCAL DEVVAULT GROUNDING]"));
    CHECK(has_substr_n(out1.data, out1.len, "\"think_temperature\":0.9"));

    /* Array content + existing system prompt -> no duplicate ruleset */
    const char* raw2 =
        "{\"stream\":true,\"messages\":[{\"role\":\"system\",\"content\":\"Base sys\"},"
        "{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Check Z420\"}]}]}";
    StrBuf out2, usr2;
    sb_init(&out2); sb_init(&usr2);
    bool st2 = false;
    CHECK(rewrite_chat_json(raw2, strlen(raw2), "[Z420 REALITY & RULESET]\nR1",
                            "[LOCAL DEVVAULT GROUNDING]\nG2",
                            &out2, &usr2, &st2));
    CHECK(st2 == true);
    CHECK(strcmp(usr2.data, "Check Z420") == 0);
    CHECK(has_substr_n(out2.data, out2.len, "Base sys"));
    CHECK(has_substr_n(out2.data, out2.len, "{\"type\":\"text\",\"text\":\"\\n\\n[LOCAL DEVVAULT GROUNDING]\\nG2\"}"));

    sb_free(&out1); sb_free(&usr1);
    sb_free(&out2); sb_free(&usr2);
    printf("  [PASS] test_json_and_rewriter\n");
}

static void test_ruleset_and_rag_triggers(const ZProxyConfig* cfg) {
    ZRulesetCache rc;
    zruleset_cache_init(&rc);
    StrBuf blk1, blk2;
    sb_init(&blk1); sb_init(&blk2);
    int  cnt1 = 0, cnt2 = 0;
    bool hit1 = true, hit2 = false;

    zruleset_cache_get(&rc, cfg, &blk1, &cnt1, &hit1);
    CHECK(!hit1);
    CHECK(blk1.len > 100 && blk1.len <= Z420_RULESET_MAX_BYTES);
    CHECK(cnt1 >= 5);
    CHECK(has_substr_n(blk1.data, blk1.len, "[Z420 REALITY & RULESET]"));
    CHECK(has_substr_n(blk1.data, blk1.len, "OG-01"));

    zruleset_cache_get(&rc, cfg, &blk2, &cnt2, &hit2);
    CHECK(hit2);
    CHECK(blk1.len == blk2.len && memcmp(blk1.data, blk2.data, blk1.len) == 0);

    CHECK(!should_trigger_rag("Explain quicksort in Python and show time complexity.", Z_MODE_AUTO));
    CHECK(!should_trigger_rag("Hi", Z_MODE_AUTO));
    CHECK(should_trigger_rag("What power limit does Quadro P6000 use on HP Z420?", Z_MODE_AUTO));
    CHECK(should_trigger_rag("Explain quicksort in Python and show time complexity.", Z_MODE_ON));
    CHECK(!should_trigger_rag("What power limit does Quadro P6000 use on HP Z420?", Z_MODE_OFF));

    size_t rbytes = blk1.len;
    sb_free(&blk1); sb_free(&blk2);
    zruleset_cache_free(&rc);
    printf("  [PASS] test_ruleset_and_rag_triggers (rules=%d, bytes=%zu)\n", cnt1, rbytes);
}

static void test_live_devvault_rag_and_gates(const ZProxyConfig* cfg) {
    CHECK(zproxy_resolve_devvault(cfg) != NULL);

    ZRagCache rc;
    zrag_cache_init(&rc);

    /* Query that hits tech DevVault */
    ZRagOutcome o1, o2;
    zrag_outcome_init(&o1);
    zrag_outcome_init(&o2);
    const char* q = "What power limit does Quadro P6000 sm_61 use on HP Z420 with Q8_0?";
    zproxy_run_rag(&rc, cfg, q, Z_MODE_AUTO, true, false, 4, &o1);
    CHECK(o1.triggered);
    CHECK(!o1.cache_hit);
    CHECK(o1.grounding.len > 50);
    CHECK(o1.citations.len > 0);
    CHECK(has_substr_n(o1.grounding.data, o1.grounding.len, "[LOCAL DEVVAULT GROUNDING]"));

    /* Repeat hits LRU cache in < 5 ms */
    zproxy_run_rag(&rc, cfg, q, Z_MODE_AUTO, true, false, 4, &o2);
    CHECK(o2.triggered);
    CHECK(o2.cache_hit);
    CHECK(strcmp(o1.grounding.data, o2.grounding.data) == 0);
    CHECK(o2.latency_ms < 5.0);

    printf("  [PASS] test_live_devvault_rag (cold=%.1f ms, lru=%.3f ms, cites=%s)\n",
           o1.latency_ms, o2.latency_ms, o1.citations.data);
    zrag_outcome_free(&o1);
    zrag_outcome_free(&o2);
    zrag_cache_free(&rc);

    /* Gate test 1: Clean C passes both Ontology & Syntax gates */
    const char* resp_ok =
        "{\"choices\":[{\"message\":{\"content\":"
        "\"Here is C:\\n```c\\nint add_z420(int a, int b) { return a + b; }\\n```\"}}]}";
    ZGateOutcome g_ok;
    zgate_outcome_init(&g_ok);
    evaluate_response_gates(cfg, "orchestrator", true, true, resp_ok, strlen(resp_ok), &g_ok);
    CHECK(strcmp(g_ok.ontology_status, "pass") == 0);
    CHECK(strcmp(g_ok.syntax_status, "pass") == 0);
    zgate_outcome_free(&g_ok);

    /* Gate test 2: Banned AVX2 intrinsic built at runtime triggers OG-01 deny */
    StrBuf resp_avx2;
    sb_init(&resp_avx2);
    sb_append(&resp_avx2,
              "{\"choices\":[{\"message\":{\"content\":\"```cpp\\n__m256 f(__m256 a, __m256 b, __m256 c) "
              "{ return _mm256_");
    sb_append(&resp_avx2, "fmadd_ps(a, b, c); }\\n```\"}}]}");
    ZGateOutcome g_bad_ont;
    zgate_outcome_init(&g_bad_ont);
    evaluate_response_gates(cfg, "orchestrator", true, false, resp_avx2.data, resp_avx2.len, &g_bad_ont);
    CHECK(strcmp(g_bad_ont.ontology_status, "deny") == 0);
    CHECK(has_substr_n(g_bad_ont.first_error.data, g_bad_ont.first_error.len, "OG-01"));
    zgate_outcome_free(&g_bad_ont);
    sb_free(&resp_avx2);

    /* Gate test 3: Broken Python triggers static syntax failure */
    const char* resp_bad_py =
        "{\"choices\":[{\"message\":{\"content\":\"```python\\ndef broken(:\\n    return 1\\n```\"}}]}";
    ZGateOutcome g_bad_syn;
    zgate_outcome_init(&g_bad_syn);
    evaluate_response_gates(cfg, "orchestrator", true, true, resp_bad_py, strlen(resp_bad_py), &g_bad_syn);
    CHECK(strcmp(g_bad_syn.syntax_status, "fail") == 0);
    CHECK(has_substr_n(g_bad_syn.first_error.data, g_bad_syn.first_error.len, "SyntaxError"));
    zgate_outcome_free(&g_bad_syn);

    printf("  [PASS] test_live_devvault_ontology_and_syntax_gates\n");
}

static void http_call(int port, const char* req_str, StrBuf* out_raw) {
    int fd = connect_loopback(port);
    CHECK(fd >= 0);
    CHECK(send_str(fd, req_str, strlen(req_str)) == 0);
    char buf[4096];
    for (;;) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        sb_append_n(out_raw, buf, (size_t)n);
    }
    close(fd);
}

static void test_http_loopback_end_to_end(void) {
    int mfd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(mfd >= 0);
    int opt = 1;
    setsockopt(mfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in maddr;
    memset(&maddr, 0, sizeof(maddr));
    maddr.sin_family = AF_INET;
    maddr.sin_port   = 0;
    inet_pton(AF_INET, "127.0.0.1", &maddr.sin_addr);
    CHECK(bind(mfd, (struct sockaddr*)&maddr, sizeof(maddr)) == 0);
    CHECK(listen(mfd, 16) == 0);
    socklen_t mlen = sizeof(maddr);
    CHECK(getsockname(mfd, (struct sockaddr*)&maddr, &mlen) == 0);
    int mock_port = (int)ntohs(maddr.sin_port);

    MockUpstream mock = {mfd, mock_port, 0, 0, false, false, false, false};
    pthread_t mtid;
    CHECK(pthread_create(&mtid, NULL, mock_upstream_thread, &mock) == 0);

    int proxy_port = 18098;
    char mport_s[16], pport_s[16];
    snprintf(mport_s, sizeof(mport_s), "%d", mock_port);
    snprintf(pport_s, sizeof(pport_s), "%d", proxy_port);

    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDOUT_FILENO); close(devnull); }
        const char* argv[] = {
            "./bin/z420_devvault_proxy",
            "--port", pport_s,
            "--upstream-port", mport_s,
            NULL
        };
        execv(argv[0], (char* const*)argv);
        _exit(127);
    }

    /* Wait up to 3s for proxy /health */
    bool ready = false;
    for (int i = 0; i < 60; ++i) {
        StrBuf hr;
        sb_init(&hr);
        int cfd = connect_loopback(proxy_port);
        if (cfd >= 0) {
            const char* get_h = "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
            send_str(cfd, get_h, strlen(get_h));
            char b[1024];
            ssize_t n;
            while ((n = recv(cfd, b, sizeof(b), 0)) > 0) sb_append_n(&hr, b, (size_t)n);
            close(cfd);
            if (has_substr_n(hr.data, hr.len, "\"status\":\"ok\"") &&
                has_substr_n(hr.data, hr.len, "\"role\":\"day-to-day\"")) {
                ready = true;
            }
        }
        sb_free(&hr);
        if (ready) break;
        struct timespec ts = {0, 50000000L};
        nanosleep(&ts, NULL);
    }
    CHECK(ready);

    /* 1. Streaming SSE pass-through */
    const char* sse_body =
        "{\"model\":\"qwen4\",\"stream\":true,\"messages\":[{\"role\":\"user\",\"content\":\"Hi\"}]}";
    StrBuf sse_req, sse_resp;
    sb_init(&sse_req); sb_init(&sse_resp);
    sb_appendf(&sse_req,
               "POST /v1/chat/completions HTTP/1.1\r\n"
               "Host: 127.0.0.1\r\nContent-Type: application/json\r\n"
               "Content-Length: %zu\r\nConnection: close\r\n\r\n%s",
               strlen(sse_body), sse_body);
    http_call(proxy_port, sse_req.data, &sse_resp);
    CHECK(has_substr_n(sse_resp.data, sse_resp.len, "X-DevVault-Rules: on"));
    CHECK(has_substr_n(sse_resp.data, sse_resp.len, "X-DevVault-Ontology: skipped-stream"));
    CHECK(has_substr_n(sse_resp.data, sse_resp.len, "ok-sse"));
    sb_free(&sse_req); sb_free(&sse_resp);

    /* 2. Non-streaming RAG + ruleset + OG-01 violation -> 1-round repair */
    const char* chat_body =
        "{\"model\":\"qwen4\",\"stream\":false,\"temperature\":0.6,\"think_temperature\":0.9,"
        "\"reasoning_effort\":\"auto\","
        "\"messages\":[{\"role\":\"user\",\"content\":\"Write a Quadro P6000 sm_61 C kernel for HP Z420.\"}]}";
    StrBuf chat_req, chat_resp;
    sb_init(&chat_req); sb_init(&chat_resp);
    sb_appendf(&chat_req,
               "POST /v1/chat/completions HTTP/1.1\r\n"
               "Host: 127.0.0.1\r\nContent-Type: application/json\r\n"
               "Content-Length: %zu\r\nConnection: close\r\n\r\n%s",
               strlen(chat_body), chat_body);
    http_call(proxy_port, chat_req.data, &chat_resp);
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "HTTP/1.1 200 OK"));
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "X-DevVault-Rules: on"));
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "X-DevVault-Rag: hit"));
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "X-DevVault-Ontology: pass"));
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "X-DevVault-Syntax: pass"));
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "X-DevVault-Repaired: true"));
    CHECK(has_substr_n(chat_resp.data, chat_resp.len, "add_ok"));
    CHECK(mock.call_count == 3);
    CHECK(mock.saw_ruleset);
    CHECK(mock.saw_rag);
    CHECK(mock.saw_stage7_keys);
    CHECK(mock.saw_repair_error);

    sb_free(&chat_req); sb_free(&chat_resp);

    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    mock.stop = 1;
    pthread_join(mtid, NULL);
    close(mfd);
    printf("  [PASS] test_http_loopback_end_to_end (/health, SSE, RAG+rules, OG-01 1-round repair)\n");
}

int main(void) {
    ZProxyConfig cfg;
    zproxy_config_init(&cfg);
    printf("=== Z420 Pure C11 DevVault v3.3 Proxy Test Suite ===\n");
    test_json_and_rewriter();
    test_ruleset_and_rag_triggers(&cfg);
    test_live_devvault_rag_and_gates(&cfg);
    test_http_loopback_end_to_end();
    printf("=== ALL PURE C11 PROXY TESTS PASSED ===\n");
    return 0;
}
