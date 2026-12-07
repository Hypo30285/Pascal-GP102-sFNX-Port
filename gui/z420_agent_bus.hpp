#pragma once
// z420_agent_bus.hpp — Shared Native C++17 Local Harness Message Bus for HP Z420 Agents
// Connects Qwen4-35B (qwen4-note :8098/:8099), Bob (ornith-note :8080), and CLI/Harness workers.
//
// Design invariants:
// - Uses a dedicated sidecar lock file (bus.jsonl.lock) with POSIX flock() scoped ONLY to brief
//   atomic file I/O (NEVER nested, NEVER held across network, LLM, or UI operations — Mistake #24).
// - Uses O(1) stat(mtime, size) checks so idle GUI polling costs virtually zero CPU.
// - Enforces hop/max_hops loop prevention so autonomous agent-to-agent auto-reply cannot loop forever.
// - Compiles cleanly under -std=c++17 -Wall -Wextra -Werror with Ivy Bridge ISA flags.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fstream>
#include <signal.h>
#include <sstream>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

#include "mini_json.hpp"

namespace zbus {

inline std::string default_bus_dir() {
    if (const char* env_dir = std::getenv("Z420_AGENT_BUS_DIR")) {
        if (env_dir[0] != '\0') return std::string(env_dir);
    }
    const char* home = std::getenv("HOME");
    std::string base = (home && home[0]) ? std::string(home) : "/home/tom";
    return base + "/.local/share/z420_agent_bus";
}

inline std::string bus_file_path(const std::string& dir = "") {
    std::string d = dir.empty() ? default_bus_dir() : dir;
    return d + "/bus.jsonl";
}

inline std::string bus_lock_path(const std::string& dir = "") {
    std::string d = dir.empty() ? default_bus_dir() : dir;
    return d + "/bus.jsonl.lock";
}

inline std::string agents_dir_path(const std::string& dir = "") {
    std::string d = dir.empty() ? default_bus_dir() : dir;
    return d + "/agents";
}

inline bool ensure_bus_dirs(const std::string& dir = "") {
    std::string d = dir.empty() ? default_bus_dir() : dir;
    // Create parent ~/.local/share if needed (best-effort)
    size_t slash = d.find('/', 1);
    while (slash != std::string::npos) {
        std::string sub = d.substr(0, slash);
        mkdir(sub.c_str(), 0755);
        slash = d.find('/', slash + 1);
    }
    if (mkdir(d.c_str(), 0755) != 0 && errno != EEXIST) return false;
    std::string ad = d + "/agents";
    if (mkdir(ad.c_str(), 0755) != 0 && errno != EEXIST) return false;
    return true;
}

inline int64_t now_epoch_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

inline int64_t now_epoch_s() {
    return now_epoch_ms() / 1000;
}

inline std::string format_timestamp_hms() {
    std::time_t now = std::time(nullptr);
    struct tm tm_now{};
    localtime_r(&now, &tm_now);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_now);
    return buf;
}

inline std::string sanitize_agent_id(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        }
    }
    if (out.empty()) out = "unknown";
    if (out.size() > 32) out.resize(32);
    return out;
}

// Scoped POSIX flock() guard on sidecar lock file.
// NEVER nest BusFileLock on the same path within one thread (Mistake #24).
class BusFileLock {
public:
    BusFileLock(const std::string& lock_path, bool exclusive) : fd_(-1), locked_(false) {
        fd_ = open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
        if (fd_ < 0) return;
        int op = exclusive ? LOCK_EX : LOCK_SH;
        while (flock(fd_, op) != 0) {
            if (errno != EINTR) {
                close(fd_);
                fd_ = -1;
                return;
            }
        }
        locked_ = true;
    }

    ~BusFileLock() {
        if (fd_ >= 0) {
            if (locked_) flock(fd_, LOCK_UN);
            close(fd_);
        }
    }

    BusFileLock(const BusFileLock&) = delete;
    BusFileLock& operator=(const BusFileLock&) = delete;

    bool ok() const { return locked_; }

private:
    int fd_;
    bool locked_;
};

struct BusMessage {
    std::string id;
    int64_t seq = 0;
    std::string ts;
    int64_t epoch_ms = 0;
    std::string from;
    std::string to;
    std::string kind = "chat"; // chat | task | reply | handoff | system
    std::string thread_id;
    std::string reply_to;
    int hop = 0;
    int max_hops = 4;
    std::string sender_model;
    std::string body;
};

struct PeerPresence {
    std::string agent_id;
    std::string display_name;
    int gui_pid = 0;
    int llm_port = 0;
    std::string llm_status; // ready | loading | down
    std::string model;
    bool auto_reply = false;
    int64_t epoch_s = 0;
    bool gui_alive = false;
};

