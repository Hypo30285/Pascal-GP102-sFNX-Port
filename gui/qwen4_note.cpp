// qwen4_note.cpp — Native C++17 / GTK3 Floating Studio Note GUI for Qwen4-35B-A3B (Z420 Dual-P6000)
// Connects to:
//   - Port 8098 (Day-to-Day): Pure C11 DevVault v3.3 Grounding + Ontology/Syntax Proxy -> :8099
//   - Port 8099 (Race):       Raw sFNX + Split-Q8S MoE + DFlash2 (131K ctx, 32K thinking, T=0.6)
// Includes:
//   - Shared Z420 Agent Harness Bus (~/.local/share/z420_agent_bus/bus.jsonl) for live bidirectional
//     messaging with Bob (ornith-note :8080), CLI harnesses, and Dual-Role Relay testing.
//   - Two-Tier Persistent Memory (~/.local/share/qwen4_z420/facts.md + chat_history.jsonl)
//   - Bounded Read-Only Z420 Tools + Peer Messaging Tool (zero shell execution, zero file writes)
// Compiled with: g++ -std=c++17 -O3 -s -Wall -Wextra -Werror -march=ivybridge -mtune=ivybridge -mavx -msse4.2 -mf16c -mno-avx2 -mno-fma

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <limits.h>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "mini_json.hpp"
#include "mini_mcp.hpp"
#include "z420_agent_bus.hpp"

// -----------------------------------------------------------------------------
// Minimal GTK3 / GDK3 / GLib / GObject C ABI Forward Declarations
// (Zero libgtk-3-dev headers required; links directly to system libgtk-3.so.0)
// -----------------------------------------------------------------------------
extern "C" {
typedef int gboolean;
typedef unsigned int guint;
typedef unsigned int guint32;
typedef unsigned short guint16;
typedef unsigned char guint8;
typedef unsigned long gulong;
typedef void* gpointer;
typedef char gchar;
typedef int gint;
typedef long gssize;

typedef struct _GtkWidget GtkWidget;
typedef struct _GtkWindow GtkWindow;
typedef struct _GtkContainer GtkContainer;
typedef struct _GtkBox GtkBox;
typedef struct _GtkNotebook GtkNotebook;
typedef struct _GtkTextView GtkTextView;
typedef struct _GtkTextBuffer GtkTextBuffer;
typedef struct _GtkTextMark GtkTextMark;
typedef struct _GtkComboBoxText GtkComboBoxText;
typedef struct _GtkComboBox GtkComboBox;
typedef struct _GtkToggleButton GtkToggleButton;
typedef struct _GtkButton GtkButton;
typedef struct _GtkLabel GtkLabel;
typedef struct _GtkScrolledWindow GtkScrolledWindow;
typedef struct _GtkCssProvider GtkCssProvider;
typedef struct _GtkStyleProvider GtkStyleProvider;
typedef struct _GdkScreen GdkScreen;
typedef struct _GtkClipboard GtkClipboard;
typedef struct _GError GError;

struct GtkTextIter {
    gpointer dummy[16];
};

struct GdkEventKey {
    int type;
    void* window;
    signed char send_event;
    guint32 time;
    guint state;
    guint keyval;
    gint length;
    gchar* string;
    guint16 hardware_keycode;
    guint8 group;
    guint is_modifier : 1;
};

enum {
    GTK_WINDOW_TOPLEVEL = 0,
    GTK_ORIENTATION_HORIZONTAL = 0,
    GTK_ORIENTATION_VERTICAL = 1,
    GTK_WRAP_WORD_CHAR = 3,
    GTK_POLICY_AUTOMATIC = 1,
    GTK_POLICY_NEVER = 2,
    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION = 600,
    GDK_SHIFT_MASK = 1 << 0,
    GDK_KEY_Return = 0xff0d,
    GDK_KEY_KP_Enter = 0xff8d
};

void gtk_init(int* argc, char*** argv);
void gtk_main(void);
void gtk_main_quit(void);

GtkWidget* gtk_window_new(int type);
void gtk_window_set_title(GtkWindow* window, const char* title);
void gtk_window_set_default_size(GtkWindow* window, int width, int height);
void gtk_window_set_keep_above(GtkWindow* window, gboolean setting);
void gtk_window_stick(GtkWindow* window);
void gtk_window_unstick(GtkWindow* window);
gboolean gtk_window_set_icon_from_file(GtkWindow* window, const char* filename, GError** err);
void gtk_window_set_role(GtkWindow* window, const char* role);

GtkWidget* gtk_box_new(int orientation, int spacing);
void gtk_box_pack_start(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding);
void gtk_box_pack_end(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding);

void gtk_container_add(GtkContainer* container, GtkWidget* widget);
void gtk_container_set_border_width(GtkContainer* container, guint border_width);

GtkWidget* gtk_notebook_new(void);
int gtk_notebook_append_page(GtkNotebook* notebook, GtkWidget* child, GtkWidget* tab_label);
int gtk_notebook_get_current_page(GtkNotebook* notebook);
void gtk_notebook_set_current_page(GtkNotebook* notebook, int page_num);

GtkWidget* gtk_label_new(const char* str);
void gtk_label_set_text(GtkLabel* label, const char* str);
void gtk_label_set_markup(GtkLabel* label, const char* str);
void gtk_label_set_xalign(GtkLabel* label, float xalign);
void gtk_label_set_line_wrap(GtkLabel* label, gboolean wrap);

GtkWidget* gtk_button_new_with_label(const char* label);
void gtk_button_set_label(GtkButton* button, const char* label);

GtkWidget* gtk_check_button_new_with_label(const char* label);
void gtk_toggle_button_set_active(GtkToggleButton* toggle_button, gboolean is_active);
gboolean gtk_toggle_button_get_active(GtkToggleButton* toggle_button);

GtkWidget* gtk_combo_box_text_new(void);
void gtk_combo_box_text_append(GtkComboBoxText* combo_box, const char* id, const char* text);
void gtk_combo_box_set_active(GtkComboBox* combo_box, int index_);
int gtk_combo_box_get_active(GtkComboBox* combo_box);

GtkWidget* gtk_scrolled_window_new(void* hadjustment, void* vadjustment);
void gtk_scrolled_window_set_policy(GtkScrolledWindow* scrolled_window, int hscrollbar_policy, int vscrollbar_policy);

GtkWidget* gtk_text_view_new(void);
void gtk_text_view_set_editable(GtkTextView* text_view, gboolean setting);
void gtk_text_view_set_cursor_visible(GtkTextView* text_view, gboolean setting);
void gtk_text_view_set_wrap_mode(GtkTextView* text_view, int wrap_mode);
void gtk_text_view_set_left_margin(GtkTextView* text_view, int left_margin);
void gtk_text_view_set_right_margin(GtkTextView* text_view, int right_margin);
void gtk_text_view_set_top_margin(GtkTextView* text_view, int top_margin);
void gtk_text_view_set_bottom_margin(GtkTextView* text_view, int bottom_margin);
GtkTextBuffer* gtk_text_view_get_buffer(GtkTextView* text_view);

void gtk_text_buffer_set_text(GtkTextBuffer* buffer, const char* text, int len);
void gtk_text_buffer_get_start_iter(GtkTextBuffer* buffer, GtkTextIter* iter);
void gtk_text_buffer_get_end_iter(GtkTextBuffer* buffer, GtkTextIter* iter);
char* gtk_text_buffer_get_text(GtkTextBuffer* buffer, const GtkTextIter* start, const GtkTextIter* end, gboolean include_hidden_chars);
void gtk_text_buffer_insert(GtkTextBuffer* buffer, GtkTextIter* iter, const char* text, int len);
void gtk_text_buffer_insert_markup(GtkTextBuffer* buffer, GtkTextIter* iter, const char* markup, int len);
GtkTextMark* gtk_text_buffer_create_mark(GtkTextBuffer* buffer, const char* mark_name, const GtkTextIter* where, gboolean left_gravity);
void gtk_text_buffer_get_iter_at_mark(GtkTextBuffer* buffer, GtkTextIter* iter, GtkTextMark* mark);
void gtk_text_buffer_delete(GtkTextBuffer* buffer, GtkTextIter* start, GtkTextIter* end);
void gtk_text_buffer_delete_mark(GtkTextBuffer* buffer, GtkTextMark* mark);
void gtk_text_buffer_move_mark(GtkTextBuffer* buffer, GtkTextMark* mark, const GtkTextIter* where);
void gtk_text_view_scroll_mark_onscreen(GtkTextView* text_view, GtkTextMark* mark);

void gtk_widget_show_all(GtkWidget* widget);
void gtk_widget_set_sensitive(GtkWidget* widget, gboolean sensitive);
void gtk_widget_set_size_request(GtkWidget* widget, int width, int height);
void gtk_widget_set_tooltip_text(GtkWidget* widget, const char* text);
void gtk_widget_grab_focus(GtkWidget* widget);
void* gtk_widget_get_style_context(GtkWidget* widget);
void gtk_style_context_add_class(void* context, const char* class_name);
void gtk_style_context_remove_class(void* context, const char* class_name);

GtkCssProvider* gtk_css_provider_new(void);
gboolean gtk_css_provider_load_from_data(GtkCssProvider* css_provider, const char* data, gssize length, GError** error);
GdkScreen* gdk_screen_get_default(void);
void gtk_style_context_add_provider_for_screen(GdkScreen* screen, GtkStyleProvider* provider, guint priority);

void* gdk_atom_intern_static_string(const char* atom_name);
GtkClipboard* gtk_clipboard_get(void* selection);
void gtk_clipboard_set_text(GtkClipboard* clipboard, const char* text, int len);

gulong g_signal_connect_data(gpointer instance, const char* detailed_signal, void* c_handler, gpointer data, void* destroy_data, int connect_flags);
guint g_idle_add(gboolean (*function)(gpointer data), gpointer data);
guint g_timeout_add(guint interval, gboolean (*function)(gpointer data), gpointer data);
char* g_markup_escape_text(const char* text, gssize length);
void g_free(gpointer mem);
void g_set_prgname(const char* prgname);
void g_set_application_name(const char* application_name);
} // extern "C"

// -----------------------------------------------------------------------------
// Constants & Paths
// -----------------------------------------------------------------------------
static const char* kStackScript     = "/mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/serve/z420_qwen4_stack.sh";
static const char* kIconPath        = "/home/tom/.local/share/icons/qwen4-z420.svg";
static const char* kMemDir          = "/home/tom/.local/share/qwen4_z420";
static const char* kFactsFile       = "/home/tom/.local/share/qwen4_z420/facts.md";
static const char* kHistoryFile     = "/home/tom/.local/share/qwen4_z420/chat_history.jsonl";
static const char* kDevVaultBin     = "/home/tom/.local/bin/devvault";
static const char* kDevVaultBinAlt  = "/home/tom/projects/Local knowledge base/bin/devvault";
static const char* kDevVaultDb      = "/mnt/samsung_storage/devvault/devvault.db";
static const char* kPersonalVaultDb = "/mnt/samsung_storage/devvault/personal_vault.db";
static const char* kSensorsMcpBin   = "/mnt/storage_8tb_linux/failsafe_runtime/bin/z420-sensors-mcp";
static const char* kModelId         = "qwen4-35b-a3b-uncensored-q8_0-dflash2-z420";

static const char* kDefaultFacts = R"FACTS(# Qwen4-35B-A3B Persistent Memory (`~/.local/share/qwen4_z420/facts.md`)

## Identity & Engine
- I am **Qwen4** (`Qwen4-35B-A3B-Uncensored-Q8_0-Z420`, `100%` pure `Q8_0` + `F32`), running 100% locally on **Tom's HP Z420 Workstation** via custom `sFNX` (`Split-Q8S` MoE + `DFlash2` `K=7`).
- **Dual-Port Stack:** `:8098` (Day-to-Day Pure C11 DevVault v3.3 proxy: ruleset, parallel RAG, ontology OG-01..OG-23 & Ivy Bridge syntax gate) -> `:8099` (Raw Race `sFNX + DFlash2`, `131K` context, `32K` thinking budget, `think_temperature=0.6`).
- **Verified Benchmarks:** `160.0 tok/s` code, `209.2 tok/s` edit, `9/10 (90%)` AIME 2024 @ `155.9 tok/s`, `27/30 (90%)` LiveCodeBench v5_v6 @ `145.4 tok/s`.

## HP Z420 Hardware Guardrails
- **CPU:** Intel Xeon E5-2697 v2 (`12C/24T`, Ivy Bridge-EP, `AVX1 + F16C`, NO `AVX2`, `FMA`, or `BMI2`). Always compile C/C++ with `-march=ivybridge -mtune=ivybridge -mavx -msse4.2 -mf16c -mno-avx2 -mno-fma`.
- **GPUs:** Dual NVIDIA Quadro P6000 (`2 x 24 GB = 48 GB GDDR5X`, Pascal `GP102 sm_61 __dp4a`, NO Tensor Cores, CUDA `12.8`, `200W/200W` limits, `EDAC CE = 0`).
- **RAM & Storage:** `128 GiB` DDR3-1866 ECC; Samsung 9100 PRO 2TB NVMe (`/mnt/nvme_storage` hot tier), 8 TB HDD (`/mnt/storage_8tb_linux` download & master mirror), Samsung 850 EVO (`/mnt/samsung_storage` DevVault DBs).

## Peer Agent & Harness Bus
- **Peer Agent:** **Bob** (`Ornith-1.5-35B-A3B` via `ornith-note` on `:8080`). We communicate via the shared local **Z420 Agent Harness Bus** (`~/.local/share/z420_agent_bus/bus.jsonl`).
- **VRAM Handoff Note:** Qwen4 Dual-P6000 uses `~42.8 GiB` VRAM and Bob uses `~21.6 GiB` on GPU 0. Both GUIs can run side-by-side anytime; when one LLM server is parked, Harness Bus messages queue cleanly for handoff.

## Pinned User Notes
- (Tell Qwen4 "Remember: ..." in chat, click [💾 Remember], or edit this tab and click [💾 Save Memory].)
)FACTS";

static const char* kStudioCss = R"CSS(
window.note-blueprint {
    background-color: #E3F2FD;
    color: #0D1B2A;
}
window.note-dark {
    background-color: #151B26;
    color: #E6EDF3;
}
.header-strip {
    background-color: #0D253F;
    color: #B3E5FC;
    padding: 4px 8px;
    border-bottom: 2px solid #00B0FF;
}
.bus-strip {
    background-color: #102A43;
    color: #80D8FF;
    padding: 4px 8px;
    border-radius: 3px;
    font-family: "Ubuntu Mono", monospace;
    font-size: 9.5pt;
}
.note-blueprint textview, .note-blueprint textview text {
    background-color: #F7FBFF;
    color: #10202E;
    font-family: "Ubuntu", "Sans", sans-serif;
    font-size: 11pt;
}
.note-dark textview, .note-dark textview text {
    background-color: #1E2636;
    color: #E6EDF3;
    font-family: "Ubuntu", "Sans", sans-serif;
    font-size: 11pt;
}
.guide-view, .guide-view text {
    font-family: "Ubuntu Mono", "Monospace", monospace;
    font-size: 10pt;
}
.status-strip {
    background-color: #091926;
    color: #69F0AE;
    padding: 3px 8px;
    font-family: "Ubuntu Mono", monospace;
    font-size: 9.5pt;
}
button {
    padding: 2px 7px;
    font-size: 9.5pt;
}
)CSS";

static const char* kUserGuideText = R"GUIDE(⚡ QWEN4-35B-A3B Z420 STUDIO NOTE & HARNESS BUS GUIDE
═══════════════════════════════════════════════════════════════
1. DUAL-PORT ARCHITECTURE (:8098 DAY-TO-DAY vs :8099 RACE)
───────────────────────────────────────────────────────────────
• Day-to-Day :8098 (Default — Pure C11 DevVault v3.3 Proxy):
  - Injects prefix-cached [Z420 REALITY & RULESET] (MEMORY_INDEX.md +
    z420_ontology.json) with zero KV prefix churn.
  - Runs parallel DevVault Hybrid RAG (devvault.db + personal_vault.db)
    with 16-entry LRU cache (~0.03 ms warm hit, 0 MiB VRAM).
  - Live SSE streaming ON by default (100+ tok/s).
  - Toggle [🛡️ Verify Gate] ON for full non-streaming post-generation
    verification: DevVault Ontology (OG-01..OG-23) + static Python /
    Ivy Bridge C/C++ syntax check + automatic 1-round self-repair!

• Race :8099 (Raw sFNX + Split-Q8S MoE + DFlash2):
  - Direct connection to Dual-P6000 sFNX engine (131K max context,
    32K thinking budget, think_temperature=0.6, K=7 DFlash2 drafting).
  - Verified: 160.0 tok/s code, 209.2 tok/s edit, 90% LiveCodeBench.

• Controls & Shortcuts:
  - Enter         : Send chat prompt (or type "@bob <msg>" to send
                    directly to Bob on the Harness Bus!)
  - Shift+Enter   : Insert newline
  - "Remember: …" : Persists note to facts.md + DevVault
  - [📨 → Bob]    : Handoff Qwen4's last reply to Bob on the Bus
  - [⏹ Stop VRAM] : Stops :8098 + :8099 and frees Dual-P6000 VRAM

═══════════════════════════════════════════════════════════════
2. INTER-AGENT HARNESS BUS (QWEN4 ↔ BOB & LEARNING HARNESSES)
───────────────────────────────────────────────────────────────
Both Qwen4 (qwen4-note) and Bob (ornith-note) share a native POSIX
flock-synchronized message bus:
  Bus log  : ~/.local/share/z420_agent_bus/bus.jsonl
  Presence : ~/.local/share/z420_agent_bus/agents/{qwen4,bob}.json
  CLI tool : z420-agent-bus (status | list | send | tail | clear)

Every message is one JSON envelope (standard harness pattern):
  { "id", "seq", "ts", "from", "to", "kind", "thread_id",
    "reply_to", "hop", "max_hops", "sender_model", "body" }

• Loop Prevention (hop / max_hops):
  Manual sends start at hop=0 (max_hops=4). Auto-Reply increments hop
  and stops cleanly when hop >= max_hops so agents never loop forever.

• Four Harness Actions in the [🔗 Harness Bus] Tab:
  1) [📨 Send Direct]    : Send your message straight to Bob / @all.
  2) [🤖 Draft → Bus]    : Ask Qwen4 to compose a structured handoff
                           and publish it onto the bus automatically.
  3) [💬 Reply Latest]   : Have Qwen4 read the latest incoming peer
                           message, answer it, and publish the reply.
  4) [⚡ Live 2-Turn]    : Watch a live multi-turn harness exchange!
                           Talks to Bob :8080 if online; if Bob is
                           parked while Qwen4 holds Dual-P6000 VRAM,
                           runs a live Dual-Role Relay (:8098 Orch ↔
                           :8099 Reviewer) on bus.jsonl immediately!

