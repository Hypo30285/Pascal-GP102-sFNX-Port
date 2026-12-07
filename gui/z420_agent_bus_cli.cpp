// z420_agent_bus_cli.cpp — Native C++17 CLI Companion for the Z420 Agent Harness Bus
// Inspect, send, tail, clear, and stress-test inter-agent messages between Qwen4, Bob, and shell harnesses.
// Compiled with: g++ -std=c++17 -O3 -s -Wall -Wextra -Werror -march=ivybridge -mtune=ivybridge -mavx -msse4.2 -mf16c -mno-avx2 -mno-fma

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <unordered_set>
#include <vector>

#include "z420_agent_bus.hpp"

static bool probe_local_port(int port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return false;
    struct timeval tv{0, 350000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    bool ok = (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0);
    close(sock);
    return ok;
}

static void print_usage(const char* argv0) {
    std::printf(
        "Usage: %s <command> [options]\n"
        "  status                               Show peer GUIs, local ports (:8098/:8099/:8080), and bus count\n"
        "  list [--limit N] [--json]            Print recent Harness Bus messages (default 20)\n"
        "  send --from ID --to ID [opts] MSG    Append a structured envelope to bus.jsonl\n"
        "       [--kind chat|task|reply|handoff] [--thread TID] [--reply-to ID] [--hop N] [--max-hops N] [--model M]\n"
        "  tail                                 Stream new Harness Bus envelopes live (O(1) stat poll)\n"
        "  clear                                Truncate bus.jsonl cleanly\n"
        "  self-test                            Run concurrent flock, hop-guard, presence & cursor tests\n",
        argv0);
}

static int run_self_test() {
    int passed = 0;
    int failed = 0;
    auto check = [&](const char* name, bool ok) {
        if (ok) {
            ++passed;
            std::printf("[PASS] %s\n", name);
        } else {
            ++failed;
            std::printf("[FAIL] %s\n", name);
        }
    };

    char tmpl[] = "/tmp/z420_bus_test_XXXXXX";
    char* tmpdir = mkdtemp(tmpl);
    if (!tmpdir) {
        std::printf("[FAIL] mkdtemp failed\n");
        return 1;
    }
    std::string dir(tmpdir);

    // 1. Basic append + read + JSON escaping
    {
        zbus::BusMessage m;
        m.from = "Qwen4";
        m.to = "Bob";
        m.kind = "task";
        m.hop = 0;
        m.max_hops = 4;
        m.sender_model = "Qwen4-35B-A3B (:8098)";
        m.body = "Line 1 with \"quotes\" and \\backslash\\\nLine 2: check -mno-avx2";
        bool ok = zbus::append_message(m, dir);
        auto all = zbus::read_all_messages(10, dir);
        check("append + escape + parse roundtrip",
              ok && all.size() == 1 && all[0].seq == 1 &&
              all[0].from == "qwen4" && all[0].to == "bob" &&
              all[0].body == m.body && !all[0].thread_id.empty());
    }

    // 2. O(1) cursor polling + reset detection
    {
        zbus::BusCursor cur;
        std::vector<zbus::BusMessage> batch;
        bool reset = false;
        bool ch1 = zbus::poll_new_messages(cur, batch, reset, dir);
        check("cursor initial read", ch1 && batch.size() == 1 && batch[0].seq == 1);

        bool ch2 = zbus::poll_new_messages(cur, batch, reset, dir);
        check("cursor O(1) unchanged fast path", !ch2 && batch.empty());

        zbus::BusMessage m2;
        m2.from = "bob";
        m2.to = "qwen4";
        m2.kind = "reply";
        m2.hop = 1;
        m2.max_hops = 4;
        m2.body = "Verified zero AVX2 instructions.";
        zbus::append_message(m2, dir);

        bool ch3 = zbus::poll_new_messages(cur, batch, reset, dir);
        check("cursor delta read seq=2", ch3 && !reset && batch.size() == 1 && batch[0].seq == 2);

        zbus::clear_bus(dir);
        bool ch4 = zbus::poll_new_messages(cur, batch, reset, dir);
        check("cursor detects bus clear/truncate", ch4 && reset && batch.empty());
    }

    // 3. Hop-budget loop prevention
    {
        zbus::BusMessage m;
        m.from = "qwen4";
        m.to = "bob";
        m.kind = "task";
        m.hop = 3;
        m.max_hops = 4;
        check("auto-reply allowed below max_hops (3 < 4)", zbus::should_auto_reply(m, "bob", true));
        check("auto-reply blocked when disabled", !zbus::should_auto_reply(m, "bob", false));
        check("auto-reply blocked for self", !zbus::should_auto_reply(m, "qwen4", true));
        m.hop = 4;
        check("auto-reply blocked at max_hops (4 >= 4)", !zbus::should_auto_reply(m, "bob", true));
        m.hop = 0;
        m.to = "all";
        check("auto-reply allowed for broadcast @all", zbus::should_auto_reply(m, "bob", true));
        m.kind = "system";
        check("auto-reply blocked for system notice", !zbus::should_auto_reply(m, "bob", true));
    }

    // 4. Atomic presence heartbeat + PID liveness
    {
        zbus::PeerPresence p;
        p.agent_id = "qwen4";
        p.display_name = "Qwen4-35B Z420";
        p.gui_pid = static_cast<int>(getpid());
        p.llm_port = 8098;
        p.llm_status = "ready";
        p.model = "Qwen4-35B-A3B-Q8_0";
        p.auto_reply = true;
        bool w = zbus::write_presence(p, dir);
        zbus::PeerPresence read_p;
        bool r = zbus::read_presence("qwen4", read_p, dir);
        check("presence atomic write + alive PID check",
              w && r && read_p.gui_alive && read_p.llm_port == 8098 && read_p.auto_reply);
        zbus::remove_presence("qwen4", dir);
    }

    // 5. Concurrent multi-thread flock append stress test (4 threads x 25 = 100 msgs)
    {
        zbus::clear_bus(dir);
        std::atomic<int> failures{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&, t]() {
                for (int i = 0; i < 25; ++i) {
                    zbus::BusMessage m;
                    m.from = (t % 2 == 0) ? "qwen4" : "bob";
                    m.to = (t % 2 == 0) ? "bob" : "qwen4";
                    m.kind = "chat";
                    m.body = "thread_" + std::to_string(t) + "_msg_" + std::to_string(i);
                    if (!zbus::append_message(m, dir)) {
                        failures.fetch_add(1);
                    }
                }
            });
        }
        for (auto& th : threads) th.join();
        auto all = zbus::read_all_messages(500, dir);
        std::unordered_set<int64_t> seqs;
        for (const auto& m : all) seqs.insert(m.seq);
        check("concurrent flock 4x25=100 unique seqs zero corruption",
              failures.load() == 0 && all.size() == 100 && seqs.size() == 100 &&
              all.front().seq == 1 && all.back().seq == 100);
    }

    // Cleanup temp directory
    unlink((dir + "/bus.jsonl").c_str());
    unlink((dir + "/bus.jsonl.lock").c_str());
    rmdir((dir + "/agents").c_str());
    rmdir(dir.c_str());

    std::printf("z420-agent-bus self-test: %d passed, %d failed\n", passed, failed);
    return (failed == 0) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }
    std::string cmd = argv[1];
    if (cmd == "-h" || cmd == "--help") {
        print_usage(argv[0]);
        return 0;
    }
    if (cmd == "self-test") {
        return run_self_test();
    }
    if (cmd == "clear") {
        bool ok = zbus::clear_bus();
        std::printf("%s\n", ok ? "Bus cleared." : "Failed to clear bus.");
        return ok ? 0 : 1;
    }
    if (cmd == "status") {
        auto msgs = zbus::read_all_messages(0);
        auto peers = zbus::list_presences();
        std::printf("Z420 Agent Harness Bus: %s\n", zbus::bus_file_path().c_str());
        std::printf("Messages on bus       : %zu\n", msgs.size());
        std::printf("Local LLM endpoints   : :8098(Day-to-Day)=%s  :8099(Race)=%s  :8080(Bob)=%s\n",
                    probe_local_port(8098) ? "ONLINE" : "offline",
                    probe_local_port(8099) ? "ONLINE" : "offline",
                    probe_local_port(8080) ? "ONLINE" : "offline");
        std::printf("Registered GUI peers  : %zu\n", peers.size());
        for (const auto& p : peers) {
            std::printf("  - %-10s | GUI=%-6s (pid %d) | port=:%d (%s) | auto_reply=%s | %s\n",
                        p.agent_id.c_str(), p.gui_alive ? "OPEN" : "closed", p.gui_pid,
                        p.llm_port, p.llm_status.c_str(),
                        p.auto_reply ? "ON" : "off", p.model.c_str());
        }
        return 0;
    }
    if (cmd == "list") {
        size_t limit = 20;
        bool as_json = false;
        for (int i = 2; i < argc; ++i) {
            if (std::strcmp(argv[i], "--json") == 0) {
                as_json = true;
            } else if (std::strcmp(argv[i], "--limit") == 0 && i + 1 < argc) {
                limit = static_cast<size_t>(std::max(1, std::atoi(argv[++i])));
            }
        }
        auto msgs = zbus::read_all_messages(limit);
        if (msgs.empty() && !as_json) {
            std::printf("(No messages on bus)\n");
            return 0;
        }
        for (const auto& m : msgs) {
            if (as_json) {
                std::printf("%s\n", zbus::serialize_message(m).c_str());
            } else {
                std::printf("%s\n------------------------------------------------------------\n",
                            zbus::format_message_brief(m).c_str());
            }
        }
        return 0;
    }
    if (cmd == "send") {
        zbus::BusMessage m;
        m.from = "cli";
        m.to = "qwen4";
        m.kind = "chat";
        m.max_hops = 4;
        std::string body;
        for (int i = 2; i < argc; ++i) {
            if (std::strcmp(argv[i], "--from") == 0 && i + 1 < argc) m.from = argv[++i];
            else if (std::strcmp(argv[i], "--to") == 0 && i + 1 < argc) m.to = argv[++i];
            else if (std::strcmp(argv[i], "--kind") == 0 && i + 1 < argc) m.kind = argv[++i];
            else if (std::strcmp(argv[i], "--thread") == 0 && i + 1 < argc) m.thread_id = argv[++i];
            else if (std::strcmp(argv[i], "--reply-to") == 0 && i + 1 < argc) m.reply_to = argv[++i];
            else if (std::strcmp(argv[i], "--hop") == 0 && i + 1 < argc) m.hop = std::atoi(argv[++i]);
            else if (std::strcmp(argv[i], "--max-hops") == 0 && i + 1 < argc) m.max_hops = std::atoi(argv[++i]);
            else if (std::strcmp(argv[i], "--model") == 0 && i + 1 < argc) m.sender_model = argv[++i];
            else {
                if (!body.empty()) body += " ";
                body += argv[i];
            }
        }
        if (body.empty()) {
            std::fprintf(stderr, "Error: message body is required.\n");
            return 2;
        }
        m.body = body;
        if (!zbus::append_message(m)) {
            std::fprintf(stderr, "Error: failed to append to Harness Bus.\n");
            return 1;
        }
        std::printf("Sent %s (seq=%lld, %s -> %s, kind=%s, hop=%d/%d)\n",
                    m.id.c_str(), static_cast<long long>(m.seq),
                    m.from.c_str(), m.to.c_str(), m.kind.c_str(), m.hop, m.max_hops);
        return 0;
    }
    if (cmd == "tail") {
        zbus::BusCursor cur;
        std::vector<zbus::BusMessage> batch;
        bool reset = false;
        zbus::poll_new_messages(cur, batch, reset);
        for (const auto& m : batch) {
            std::printf("%s\n------------------------------------------------------------\n",
                        zbus::format_message_brief(m).c_str());
        }
        std::fflush(stdout);
        for (;;) {
            if (zbus::poll_new_messages(cur, batch, reset)) {
                if (reset) std::printf("[Bus cleared/reset]\n");
                for (const auto& m : batch) {
                    std::printf("%s\n------------------------------------------------------------\n",
                                zbus::format_message_brief(m).c_str());
                }
                std::fflush(stdout);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }

    print_usage(argv[0]);
    return 1;
}
