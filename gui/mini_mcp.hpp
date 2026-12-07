#pragma once
// mini_mcp.hpp — Zero-dependency C++17 native stdio JSON-RPC 2.0 MCP client.
// Compiles cleanly under -std=c++17 -Wall -Wextra -Werror with Ivy Bridge ISA flags.

#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sstream>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

#include "mini_json.hpp"

namespace mmcp {

struct McpCallResult {
    bool ok = false;
    std::string text;
    std::string error;
};

inline McpCallResult call_stdio_tool(
    const std::vector<std::string>& argv,
    const std::string& tool_name,
    const std::string& args_json_obj,
    const std::vector<std::pair<std::string, std::string>>& env_overrides = {},
    int timeout_ms = 6000,
    size_t max_bytes = 32768
) {
    McpCallResult res;
    if (argv.empty() || access(argv[0].c_str(), X_OK) != 0) {
        res.error = "[Error: MCP server binary missing or not executable]";
        return res;
    }

    int in_pipe[2];
    int out_pipe[2];
    if (pipe(in_pipe) != 0) {
        res.error = "[Error: pipe() failed for MCP stdin]";
        return res;
    }
    if (pipe(out_pipe) != 0) {
        close(in_pipe[0]);
        close(in_pipe[1]);
        res.error = "[Error: pipe() failed for MCP stdout]";
        return res;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(in_pipe[0]);
        close(in_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        res.error = "[Error: fork() failed for MCP server]";
        return res;
    }

    if (pid == 0) {
        close(in_pipe[1]);
        close(out_pipe[0]);
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        close(in_pipe[0]);
        close(out_pipe[1]);

        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }

        setenv("OMP_NUM_THREADS", "2", 1);
        setenv("GGML_NUM_THREADS", "2", 1);
        for (const auto& kv : env_overrides) {
            setenv(kv.first.c_str(), kv.second.c_str(), 1);
        }

        std::vector<char*> c_args;
        c_args.reserve(argv.size() + 1);
        for (const auto& s : argv) {
            c_args.push_back(const_cast<char*>(s.c_str()));
        }
        c_args.push_back(nullptr);
        execv(c_args[0], c_args.data());
        _exit(127);
    }

    close(in_pipe[0]);
    close(out_pipe[1]);

    std::string trimmed_args = args_json_obj.empty() ? "{}" : args_json_obj;
    std::ostringstream reqs;
    reqs << "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
            "\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},"
            "\"clientInfo\":{\"name\":\"ornith-note\",\"version\":\"1.0\"}}}\n"
         << "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
         << "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\","
            "\"params\":{\"name\":\"" << mjson::escape_string(tool_name)
         << "\",\"arguments\":" << trimmed_args << "}}\n";
    std::string payload = reqs.str();

    size_t sent = 0;
    while (sent < payload.size()) {
        ssize_t w = write(in_pipe[1], payload.data() + sent, payload.size() - sent);
        if (w <= 0) break;
        sent += static_cast<size_t>(w);
    }
    close(in_pipe[1]);

    int flags = fcntl(out_pipe[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(out_pipe[0], F_SETFL, flags | O_NONBLOCK);
    }

    std::string out;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    char buf[2048];
    bool timed_out = false;
    bool got_id2 = false;

    while (out.size() < max_bytes) {
        auto now = std::chrono::steady_clock::now();
        int rem_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        if (rem_ms <= 0) {
            timed_out = true;
            break;
        }
        struct pollfd pfd{};
        pfd.fd = out_pipe[0];
        pfd.events = POLLIN;
        int pr = poll(&pfd, 1, rem_ms);
        if (pr < 0) break;
        if (pr == 0) {
            timed_out = true;
            break;
        }
        if (pfd.revents & (POLLIN | POLLHUP)) {
            ssize_t n = read(out_pipe[0], buf, sizeof(buf));
            if (n > 0) {
                size_t take = std::min(static_cast<size_t>(n), max_bytes - out.size());
                out.append(buf, take);
                if (out.find("\"id\":2") != std::string::npos &&
                    out.find('\n', out.find("\"id\":2")) != std::string::npos) {
                    got_id2 = true;
                }
            } else if (n == 0) {
                break;
            }
        }
        if (got_id2) break;
    }

    if (timed_out) {
        kill(pid, SIGKILL);
    }
    close(out_pipe[0]);
    waitpid(pid, nullptr, 0);

    if (out.empty()) {
        res.error = timed_out
            ? "[Error: MCP server timed out without response]"
            : "[Error: MCP server closed stdout with no output]";
        return res;
    }

    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        mjson::Value obj;
        if (!mjson::parse(line, obj) || !obj.is_object()) continue;
        const mjson::Value* idv = obj.get("id");
        if (!idv || !idv->is_number() || idv->as_int(-1) != 2) continue;

        if (const mjson::Value* err = obj.get("error")) {
            std::string msg = "MCP error";
            if (const mjson::Value* m = err->get("message")) {
                if (m->is_string()) msg = m->str_val;
            }
            res.ok = false;
            res.error = "[MCP Error: " + msg + "]";
            return res;
        }

        if (const mjson::Value* result = obj.get("result")) {
            bool is_err = false;
            if (const mjson::Value* ie = result->get("isError")) {
                is_err = ie->as_bool(false);
            }
            std::string combined;
            if (const mjson::Value* content = result->get("content")) {
                if (content->is_array()) {
                    for (const auto& item : content->arr_val) {
                        if (const mjson::Value* t = item.get("text")) {
                            if (t->is_string() && !t->str_val.empty()) {
                                if (!combined.empty()) combined += "\n";
                                combined += t->str_val;
                            }
                        }
                    }
                }
            }
            if (is_err) {
                res.ok = false;
                res.error = combined.empty() ? "[MCP tool returned isError=true]" : combined;
            } else {
                res.ok = true;
                res.text = combined;
            }
            return res;
        }
    }

    res.error = timed_out
        ? "[Error: MCP server timed out waiting for tool response]"
        : "[Error: MCP response missing id=2 result]";
    return res;
}

} // namespace mmcp