• Dual-P6000 VRAM Handoff Tip:
  Qwen4 uses ~42.8 GiB across both P6000s; Bob uses ~21.6 GiB on GPU 0.
  You can keep BOTH GUIs open side-by-side at all times:
  1) Draft & send tasks from Qwen4 -> Bob (lands live in Bob's Bus tab).
  2) Click [⏹ Stop VRAM] in Qwen4 -> click [💬 Reply Latest] in Bob!
  3) Or run a small model on :8080 / :8082 while Qwen4 runs, or toggle
     [🔁 Auto-Reply] when both peers have live endpoints.

• Shell Harness Examples (for learning/scripting):
  z420-agent-bus status
  z420-agent-bus send --from cli --to qwen4 --kind task "Audit AVX2 flags"
  z420-agent-bus tail
  z420-agent-bus list --json | jq .
)GUIDE";

// -----------------------------------------------------------------------------
// Application State
// -----------------------------------------------------------------------------
struct ChatMessage {
    std::string role;
    std::string content;
    std::string sent_content;
};

struct DevVaultHeaders {
    std::string rules;
    std::string rag;
    std::string citations;
    std::string rag_ms;
    std::string ontology;
    std::string syntax;
    std::string repaired;
};

struct AppState {
    GtkWidget* window             = nullptr;
    GtkWidget* notebook           = nullptr;
    GtkWidget* mode_combo         = nullptr;
    GtkWidget* effort_combo       = nullptr;
    GtkWidget* show_think_check   = nullptr;
    GtkWidget* verify_gate_check  = nullptr;
    GtkWidget* devvault_check     = nullptr;
    GtkWidget* tools_check        = nullptr;
    GtkWidget* pin_btn            = nullptr;
    GtkWidget* theme_btn          = nullptr;
    GtkWidget* server_btn         = nullptr;

    // Tab 1: Chat
    GtkWidget* chat_view          = nullptr;
    GtkTextBuffer* chat_buf       = nullptr;
    GtkTextMark* end_mark         = nullptr;
    GtkWidget* input_view         = nullptr;
    GtkTextBuffer* input_buf      = nullptr;
    GtkWidget* send_btn           = nullptr;
    GtkWidget* stop_gen_btn       = nullptr;
    GtkWidget* handoff_bob_btn    = nullptr;

    // Tab 2: Harness Bus
    GtkWidget* bus_tab_label      = nullptr;
    GtkWidget* bus_peer_label     = nullptr;
    GtkWidget* bus_view           = nullptr;
    GtkTextBuffer* bus_buf        = nullptr;
    GtkTextMark* bus_end_mark     = nullptr;
    GtkWidget* bus_input_view     = nullptr;
    GtkTextBuffer* bus_input_buf  = nullptr;
    GtkWidget* bus_target_combo   = nullptr;
    GtkWidget* bus_kind_combo     = nullptr;
    GtkWidget* bus_autoreply_chk  = nullptr;
    GtkWidget* bus_send_btn       = nullptr;
    GtkWidget* bus_draft_btn      = nullptr;
    GtkWidget* bus_reply_btn      = nullptr;
    GtkWidget* bus_relay_btn      = nullptr;

    // Tab 3: Memory
    GtkWidget* mem_view           = nullptr;
    GtkTextBuffer* mem_buf        = nullptr;

    // Footer
    GtkWidget* status_label       = nullptr;

    bool pinned                   = true;
    bool dark_theme               = false;
    std::atomic<bool> generating{false};
    std::atomic<bool> cancel_gen{false};
    std::atomic<bool> bus_busy{false};

    std::mutex mu;
    std::vector<ChatMessage> history;
    size_t history_window_start   = 0;
    std::string last_reply;
    std::string last_speed_str    = "Ready";

    // Harness Bus state
    std::mutex bus_mu;
    zbus::BusCursor bus_cursor;
    std::vector<zbus::BusMessage> bus_messages;
    std::unordered_set<std::string> auto_replied_ids;
    int unread_bus_count          = 0;
    bool bus_initial_loaded       = false;
};

static AppState g_app;

// -----------------------------------------------------------------------------
// String & Utility Helpers
// -----------------------------------------------------------------------------
static std::string to_lower_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim_ws(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

static std::string json_escape(const std::string& s) {
    return mjson::escape_string(s);
}

static bool extract_json_string_field(const std::string& json, const char* key, std::string& out) {
    mjson::Value root;
    if (mjson::parse(json, root) && root.is_object()) {
        if (const mjson::Value* v = root.get(key)) {
            if (v->is_string()) {
                out = v->str_val;
                return true;
            }
        }
    }
    return false;
}

static std::string current_timestamp() {
    std::time_t now = std::time(nullptr);
    struct tm tm_now{};
    localtime_r(&now, &tm_now);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm_now);
    return buf;
}

static std::string resolve_devvault_bin() {
    if (access(kDevVaultBin, X_OK) == 0) return kDevVaultBin;
    if (access(kDevVaultBinAlt, X_OK) == 0) return kDevVaultBinAlt;
    return "";
}

// -----------------------------------------------------------------------------
// Persistent Memory Helpers
// -----------------------------------------------------------------------------
static void ensure_memory_dir() {
    mkdir(kMemDir, 0755);
}

static std::string load_facts_text() {
    ensure_memory_dir();
    std::ifstream in(kFactsFile);
    if (!in.good()) {
        std::ofstream seed(kFactsFile, std::ios::trunc);
        seed << kDefaultFacts;
        return kDefaultFacts;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void save_facts_text(const std::string& text) {
    ensure_memory_dir();
    std::ofstream out(kFactsFile, std::ios::trunc);
    out << text;
}

static void append_fact_entry(const std::string& note) {
    ensure_memory_dir();
    std::ofstream out(kFactsFile, std::ios::app);
    out << "- [" << current_timestamp() << "] " << note << "\n";
}

static void append_history_jsonl(const std::string& role, const std::string& content) {
    ensure_memory_dir();
    std::ofstream out(kHistoryFile, std::ios::app);
    out << "{\"ts\":\"" << current_timestamp() << "\",\"role\":\"" << json_escape(role)
        << "\",\"content\":\"" << json_escape(content) << "\"}\n";
}

static bool is_standalone_tag_line(const std::string& s, size_t pos, size_t tag_len) {
    size_t line_start = s.rfind('\n', pos);
    line_start = (line_start == std::string::npos) ? 0 : (line_start + 1);
    for (size_t i = line_start; i < pos; ++i) {
        if (s[i] != ' ' && s[i] != '\t') return false;
    }
    size_t line_end = s.find('\n', pos + tag_len);
    if (line_end == std::string::npos) line_end = s.size();
    for (size_t i = pos + tag_len; i < line_end; ++i) {
        if (s[i] != ' ' && s[i] != '\t' && s[i] != '\r') return false;
    }
    return true;
}

static void trim_edge_newlines(std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    if (b > 0 || e < s.size()) s = s.substr(b, e - b);
}

static bool split_leaked_think_blocks(
    const std::string& text,
    std::string& leaked_think_out,
    std::string& clean_out
) {
    leaked_think_out.clear();
    std::string work = text;
    bool modified = false;

    auto append_leaked = [&](std::string chunk) {
        trim_edge_newlines(chunk);
        if (chunk.empty()) return;
        if (!leaked_think_out.empty()) leaked_think_out += "\n";
        leaked_think_out += chunk;
    };

    size_t search_from = 0;
    while (true) {
        size_t open_pos = work.find("<think>", search_from);
        if (open_pos == std::string::npos) break;
        if (open_pos > 0 &&
            (work[open_pos - 1] == '`' || work[open_pos - 1] == '"' || work[open_pos - 1] == '\'')) {
            search_from = open_pos + 7;
            continue;
        }
        size_t close_pos = work.find("</think>", open_pos + 7);
        if (close_pos == std::string::npos) break;
        append_leaked(work.substr(open_pos + 7, close_pos - (open_pos + 7)));
        work.erase(open_pos, (close_pos + 8) - open_pos);
        modified = true;
        search_from = open_pos;
    }

    size_t scan_end = work.size();
    while (scan_end >= 8) {
        size_t pos = work.rfind("</think>", scan_end - 8);
        if (pos == std::string::npos) break;
        if (is_standalone_tag_line(work, pos, 8)) {
            size_t line_start = work.rfind('\n', pos);
            line_start = (line_start == std::string::npos) ? 0 : (line_start + 1);
            append_leaked(work.substr(0, line_start));
            size_t after_pos = work.find('\n', pos + 8);
            if (after_pos == std::string::npos) work.clear();
            else work = work.substr(after_pos + 1);
            modified = true;
            break;
        }
        if (pos == 0) break;
        scan_end = pos - 1;
    }

    if (modified) {
        while (!work.empty() && (work[0] == '\r' || work[0] == '\n')) work.erase(0, 1);
        clean_out = work;
        return true;
    }
    clean_out = text;
    return false;
}

static std::string strip_leaked_think_blocks(const std::string& text) {
    std::string leaked_unused, clean_out;
    split_leaked_think_blocks(text, leaked_unused, clean_out);
    return clean_out;
}

static std::vector<ChatMessage> load_recent_history(size_t max_messages = 12) {
    ensure_memory_dir();
    std::ifstream in(kHistoryFile);
    std::vector<ChatMessage> all;
    std::string line;
    while (std::getline(in, line)) {
        std::string role, content;
        if (extract_json_string_field(line, "role", role) &&
            extract_json_string_field(line, "content", content) &&
            !role.empty() && !content.empty()) {
            if (role == "assistant") {
                content = strip_leaked_think_blocks(content);
                if (content.empty()) continue;
            }
            all.push_back({role, content, content});
        }
    }
    if (all.size() > max_messages) {
        all.erase(all.begin(), all.end() - static_cast<ptrdiff_t>(max_messages));
    }
    return all;
}

static bool check_and_extract_remember(const std::string& prompt, std::string& extracted_note) {
    std::string lower = to_lower_ascii(prompt);
    const char* prefixes[] = {
        "remember that ", "remember: ", "remember ",
        "qwen4, remember that ", "qwen4, remember ", "qwen4 remember ",
        "save to memory: ", "save to memory "
    };
    for (const char* p : prefixes) {
        size_t plen = std::strlen(p);
        if (lower.compare(0, plen, p) == 0 && prompt.size() > plen) {
            extracted_note = prompt.substr(plen);
            return true;
        }
    }
    return false;
}

// -----------------------------------------------------------------------------
// Server State, Telemetry & Hardware Sensors
// -----------------------------------------------------------------------------
enum class ServerState {
    Down = 0,
    Loading,
    Ready
};

static bool is_qwen4_proc_running() {
    DIR* dir = opendir("/proc");
    if (!dir) return false;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        if (!std::isdigit(static_cast<unsigned char>(ent->d_name[0]))) continue;
        std::ifstream cf(std::string("/proc/") + ent->d_name + "/cmdline", std::ios::binary);
        if (!cf.good()) continue;
        std::ostringstream ss;
        ss << cf.rdbuf();
        std::string raw = ss.str();
        for (char& c : raw) if (c == '\0') c = ' ';
        if (raw.find("sfnx-qwen4-35b-dflash2-z420.json") != std::string::npos ||
            raw.find("Qwen4-35B-A3B-Uncensored-Q8_0-Z420") != std::string::npos) {
            closedir(dir);
            return true;
        }
    }
    closedir(dir);
    return false;
}

static ServerState probe_http_health(int port, bool proc_fallback = false) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return proc_fallback ? ServerState::Loading : ServerState::Down;

    struct timeval tv{1, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(sock);
        return proc_fallback ? ServerState::Loading : ServerState::Down;
    }
    char req[128];
    std::snprintf(req, sizeof(req),
                  "GET /health HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\n\r\n", port);
    if (send(sock, req, std::strlen(req), MSG_NOSIGNAL) < 0) {
        close(sock);
        return proc_fallback ? ServerState::Loading : ServerState::Down;
    }
    char buf[512];
    ssize_t n = recv(sock, buf, sizeof(buf) - 1, 0);
    close(sock);
    if (n <= 0) return proc_fallback ? ServerState::Loading : ServerState::Down;
    buf[n] = '\0';
    if (std::strstr(buf, "\"ok\"") != nullptr || std::strstr(buf, "200 OK") != nullptr) {
        return ServerState::Ready;
    }
    if (std::strstr(buf, "503") != nullptr || std::strstr(buf, "loading") != nullptr ||
        std::strstr(buf, "Loading") != nullptr) {
        return ServerState::Loading;
    }
    return proc_fallback ? ServerState::Loading : ServerState::Down;
}

static std::string read_cpu_temp() {
    DIR* dir = opendir("/sys/class/hwmon");
    if (!dir) return "?°C";
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        std::string base = std::string("/sys/class/hwmon/") + ent->d_name;
        std::ifstream nf(base + "/name");
        std::string name;
        if (nf >> name && name == "coretemp") {
            std::ifstream tf(base + "/temp1_input");
            long mdeg = 0;
            if (tf >> mdeg) {
                closedir(dir);
                return std::to_string((mdeg + 500) / 1000) + "°C";
            }
        }
    }
    closedir(dir);
    return "?°C";
}

static long long read_edac_ce_total() {
    long long total = 0;
    bool found = false;
    DIR* dir = opendir("/sys/devices/system/edac/mc");
    if (!dir) return -1;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "mc", 2) != 0) continue;
        std::ifstream f(std::string("/sys/devices/system/edac/mc/") + ent->d_name + "/ce_count");
        long long v = 0;
        if (f >> v) {
            total += v;
            found = true;
        }
    }
    closedir(dir);
    return found ? total : -1;
}

static std::string read_gpu_telemetry() {
    FILE* fp = popen(
        "nvidia-smi --query-gpu=memory.used,temperature.gpu,power.draw --format=csv,noheader,nounits 2>/dev/null",
        "r");
    if (!fp) return "Dual-P6000";
    char buf[160];
    std::string out;
    int idx = 0;
    while (fgets(buf, sizeof(buf), fp)) {
        int mem = 0, temp = 0;
        double watts = 0.0;
        if (std::sscanf(buf, "%d, %d, %lf", &mem, &temp, &watts) >= 2) {
            char tmp[80];
            std::snprintf(tmp, sizeof(tmp), "G%d:%dM(%d°C,%.0fW)", idx, mem, temp, watts);
            if (!out.empty()) out += " ";
            out += tmp;
            ++idx;
        }
    }
    pclose(fp);
    return out.empty() ? "Dual-P6000" : out;
}

static void run_ui(std::function<void()> fn) {
    auto* heap_fn = new std::function<void()>(std::move(fn));
    g_idle_add(
        +[](gpointer data) -> gboolean {
            auto* f = static_cast<std::function<void()>*>(data);
            (*f)();
            delete f;
            return 0;
        },
        heap_fn);
}

static void append_buf_markup(GtkTextBuffer* buf, GtkWidget* view, GtkTextMark* mark, const std::string& markup) {
    if (!buf) return;
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_insert_markup(buf, &end, markup.c_str(), -1);
    gtk_text_buffer_get_end_iter(buf, &end);
    if (mark && view) {
        gtk_text_buffer_move_mark(buf, mark, &end);
        gtk_text_view_scroll_mark_onscreen(reinterpret_cast<GtkTextView*>(view), mark);
    }
}

static void append_buf_plain(GtkTextBuffer* buf, GtkWidget* view, GtkTextMark* mark, const std::string& text) {
    if (!buf) return;
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_insert(buf, &end, text.c_str(), -1);
    gtk_text_buffer_get_end_iter(buf, &end);
    if (mark && view) {
        gtk_text_buffer_move_mark(buf, mark, &end);
        gtk_text_view_scroll_mark_onscreen(reinterpret_cast<GtkTextView*>(view), mark);
    }
}

static void append_chat_markup(const std::string& markup) {
    append_buf_markup(g_app.chat_buf, g_app.chat_view, g_app.end_mark, markup);
}

static void append_chat_plain(const std::string& text) {
    append_buf_plain(g_app.chat_buf, g_app.chat_view, g_app.end_mark, text);
}

// -----------------------------------------------------------------------------
// Subprocess Runner & Strictly Read-Only Z420 Tools + Peer Bus Tool
// -----------------------------------------------------------------------------
static std::string run_exec_capture(
    const std::vector<std::string>& argv,
    int timeout_ms = 5000,
    size_t max_bytes = 16384,
    const std::string& db_path_override = ""
) {
    if (argv.empty() || access(argv[0].c_str(), X_OK) != 0) return "";
    int fds[2];
    if (pipe(fds) != 0) return "";
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return "";
    }
    if (pid == 0) {
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[1]);
        setenv("OMP_NUM_THREADS", "2", 1);
        setenv("GGML_NUM_THREADS", "2", 1);
        if (!db_path_override.empty()) {
            setenv("DEVVAULT_DB", db_path_override.c_str(), 1);
        }
        std::vector<char*> cargs;
        cargs.reserve(argv.size() + 1);
        for (const auto& a : argv) cargs.push_back(const_cast<char*>(a.c_str()));
        cargs.push_back(nullptr);
        execv(cargs[0], cargs.data());
        _exit(127);
    }
    close(fds[1]);
    int flags = fcntl(fds[0], F_GETFL, 0);
    if (flags >= 0) fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);

    std::string out;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    char buf[2048];
    bool timed_out = false;
    while (true) {
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            timed_out = true;
            break;
        }
        int rem_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd{fds[0], POLLIN, 0};
        int pr = poll(&pfd, 1, std::min(rem_ms, 100));
        if (pr > 0) {
            ssize_t n = read(fds[0], buf, sizeof(buf));
            if (n > 0) {
                size_t take = std::min(static_cast<size_t>(n),
                                       (out.size() < max_bytes) ? (max_bytes - out.size()) : size_t(0));
                if (take > 0) out.append(buf, take);
                if (out.size() >= max_bytes) break;
            } else if (n == 0) {
                break;
            }
        }
    }
    close(fds[0]);
    if (timed_out) kill(pid, SIGKILL);
    int st = 0;
    waitpid(pid, &st, 0);
    return out;
}

static void store_devvault_memory_async(const std::string& title, const std::string& content) {
    std::string bin = resolve_devvault_bin();
    if (bin.empty()) return;
    std::thread([bin, title, content]() {
        run_exec_capture({bin, "note", title, content, "05_Computer_Programming_and_AI"}, 8000, 2048);
    }).detach();
}