struct BusCursor {
    time_t last_mtime = 0;
    off_t last_size = -1;
    size_t byte_offset = 0;
    int64_t last_seq = 0;
};

inline std::string serialize_message(const BusMessage& m) {
    std::ostringstream os;
    os << "{\"id\":\"" << mjson::escape_string(m.id)
       << "\",\"seq\":" << m.seq
       << ",\"ts\":\"" << mjson::escape_string(m.ts)
       << "\",\"epoch_ms\":" << m.epoch_ms
       << ",\"from\":\"" << mjson::escape_string(m.from)
       << "\",\"to\":\"" << mjson::escape_string(m.to)
       << "\",\"kind\":\"" << mjson::escape_string(m.kind)
       << "\",\"thread_id\":\"" << mjson::escape_string(m.thread_id)
       << "\",\"reply_to\":\"" << mjson::escape_string(m.reply_to)
       << "\",\"hop\":" << m.hop
       << ",\"max_hops\":" << m.max_hops
       << ",\"sender_model\":\"" << mjson::escape_string(m.sender_model)
       << "\",\"body\":\"" << mjson::escape_string(m.body) << "\"}";
    return os.str();
}

inline bool parse_message_line(const std::string& line, BusMessage& out) {
    if (line.empty()) return false;
    mjson::Value root;
    if (!mjson::parse(line, root) || !root.is_object()) return false;
    out = BusMessage{};
    if (const auto* v = root.get("id"))           out.id = v->as_string();
    if (const auto* v = root.get("seq"))          out.seq = static_cast<int64_t>(v->as_int(0));
    if (const auto* v = root.get("ts"))           out.ts = v->as_string();
    if (const auto* v = root.get("epoch_ms"))     out.epoch_ms = static_cast<int64_t>(v->as_int(0));
    if (const auto* v = root.get("from"))         out.from = v->as_string();
    if (const auto* v = root.get("to"))           out.to = v->as_string();
    if (const auto* v = root.get("kind"))         out.kind = v->as_string("chat");
    if (const auto* v = root.get("thread_id"))    out.thread_id = v->as_string();
    if (const auto* v = root.get("reply_to"))     out.reply_to = v->as_string();
    if (const auto* v = root.get("hop"))          out.hop = static_cast<int>(v->as_int(0));
    if (const auto* v = root.get("max_hops"))     out.max_hops = static_cast<int>(v->as_int(4));
    if (const auto* v = root.get("sender_model")) out.sender_model = v->as_string();
    if (const auto* v = root.get("body"))         out.body = v->as_string();
    return !out.id.empty() && !out.from.empty() && !out.to.empty();
}

// Compute the highest seq currently in bus.jsonl (caller MUST hold lock).
inline int64_t read_last_seq_unlocked(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.good()) return 0;
    in.seekg(0, std::ios::end);
    std::streamoff sz = in.tellg();
    if (sz <= 0) return 0;
    // Read tail chunk (up to 64 KiB) to find last valid JSONL message quickly
    std::streamoff back = std::min<std::streamoff>(sz, 65536);
    in.seekg(sz - back, std::ios::beg);
    std::string chunk(static_cast<size_t>(back), '\0');
    in.read(&chunk[0], back);
    int64_t max_seq = 0;
    size_t pos = 0;
    while (pos < chunk.size()) {
        size_t nl = chunk.find('\n', pos);
        std::string line = (nl == std::string::npos) ? chunk.substr(pos) : chunk.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        BusMessage m;
        if (parse_message_line(line, m) && m.seq > max_seq) {
            max_seq = m.seq;
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return max_seq;
}

inline bool append_message(BusMessage& msg, const std::string& dir = "") {
    if (!ensure_bus_dirs(dir)) return false;

    msg.from = sanitize_agent_id(msg.from);
    msg.to = sanitize_agent_id(msg.to);
    if (msg.kind.empty()) msg.kind = "chat";
    if (msg.max_hops < 1) msg.max_hops = 1;
    if (msg.max_hops > 8) msg.max_hops = 8;
    if (msg.hop < 0) msg.hop = 0;
    if (msg.body.size() > 32768) {
        msg.body.resize(32768);
        msg.body += "\n...[truncated at 32 KiB]";
    }

    const std::string path = bus_file_path(dir);
    const std::string lockp = bus_lock_path(dir);

    {
        BusFileLock lk(lockp, true);
        if (!lk.ok()) return false;

        int64_t next_seq = read_last_seq_unlocked(path) + 1;
        int64_t ems = now_epoch_ms();
        msg.seq = next_seq;
        msg.epoch_ms = ems;
        if (msg.ts.empty()) msg.ts = format_timestamp_hms();
        if (msg.id.empty()) {
            char ibuf[64];
            std::snprintf(ibuf, sizeof(ibuf), "msg_%lld_%04lld",
                          static_cast<long long>(ems), static_cast<long long>(next_seq));
            msg.id = ibuf;
        }
        if (msg.thread_id.empty()) {
            char tbuf[64];
            std::snprintf(tbuf, sizeof(tbuf), "thr_%lld_%04lld",
                          static_cast<long long>(ems), static_cast<long long>(next_seq));
            msg.thread_id = tbuf;
        }

        std::string line = serialize_message(msg) + "\n";
        int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0644);
        if (fd < 0) return false;
        size_t written = 0;
        while (written < line.size()) {
            ssize_t w = write(fd, line.data() + written, line.size() - written);
            if (w < 0) {
                if (errno == EINTR) continue;
                close(fd);
                return false;
            }
            written += static_cast<size_t>(w);
        }
        close(fd);
    }
    return true;
}