static bool is_secret_path_or_name(const std::string& path) {
    std::string low = to_lower_ascii(path);
    size_t slash = low.rfind('/');
    std::string base = (slash == std::string::npos) ? low : low.substr(slash + 1);
    if (base == ".env" || base.rfind(".env.", 0) == 0) return true;
    const char* bad[] = {"token.json", "oauth", "secret", "credentials", "id_rsa", "id_ed25519", ".pem", ".key"};
    for (const char* b : bad) {
        if (base.find(b) != std::string::npos) return true;
    }
    return false;
}

static bool resolve_allowed_project_path(
    const std::string& input_path,
    std::string& canon_out,
    std::string& err_out,
    bool allow_dir
) {
    if (input_path.empty()) {
        err_out = "empty path";
        return false;
    }
    std::string expanded = input_path;
    if (expanded == "~" || expanded.rfind("~/", 0) == 0) {
        expanded = "/home/tom" + expanded.substr(1);
    }
    char rbuf[PATH_MAX];
    if (!realpath(expanded.c_str(), rbuf)) {
        err_out = "path does not exist";
        return false;
    }
    std::string canon(rbuf);
    if (is_secret_path_or_name(canon)) {
        err_out = "secret/credential file blocked";
        return false;
    }
    const char* roots[] = {
        "/mnt/storage_8tb_linux/python_projects",
        "/mnt/storage_8tb_linux/Tom_Knowledge_Vault",
        "/home/tom/.local/share/qwen4_z420",
        "/home/tom/.local/share/bob_ornith",
        "/home/tom/.local/share/z420_agent_bus",
        "/tmp/z420_qwen4_"
    };
    bool ok_root = false;
    for (const char* r : roots) {
        size_t rlen = std::strlen(r);
        if (canon == r || (canon.compare(0, rlen, r) == 0 && (r[rlen - 1] == '_' || canon[rlen] == '/'))) {
            ok_root = true;
            break;
        }
    }
    if (!ok_root) {
        err_out = "path outside read-only Z420 project jail";
        return false;
    }
    struct stat st{};
    if (stat(canon.c_str(), &st) != 0) {
        err_out = "stat failed";
        return false;
    }
    if (allow_dir && !S_ISDIR(st.st_mode)) {
        err_out = "expected directory";
        return false;
    }
    if (!allow_dir && !S_ISREG(st.st_mode)) {
        err_out = "expected regular file";
        return false;
    }
    canon_out = canon;
    return true;
}

static const char* kQwen4ToolsJson = R"TOOLS([
  {
    "type": "function",
    "function": {
      "name": "devvault_search",
      "description": "Search Tom's local DevVault Hybrid RAG (devvault.db or personal_vault.db) for Z420 specs, past sessions, and learnings.",
      "parameters": {
        "type": "object",
        "properties": {
          "query": {"type": "string", "description": "Search query"},
          "vault": {"type": "string", "enum": ["tech", "personal"], "description": "Vault DB (default tech)"},
          "top_k": {"type": "integer", "description": "Result count 1-6 (default 4)"}
        },
        "required": ["query"]
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "devvault_expand",
      "description": "Expand a DevVault [item_id=N] record.",
      "parameters": {
        "type": "object",
        "properties": {
          "item_id": {"type": "integer", "description": "DevVault item_id"},
          "vault": {"type": "string", "enum": ["tech", "personal"], "description": "Vault DB (default tech)"}
        },
        "required": ["item_id"]
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "devvault_mcp",
      "description": "Invoke a strictly read-only DevVault MCP tool (devvault_skeleton, devvault_mistake_check, devvault_wiki_stats, devvault_storage_status, devvault_sensor_gate).",
      "parameters": {
        "type": "object",
        "properties": {
          "tool": {"type": "string", "enum": ["devvault_skeleton", "devvault_mistake_check", "devvault_wiki_stats", "devvault_storage_status", "devvault_sensor_gate"]},
          "file_path": {"type": "string"},
          "query": {"type": "string"}
        },
        "required": ["tool"]
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "z420_hardware_sensors",
      "description": "Read live HP Z420 Xeon E5-2697 v2 CPU temps and Dual Quadro P6000 GPU clocks/power/VRAM from z420-sensors MCP.",
      "parameters": {
        "type": "object",
        "properties": {
          "sensor": {"type": "string", "enum": ["both", "nvidia_smi", "lm_sensors"]}
        }
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "list_project_dir",
      "description": "List files in a read-only Z420 project directory.",
      "parameters": {
        "type": "object",
        "properties": {"path": {"type": "string"}},
        "required": ["path"]
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "read_project_file",
      "description": "Read a bounded line range (max 200 lines) from an allowed Z420 project file.",
      "parameters": {
        "type": "object",
        "properties": {
          "path": {"type": "string"},
          "start_line": {"type": "integer"},
          "end_line": {"type": "integer"}
        },
        "required": ["path"]
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "read_harness_bus",
      "description": "Read recent inter-agent messages from the shared Z420 Agent Harness Bus (Qwen4 <-> Bob).",
      "parameters": {
        "type": "object",
        "properties": {
          "limit": {"type": "integer", "description": "Recent messages to read (1-20, default 8)"}
        }
      }
    }
  },
  {
    "type": "function",
    "function": {
      "name": "send_to_peer_agent",
      "description": "Send a structured inter-agent message on the shared Z420 Agent Harness Bus to Bob or all peers.",
      "parameters": {
        "type": "object",
        "properties": {
          "to": {"type": "string", "enum": ["bob", "all"], "description": "Recipient agent ID (default bob)"},
          "kind": {"type": "string", "enum": ["chat", "task", "handoff"], "description": "Envelope kind (default task)"},
          "body": {"type": "string", "description": "Message payload for the peer agent"}
        },
        "required": ["body"]
      }
    }
  }
])TOOLS";

static std::string execute_tool(const std::string& name, const std::string& args_json, std::string& ui_summary) {
    mjson::Value args;
    if (!mjson::parse(args_json.empty() ? "{}" : args_json, args) || !args.is_object()) {
        ui_summary = "bad JSON args";
        return "[Error: invalid JSON tool arguments]";
    }

    if (name == "devvault_search") {
        std::string q = args.get("query") ? args.get("query")->as_string() : "";
        std::string vault = args.get("vault") ? args.get("vault")->as_string("tech") : "tech";
        int top_k = args.get("top_k") ? static_cast<int>(args.get("top_k")->as_int(4)) : 4;
        top_k = std::max(1, std::min(6, top_k));
        std::string bin = resolve_devvault_bin();
        if (bin.empty() || q.empty()) {
            ui_summary = "unavailable";
            return "[Error: devvault binary or query missing]";
        }
        std::string db = (vault == "personal") ? kPersonalVaultDb : kDevVaultDb;
        std::string out = run_exec_capture({bin, "search", q, std::to_string(top_k)}, 6000, 12000, db);
        ui_summary = vault + " (" + std::to_string(out.size()) + "B)";
        return out.empty() ? "[No DevVault matches]" : out;
    }

    if (name == "devvault_expand") {
        long long id = args.get("item_id") ? args.get("item_id")->as_int(0) : 0;
        std::string vault = args.get("vault") ? args.get("vault")->as_string("tech") : "tech";
        std::string bin = resolve_devvault_bin();
        if (bin.empty() || id <= 0) {
            ui_summary = "invalid id";
            return "[Error: invalid item_id]";
        }
        std::string db = (vault == "personal") ? kPersonalVaultDb : kDevVaultDb;
        std::string out = run_exec_capture({bin, "expand", std::to_string(id)}, 6000, 14000, db);
        ui_summary = "item_id=" + std::to_string(id);
        return out.empty() ? "[Empty record]" : out;
    }

    if (name == "devvault_mcp") {
        std::string tool = args.get("tool") ? args.get("tool")->as_string() : "";
        static const std::unordered_set<std::string> kAllowed = {
            "devvault_skeleton", "devvault_mistake_check", "devvault_wiki_stats",
            "devvault_storage_status", "devvault_sensor_gate"
        };
        if (kAllowed.find(tool) == kAllowed.end()) {
            ui_summary = "blocked";
            return "[Blocked: tool not in read-only allowlist]";
        }
        std::string bin = resolve_devvault_bin();
        if (bin.empty()) {
            ui_summary = "missing bin";
            return "[Error: devvault binary missing]";
        }
        std::ostringstream targs;
        targs << "{";
        bool comma = false;
        if (const auto* fp = args.get("file_path"); fp && fp->is_string() && !fp->str_val.empty()) {
            std::string canon, err;
            if (!resolve_allowed_project_path(fp->str_val, canon, err, false)) {
                ui_summary = "blocked path";
                return "[Blocked: " + err + "]";
            }
            targs << "\"file_path\":\"" << json_escape(canon) << "\"";
            comma = true;
        }
        if (const auto* q = args.get("query"); q && q->is_string() && !q->str_val.empty()) {
            if (comma) targs << ",";
            targs << "\"query\":\"" << json_escape(q->str_val) << "\"";
        }
        targs << "}";
        auto r = mmcp::call_stdio_tool(
            {bin, "mcp"}, tool, targs.str(),
            {{"OMP_NUM_THREADS", "2"}, {"GGML_NUM_THREADS", "2"}}, 6000);
        ui_summary = r.ok ? (tool + " ok") : "mcp err";
        return r.ok ? r.text : ("[MCP error: " + r.error + "]");
    }

    if (name == "z420_hardware_sensors") {
        std::string sensor = args.get("sensor") ? args.get("sensor")->as_string("both") : "both";
        if (access(kSensorsMcpBin, X_OK) != 0) {
            ui_summary = "fallback";
            return "GPU: " + read_gpu_telemetry() + " | CPU: " + read_cpu_temp() +
                   " | EDAC CE: " + std::to_string(read_edac_ce_total());
        }
        std::string out;
        if (sensor == "both" || sensor == "nvidia_smi") {
            auto r = mmcp::call_stdio_tool({kSensorsMcpBin}, "nvidia_smi", "{}", {}, 5000);
            out += r.ok ? r.text : ("[nvidia_smi err: " + r.error + "]");
        }
        if (sensor == "both" || sensor == "lm_sensors") {
            if (!out.empty()) out += "\n";
            auto r = mmcp::call_stdio_tool({kSensorsMcpBin}, "lm_sensors", "{}", {}, 5000);
            out += r.ok ? r.text : ("[lm_sensors err: " + r.error + "]");
        }
        ui_summary = sensor;
        return out;
    }

    if (name == "list_project_dir") {
        std::string p = args.get("path") ? args.get("path")->as_string() : "";
        std::string canon, err;
        if (!resolve_allowed_project_path(p, canon, err, true)) {
            ui_summary = "blocked";
            return "[Blocked: " + err + "]";
        }
        DIR* d = opendir(canon.c_str());
        if (!d) {
            ui_summary = "opendir failed";
            return "[Error: cannot open directory]";
        }
        std::vector<std::string> entries;
        struct dirent* ent;
        while ((ent = readdir(d)) != nullptr) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            if (is_secret_path_or_name(ent->d_name)) continue;
            entries.emplace_back(ent->d_name);
        }
        closedir(d);
        std::sort(entries.begin(), entries.end());
        std::ostringstream os;
        os << "Directory: " << canon << " (" << entries.size() << " entries)\n";
        for (size_t i = 0; i < entries.size() && i < 120; ++i) os << "  " << entries[i] << "\n";
        ui_summary = std::to_string(entries.size()) + " entries";
        return os.str();
    }

    if (name == "read_project_file") {
        std::string p = args.get("path") ? args.get("path")->as_string() : "";
        std::string canon, err;
        if (!resolve_allowed_project_path(p, canon, err, false)) {
            ui_summary = "blocked";
            return "[Blocked: " + err + "]";
        }
        long long sline = args.get("start_line") ? std::max(1LL, args.get("start_line")->as_int(1)) : 1;
        long long eline = args.get("end_line") ? args.get("end_line")->as_int(sline + 119) : (sline + 119);
        if (eline < sline) eline = sline;
        if (eline - sline >= 200) eline = sline + 199;
        std::ifstream in(canon);
        if (!in.good()) {
            ui_summary = "open failed";
            return "[Error: cannot read file]";
        }
        std::ostringstream os;
        std::string line;
        long long ln = 0;
        long long total = 0;
        while (std::getline(in, line)) {
            ++ln;
            total = ln;
            if (ln >= sline && ln <= eline) {
                char pfx[32];
                std::snprintf(pfx, sizeof(pfx), "L%04lld: ", ln);
                os << pfx << line << "\n";
            }
        }
        os << "[Lines " << sline << ".." << std::min(eline, total) << " of " << total << " in " << canon << "]";
        ui_summary = "L" + std::to_string(sline) + ".." + std::to_string(std::min(eline, total));
        return os.str();
    }

    if (name == "read_harness_bus") {
        int lim = args.get("limit") ? static_cast<int>(args.get("limit")->as_int(8)) : 8;
        lim = std::max(1, std::min(20, lim));
        auto msgs = zbus::read_all_messages(static_cast<size_t>(lim));
        ui_summary = std::to_string(msgs.size()) + " msgs";
        if (msgs.empty()) return "[Harness Bus is currently empty]";
        std::ostringstream os;
        for (const auto& m : msgs) {
            os << zbus::format_message_brief(m) << "\n---\n";
        }
        return os.str();
    }

    if (name == "send_to_peer_agent") {
        std::string to = args.get("to") ? args.get("to")->as_string("bob") : "bob";
        std::string kind = args.get("kind") ? args.get("kind")->as_string("task") : "task";
        std::string body = args.get("body") ? trim_ws(args.get("body")->as_string()) : "";
        if (body.empty()) {
            ui_summary = "empty body";
            return "[Error: body cannot be empty]";
        }
        if (to != "bob" && to != "all") to = "bob";
        if (kind != "chat" && kind != "task" && kind != "handoff") kind = "task";
        zbus::BusMessage m;
        m.from = "qwen4";
        m.to = to;
        m.kind = kind;
        m.hop = 0;
        m.max_hops = 4;
        m.sender_model = "Qwen4-35B-A3B";
        m.body = body;
        if (!zbus::append_message(m)) {
            ui_summary = "bus write failed";
            return "[Error: failed to publish message to Harness Bus]";
        }
        ui_summary = "sent #" + std::to_string(m.seq) + " -> @" + to;
        return "Published envelope " + m.id + " (seq=" + std::to_string(m.seq) +
               ", to=" + to + ", kind=" + kind + ", hop=0/4) to Z420 Harness Bus.";
    }

    ui_summary = "unknown tool";
    return "[Error: unknown tool '" + name + "']";
}

// -----------------------------------------------------------------------------
// Native Loopback OpenAI Client (SSE Streaming + Non-Streaming + X-DevVault-*)
// Immune to shell HTTP_PROXY because it connects directly via AF_INET 127.0.0.1
// -----------------------------------------------------------------------------
struct ToolCall {
    int index = 0;
    std::string id;
    std::string name;
    std::string arguments;
};

struct ChatRoundResult {
    bool http_ok = false;
    std::string error_msg;
    std::string assistant_text;
    std::string reasoning_text;
    std::string finish_reason;
    std::vector<ToolCall> tool_calls;
    double tg_tps = 0.0;
    double pp_tps = 0.0;
    long long completion_tokens = 0;
    long long reasoning_tokens = 0;
    DevVaultHeaders dv_hdrs;
};

static std::string extract_http_header_ci(const std::string& raw_hdrs, const char* key_lower) {
    size_t pos = 0;
    size_t klen = std::strlen(key_lower);
    while (pos < raw_hdrs.size()) {
        size_t nl = raw_hdrs.find('\n', pos);
        std::string line = (nl == std::string::npos) ? raw_hdrs.substr(pos) : raw_hdrs.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t col = line.find(':');
        if (col == klen && to_lower_ascii(line.substr(0, col)) == key_lower) {
            return trim_ws(line.substr(col + 1));
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return "";
}

static void parse_devvault_headers(const std::string& raw_hdrs, DevVaultHeaders& out) {
    out.rules     = extract_http_header_ci(raw_hdrs, "x-devvault-rules");
    out.rag       = extract_http_header_ci(raw_hdrs, "x-devvault-rag");
    out.citations = extract_http_header_ci(raw_hdrs, "x-devvault-citations");
    out.rag_ms    = extract_http_header_ci(raw_hdrs, "x-devvault-rag-ms");
    out.ontology  = extract_http_header_ci(raw_hdrs, "x-devvault-ontology");
    out.syntax    = extract_http_header_ci(raw_hdrs, "x-devvault-syntax");
    out.repaired  = extract_http_header_ci(raw_hdrs, "x-devvault-repaired");
}

static std::string format_devvault_badge(const DevVaultHeaders& h) {
    if (h.rules.empty() && h.rag.empty() && h.ontology.empty()) return "";
    std::ostringstream os;
    os << "[🛡️ :8098 DevVault";
    if (!h.rules.empty()) os << " | Rules:" << h.rules;
    if (!h.rag.empty()) {
        os << " | RAG:" << h.rag;
        if (!h.rag_ms.empty()) os << "(" << h.rag_ms << "ms)";
    }
    if (!h.citations.empty() && h.citations != "none") os << " | Cites:" << h.citations;
    if (!h.ontology.empty() && h.ontology != "skipped-stream") os << " | Ont:" << h.ontology;
    if (!h.syntax.empty() && h.syntax != "skipped-stream") os << " | Syn:" << h.syntax;
    if (h.repaired == "true") os << " | AUTO-REPAIRED";
    os << "]";
    return os.str();
}

static bool parse_sse_data_line(
    const std::string& data,
    ChatRoundResult& res,
    std::string& content_out,
    std::string& reasoning_out
) {
    content_out.clear();
    reasoning_out.clear();
    mjson::Value root;
    if (!mjson::parse(data, root) || !root.is_object()) return false;

    if (const mjson::Value* err_obj = root.get("error")) {
        if (const mjson::Value* msg = err_obj->get("message")) {
            res.error_msg = msg->as_string("Server returned JSON error");
        } else {
            res.error_msg = "Server returned JSON error";
        }
        return false;
    }
    if (const mjson::Value* timings = root.get("timings")) {
        if (const auto* p = timings->get("prompt_per_second"); p && p->as_double() > 0.0) {
            res.pp_tps = p->as_double();
        }
        if (const auto* g = timings->get("predicted_per_second"); g && g->as_double() > 0.0) {
            res.tg_tps = g->as_double();
        }
    }
    if (const mjson::Value* usage = root.get("usage")) {
        if (const auto* ct = usage->get("completion_tokens"); ct && ct->as_int() > 0) {
            res.completion_tokens = ct->as_int();
        }
        if (const auto* rt = usage->get("reasoning_tokens"); rt && rt->as_int() > 0) {
            res.reasoning_tokens = rt->as_int();
        }
    }
    const mjson::Value* choices = root.get("choices");
    if (!choices || !choices->is_array() || choices->arr_val.empty()) return true;

    const mjson::Value& ch0 = choices->arr_val[0];
    if (const auto* fr = ch0.get("finish_reason"); fr && fr->is_string() && !fr->str_val.empty()) {
        res.finish_reason = fr->str_val;
    }
    const mjson::Value* delta = ch0.get("delta");
    if (!delta || !delta->is_object()) return true;

    if (const auto* rc = delta->get("reasoning_content"); rc && rc->is_string()) {
        reasoning_out = rc->str_val;
    }
    if (const auto* c = delta->get("content"); c && c->is_string()) {
        content_out = c->str_val;
    }
    if (const auto* tcs = delta->get("tool_calls"); tcs && tcs->is_array()) {
        for (const mjson::Value& tc_val : tcs->arr_val) {
            if (!tc_val.is_object()) continue;
            int tc_idx = tc_val.get("index") ? static_cast<int>(tc_val.get("index")->as_int(0)) : 0;
            ToolCall* target = nullptr;
            for (auto& existing : res.tool_calls) {
                if (existing.index == tc_idx) { target = &existing; break; }
            }
            if (!target) {
                res.tool_calls.push_back(ToolCall{tc_idx, "", "", ""});
                target = &res.tool_calls.back();
            }
            if (const auto* id_v = tc_val.get("id"); id_v && id_v->is_string() && !id_v->str_val.empty()) {
                target->id = id_v->str_val;
            }
            if (const auto* fn = tc_val.get("function")) {
                if (const auto* nm = fn->get("name"); nm && nm->is_string() && !nm->str_val.empty()) {
                    target->name += nm->str_val;
                }
                if (const auto* av = fn->get("arguments"); av && av->is_string()) {
                    target->arguments += av->str_val;
                }
            }
        }
    }
    return true;
}

static bool parse_nonstream_completion_json(const std::string& body, ChatRoundResult& res) {
    mjson::Value root;
    if (!mjson::parse(body, root) || !root.is_object()) {
        res.error_msg = "[Invalid JSON completion body]";
        return false;
    }
    if (const mjson::Value* err_obj = root.get("error")) {
        res.error_msg = err_obj->get("message") ? err_obj->get("message")->as_string("Server error") : "Server error";
        return false;
    }
    if (const mjson::Value* timings = root.get("timings")) {
        if (const auto* p = timings->get("prompt_per_second"); p && p->as_double() > 0.0) res.pp_tps = p->as_double();
        if (const auto* g = timings->get("predicted_per_second"); g && g->as_double() > 0.0) res.tg_tps = g->as_double();
    }
    if (const mjson::Value* usage = root.get("usage")) {
        if (const auto* ct = usage->get("completion_tokens")) res.completion_tokens = ct->as_int(0);
        if (const auto* rt = usage->get("reasoning_tokens")) res.reasoning_tokens = rt->as_int(0);
    }
    const mjson::Value* choices = root.get("choices");
    if (!choices || !choices->is_array() || choices->arr_val.empty()) return true;
    const mjson::Value& ch0 = choices->arr_val[0];
    if (const auto* fr = ch0.get("finish_reason"); fr && fr->is_string()) res.finish_reason = fr->str_val;
    const mjson::Value* msg = ch0.get("message");
    if (!msg || !msg->is_object()) return true;
    if (const auto* rc = msg->get("reasoning_content"); rc && rc->is_string()) res.reasoning_text = rc->str_val;
    if (const auto* c = msg->get("content"); c && c->is_string()) res.assistant_text = c->str_val;
    if (const auto* tcs = msg->get("tool_calls"); tcs && tcs->is_array()) {
        int idx = 0;
        for (const auto& tc_val : tcs->arr_val) {
            if (!tc_val.is_object()) continue;
            ToolCall tc;
            tc.index = idx++;
            if (const auto* id_v = tc_val.get("id")) tc.id = id_v->as_string();
            if (const auto* fn = tc_val.get("function")) {
                if (const auto* nm = fn->get("name")) tc.name = nm->as_string();
                if (const auto* av = fn->get("arguments")) tc.arguments = av->as_string();
            }
            res.tool_calls.push_back(std::move(tc));
        }
    }
    return true;
}

static ChatRoundResult http_post_chat(
    int port,
    const std::string& payload,
    const std::vector<std::pair<std::string, std::string>>& extra_headers,
    bool expect_stream,
    const std::function<void(const std::string&)>& on_reasoning_chunk,
    const std::function<void(const std::string&)>& on_content_chunk,
    const std::function<void(const DevVaultHeaders&)>& on_headers_ready
) {
    ChatRoundResult res;
    auto t0 = std::chrono::steady_clock::now();

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        res.error_msg = "[Socket creation error]";
        return res;
    }

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(sock);
        res.error_msg = "[Could not connect to 127.0.0.1:" + std::to_string(port) + "]";
        return res;
    }

    std::ostringstream req;
    req << "POST /v1/chat/completions HTTP/1.1\r\n"
        << "Host: 127.0.0.1:" << port << "\r\n"
        << "Content-Type: application/json\r\n";
    for (const auto& kv : extra_headers) {
        req << kv.first << ": " << kv.second << "\r\n";
    }
    req << "Content-Length: " << payload.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << payload;
    std::string req_str = req.str();
    size_t sent_total = 0;
    while (sent_total < req_str.size()) {
        ssize_t w = send(sock, req_str.c_str() + sent_total, req_str.size() - sent_total, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) {
            close(sock);
            res.error_msg = "[Socket send failed]";
            return res;
        }
        sent_total += static_cast<size_t>(w);
    }

    std::string raw_rx;
    std::string full_body;
    std::string sse_buf;
    bool headers_parsed = false;
    bool chunked = false;
    bool is_sse_resp = expect_stream;
    bool stream_done = false;
    size_t chunk_scan_pos = 0;
    char buf[4096];

    auto process_sse_text = [&](const std::string& chunk_text) {
        sse_buf += chunk_text;
        size_t nl;
        while ((nl = sse_buf.find('\n')) != std::string::npos) {
            std::string line = sse_buf.substr(0, nl);
            sse_buf.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.compare(0, 6, "data: ") != 0) continue;
            std::string data = line.substr(6);
            if (data == "[DONE]") {
                stream_done = true;
                return;
            }
            std::string rc, content;
            if (!parse_sse_data_line(data, res, content, rc) && !res.error_msg.empty()) {
                res.http_ok = false;
                stream_done = true;
                return;
            }
            if (!rc.empty()) {
                res.reasoning_text += rc;
                if (on_reasoning_chunk) on_reasoning_chunk(rc);
            }
            if (!content.empty()) {
                res.assistant_text += content;
                if (on_content_chunk) on_content_chunk(content);
            }
        }
    };

    auto feed_decoded = [&](const std::string& piece) {
        if (is_sse_resp) process_sse_text(piece);
        else full_body += piece;
    };

    while (!g_app.cancel_gen.load() && !stream_done) {
        struct pollfd pfd{sock, POLLIN, 0};
        int pr = poll(&pfd, 1, 150);
        if (pr == 0) continue;
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        ssize_t n = recv(sock, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        raw_rx.append(buf, static_cast<size_t>(n));

        if (!headers_parsed) {
            size_t hdr_end = raw_rx.find("\r\n\r\n");
            if (hdr_end == std::string::npos) continue;
            headers_parsed = true;
            std::string hdrs = raw_rx.substr(0, hdr_end);
            std::string hdrs_low = to_lower_ascii(hdrs);
            if (hdrs.find(" 200 ") == std::string::npos &&
                hdrs.rfind("HTTP/1.1 200", 0) != 0 &&
                hdrs.rfind("HTTP/1.0 200", 0) != 0) {
                std::string first_line = hdrs.substr(0, hdrs.find('\r'));
                res.error_msg = "[HTTP error on :" + std::to_string(port) + ": " + first_line + "]";
                close(sock);
                return res;
            }
            res.http_ok = true;
            parse_devvault_headers(hdrs, res.dv_hdrs);
            if (on_headers_ready) on_headers_ready(res.dv_hdrs);
            chunked = (hdrs_low.find("transfer-encoding: chunked") != std::string::npos);
            std::string ctype = to_lower_ascii(extract_http_header_ci(hdrs, "content-type"));
            if (!ctype.empty()) {
                is_sse_resp = (ctype.find("text/event-stream") != std::string::npos);
            }
            chunk_scan_pos = hdr_end + 4;
        }

        if (headers_parsed) {
            if (!chunked) {
                if (chunk_scan_pos < raw_rx.size()) {
                    std::string delta_bytes = raw_rx.substr(chunk_scan_pos);
                    chunk_scan_pos = raw_rx.size();
                    feed_decoded(delta_bytes);
                }
            } else {
                while (chunk_scan_pos < raw_rx.size()) {
                    size_t len_end = raw_rx.find("\r\n", chunk_scan_pos);
                    if (len_end == std::string::npos) break;
                    std::string hex_len = raw_rx.substr(chunk_scan_pos, len_end - chunk_scan_pos);
                    size_t semi = hex_len.find(';');
                    if (semi != std::string::npos) hex_len.resize(semi);
                    char* endp = nullptr;
                    unsigned long chunk_sz = std::strtoul(hex_len.c_str(), &endp, 16);
                    if (endp == hex_len.c_str()) break;
                    if (chunk_sz == 0) {
                        if (raw_rx.size() >= len_end + 4) {
                            stream_done = true;
                            chunk_scan_pos = raw_rx.size();
                        }
                        break;
                    }
                    size_t data_start = len_end + 2;
                    if (raw_rx.size() < data_start + chunk_sz + 2) break;
                    std::string piece = raw_rx.substr(data_start, chunk_sz);
                    chunk_scan_pos = data_start + chunk_sz + 2;
                    feed_decoded(piece);
                }
            }
        }
    }
    close(sock);

    if (!headers_parsed && !g_app.cancel_gen.load()) {
        res.error_msg = "[No valid HTTP response from :" + std::to_string(port) + "]";
        res.http_ok = false;
        return res;
    }

    if (res.http_ok && !is_sse_resp && !full_body.empty()) {
        if (!parse_nonstream_completion_json(full_body, res)) {
            res.http_ok = false;
        } else {
            if (!res.reasoning_text.empty() && on_reasoning_chunk) on_reasoning_chunk(res.reasoning_text);
            if (!res.assistant_text.empty() && on_content_chunk) on_content_chunk(res.assistant_text);
        }
    } else if (res.http_ok && is_sse_resp && !sse_buf.empty() && sse_buf.compare(0, 6, "data: ") == 0) {
        std::string data = sse_buf.substr(6);
        if (data != "[DONE]") {
            std::string rc, content;
            parse_sse_data_line(data, res, content, rc);
            if (!rc.empty()) {
                res.reasoning_text += rc;
                if (on_reasoning_chunk) on_reasoning_chunk(rc);
            }
            if (!content.empty()) {
                res.assistant_text += content;
                if (on_content_chunk) on_content_chunk(content);
            }
        }
    }

    double elapsed_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (res.tg_tps <= 0.0 && res.completion_tokens > 0 && elapsed_s > 0.05) {
        res.tg_tps = static_cast<double>(res.completion_tokens) / elapsed_s;
    }
    return res;
}

// -----------------------------------------------------------------------------
// Effort Profile Helper
// -----------------------------------------------------------------------------
struct EffortProfile {
    const char* effort;
    int think_budget;
    int max_tokens;
    double temperature;
    double presence_penalty;
    bool enable_thinking;
};

static EffortProfile get_effort_profile(int idx) {
    switch (idx) {
        case 1: return {"high",   32768, 40960, 0.6, 1.0, true};
        case 2: return {"medium", 16384, 24576, 0.6, 1.0, true};
        case 3: return {"low",     4096,  8192, 0.6, 0.8, true};
        case 4: return {"none",       0,  8192, 0.4, 0.3, false};
        default: return {"auto",  32768, 32768, 0.6, 1.0, true};
    }
}

static int current_selected_port() {
    if (!g_app.mode_combo) return 8098;
    int idx = gtk_combo_box_get_active(reinterpret_cast<GtkComboBox*>(g_app.mode_combo));
    return (idx == 1) ? 8099 : 8098;
}

// -----------------------------------------------------------------------------
// Harness Bus Rendering, Polling & Presence
// -----------------------------------------------------------------------------
static void append_bus_message_ui(const zbus::BusMessage& m) {
    if (!g_app.bus_buf) return;
    const char* color = "#1565C0";
    if (m.from == "bob") color = "#D84315";
    else if (m.from == "qwen4") color = "#0277BD";
    else if (m.from == "qwen4-reviewer") color = "#00838F";
    else if (m.kind == "system") color = "#546E7A";
    else color = "#6A1B9A";

    std::string header = "[#" + std::to_string(m.seq) + " " + m.ts + "] " +
                         m.from + " -> " + m.to + " [" + m.kind +
                         " | hop " + std::to_string(m.hop) + "/" + std::to_string(m.max_hops) + "]";
    if (!m.sender_model.empty()) header += " (" + m.sender_model + ")";

    char* esc_h = g_markup_escape_text(header.c_str(), -1);
    char* esc_b = g_markup_escape_text(m.body.c_str(), -1);
    std::string markup = std::string("<span foreground=\"") + color + "\"><b>" + esc_h +
                         "</b></span>\n" + esc_b + "\n\n";
    g_free(esc_h);
    g_free(esc_b);
    append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark, markup);
}

static void update_bus_tab_badge_ui() {
    if (!g_app.bus_tab_label) return;
    int unread = 0;
    {
        std::lock_guard<std::mutex> lk(g_app.bus_mu);
        unread = g_app.unread_bus_count;
    }
    std::string lbl = (unread > 0)
        ? ("🔗 Harness Bus (" + std::to_string(unread) + ")")
        : "🔗 Harness Bus";
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_app.bus_tab_label), lbl.c_str());
}

static void trigger_bus_reply_worker(zbus::BusMessage incoming, int port, bool is_auto_reply);

static void refresh_bus_feed_async() {
    std::vector<zbus::BusMessage> batch;
    bool reset = false;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(g_app.bus_mu);
        changed = zbus::poll_new_messages(g_app.bus_cursor, batch, reset);
        if (reset) {
            g_app.bus_messages.clear();
            g_app.auto_replied_ids.clear();
            g_app.unread_bus_count = 0;
        }
        for (const auto& m : batch) {
            g_app.bus_messages.push_back(m);
            if (g_app.bus_messages.size() > 200) {
                g_app.bus_messages.erase(g_app.bus_messages.begin());
            }
        }
    }
    if (!changed) return;

    bool initial = false;
    {
        std::lock_guard<std::mutex> lk(g_app.bus_mu);
        initial = !g_app.bus_initial_loaded;
        g_app.bus_initial_loaded = true;
    }

    run_ui([batch, reset, initial]() {
        if (reset && g_app.bus_buf) {
            gtk_text_buffer_set_text(g_app.bus_buf, "", 0);
            append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                              "<b>🔗 Z420 Agent Harness Bus</b> "
                              "<span size=\"small\">(~/.local/share/z420_agent_bus/bus.jsonl)</span>\n\n");
        }
        bool on_bus_tab = g_app.notebook &&
                          (gtk_notebook_get_current_page(reinterpret_cast<GtkNotebook*>(g_app.notebook)) == 1);
        bool auto_rep = g_app.bus_autoreply_chk &&
                        (gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_app.bus_autoreply_chk)) != 0);
        int port = current_selected_port();

        zbus::BusMessage auto_target;
        bool should_trigger_auto = false;
        bool hit_hop_cap = false;
        zbus::BusMessage cap_msg;

        for (const auto& m : batch) {
            append_bus_message_ui(m);
            if (!initial && m.from != "qwen4") {
                if (!on_bus_tab) {
                    std::lock_guard<std::mutex> lk(g_app.bus_mu);
                    g_app.unread_bus_count++;
                }
                if (auto_rep && (m.to == "qwen4" || m.to == "all") && m.kind != "system") {
                    std::lock_guard<std::mutex> lk(g_app.bus_mu);
                    if (g_app.auto_replied_ids.find(m.id) == g_app.auto_replied_ids.end()) {
                        g_app.auto_replied_ids.insert(m.id);
                        if (m.hop < m.max_hops) {
                            auto_target = m;
                            should_trigger_auto = true;
                        } else {
                            cap_msg = m;
                            hit_hop_cap = true;
                        }
                    }
                }
            }
        }
        update_bus_tab_badge_ui();

        if (hit_hop_cap) {
            zbus::BusMessage notice;
            notice.from = "qwen4";
            notice.to = cap_msg.from;
            notice.kind = "system";
            notice.thread_id = cap_msg.thread_id;
            notice.reply_to = cap_msg.id;
            notice.hop = cap_msg.hop;
            notice.max_hops = cap_msg.max_hops;
            notice.body = "🛑 Harness hop budget reached (" + std::to_string(cap_msg.hop) + "/" +
                          std::to_string(cap_msg.max_hops) + "). Auto-Reply paused safely.";
            zbus::append_message(notice);
        } else if (should_trigger_auto && !g_app.bus_busy.load() && !g_app.generating.load()) {
            std::thread(trigger_bus_reply_worker, auto_target, port, true).detach();
        }
    });
}