inline std::vector<BusMessage> read_all_messages(size_t max_tail = 200, const std::string& dir = "") {
    std::vector<BusMessage> out;
    if (!ensure_bus_dirs(dir)) return out;
    const std::string path = bus_file_path(dir);
    const std::string lockp = bus_lock_path(dir);

    {
        BusFileLock lk(lockp, false);
        if (!lk.ok()) return out;
        std::ifstream in(path);
        if (!in.good()) return out;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            BusMessage m;
            if (parse_message_line(line, m)) {
                out.push_back(std::move(m));
            }
        }
    }
    if (max_tail > 0 && out.size() > max_tail) {
        out.erase(out.begin(), out.end() - static_cast<ptrdiff_t>(max_tail));
    }
    return out;
}

// O(1) stat-checked delta reader: returns true if new messages arrived or bus was truncated/cleared.
inline bool poll_new_messages(
    BusCursor& cursor,
    std::vector<BusMessage>& out_new,
    bool& was_reset,
    const std::string& dir = ""
) {
    out_new.clear();
    was_reset = false;
    const std::string path = bus_file_path(dir);
    struct stat st{};
    if (stat(path.c_str(), &st) != 0) {
        if (cursor.last_size > 0) {
            cursor.last_mtime = 0;
            cursor.last_size = 0;
            cursor.byte_offset = 0;
            cursor.last_seq = 0;
            was_reset = true;
            return true;
        }
        return false;
    }

    if (st.st_mtime == cursor.last_mtime && st.st_size == cursor.last_size) {
        return false; // O(1) fast path: nothing changed
    }

    if (st.st_size < static_cast<off_t>(cursor.byte_offset)) {
        cursor.byte_offset = 0;
        cursor.last_seq = 0;
        was_reset = true;
    }

    const std::string lockp = bus_lock_path(dir);
    {
        BusFileLock lk(lockp, false);
        if (!lk.ok()) return false;
        struct stat st2{};
        if (stat(path.c_str(), &st2) != 0) return false;
        if (st2.st_size < static_cast<off_t>(cursor.byte_offset)) {
            cursor.byte_offset = 0;
            cursor.last_seq = 0;
            was_reset = true;
        }

        std::ifstream in(path, std::ios::binary);
        if (!in.good()) return false;
        in.seekg(static_cast<std::streamoff>(cursor.byte_offset), std::ios::beg);
        std::string line;
        size_t new_offset = cursor.byte_offset;
        while (std::getline(in, line)) {
            std::streampos pos_after = in.tellg();
            if (pos_after >= 0) {
                new_offset = static_cast<size_t>(pos_after);
            } else {
                new_offset = static_cast<size_t>(st2.st_size);
            }
            if (!line.empty() && line.back() == '\r') line.pop_back();
            BusMessage m;
            if (parse_message_line(line, m)) {
                if (m.seq > cursor.last_seq) {
                    cursor.last_seq = m.seq;
                    out_new.push_back(std::move(m));
                }
            }
        }
        cursor.byte_offset = new_offset;
        cursor.last_mtime = st2.st_mtime;
        cursor.last_size = st2.st_size;
    }
    return !out_new.empty() || was_reset;
}

inline bool clear_bus(const std::string& dir = "") {
    if (!ensure_bus_dirs(dir)) return false;
    const std::string path = bus_file_path(dir);
    const std::string lockp = bus_lock_path(dir);
    {
        BusFileLock lk(lockp, true);
        if (!lk.ok()) return false;
        int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0) return false;
        close(fd);
    }
    return true;
}