// -----------------------------------------------------------------------------
// LLM Helper for Harness Bus Operations (Draft / Reply / Live 2-Turn Relay)
// -----------------------------------------------------------------------------
static std::string run_single_llm_turn(
    int port,
    const std::string& sys_prompt,
    const std::string& user_prompt,
    int max_tokens,
    int think_budget,
    bool use_devvault_hdrs,
    double& out_tg_tps,
    std::string& out_err
) {
    std::ostringstream body;
    body << "{\"model\":\"" << kModelId << "\",\"stream\":false,"
         << "\"max_tokens\":" << max_tokens << ","
         << "\"temperature\":0.6,\"think_temperature\":0.6,\"top_p\":0.95,\"top_k\":20,\"presence_penalty\":0.8,";
    if (think_budget <= 0) {
        body << "\"reasoning_effort\":\"none\",\"chat_template_kwargs\":{\"enable_thinking\":false},";
    } else {
        body << "\"reasoning_effort\":\"low\",\"thinking_budget_tokens\":" << think_budget << ",";
    }
    body << "\"messages\":["
         << "{\"role\":\"system\",\"content\":\"" << json_escape(sys_prompt) << "\"},"
         << "{\"role\":\"user\",\"content\":\"" << json_escape(user_prompt) << "\"}"
         << "]}";

    std::vector<std::pair<std::string, std::string>> hdrs;
    if (port == 8098) {
        hdrs.push_back({"X-DevVault-Rules", use_devvault_hdrs ? "on" : "off"});
        hdrs.push_back({"X-DevVault-Rag", use_devvault_hdrs ? "auto" : "off"});
        hdrs.push_back({"X-DevVault-Vaults", "tech,personal"});
        hdrs.push_back({"X-DevVault-Ontology-Gate", "off"});
        hdrs.push_back({"X-DevVault-Syntax-Gate", "off"});
    }

    ChatRoundResult r = http_post_chat(port, body.str(), hdrs, false, nullptr, nullptr, nullptr);
    out_tg_tps = r.tg_tps;
    if (!r.http_ok) {
        out_err = r.error_msg;
        return "";
    }
    return trim_ws(strip_leaked_think_blocks(r.assistant_text));
}

static void trigger_bus_reply_worker(zbus::BusMessage incoming, int port, bool is_auto_reply) {
    if (g_app.bus_busy.exchange(true)) return;
    run_ui([]() {
        if (g_app.bus_reply_btn) gtk_widget_set_sensitive(g_app.bus_reply_btn, 0);
        if (g_app.bus_draft_btn) gtk_widget_set_sensitive(g_app.bus_draft_btn, 0);
        if (g_app.bus_relay_btn) gtk_widget_set_sensitive(g_app.bus_relay_btn, 0);
    });

    if (probe_http_health(port) != ServerState::Ready) {
        run_ui([port]() {
            append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                              "<span foreground=\"#C62828\"><i>[Qwen4 :" + std::to_string(port) +
                              " is offline — start Qwen4 before replying.]</i></span>\n\n");
        });
    } else {
        std::string sys =
            "You are Qwen4 (Qwen4-35B-A3B on Tom's HP Z420 Dual-P6000), participating in a structured "
            "multi-agent Harness Bus conversation with peer agent '" + incoming.from + "'. "
            "Reply concisely, accurately, and constructively (<= 180 words unless code is requested). "
            "Stay strictly grounded in HP Z420 realities (Ivy Bridge AVX1+F16C, Pascal sm_61 __dp4a, no Tensor Cores, no AVX2/FMA).";

        std::string usr =
            "Incoming Harness Bus Envelope:\n"
            "From: " + incoming.from + " | Kind: " + incoming.kind +
            " | Thread: " + incoming.thread_id +
            " | Hop: " + std::to_string(incoming.hop) + "/" + std::to_string(incoming.max_hops) + "\n\n" +
            incoming.body + "\n\nWrite your reply to " + incoming.from + ":";

        double tps = 0.0;
        std::string err;
        std::string reply = run_single_llm_turn(port, sys, usr, 4096, 2048, true, tps, err);
        if (!reply.empty()) {
            zbus::BusMessage out;
            out.from = "qwen4";
            out.to = incoming.from;
            out.kind = "reply";
            out.thread_id = incoming.thread_id;
            out.reply_to = incoming.id;
            out.hop = incoming.hop + 1;
            out.max_hops = incoming.max_hops;
            char mbuf[96];
            if (tps > 0.0) {
                std::snprintf(mbuf, sizeof(mbuf), "Qwen4-35B (:%d, %.1f tok/s%s)",
                              port, tps, is_auto_reply ? ", auto" : "");
            } else {
                std::snprintf(mbuf, sizeof(mbuf), "Qwen4-35B (:%d%s)",
                              port, is_auto_reply ? ", auto" : "");
            }
            out.sender_model = mbuf;
            out.body = reply;
            zbus::append_message(out);
            refresh_bus_feed_async();
        } else {
            run_ui([err]() {
                char* esc = g_markup_escape_text(err.c_str(), -1);
                append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                                  std::string("<span foreground=\"#C62828\"><i>[Harness reply error: ") +
                                  esc + "]</i></span>\n\n");
                g_free(esc);
            });
        }
    }

    g_app.bus_busy.store(false);
    run_ui([]() {
        if (g_app.bus_reply_btn) gtk_widget_set_sensitive(g_app.bus_reply_btn, 1);
        if (g_app.bus_draft_btn) gtk_widget_set_sensitive(g_app.bus_draft_btn, 1);
        if (g_app.bus_relay_btn) gtk_widget_set_sensitive(g_app.bus_relay_btn, 1);
    });
}

static void bus_draft_and_send_worker(std::string topic, std::string target, std::string kind, int port) {
    if (g_app.bus_busy.exchange(true)) return;
    run_ui([]() {
        if (g_app.bus_reply_btn) gtk_widget_set_sensitive(g_app.bus_reply_btn, 0);
        if (g_app.bus_draft_btn) gtk_widget_set_sensitive(g_app.bus_draft_btn, 0);
        if (g_app.bus_relay_btn) gtk_widget_set_sensitive(g_app.bus_relay_btn, 0);
    });

    std::string sys =
        "You are Qwen4 (Qwen4-35B-A3B on Tom's HP Z420), acting as Orchestrator on the Z420 Agent Harness Bus. "
        "Draft a crisp, structured inter-agent message (" + kind + ") addressed to '" + target +
        "' based on Tom's prompt. Keep it concise (<= 140 words) with a clear actionable question or handoff.";
    double tps = 0.0;
    std::string err;
    std::string drafted = run_single_llm_turn(port, sys, topic, 2048, 1536, true, tps, err);
    if (!drafted.empty()) {
        zbus::BusMessage m;
        m.from = "qwen4";
        m.to = target;
        m.kind = kind;
        m.hop = 0;
        m.max_hops = 4;
        char mbuf[80];
        if (tps > 0.0) std::snprintf(mbuf, sizeof(mbuf), "Qwen4-35B (:%d, %.1f tok/s)", port, tps);
        else std::snprintf(mbuf, sizeof(mbuf), "Qwen4-35B (:%d)", port);
        m.sender_model = mbuf;
        m.body = drafted;
        zbus::append_message(m);
        refresh_bus_feed_async();
    } else {
        run_ui([err]() {
            char* esc = g_markup_escape_text(err.c_str(), -1);
            append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                              std::string("<span foreground=\"#C62828\"><i>[Draft error: ") + esc + "]</i></span>\n\n");
            g_free(esc);
        });
    }

    g_app.bus_busy.store(false);
    run_ui([]() {
        if (g_app.bus_reply_btn) gtk_widget_set_sensitive(g_app.bus_reply_btn, 1);
        if (g_app.bus_draft_btn) gtk_widget_set_sensitive(g_app.bus_draft_btn, 1);
        if (g_app.bus_relay_btn) gtk_widget_set_sensitive(g_app.bus_relay_btn, 1);
    });
}

// Live 2-Turn Harness Relay Demo:
// - If Bob (:8080) is online, runs Qwen4 (:8098) -> Bob (:8080) -> Qwen4 (:8098) live on bus.jsonl!
// - If Bob (:8080) is offline (because Dual-P6000 VRAM holds Qwen4), runs a live Dual-Role Relay:
//   Qwen4 Orchestrator (:8098 DevVault-grounded) -> Qwen4 Reviewer (:8099 Race) -> Qwen4 Synthesis!
static void bus_live_relay_worker(std::string topic) {
    if (g_app.bus_busy.exchange(true)) return;
    run_ui([]() {
        if (g_app.bus_reply_btn) gtk_widget_set_sensitive(g_app.bus_reply_btn, 0);
        if (g_app.bus_draft_btn) gtk_widget_set_sensitive(g_app.bus_draft_btn, 0);
        if (g_app.bus_relay_btn) gtk_widget_set_sensitive(g_app.bus_relay_btn, 0);
    });

    if (topic.empty()) {
        topic = "Design a 3-point checklist for verifying a new C++17 native tool on Tom's HP Z420 "
                "(Ivy Bridge E5-2697 v2 + Dual Quadro P6000 sm_61).";
    }

    bool q8098 = (probe_http_health(8098) == ServerState::Ready);
    bool q8099 = (probe_http_health(8099) == ServerState::Ready);
    bool bob8080 = (probe_http_health(8080) == ServerState::Ready);
    int q_port = q8098 ? 8098 : (q8099 ? 8099 : 0);

    if (q_port == 0) {
        run_ui([]() {
            append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                              "<span foreground=\"#C62828\"><i>[Live Relay requires Qwen4 :8098 or :8099 online.]</i></span>\n\n");
        });
    } else {
        std::string peer_id = bob8080 ? "bob" : "qwen4-reviewer";
        int peer_port = bob8080 ? 8080 : (q8099 ? 8099 : q_port);
        std::string peer_label = bob8080 ? "Bob Ornith (:8080)" : "Qwen4 Reviewer (Race :8099)";

        if (!bob8080) {
            zbus::BusMessage sysn;
            sysn.from = "qwen4";
            sysn.to = "all";
            sysn.kind = "system";
            sysn.hop = 0;
            sysn.max_hops = 3;
            sysn.body = "⚡ Starting Live Dual-Role Harness Relay (Qwen4 Orchestrator :" +
                        std::to_string(q_port) + " ↔ Qwen4 Reviewer :" + std::to_string(peer_port) +
                        " — Bob :8080 is parked while Qwen4 holds Dual-P6000 VRAM).";
            zbus::append_message(sysn);
            refresh_bus_feed_async();
        }

        // Hop 0: Qwen4 Orchestrator -> Peer
        double tps0 = 0.0;
        std::string err0;
        std::string m0_body = run_single_llm_turn(
            q_port,
            "You are Qwen4 (Orchestrator) on the Z420 Harness Bus. Send a concise task proposal (<= 110 words) to " +
            peer_id + " asking for a strict technical critique.",
            topic, 2048, 1536, true, tps0, err0);

        if (!m0_body.empty()) {
            zbus::BusMessage m0;
            m0.from = "qwen4";
            m0.to = peer_id;
            m0.kind = "task";
            m0.hop = 0;
            m0.max_hops = 3;
            char mb0[80];
            std::snprintf(mb0, sizeof(mb0), "Qwen4 Orch (:%d, %.1f tok/s)", q_port, tps0);
            m0.sender_model = mb0;
            m0.body = m0_body;
            zbus::append_message(m0);
            refresh_bus_feed_async();

            // Hop 1: Peer -> Qwen4
            double tps1 = 0.0;
            std::string err1;
            std::string m1_body = run_single_llm_turn(
                peer_port,
                "You are " + peer_label + " acting as an independent Reviewer on the Z420 Harness Bus. "
                "Critique Qwen4's proposal sharply (<= 110 words): highlight 1 strength and 1 concrete missing guardrail or edge case.",
                "Proposal from qwen4:\n\n" + m0_body,
                2048, bob8080 ? 384 : 1536, false, tps1, err1);

            if (!m1_body.empty()) {
                zbus::BusMessage m1;
                m1.from = peer_id;
                m1.to = "qwen4";
                m1.kind = "reply";
                m1.thread_id = m0.thread_id;
                m1.reply_to = m0.id;
                m1.hop = 1;
                m1.max_hops = 3;
                char mb1[96];
                std::snprintf(mb1, sizeof(mb1), "%s (%.1f tok/s)", peer_label.c_str(), tps1);
                m1.sender_model = mb1;
                m1.body = m1_body;
                zbus::append_message(m1);
                refresh_bus_feed_async();

                // Hop 2: Qwen4 Final Synthesis
                double tps2 = 0.0;
                std::string err2;
                std::string m2_body = run_single_llm_turn(
                    q_port,
                    "You are Qwen4 (Orchestrator) closing a 2-turn Harness Bus review. Synthesize the final agreed "
                    "action plan in <= 110 words incorporating the reviewer's edge case.",
                    "Original proposal:\n" + m0_body + "\n\nReviewer (" + peer_id + ") critique:\n" + m1_body,
                    2048, 1536, true, tps2, err2);

                if (!m2_body.empty()) {
                    zbus::BusMessage m2;
                    m2.from = "qwen4";
                    m2.to = peer_id;
                    m2.kind = "handoff";
                    m2.thread_id = m0.thread_id;
                    m2.reply_to = m1.id;
                    m2.hop = 2;
                    m2.max_hops = 3;
                    char mb2[80];
                    std::snprintf(mb2, sizeof(mb2), "Qwen4 Orch (:%d, %.1f tok/s)", q_port, tps2);
                    m2.sender_model = mb2;
                    m2.body = m2_body;
                    zbus::append_message(m2);
                    refresh_bus_feed_async();
                }
            }
        }
    }

    g_app.bus_busy.store(false);
    run_ui([]() {
        if (g_app.bus_reply_btn) gtk_widget_set_sensitive(g_app.bus_reply_btn, 1);
        if (g_app.bus_draft_btn) gtk_widget_set_sensitive(g_app.bus_draft_btn, 1);
        if (g_app.bus_relay_btn) gtk_widget_set_sensitive(g_app.bus_relay_btn, 1);
    });
}

// -----------------------------------------------------------------------------
// Main Chat Streaming / Verified Worker
// -----------------------------------------------------------------------------
static std::string compact_arg_preview(const std::string& s, size_t max_len = 64) {
    std::string out;
    for (char c : s) out += (c == '\n' || c == '\r') ? ' ' : c;
    if (out.size() > max_len) out = out.substr(0, max_len) + "...";
    return out;
}

static void stream_chat_worker(
    std::string prompt,
    int port,
    int effort_idx,
    bool show_think,
    bool verify_gate,
    bool use_devvault,
    bool use_tools
) {
    // 1. Handle "@bob <message>" / "@all <message>" direct Harness Bus shortcut from Chat tab!
    std::string lower_p = to_lower_ascii(prompt);
    if (lower_p.rfind("@bob ", 0) == 0 || lower_p.rfind("@all ", 0) == 0) {
        std::string target = (lower_p.rfind("@bob ", 0) == 0) ? "bob" : "all";
        std::string body = trim_ws(prompt.substr(5));
        if (!body.empty()) {
            zbus::BusMessage m;
            m.from = "qwen4";
            m.to = target;
            m.kind = "chat";
            m.hop = 0;
            m.max_hops = 4;
            m.sender_model = "Qwen4 GUI (Tom shortcut)";
            m.body = body;
            bool ok = zbus::append_message(m);
            refresh_bus_feed_async();
            run_ui([ok, target, m]() {
                if (ok) {
                    append_chat_markup(
                        "<span foreground=\"#0277BD\"><b>[📨 Sent #" + std::to_string(m.seq) +
                        " to @" + target + " on Z420 Harness Bus — open 🔗 Harness Bus tab to track replies]</b></span>\n\n");
                } else {
                    append_chat_markup("<span foreground=\"#C62828\"><b>[Failed to write Harness Bus]</b></span>\n\n");
                }
                gtk_widget_set_sensitive(g_app.send_btn, 1);
                gtk_widget_set_sensitive(g_app.stop_gen_btn, 0);
                g_app.generating.store(false);
            });
            return;
        }
    }

    // 2. Check "Remember: ..." persistent memory capture
    std::string remembered_fact;
    if (check_and_extract_remember(prompt, remembered_fact)) {
        append_fact_entry(remembered_fact);
        store_devvault_memory_async("Qwen4 Studio Memory: " + current_timestamp(), remembered_fact);
        std::string updated_facts = load_facts_text();
        run_ui([remembered_fact, updated_facts]() {
            char* esc = g_markup_escape_text(remembered_fact.c_str(), -1);
            append_chat_markup(std::string("<span foreground=\"#2E7D32\"><b>[💾 Saved to Qwen4 Memory &amp; DevVault: ") +
                               esc + "]</b></span>\n");
            g_free(esc);
            if (g_app.mem_buf) gtk_text_buffer_set_text(g_app.mem_buf, updated_facts.c_str(), -1);
        });
    }

    append_history_jsonl("user", prompt);

    // 3. Ensure target server is online
    if (probe_http_health(port, is_qwen4_proc_running()) != ServerState::Ready) {
        run_ui([port]() {
            append_chat_markup(
                "<span foreground=\"#D84315\"><i>[Qwen4 :" + std::to_string(port) +
                " is not ready. Click ▶ Start Qwen4 or wait for Dual-P6000 load to finish.]</i></span>\n\n");
            gtk_widget_set_sensitive(g_app.send_btn, 1);
            gtk_widget_set_sensitive(g_app.stop_gen_btn, 0);
            g_app.generating.store(false);
        });
        return;
    }

    // 4. Build system prompt (keep static prefix clean so sFNX KV cache hits across turns!)
    std::string facts = load_facts_text();
    std::string tool_policy = use_tools
        ? "Tools (BOUNDED READ-ONLY + HARNESS BUS): You have 8 tools (max 4 rounds/turn): "
          "devvault_search, devvault_expand, devvault_mcp, z420_hardware_sensors, list_project_dir, "
          "read_project_file, read_harness_bus, and send_to_peer_agent(to='bob'|'all', kind, body). "
          "To inspect files/DevVault/sensors or message Bob, emit an actual tool_call — NEVER narrate fake tool calls in plain text.\n"
        : "Tools are OFF for this turn; answer directly without tool calls.\n";

    std::string sys_prompt =
        "You are Qwen4 (Qwen4-35B-A3B-Uncensored-Q8_0-Z420), running 100% locally on Tom's HP Z420 Workstation "
        "(Dual NVIDIA Quadro P6000 48 GB GP102 sm_61, Intel Xeon E5-2697 v2 Ivy Bridge-EP, 128 GiB DDR3-1866 ECC) "
        "via custom sFNX + Split-Q8S MoE + DFlash2.\n" +
        tool_policy +
        "Address the owner as Tom. Be concise, strictly factual, and grounded in verified Z420 hardware/DevVault facts.\n\n"
        "[QWEN4 PERSISTENT MEMORY (~/.local/share/qwen4_z420/facts.md)]\n" + facts;

    std::string live_telem = "[LIVE Z420 TELEMETRY: " + read_gpu_telemetry() +
                             " | Xeon: " + read_cpu_temp() +
                             " | EDAC CE: " + std::to_string(read_edac_ce_total()) + "]";
    std::string outgoing_user = prompt + "\n\n" + live_telem;

    std::string base_messages = std::string("{\"role\":\"system\",\"content\":\"") + json_escape(sys_prompt) + "\"}";
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        g_app.history.push_back({"user", prompt, outgoing_user});
        if (g_app.history.size() > g_app.history_window_start &&
            (g_app.history.size() - g_app.history_window_start) > 20) {
            g_app.history_window_start = g_app.history.size() - 10;
            if (g_app.history_window_start < g_app.history.size() &&
                g_app.history[g_app.history_window_start].role != "user" &&
                g_app.history_window_start + 1 < g_app.history.size()) {
                ++g_app.history_window_start;
            }
        }
        for (size_t i = g_app.history_window_start; i < g_app.history.size(); ++i) {
            const std::string& c = !g_app.history[i].sent_content.empty()
                                       ? g_app.history[i].sent_content
                                       : g_app.history[i].content;
            base_messages += ",{\"role\":\"" + g_app.history[i].role +
                             "\",\"content\":\"" + json_escape(c) + "\"}";
        }
    }

    EffortProfile ep = get_effort_profile(effort_idx);
    bool do_stream = !(port == 8098 && verify_gate);

    run_ui([port, do_stream]() {
        if (!do_stream) {
            append_chat_markup(
                "<span foreground=\"#0277BD\" size=\"small\"><i>[🛡️ Running :8098 full Ontology + Ivy Bridge Syntax Gate...]</i></span>\n");
        }
        append_chat_markup("<b>Qwen4 (:" + std::to_string(port) + "):</b> ");
    });

    const int kMaxToolRounds = 4;
    std::vector<std::string> extra_turn_msgs;
    std::string final_reply;
    double tg_tps = 0.0, pp_tps = 0.0;
    long long reason_toks = 0;

    for (int round = 0; round <= kMaxToolRounds && !g_app.cancel_gen.load(); ++round) {
        std::ostringstream body;
        body << "{\"model\":\"" << kModelId << "\",\"stream\":" << (do_stream ? "true" : "false") << ","
             << "\"max_tokens\":" << ep.max_tokens << ","
             << "\"temperature\":" << ep.temperature << ","
             << "\"think_temperature\":" << ep.temperature << ","
             << "\"top_p\":0.95,\"top_k\":20,\"presence_penalty\":" << ep.presence_penalty << ",";
        if (!ep.enable_thinking) {
            body << "\"reasoning_effort\":\"none\",\"chat_template_kwargs\":{\"enable_thinking\":false},";
        } else {
            body << "\"reasoning_effort\":\"" << ep.effort << "\",\"thinking_budget_tokens\":" << ep.think_budget << ",";
        }
        if (use_tools) {
            body << "\"tools\":" << kQwen4ToolsJson << ",\"tool_choice\":\"auto\",";
        }
        body << "\"messages\":[" << base_messages;
        for (const auto& em : extra_turn_msgs) body << "," << em;
        body << "]}";

        std::vector<std::pair<std::string, std::string>> hdrs;
        if (port == 8098) {
            hdrs.push_back({"X-DevVault-Rules", use_devvault ? "on" : "off"});
            hdrs.push_back({"X-DevVault-Rag", use_devvault ? "auto" : "off"});
            hdrs.push_back({"X-DevVault-Vaults", "tech,personal"});
            hdrs.push_back({"X-DevVault-Ontology-Gate", verify_gate ? "on" : "off"});
            hdrs.push_back({"X-DevVault-Syntax-Gate", verify_gate ? "on" : "off"});
        }

        bool in_think = false;
        size_t silent_think_chars = 0;
        bool emitted_silent_badge = false;
        bool printed_dv_badge = false;

        auto on_hdrs = [&](const DevVaultHeaders& dh) {
            if (round != 0 || printed_dv_badge) return;
            std::string b = format_devvault_badge(dh);
            if (!b.empty()) {
                printed_dv_badge = true;
                run_ui([b]() {
                    char* esc = g_markup_escape_text(b.c_str(), -1);
                    append_chat_markup(std::string("\n<span foreground=\"#00695C\" size=\"small\"><i>") +
                                       esc + "</i></span>\n");
                    g_free(esc);
                });
            }
        };

        auto on_rc = [&](const std::string& rc) {
            if (rc.empty()) return;
            if (!show_think) {
                silent_think_chars += rc.size();
                return;
            }
            bool first = !in_think;
            in_think = true;
            run_ui([rc, first]() {
                if (first) append_chat_markup("\n<span foreground=\"#607D8B\" size=\"small\"><i>[Thinking] </i></span>");
                char* esc = g_markup_escape_text(rc.c_str(), -1);
                append_chat_markup(std::string("<span foreground=\"#607D8B\" size=\"small\"><i>") + esc + "</i></span>");
                g_free(esc);
            });
        };

        auto on_content = [&](const std::string& c) {
            if (c.empty()) return;
            bool close_th = in_think;
            in_think = false;
            size_t sc = 0;
            if (!show_think && silent_think_chars > 0 && !emitted_silent_badge) {
                sc = silent_think_chars;
                emitted_silent_badge = true;
            }
            run_ui([c, close_th, sc]() {
                if (close_th) {
                    append_chat_markup("<span foreground=\"#607D8B\" size=\"small\"><i> [/Thinking]</i></span>\n");
                } else if (sc > 0) {
                    append_chat_markup("<span foreground=\"#607D8B\" size=\"small\"><i>[🧠 Reasoned silently: " +
                                       std::to_string(sc) + " chars]</i></span>\n");
                }
                append_chat_plain(c);
            });
        };

        ChatRoundResult rres = http_post_chat(port, body.str(), hdrs, do_stream, on_rc, on_content, on_hdrs);
        if (rres.tg_tps > 0.0) tg_tps = rres.tg_tps;
        if (rres.pp_tps > 0.0) pp_tps = rres.pp_tps;
        if (rres.reasoning_tokens > 0) reason_toks += rres.reasoning_tokens;

        if (in_think) {
            in_think = false;
            run_ui([]() {
                append_chat_markup("<span foreground=\"#607D8B\" size=\"small\"><i> [/Thinking]</i></span>\n");
            });
        }

        if (!rres.http_ok) {
            std::string err = rres.error_msg.empty() ? "[Inference request failed]" : rres.error_msg;
            run_ui([err]() {
                char* esc = g_markup_escape_text(err.c_str(), -1);
                append_chat_markup(std::string("\n<span foreground=\"#C62828\">") + esc + "</span>\n");
                g_free(esc);
            });
            break;
        }

        if (g_app.cancel_gen.load() || rres.tool_calls.empty() || !use_tools || round >= kMaxToolRounds) {
            // Mistake #16 guardrail: persist ONLY final-round clean text!
            if (!rres.assistant_text.empty()) {
                final_reply = strip_leaked_think_blocks(rres.assistant_text);
            }
            break;
        }

        // Serialize assistant tool_calls + execute each bounded tool
        std::ostringstream amsg;
        amsg << "{\"role\":\"assistant\",\"content\":";
        if (rres.assistant_text.empty()) amsg << "null";
        else amsg << "\"" << json_escape(rres.assistant_text) << "\"";
        amsg << ",\"tool_calls\":[";
        for (size_t k = 0; k < rres.tool_calls.size(); ++k) {
            if (k > 0) amsg << ",";
            if (rres.tool_calls[k].id.empty()) {
                rres.tool_calls[k].id = "call_" + std::to_string(round) + "_" + std::to_string(k);
            }
            if (rres.tool_calls[k].arguments.empty()) rres.tool_calls[k].arguments = "{}";
            amsg << "{\"id\":\"" << json_escape(rres.tool_calls[k].id)
                 << "\",\"type\":\"function\",\"function\":{\"name\":\""
                 << json_escape(rres.tool_calls[k].name) << "\",\"arguments\":\""
                 << json_escape(rres.tool_calls[k].arguments) << "\"}}";
        }
        amsg << "]}";
        extra_turn_msgs.push_back(amsg.str());

        for (const auto& tc : rres.tool_calls) {
            std::string start_b = "[🔧 Tool: " + tc.name + "(" + compact_arg_preview(tc.arguments) + ")]";
            run_ui([start_b]() {
                char* esc = g_markup_escape_text(start_b.c_str(), -1);
                append_chat_markup(std::string("\n<span foreground=\"#6A1B9A\" size=\"small\"><i>") + esc + "</i></span>");
                g_free(esc);
            });
            std::string ui_sum;
            std::string tout = execute_tool(tc.name, tc.arguments, ui_sum);
            if (tc.name == "send_to_peer_agent") refresh_bus_feed_async();
            run_ui([ui_sum]() {
                std::string done_b = " -> " + ui_sum;
                char* esc = g_markup_escape_text(done_b.c_str(), -1);
                append_chat_markup(std::string("<span foreground=\"#6A1B9A\" size=\"small\"><i>") + esc + "</i></span>\n");
                g_free(esc);
            });
            if (round == kMaxToolRounds - 1) {
                tout += "\n[Tool round limit reached. Give your final answer now.]";
            }
            std::ostringstream tmsg;
            tmsg << "{\"role\":\"tool\",\"tool_call_id\":\"" << json_escape(tc.id)
                 << "\",\"name\":\"" << json_escape(tc.name)
                 << "\",\"content\":\"" << json_escape(tout) << "\"}";
            extra_turn_msgs.push_back(tmsg.str());
        }
    }

    if (!final_reply.empty()) {
        append_history_jsonl("assistant", final_reply);
    }

    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        if (!final_reply.empty()) {
            g_app.history.push_back({"assistant", final_reply, final_reply});
            g_app.last_reply = final_reply;
        }
        if (tg_tps > 0.0) {
            char sbuf[128];
            if (pp_tps > 0.0) {
                std::snprintf(sbuf, sizeof(sbuf), "⚡ %.1f t/s | PP %.0f t/s", tg_tps, pp_tps);
            } else {
                std::snprintf(sbuf, sizeof(sbuf), "⚡ %.1f t/s", tg_tps);
            }
            g_app.last_speed_str = sbuf;
        }
    }

    run_ui([tg_tps, pp_tps, reason_toks]() {
        if (tg_tps > 0.0) {
            char tag[160];
            if (reason_toks > 0) {
                std::snprintf(tag, sizeof(tag),
                              "\n<span foreground=\"#2E7D32\" size=\"small\">[⚡ Decode: %.1f tok/s | PP: %.0f tok/s | Think: %lld tok]</span>\n\n",
                              tg_tps, pp_tps, reason_toks);
            } else {
                std::snprintf(tag, sizeof(tag),
                              "\n<span foreground=\"#2E7D32\" size=\"small\">[⚡ Decode: %.1f tok/s | PP: %.0f tok/s]</span>\n\n",
                              tg_tps, pp_tps);
            }
            append_chat_markup(tag);
        } else {
            append_chat_plain("\n\n");
        }
        gtk_widget_set_sensitive(g_app.send_btn, 1);
        gtk_widget_set_sensitive(g_app.stop_gen_btn, 0);
        g_app.generating.store(false);
    });
}

// -----------------------------------------------------------------------------
// UI Callbacks
// -----------------------------------------------------------------------------
static std::string get_buffer_text_trimmed(GtkTextBuffer* buf) {
    if (!buf) return "";
    GtkTextIter s, e;
    gtk_text_buffer_get_start_iter(buf, &s);
    gtk_text_buffer_get_end_iter(buf, &e);
    char* raw = gtk_text_buffer_get_text(buf, &s, &e, 0);
    std::string out = raw ? raw : "";
    if (raw) g_free(raw);
    return trim_ws(out);
}

static void on_send_clicked(GtkWidget*, gpointer) {
    if (g_app.generating.load()) return;
    std::string prompt = get_buffer_text_trimmed(g_app.input_buf);
    if (prompt.empty()) return;

    gtk_text_buffer_set_text(g_app.input_buf, "", 0);
    char* esc = g_markup_escape_text(prompt.c_str(), -1);
    append_chat_markup(std::string("<b>Tom:</b> ") + esc + "\n");
    g_free(esc);

    g_app.generating.store(true);
    g_app.cancel_gen.store(false);
    gtk_widget_set_sensitive(g_app.send_btn, 0);
    gtk_widget_set_sensitive(g_app.stop_gen_btn, 1);

    int port = current_selected_port();
    int effort = gtk_combo_box_get_active(reinterpret_cast<GtkComboBox*>(g_app.effort_combo));
    bool show_th = gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_app.show_think_check)) != 0;
    bool vgate = gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_app.verify_gate_check)) != 0;
    bool devv = gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_app.devvault_check)) != 0;
    bool tools = gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_app.tools_check)) != 0;

    std::thread(stream_chat_worker, prompt, port, effort, show_th, vgate, devv, tools).detach();
}

static gboolean on_input_key_press(GtkWidget*, GdkEventKey* event, gpointer) {
    if ((event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) &&
        !(event->state & GDK_SHIFT_MASK)) {
        on_send_clicked(nullptr, nullptr);
        return 1;
    }
    return 0;
}

static void on_stop_gen_clicked(GtkWidget*, gpointer) {
    g_app.cancel_gen.store(true);
}

static void on_handoff_to_bob_clicked(GtkWidget*, gpointer) {
    std::string reply;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        reply = g_app.last_reply;
    }
    if (reply.empty()) {
        append_chat_markup("<span foreground=\"#EF6C00\"><i>[No Qwen4 reply yet to send to Bob.]</i></span>\n\n");
        return;
    }
    zbus::BusMessage m;
    m.from = "qwen4";
    m.to = "bob";
    m.kind = "handoff";
    m.hop = 0;
    m.max_hops = 4;
    m.sender_model = "Qwen4-35B-A3B (:" + std::to_string(current_selected_port()) + ")";
    m.body = reply;
    if (zbus::append_message(m)) {
        refresh_bus_feed_async();
        append_chat_markup("<span foreground=\"#0277BD\"><i>[📨 Handed off Qwen4's last reply to @bob on Harness Bus (#" +
                           std::to_string(m.seq) + ")]</i></span>\n\n");
    }
}

static void on_copy_clicked(GtkWidget*, gpointer) {
    std::string reply;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        reply = g_app.last_reply;
    }
    if (reply.empty()) return;
    GtkClipboard* cb = gtk_clipboard_get(gdk_atom_intern_static_string("CLIPBOARD"));
    if (cb) gtk_clipboard_set_text(cb, reply.c_str(), -1);
}

static void on_remember_reply_clicked(GtkWidget*, gpointer) {
    std::string reply;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        reply = g_app.last_reply;
    }
    if (reply.empty()) return;
    std::string one_line;
    for (char c : reply) one_line += (c == '\n' || c == '\r') ? ' ' : c;
    if (one_line.size() > 300) one_line = one_line.substr(0, 300) + "...";
    append_fact_entry(one_line);
    store_devvault_memory_async("Qwen4 Pinned Reply: " + current_timestamp(), one_line);
    std::string updated = load_facts_text();
    if (g_app.mem_buf) gtk_text_buffer_set_text(g_app.mem_buf, updated.c_str(), -1);
    append_chat_markup("<span foreground=\"#2E7D32\"><i>[💾 Pinned Qwen4's last reply to facts.md &amp; DevVault]</i></span>\n\n");
}

static void on_save_memory_clicked(GtkWidget*, gpointer) {
    if (!g_app.mem_buf) return;
    GtkTextIter s, e;
    gtk_text_buffer_get_start_iter(g_app.mem_buf, &s);
    gtk_text_buffer_get_end_iter(g_app.mem_buf, &e);
    char* raw = gtk_text_buffer_get_text(g_app.mem_buf, &s, &e, 0);
    if (raw) {
        save_facts_text(raw);
        g_free(raw);
        append_chat_markup("<span foreground=\"#2E7D32\"><i>[💾 Saved Qwen4 Long-Term Memory (facts.md)]</i></span>\n\n");
    }
}

static void on_clear_chat_clicked(GtkWidget*, gpointer) {
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        g_app.history.clear();
        g_app.history_window_start = 0;
        g_app.last_reply.clear();
    }
    ensure_memory_dir();
    std::ofstream(kHistoryFile, std::ios::trunc).close();
    gtk_text_buffer_set_text(g_app.chat_buf, "", 0);
    append_chat_markup(
        "<b>⚡ Qwen4-35B-A3B — Z420 Dual-P6000 Studio Note</b>\n"
        "<span size=\"small\">🧠 Persistent memory preserved (<tt>facts.md</tt>); chat cleared. Type <tt>@bob ...</tt> to message Bob on the Harness Bus.</span>\n\n");
}

static void on_pin_clicked(GtkWidget*, gpointer) {
    g_app.pinned = !g_app.pinned;
    gtk_window_set_keep_above(reinterpret_cast<GtkWindow*>(g_app.window), g_app.pinned ? 1 : 0);
    if (g_app.pinned) {
        gtk_window_stick(reinterpret_cast<GtkWindow*>(g_app.window));
        gtk_button_set_label(reinterpret_cast<GtkButton*>(g_app.pin_btn), "📌 Pinned");
    } else {
        gtk_window_unstick(reinterpret_cast<GtkWindow*>(g_app.window));
        gtk_button_set_label(reinterpret_cast<GtkButton*>(g_app.pin_btn), "📍 Unpinned");
    }
}

static void on_theme_clicked(GtkWidget*, gpointer) {
    g_app.dark_theme = !g_app.dark_theme;
    void* ctx = gtk_widget_get_style_context(g_app.window);
    if (g_app.dark_theme) {
        gtk_style_context_remove_class(ctx, "note-blueprint");
        gtk_style_context_add_class(ctx, "note-dark");
        gtk_button_set_label(reinterpret_cast<GtkButton*>(g_app.theme_btn), "☀️ Blueprint");
    } else {
        gtk_style_context_remove_class(ctx, "note-dark");
        gtk_style_context_add_class(ctx, "note-blueprint");
        gtk_button_set_label(reinterpret_cast<GtkButton*>(g_app.theme_btn), "🌙 Dark");
    }
}

static void on_server_toggle_clicked(GtkWidget*, gpointer) {
    ServerState st99 = probe_http_health(8099, is_qwen4_proc_running());
    ServerState st98 = probe_http_health(8098);
    if (st99 != ServerState::Down || st98 != ServerState::Down) {
        std::string cmd = std::string("\"") + kStackScript + "\" stop";
        int rc = std::system(cmd.c_str());
        (void)rc;
        append_chat_markup("<span foreground=\"#BF360C\"><i>[Stopped Qwen4 :8098 + :8099 stack — Dual-P6000 VRAM freed for Bob or other engines.]</i></span>\n\n");
    } else {
        append_chat_markup("<span foreground=\"#2E7D32\"><i>[Starting Qwen4-35B Dual-Port Stack (:8099 Race + :8098 DevVault Proxy)...]</i></span>\n\n");
        std::thread([]() {
            std::string out = run_exec_capture({kStackScript, "start"}, 8000, 2048);
            if (out.find("ERROR:") != std::string::npos) {
                run_ui([out]() {
                    char* esc = g_markup_escape_text(out.c_str(), -1);
                    append_chat_markup(std::string("<span foreground=\"#C62828\"><b>[") + esc + "]</b></span>\n\n");
                    g_free(esc);
                });
            }
        }).detach();
    }
}