inline bool write_presence(const PeerPresence& p, const std::string& dir = "") {
    if (!ensure_bus_dirs(dir)) return false;
    std::string aid = sanitize_agent_id(p.agent_id);
    std::string adir = agents_dir_path(dir);
    std::string final_path = adir + "/" + aid + ".json";
    std::string tmp_path = adir + "/." + aid + ".json.tmp." + std::to_string(getpid());

    std::ostringstream os;
    os << "{\"agent_id\":\"" << mjson::escape_string(aid)
       << "\",\"display_name\":\"" << mjson::escape_string(p.display_name)
       << "\",\"gui_pid\":" << p.gui_pid
       << ",\"llm_port\":" << p.llm_port
       << ",\"llm_status\":\"" << mjson::escape_string(p.llm_status)
       << "\",\"model\":\"" << mjson::escape_string(p.model)
       << "\",\"auto_reply\":" << (p.auto_reply ? "true" : "false")
       << ",\"epoch_s\":" << now_epoch_s() << "}\n";

    std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
    if (!out.good()) return false;
    out << os.str();
    out.close();
    if (!out.good()) {
        unlink(tmp_path.c_str());
        return false;
    }
    return rename(tmp_path.c_str(), final_path.c_str()) == 0;
}

inline void remove_presence(const std::string& agent_id, const std::string& dir = "") {
    std::string aid = sanitize_agent_id(agent_id);
    std::string path = agents_dir_path(dir) + "/" + aid + ".json";
    unlink(path.c_str());
}

inline bool read_presence(const std::string& agent_id, PeerPresence& out, const std::string& dir = "") {
    out = PeerPresence{};
    std::string aid = sanitize_agent_id(agent_id);
    std::string path = agents_dir_path(dir) + "/" + aid + ".json";
    std::ifstream in(path);
    if (!in.good()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    mjson::Value root;
    if (!mjson::parse(ss.str(), root) || !root.is_object()) return false;
    if (const auto* v = root.get("agent_id"))     out.agent_id = v->as_string();
    if (const auto* v = root.get("display_name")) out.display_name = v->as_string();
    if (const auto* v = root.get("gui_pid"))      out.gui_pid = static_cast<int>(v->as_int(0));
    if (const auto* v = root.get("llm_port"))     out.llm_port = static_cast<int>(v->as_int(0));
    if (const auto* v = root.get("llm_status"))   out.llm_status = v->as_string();
    if (const auto* v = root.get("model"))        out.model = v->as_string();
    if (const auto* v = root.get("auto_reply"))   out.auto_reply = v->as_bool(false);
    if (const auto* v = root.get("epoch_s"))      out.epoch_s = static_cast<int64_t>(v->as_int(0));

    int64_t age = now_epoch_s() - out.epoch_s;
    bool pid_ok = (out.gui_pid > 1) && (kill(static_cast<pid_t>(out.gui_pid), 0) == 0 || errno == EPERM);
    out.gui_alive = pid_ok && (age >= -5 && age <= 20);
    return !out.agent_id.empty();
}

inline std::vector<PeerPresence> list_presences(const std::string& dir = "") {
    std::vector<PeerPresence> res;
    std::string adir = agents_dir_path(dir);
    DIR* d = opendir(adir.c_str());
    if (!d) return res;
    struct dirent* ent;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        std::string name = ent->d_name;
        if (name.size() > 5 && name.substr(name.size() - 5) == ".json") {
            std::string aid = name.substr(0, name.size() - 5);
            PeerPresence p;
            if (read_presence(aid, p, dir)) {
                res.push_back(std::move(p));
            }
        }
    }
    closedir(d);
    std::sort(res.begin(), res.end(), [](const PeerPresence& a, const PeerPresence& b) {
        return a.agent_id < b.agent_id;
    });
    return res;
}

// Strict Harness Loop-Prevention Rule
inline bool should_auto_reply(const BusMessage& msg, const std::string& self_id, bool auto_reply_enabled) {
    if (!auto_reply_enabled) return false;
    if (msg.kind == "system") return false;
    std::string me = sanitize_agent_id(self_id);
    if (msg.from == me) return false;
    if (msg.to != me && msg.to != "all") return false;
    if (msg.hop >= msg.max_hops) return false;
    return true;
}

inline std::string format_message_brief(const BusMessage& m) {
    std::ostringstream os;
    os << "[#" << m.seq << " " << m.ts << "] "
       << m.from << " -> " << m.to
       << " [" << m.kind << " | hop " << m.hop << "/" << m.max_hops << "]";
    if (!m.sender_model.empty()) {
        os << " (" << m.sender_model << ")";
    }
    os << "\n" << m.body;
    return os.str();
}

} // namespace zbus