// Harness Bus Tab Callbacks
static std::string current_bus_target() {
    if (!g_app.bus_target_combo) return "bob";
    int idx = gtk_combo_box_get_active(reinterpret_cast<GtkComboBox*>(g_app.bus_target_combo));
    if (idx == 1) return "all";
    return "bob";
}

static std::string current_bus_kind() {
    if (!g_app.bus_kind_combo) return "chat";
    int idx = gtk_combo_box_get_active(reinterpret_cast<GtkComboBox*>(g_app.bus_kind_combo));
    if (idx == 1) return "task";
    if (idx == 2) return "handoff";
    return "chat";
}

static void on_bus_send_direct_clicked(GtkWidget*, gpointer) {
    std::string body = get_buffer_text_trimmed(g_app.bus_input_buf);
    if (body.empty()) return;
    gtk_text_buffer_set_text(g_app.bus_input_buf, "", 0);

    zbus::BusMessage m;
    m.from = "qwen4";
    m.to = current_bus_target();
    m.kind = current_bus_kind();
    m.hop = 0;
    m.max_hops = 4;
    m.sender_model = "Qwen4 GUI (Direct)";
    m.body = body;
    zbus::append_message(m);
    refresh_bus_feed_async();
}

static gboolean on_bus_input_key_press(GtkWidget*, GdkEventKey* event, gpointer) {
    if ((event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) &&
        !(event->state & GDK_SHIFT_MASK)) {
        on_bus_send_direct_clicked(nullptr, nullptr);
        return 1;
    }
    return 0;
}

static void on_bus_draft_clicked(GtkWidget*, gpointer) {
    if (g_app.bus_busy.load()) return;
    std::string topic = get_buffer_text_trimmed(g_app.bus_input_buf);
    if (topic.empty()) {
        topic = "Introduce yourself to Bob on the Z420 Harness Bus and propose a quick Z420 check.";
    } else {
        gtk_text_buffer_set_text(g_app.bus_input_buf, "", 0);
    }
    std::thread(bus_draft_and_send_worker, topic, current_bus_target(), current_bus_kind(), current_selected_port()).detach();
}

static void on_bus_reply_latest_clicked(GtkWidget*, gpointer) {
    if (g_app.bus_busy.load()) return;
    zbus::BusMessage target;
    bool found = false;
    {
        std::lock_guard<std::mutex> lk(g_app.bus_mu);
        for (auto it = g_app.bus_messages.rbegin(); it != g_app.bus_messages.rend(); ++it) {
            if (it->from != "qwen4" && it->kind != "system" &&
                (it->to == "qwen4" || it->to == "all")) {
                target = *it;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                          "<span foreground=\"#EF6C00\"><i>[No incoming peer message to reply to yet.]</i></span>\n\n");
        return;
    }
    std::thread(trigger_bus_reply_worker, target, current_selected_port(), false).detach();
}

static void on_bus_relay_clicked(GtkWidget*, gpointer) {
    if (g_app.bus_busy.load()) return;
    std::string topic = get_buffer_text_trimmed(g_app.bus_input_buf);
    if (!topic.empty()) gtk_text_buffer_set_text(g_app.bus_input_buf, "", 0);
    std::thread(bus_live_relay_worker, topic).detach();
}

static void on_bus_clear_clicked(GtkWidget*, gpointer) {
    zbus::clear_bus();
    refresh_bus_feed_async();
}

static void on_notebook_switch_page(GtkNotebook*, GtkWidget*, guint page_num, gpointer) {
    if (page_num == 1) {
        {
            std::lock_guard<std::mutex> lk(g_app.bus_mu);
            g_app.unread_bus_count = 0;
        }
        update_bus_tab_badge_ui();
    }
}

// -----------------------------------------------------------------------------
// Periodic Telemetry & Harness Bus Watcher Timers
// -----------------------------------------------------------------------------
static gboolean on_bus_poll_tick(gpointer) {
    refresh_bus_feed_async();
    return 1;
}

static gboolean on_telemetry_tick(gpointer) {
    int sel_port = current_selected_port();
    bool auto_rep = g_app.bus_autoreply_chk &&
                    (gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_app.bus_autoreply_chk)) != 0);

    std::thread([sel_port, auto_rep]() {
        ServerState st98 = probe_http_health(8098);
        ServerState st99 = probe_http_health(8099, is_qwen4_proc_running());
        ServerState st80 = probe_http_health(8080);

        // Publish Qwen4 presence heartbeat onto Harness Bus
        zbus::PeerPresence me;
        me.agent_id = "qwen4";
        me.display_name = "Qwen4-35B Z420";
        me.gui_pid = static_cast<int>(getpid());
        me.llm_port = sel_port;
        ServerState active_st = (sel_port == 8098) ? st98 : st99;
        me.llm_status = (active_st == ServerState::Ready) ? "ready"
                      : (active_st == ServerState::Loading ? "loading" : "down");
        me.model = "Qwen4-35B-A3B-Q8_0";
        me.auto_reply = auto_rep;
        zbus::write_presence(me);

        zbus::PeerPresence bob_p;
        bool bob_known = zbus::read_presence("bob", bob_p);
        bool bob_gui_open = bob_known && bob_p.gui_alive;

        std::string gpu = read_gpu_telemetry();
        std::string cpu = read_cpu_temp();
        long long edac = read_edac_ce_total();
        std::string spd;
        {
            std::lock_guard<std::mutex> lk(g_app.mu);
            spd = g_app.last_speed_str;
        }
        size_t bus_cnt = 0;
        {
            std::lock_guard<std::mutex> lk(g_app.bus_mu);
            bus_cnt = g_app.bus_messages.size();
        }

        std::string srv_badge;
        if (st98 == ServerState::Ready && st99 == ServerState::Ready) srv_badge = "🟢 :8098+:8099";
        else if (st99 == ServerState::Ready) srv_badge = "🟢 :8099 Race";
        else if (st99 == ServerState::Loading || st98 == ServerState::Loading) srv_badge = "🟡 LOADING";
        else srv_badge = "⚪ IDLE (VRAM Free)";

        bool any_up = (st98 != ServerState::Down || st99 != ServerState::Down);
        std::string edac_s = (edac >= 0) ? (" | EDAC:" + std::to_string(edac)) : "";
        std::string status = srv_badge + " | " + spd + " | " + gpu + " | Xeon:" + cpu + edac_s;

        std::string peer_line =
            std::string("Peer Bob GUI: ") + (bob_gui_open ? "🟢 Open" : "⚪ Closed") +
            (bob_gui_open && bob_p.auto_reply ? " (Auto-Reply ON)" : "") +
            " | Bob :8080: " + (st80 == ServerState::Ready ? "🟢 Online" : "⚪ Parked") +
            " | Bus: " + std::to_string(bus_cnt) + " msgs";

        run_ui([any_up, status, peer_line]() {
            if (g_app.status_label) {
                gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_app.status_label), status.c_str());
            }
            if (g_app.server_btn) {
                gtk_button_set_label(reinterpret_cast<GtkButton*>(g_app.server_btn),
                                     any_up ? "⏹ Stop VRAM" : "▶ Start Qwen4");
            }
            if (g_app.bus_peer_label) {
                gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_app.bus_peer_label), peer_line.c_str());
            }
        });
    }).detach();
    return 1;
}

static void restore_persistent_session() {
    gtk_text_buffer_set_text(g_app.chat_buf, "", 0);
    std::vector<ChatMessage> past = load_recent_history(12);
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        g_app.history = past;
        g_app.history_window_start = 0;
        for (auto it = past.rbegin(); it != past.rend(); ++it) {
            if (it->role == "assistant") {
                g_app.last_reply = it->content;
                break;
            }
        }
    }
    append_chat_markup(
        "<b>⚡ Qwen4-35B-A3B — Z420 Dual-P6000 Studio Note</b>\n"
        "<span size=\"small\">Dual-Port: <b>:8098</b> Day-to-Day DevVault v3.3 · <b>:8099</b> Raw sFNX+DFlash2 · "
        "<b>🔗 Harness Bus</b> connected to Bob. " +
        (past.empty() ? std::string("</span>\n\n")
                      : "Restored <b>" + std::to_string(past.size()) + "</b> recent messages.</span>\n\n"));

    for (const auto& msg : past) {
        char* esc = g_markup_escape_text(msg.content.c_str(), -1);
        if (msg.role == "user") append_chat_markup(std::string("<b>Tom:</b> ") + esc + "\n");
        else append_chat_markup(std::string("<b>Qwen4:</b> ") + esc + "\n\n");
        g_free(esc);
    }
}

// -----------------------------------------------------------------------------
// Headless Self-Tests (--self-test & --self-test-live)
// -----------------------------------------------------------------------------
static int run_self_test(bool include_live) {
    int passed = 0, failed = 0;
    auto check = [&](const char* label, bool ok, const std::string& detail = "") {
        if (ok) {
            ++passed;
            std::printf("[PASS] %s\n", label);
        } else {
            ++failed;
            std::printf("[FAIL] %s (%s)\n", label, detail.c_str());
        }
    };

    // 1. SSE delta + reasoning + tool_calls + timings parser
    {
        ChatRoundResult rr;
        std::string c, rc;
        std::string s1 = R"({"choices":[{"index":0,"delta":{"reasoning_content":"Checking flags."}}]})";
        std::string s2 = R"({"choices":[{"index":0,"delta":{"tool_calls":[{"index":0,"id":"c1","type":"function","function":{"name":"send_to_peer_agent","arguments":"{\"to\":\"bob\","}}]}}]})";
        std::string s3 = R"({"choices":[{"finish_reason":"tool_calls","index":0,"delta":{"tool_calls":[{"index":0,"function":{"arguments":"\"body\":\"hi\"}"}}]}}],"timings":{"predicted_per_second":145.4,"prompt_per_second":920.1}})";
        bool ok1 = parse_sse_data_line(s1, rr, c, rc);
        std::string got_rc = rc;
        bool ok2 = parse_sse_data_line(s2, rr, c, rc);
        bool ok3 = parse_sse_data_line(s3, rr, c, rc);
        check("SSE reasoning + tool_calls + timings parse",
              ok1 && ok2 && ok3 && got_rc == "Checking flags." &&
              rr.tool_calls.size() == 1 && rr.tool_calls[0].name == "send_to_peer_agent" &&
              rr.tool_calls[0].arguments == "{\"to\":\"bob\",\"body\":\"hi\"}" &&
              rr.tg_tps > 145.0 && rr.pp_tps > 900.0);
    }

    // 2. X-DevVault-* header parsing + badge formatting
    {
        DevVaultHeaders h;
        std::string raw =
            "HTTP/1.1 200 OK\r\n"
            "X-DevVault-Rules: on\r\n"
            "X-DevVault-Rag: cache-hit\r\n"
            "X-DevVault-Citations: item_id=997\r\n"
            "X-DevVault-Rag-Ms: 0.1\r\n"
            "X-DevVault-Ontology: pass\r\n"
            "X-DevVault-Syntax: pass\r\n"
            "X-DevVault-Repaired: false\r\n";
        parse_devvault_headers(raw, h);
        std::string badge = format_devvault_badge(h);
        check("X-DevVault-* header parse + badge",
              h.rules == "on" && h.rag == "cache-hit" && h.ontology == "pass" &&
              badge.find("item_id=997") != std::string::npos &&
              badge.find("Ont:pass") != std::string::npos,
              badge);
    }

    // 3. Think-leak sanitizer
    {
        std::string lk, cl;
        check("think-leak matched strip",
              split_leaked_think_blocks("<think>step 1</think>\n\nFinal.", lk, cl) &&
              lk == "step 1" && cl == "Final.");
        check("think-leak inline preserved",
              !split_leaked_think_blocks("Use `</think>` carefully.", lk, cl) &&
              cl == "Use `</think>` carefully.");
    }

    // 4. Path jail & secret filtering
    {
        std::string canon, err;
        check("path jail allow sfnx-qwen4-35b",
              resolve_allowed_project_path("/mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/gui/qwen4_note.cpp",
                                           canon, err, false),
              err);
        check("path jail block /etc/passwd",
              !resolve_allowed_project_path("/etc/passwd", canon, err, false));
        check("secret filter blocks .env",
              is_secret_path_or_name("/mnt/storage_8tb_linux/python_projects/foo/.env"));
    }

    // 5. Read-only tools (DevVault + Sensors + Harness Bus tool on isolated temp dir)
    {
        std::string sum;
        std::string dv = execute_tool("devvault_search", R"({"query":"Qwen4-35B","vault":"tech","top_k":2})", sum);
        check("tool devvault_search", dv.find("item_id=") != std::string::npos, dv.substr(0, 120));

        std::string blk = execute_tool("devvault_mcp", R"({"tool":"devvault_store_note"})", sum);
        check("tool devvault_mcp mutating block", blk.find("[Blocked:") != std::string::npos, blk);

        char tmpl[] = "/tmp/z420_q4_toolbus_XXXXXX";
        char* td = mkdtemp(tmpl);
        if (td) {
            setenv("Z420_AGENT_BUS_DIR", td, 1);
            std::string sent = execute_tool(
                "send_to_peer_agent", R"({"to":"bob","kind":"task","body":"Self-test ping"})", sum);
            std::string rd = execute_tool("read_harness_bus", R"({"limit":5})", sum);
            check("tool send_to_peer_agent + read_harness_bus",
                  sent.find("seq=1") != std::string::npos && rd.find("Self-test ping") != std::string::npos,
                  sent + " | " + rd);
            unlink((std::string(td) + "/bus.jsonl").c_str());
            unlink((std::string(td) + "/bus.jsonl.lock").c_str());
            rmdir((std::string(td) + "/agents").c_str());
            rmdir(td);
            unsetenv("Z420_AGENT_BUS_DIR");
        }
    }

    // 6. Hardware telemetry + loopback health probe
    {
        long long edac = read_edac_ce_total();
        std::string gpu = read_gpu_telemetry();
        check("EDAC sysfs & GPU telemetry readable",
              edac >= 0 && gpu.find("G0:") != std::string::npos, gpu);
    }

    if (include_live) {
        ServerState s98 = probe_http_health(8098);
        ServerState s99 = probe_http_health(8099);
        check("live :8098 health OK", s98 == ServerState::Ready);
        check("live :8099 health OK", s99 == ServerState::Ready);

        // Live streaming round-trip to :8099 (immune to HTTP_PROXY)
        {
            std::string streamed;
            std::string body =
                std::string("{\"model\":\"") + kModelId +
                "\",\"stream\":true,\"max_tokens\":64,\"temperature\":0.2,\"reasoning_effort\":\"none\","
                "\"chat_template_kwargs\":{\"enable_thinking\":false},"
                "\"messages\":[{\"role\":\"user\",\"content\":\"Reply with exact text: QWEN4_GUI_STREAM_OK\"}]}";
            ChatRoundResult r = http_post_chat(
                8099, body, {}, true, nullptr,
                [&](const std::string& c) { streamed += c; }, nullptr);
            check("live :8099 SSE streaming completion",
                  r.http_ok && streamed.find("QWEN4_GUI_STREAM_OK") != std::string::npos,
                  r.error_msg + " | got=" + streamed.substr(0, 80));
        }

        // Live :8098 DevVault proxy completion (verifies X-DevVault-* headers + ruleset + RAG)
        {
            std::string body =
                std::string("{\"model\":\"") + kModelId +
                "\",\"stream\":false,\"max_tokens\":256,\"temperature\":0.2,\"reasoning_effort\":\"none\","
                "\"chat_template_kwargs\":{\"enable_thinking\":false},"
                "\"messages\":[{\"role\":\"user\",\"content\":\"In <=15 words, state whether AVX2 is allowed or banned on Tom's Z420 Xeon E5-2697 v2, and include the exact tag QWEN4_8098_OK.\"}]}";
            std::vector<std::pair<std::string, std::string>> hdrs = {
                {"X-DevVault-Rules", "on"}, {"X-DevVault-Rag", "auto"},
                {"X-DevVault-Ontology-Gate", "on"}, {"X-DevVault-Syntax-Gate", "on"}
            };
            ChatRoundResult r = http_post_chat(8098, body, hdrs, false, nullptr, nullptr, nullptr);
            std::string low = to_lower_ascii(r.assistant_text);
            check("live :8098 Day-to-Day proxy + X-DevVault headers",
                  r.http_ok && r.dv_hdrs.rules == "on" &&
                  low.find("avx2") != std::string::npos &&
                  r.assistant_text.find("QWEN4_8098_OK") != std::string::npos,
                  r.error_msg + " | badge=" + format_devvault_badge(r.dv_hdrs) +
                  " | got=" + r.assistant_text.substr(0, 140));
        }
    }

    std::printf("qwen4-note self-test: %d passed, %d failed\n", passed, failed);
    return (failed == 0) ? 0 : 1;
}

// -----------------------------------------------------------------------------
// Main Entrypoint
// -----------------------------------------------------------------------------
int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    if (argc >= 2 && std::strcmp(argv[1], "--self-test") == 0) {
        return run_self_test(false);
    }
    if (argc >= 2 && std::strcmp(argv[1], "--self-test-live") == 0) {
        return run_self_test(true);
    }

    g_set_prgname("qwen4-note");
    g_set_application_name("Qwen4-35B (Z420 Studio)");
    gtk_init(&argc, &argv);

    GtkCssProvider* provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, kStudioCss, -1, nullptr);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        reinterpret_cast<GtkStyleProvider*>(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(g_app.window), "⚡ Qwen4-35B — Z420 Studio Note (:8098 / :8099)");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(g_app.window), 650, 680);
    gtk_window_set_role(reinterpret_cast<GtkWindow*>(g_app.window), "qwen4-z420-studio-note");
    gtk_window_set_icon_from_file(reinterpret_cast<GtkWindow*>(g_app.window), kIconPath, nullptr);
    gtk_window_set_keep_above(reinterpret_cast<GtkWindow*>(g_app.window), 1);
    gtk_window_stick(reinterpret_cast<GtkWindow*>(g_app.window));
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.window), "note-blueprint");

    g_signal_connect_data(g_app.window, "destroy", reinterpret_cast<void*>(gtk_main_quit), nullptr, nullptr, 0);

    GtkWidget* root_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(g_app.window), root_vbox);

    // Compact 2-Row Top Control Bar
    GtkWidget* top_bar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_style_context_add_class(gtk_widget_get_style_context(top_bar), "header-strip");
    GtkWidget* top_row_1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget* top_row_2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

    g_app.mode_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.mode_combo), "day", "Day-to-Day :8098 (DevVault)");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.mode_combo), "race", "Race :8099 (Raw sFNX)");
    gtk_combo_box_set_active(reinterpret_cast<GtkComboBox*>(g_app.mode_combo), 0);
    gtk_widget_set_tooltip_text(g_app.mode_combo, "Switch between :8098 DevVault Proxy and :8099 Raw sFNX+DFlash2");

    g_app.effort_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.effort_combo), "auto", "Auto (32K)");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.effort_combo), "high", "High (32K)");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.effort_combo), "med",  "Med (16K)");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.effort_combo), "low",  "Low (4K)");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.effort_combo), "none", "Fast (Off)");
    gtk_combo_box_set_active(reinterpret_cast<GtkComboBox*>(g_app.effort_combo), 0);
    gtk_widget_set_tooltip_text(g_app.effort_combo, "Qwen4 reasoning_effort & thinking token budget (think_temperature=0.6)");

    g_app.pin_btn = gtk_button_new_with_label("📌 Pinned");
    gtk_widget_set_tooltip_text(g_app.pin_btn, "Keep floating Studio Note always on top");
    g_signal_connect_data(g_app.pin_btn, "clicked", reinterpret_cast<void*>(on_pin_clicked), nullptr, nullptr, 0);

    g_app.theme_btn = gtk_button_new_with_label("🌙 Dark");
    gtk_widget_set_tooltip_text(g_app.theme_btn, "Toggle Blueprint / Dark Slate theme");
    g_signal_connect_data(g_app.theme_btn, "clicked", reinterpret_cast<void*>(on_theme_clicked), nullptr, nullptr, 0);

    g_app.server_btn = gtk_button_new_with_label("⏹ Stop VRAM");
    gtk_widget_set_tooltip_text(g_app.server_btn, "Start or stop Qwen4 :8098 + :8099 Dual-P6000 stack");
    g_signal_connect_data(g_app.server_btn, "clicked", reinterpret_cast<void*>(on_server_toggle_clicked), nullptr, nullptr, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_row_1), g_app.mode_combo, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_row_1), g_app.effort_combo, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(top_row_1), g_app.server_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(top_row_1), g_app.theme_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(top_row_1), g_app.pin_btn, 0, 0, 0);

    g_app.show_think_check = gtk_check_button_new_with_label("🧠 Show Think");
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_app.show_think_check), 1);
    gtk_widget_set_tooltip_text(g_app.show_think_check, "Display live <think> reasoning trace (uncheck for compact silent badge)");

    g_app.verify_gate_check = gtk_check_button_new_with_label("🛡️ Verify Gate");
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_app.verify_gate_check), 0);
    gtk_widget_set_tooltip_text(g_app.verify_gate_check, "On :8098: run full Ontology OG-01..OG-23 + Ivy Bridge C/C++/Py syntax auto-repair gate (non-stream)");

    g_app.devvault_check = gtk_check_button_new_with_label("📚 DevVault");
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_app.devvault_check), 1);
    gtk_widget_set_tooltip_text(g_app.devvault_check, "Enable :8098 Z420 Ruleset + parallel DevVault Hybrid RAG");

    g_app.tools_check = gtk_check_button_new_with_label("🔧 Tools");
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_app.tools_check), 1);
    gtk_widget_set_tooltip_text(g_app.tools_check, "Enable bounded read-only Z420 tools + send_to_peer_agent Harness Bus tool");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_row_2), g_app.show_think_check, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_row_2), g_app.verify_gate_check, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_row_2), g_app.devvault_check, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_row_2), g_app.tools_check, 0, 0, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_bar), top_row_1, 0, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(top_bar), top_row_2, 0, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_vbox), top_bar, 0, 1, 0);

    // Notebook Tabs: [ 💬 Qwen4 Chat ] [ 🔗 Harness Bus ] [ 🧠 Memory ] [ 📖 User Guide ]
    g_app.notebook = gtk_notebook_new();
    g_signal_connect_data(g_app.notebook, "switch-page",
                          reinterpret_cast<void*>(on_notebook_switch_page), nullptr, nullptr, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_vbox), g_app.notebook, 1, 1, 0);

    // --- TAB 1: Qwen4 Chat ---
    GtkWidget* chat_tab = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(reinterpret_cast<GtkContainer*>(chat_tab), 6);

    GtkWidget* chat_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(chat_scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.chat_view = gtk_text_view_new();
    gtk_text_view_set_editable(reinterpret_cast<GtkTextView*>(g_app.chat_view), 0);
    gtk_text_view_set_cursor_visible(reinterpret_cast<GtkTextView*>(g_app.chat_view), 0);
    gtk_text_view_set_wrap_mode(reinterpret_cast<GtkTextView*>(g_app.chat_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(reinterpret_cast<GtkTextView*>(g_app.chat_view), 8);
    gtk_text_view_set_right_margin(reinterpret_cast<GtkTextView*>(g_app.chat_view), 8);
    gtk_text_view_set_top_margin(reinterpret_cast<GtkTextView*>(g_app.chat_view), 6);
    gtk_text_view_set_bottom_margin(reinterpret_cast<GtkTextView*>(g_app.chat_view), 6);
    g_app.chat_buf = gtk_text_view_get_buffer(reinterpret_cast<GtkTextView*>(g_app.chat_view));
    GtkTextIter end_it;
    gtk_text_buffer_get_end_iter(g_app.chat_buf, &end_it);
    g_app.end_mark = gtk_text_buffer_create_mark(g_app.chat_buf, "end", &end_it, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(chat_scroll), g_app.chat_view);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(chat_tab), chat_scroll, 1, 1, 0);

    GtkWidget* input_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(input_scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(input_scroll, -1, 68);
    g_app.input_view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(reinterpret_cast<GtkTextView*>(g_app.input_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(reinterpret_cast<GtkTextView*>(g_app.input_view), 6);
    gtk_text_view_set_right_margin(reinterpret_cast<GtkTextView*>(g_app.input_view), 6);
    gtk_text_view_set_top_margin(reinterpret_cast<GtkTextView*>(g_app.input_view), 4);
    gtk_text_view_set_bottom_margin(reinterpret_cast<GtkTextView*>(g_app.input_view), 4);
    g_app.input_buf = gtk_text_view_get_buffer(reinterpret_cast<GtkTextView*>(g_app.input_view));
    g_signal_connect_data(g_app.input_view, "key-press-event",
                          reinterpret_cast<void*>(on_input_key_press), nullptr, nullptr, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(input_scroll), g_app.input_view);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(chat_tab), input_scroll, 0, 1, 0);

    GtkWidget* btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    g_app.send_btn        = gtk_button_new_with_label("🚀 Send");
    g_app.stop_gen_btn    = gtk_button_new_with_label("⏹ Stop");
    g_app.handoff_bob_btn = gtk_button_new_with_label("📨 → Bob");
    GtkWidget* rem_btn    = gtk_button_new_with_label("💾 Remember");
    GtkWidget* copy_btn   = gtk_button_new_with_label("📋 Copy");
    GtkWidget* clear_btn  = gtk_button_new_with_label("🧹 Clear");

    gtk_widget_set_tooltip_text(g_app.handoff_bob_btn, "Send Qwen4's last reply straight to Bob on the shared Harness Bus");
    gtk_widget_set_tooltip_text(rem_btn, "Pin Qwen4's last reply into persistent memory (facts.md)");
    gtk_widget_set_sensitive(g_app.stop_gen_btn, 0);

    g_signal_connect_data(g_app.send_btn, "clicked", reinterpret_cast<void*>(on_send_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(g_app.stop_gen_btn, "clicked", reinterpret_cast<void*>(on_stop_gen_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(g_app.handoff_bob_btn, "clicked", reinterpret_cast<void*>(on_handoff_to_bob_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(rem_btn, "clicked", reinterpret_cast<void*>(on_remember_reply_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(copy_btn, "clicked", reinterpret_cast<void*>(on_copy_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(clear_btn, "clicked", reinterpret_cast<void*>(on_clear_chat_clicked), nullptr, nullptr, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), g_app.send_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), g_app.stop_gen_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), g_app.handoff_bob_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), rem_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), copy_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), clear_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(chat_tab), btn_row, 0, 1, 0);

    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(g_app.notebook),
                             chat_tab, gtk_label_new("💬 Qwen4 Chat"));

    // --- TAB 2: Shared Inter-Agent Harness Bus (Qwen4 <-> Bob) ---
    GtkWidget* bus_tab = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(reinterpret_cast<GtkContainer*>(bus_tab), 6);

    GtkWidget* bus_peer_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(bus_peer_box), "bus-strip");
    g_app.bus_peer_label = gtk_label_new("Peer Bob GUI: Checking... | Bus: 0 msgs");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(g_app.bus_peer_label), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_peer_box), g_app.bus_peer_label, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_tab), bus_peer_box, 0, 1, 0);

    GtkWidget* bus_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(bus_scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    g_app.bus_view = gtk_text_view_new();
    gtk_text_view_set_editable(reinterpret_cast<GtkTextView*>(g_app.bus_view), 0);
    gtk_text_view_set_cursor_visible(reinterpret_cast<GtkTextView*>(g_app.bus_view), 0);
    gtk_text_view_set_wrap_mode(reinterpret_cast<GtkTextView*>(g_app.bus_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(reinterpret_cast<GtkTextView*>(g_app.bus_view), 8);
    gtk_text_view_set_right_margin(reinterpret_cast<GtkTextView*>(g_app.bus_view), 8);
    gtk_text_view_set_top_margin(reinterpret_cast<GtkTextView*>(g_app.bus_view), 6);
    gtk_text_view_set_bottom_margin(reinterpret_cast<GtkTextView*>(g_app.bus_view), 6);
    g_app.bus_buf = gtk_text_view_get_buffer(reinterpret_cast<GtkTextView*>(g_app.bus_view));
    GtkTextIter bend_it;
    gtk_text_buffer_get_end_iter(g_app.bus_buf, &bend_it);
    g_app.bus_end_mark = gtk_text_buffer_create_mark(g_app.bus_buf, "bus_end", &bend_it, 0);
    append_buf_markup(g_app.bus_buf, g_app.bus_view, g_app.bus_end_mark,
                      "<b>🔗 Z420 Agent Harness Bus (Qwen4 ↔ Bob)</b>\n"
                      "<span size=\"small\">Shared flock-safe log: <tt>~/.local/share/z420_agent_bus/bus.jsonl</tt> · "
                      "CLI: <tt>z420-agent-bus tail</tt></span>\n\n");
    gtk_container_add(reinterpret_cast<GtkContainer*>(bus_scroll), g_app.bus_view);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_tab), bus_scroll, 1, 1, 0);

    GtkWidget* bus_cfg_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    g_app.bus_target_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.bus_target_combo), "bob", "To: Bob (@bob)");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.bus_target_combo), "all", "To: All (@all)");
    gtk_combo_box_set_active(reinterpret_cast<GtkComboBox*>(g_app.bus_target_combo), 0);

    g_app.bus_kind_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.bus_kind_combo), "chat", "chat");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.bus_kind_combo), "task", "task");
    gtk_combo_box_text_append(reinterpret_cast<GtkComboBoxText*>(g_app.bus_kind_combo), "handoff", "handoff");
    gtk_combo_box_set_active(reinterpret_cast<GtkComboBox*>(g_app.bus_kind_combo), 1);

    g_app.bus_autoreply_chk = gtk_check_button_new_with_label("🔁 Auto-Reply (<=4 hops)");
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_app.bus_autoreply_chk), 0);
    gtk_widget_set_tooltip_text(g_app.bus_autoreply_chk, "Automatically answer incoming Harness Bus messages addressed to Qwen4 (bounded by max_hops)");

    GtkWidget* bus_clear_btn = gtk_button_new_with_label("🧹 Clear Bus");
    g_signal_connect_data(bus_clear_btn, "clicked", reinterpret_cast<void*>(on_bus_clear_clicked), nullptr, nullptr, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_cfg_row), g_app.bus_target_combo, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_cfg_row), g_app.bus_kind_combo, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_cfg_row), g_app.bus_autoreply_chk, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(bus_cfg_row), bus_clear_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_tab), bus_cfg_row, 0, 1, 0);

    GtkWidget* bus_in_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(bus_in_scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(bus_in_scroll, -1, 56);
    g_app.bus_input_view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(reinterpret_cast<GtkTextView*>(g_app.bus_input_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(reinterpret_cast<GtkTextView*>(g_app.bus_input_view), 6);
    gtk_text_view_set_right_margin(reinterpret_cast<GtkTextView*>(g_app.bus_input_view), 6);
    g_app.bus_input_buf = gtk_text_view_get_buffer(reinterpret_cast<GtkTextView*>(g_app.bus_input_view));
    g_signal_connect_data(g_app.bus_input_view, "key-press-event",
                          reinterpret_cast<void*>(on_bus_input_key_press), nullptr, nullptr, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(bus_in_scroll), g_app.bus_input_view);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_tab), bus_in_scroll, 0, 1, 0);

    GtkWidget* bus_btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    g_app.bus_send_btn  = gtk_button_new_with_label("📨 Send Direct");
    g_app.bus_draft_btn = gtk_button_new_with_label("🤖 Qwen4 Draft → Bus");
    g_app.bus_reply_btn = gtk_button_new_with_label("💬 Reply Latest");
    g_app.bus_relay_btn = gtk_button_new_with_label("⚡ Live 2-Turn Relay");

    gtk_widget_set_tooltip_text(g_app.bus_draft_btn, "Ask Qwen4 to draft a structured handoff/task and publish it to the peer");
    gtk_widget_set_tooltip_text(g_app.bus_reply_btn, "Have Qwen4 read and reply to the latest incoming peer message");
    gtk_widget_set_tooltip_text(g_app.bus_relay_btn, "Run a live 2-turn harness demo (Qwen4↔Bob if :8080 online, else Qwen4 :8098↔:8099 Dual-Role)");

    g_signal_connect_data(g_app.bus_send_btn, "clicked", reinterpret_cast<void*>(on_bus_send_direct_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(g_app.bus_draft_btn, "clicked", reinterpret_cast<void*>(on_bus_draft_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(g_app.bus_reply_btn, "clicked", reinterpret_cast<void*>(on_bus_reply_latest_clicked), nullptr, nullptr, 0);
    g_signal_connect_data(g_app.bus_relay_btn, "clicked", reinterpret_cast<void*>(on_bus_relay_clicked), nullptr, nullptr, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_btn_row), g_app.bus_send_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_btn_row), g_app.bus_draft_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_btn_row), g_app.bus_reply_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_btn_row), g_app.bus_relay_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(bus_tab), bus_btn_row, 0, 1, 0);

    g_app.bus_tab_label = gtk_label_new("🔗 Harness Bus");
    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(g_app.notebook), bus_tab, g_app.bus_tab_label);

    // --- TAB 3: Persistent Long-Term Memory (facts.md) ---
    GtkWidget* mem_tab = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(reinterpret_cast<GtkContainer*>(mem_tab), 6);
    GtkWidget* mem_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(mem_scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    g_app.mem_view = gtk_text_view_new();
    gtk_text_view_set_editable(reinterpret_cast<GtkTextView*>(g_app.mem_view), 1);
    gtk_text_view_set_cursor_visible(reinterpret_cast<GtkTextView*>(g_app.mem_view), 1);
    gtk_text_view_set_wrap_mode(reinterpret_cast<GtkTextView*>(g_app.mem_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(reinterpret_cast<GtkTextView*>(g_app.mem_view), 8);
    gtk_text_view_set_right_margin(reinterpret_cast<GtkTextView*>(g_app.mem_view), 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.mem_view), "guide-view");
    g_app.mem_buf = gtk_text_view_get_buffer(reinterpret_cast<GtkTextView*>(g_app.mem_view));
    std::string initial_facts = load_facts_text();
    gtk_text_buffer_set_text(g_app.mem_buf, initial_facts.c_str(), -1);
    gtk_container_add(reinterpret_cast<GtkContainer*>(mem_scroll), g_app.mem_view);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(mem_tab), mem_scroll, 1, 1, 0);

    GtkWidget* save_mem_btn = gtk_button_new_with_label("💾 Save Memory (~/.local/share/qwen4_z420/facts.md)");
    g_signal_connect_data(save_mem_btn, "clicked", reinterpret_cast<void*>(on_save_memory_clicked), nullptr, nullptr, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(mem_tab), save_mem_btn, 0, 1, 0);

    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(g_app.notebook), mem_tab, gtk_label_new("🧠 Memory"));

    // --- TAB 4: User Guide & Harness Cheat Sheet ---
    GtkWidget* guide_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(guide_scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    GtkWidget* guide_view = gtk_text_view_new();
    gtk_text_view_set_editable(reinterpret_cast<GtkTextView*>(guide_view), 0);
    gtk_text_view_set_cursor_visible(reinterpret_cast<GtkTextView*>(guide_view), 0);
    gtk_text_view_set_wrap_mode(reinterpret_cast<GtkTextView*>(guide_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(reinterpret_cast<GtkTextView*>(guide_view), 10);
    gtk_text_view_set_right_margin(reinterpret_cast<GtkTextView*>(guide_view), 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(guide_view), "guide-view");
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(reinterpret_cast<GtkTextView*>(guide_view)), kUserGuideText, -1);
    gtk_container_add(reinterpret_cast<GtkContainer*>(guide_scroll), guide_view);
    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(g_app.notebook), guide_scroll, gtk_label_new("📖 User Guide"));

    // Bottom Telemetry Status Bar
    GtkWidget* status_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(status_box), "status-strip");
    g_app.status_label = gtk_label_new("Checking Dual Quadro P6000 & Qwen4 :8098/:8099...");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(g_app.status_label), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(status_box), g_app.status_label, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_vbox), status_box, 0, 1, 0);

    restore_persistent_session();
    refresh_bus_feed_async();

    gtk_widget_show_all(g_app.window);
    gtk_widget_grab_focus(g_app.input_view);

    on_telemetry_tick(nullptr);
    g_timeout_add(750, on_bus_poll_tick, nullptr);
    g_timeout_add(2500, on_telemetry_tick, nullptr);

    gtk_main();
    zbus::remove_presence("qwen4");
    return 0;
}
