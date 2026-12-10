#include "core/Common.hpp"
#include "core/Database.hpp"
#include "core/Ipc.hpp"
#include "core/TimerEngine.hpp"
#include "gui/TextRenderer.hpp"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <poll.h>
#include <string>
#include <vector>

namespace {

using namespace aegis;
using aegis::gui::Canvas;

constexpr int kWinW = 980;
constexpr int kWinH = 680;

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

namespace col {
constexpr uint32_t bg = 0x0B1220;
constexpr uint32_t card = 0x121D31;
constexpr uint32_t card2 = 0x18253D;
constexpr uint32_t border = 0x27395A;
constexpr uint32_t accent = 0x3B82F6;
constexpr uint32_t accentSoft = 0x1E3A8A;
constexpr uint32_t green = 0x22C55E;
constexpr uint32_t red = 0xEF4444;
constexpr uint32_t text = 0xE8EEF9;
constexpr uint32_t muted = 0x8FA3C0;
constexpr uint32_t white = 0xFFFFFF;
constexpr uint32_t dark = 0x0B1220;
}  // namespace col

struct Action {
    Rect rect;
    std::function<void()> fn;
    bool enabled = true;
};

class App {
public:
    App(Display* d, Window w, GC gc, int screen, XImage* img)
        : d_(d), w_(w), gc_(gc), screen_(screen), img_(img), canvas_(kWinW, kWinH) {
        (void)screen_;
        if (const char* env = std::getenv("AEGISGUARD_SOCKET")) socketPath_ = env;
        XSetWindowBackground(d_, w_, 0);
        refresh();
    }

    bool running() const { return running_; }
    bool dirty() const { return dirty_; }
    void clearDirty() { dirty_ = false; }

    void tick(int64_t now) {
        if (now - lastRefresh_ >= 2) refresh();
    }

    void handleEvent(XEvent& ev) {
        switch (ev.type) {
            case Expose:
                dirty_ = true;
                break;
            case ButtonPress:
                if (ev.xbutton.button == Button1) handleClick(ev.xbutton.x, ev.xbutton.y);
                break;
            case KeyPress:
                handleKey(ev.xkey);
                break;
            case ClientMessage:
                if (static_cast<Atom>(ev.xclient.message_type) ==
                    XInternAtom(d_, "WM_PROTOCOLS", False)) {
                    running_ = false;
                }
                break;
            default:
                break;
        }
    }

    // ================= drawing =================

    void draw(int64_t now) {
        actions_.clear();
        canvas_.fillRect(0, 0, kWinW, kWinH, col::bg);
        drawHeader();
        drawNav();
        switch (tab_) {
            case Tab::Blocker: drawBlocker(now); break;
            case Tab::Filters: drawFilters(); break;
            case Tab::Protection: drawProtection(now); break;
        }
        drawToast(now);
        drawFooter();
        std::memcpy(img_->data, canvas_.pixels(),
                    static_cast<size_t>(kWinW) * kWinH * sizeof(uint32_t));
        XPutImage(d_, w_, gc_, img_, 0, 0, 0, 0, kWinW, kWinH);
        XFlush(d_);
    }

private:
    enum class Tab { Blocker, Filters, Protection };

    // ---------- text helpers ----------

    int twidth(const std::string& s, int size, bool bold) {
        return canvas_.textWidth(s, size, bold);
    }

    void text(int x, int baseline, const std::string& s, int size, bool bold, uint32_t c,
              bool rtlAlign = false) {
        // For right-aligned Arabic the caller gives the right edge; handled
        // by textRight. Plain text draws left to right at x.
        canvas_.drawText(rtlAlign ? x - twidth(s, size, bold) : x, baseline, s, size, bold, c);
    }

    void textRight(int right, int baseline, const std::string& s, int size, bool bold,
                   uint32_t c) {
        text(right, baseline, s, size, bold, c, true);
    }

    void textCenter(const Rect& r, const std::string& s, int size, bool bold, uint32_t c) {
        const int asc = static_cast<int>(size * 0.72);
        const int base = r.y + (r.h + asc) / 2 - 1;
        text(r.x + (r.w - twidth(s, size, bold)) / 2, base, s, size, bold, c);
    }

    std::string clip(const std::string& s, int maxW, int size, bool bold) {
        if (twidth(s, size, bold) <= maxW) return s;
        std::string out = s;
        while (!out.empty() && twidth(out + "...", size, bold) > maxW) out.pop_back();
        return out + "...";
    }

    // ---------- widget helpers ----------

    void button(const Rect& r, const std::string& label, bool enabled, int style,
                std::function<void()> fn) {
        // style: 0 ghost, 1 primary, 2 danger
        uint32_t bgc = col::card2;
        uint32_t fgc = col::text;
        uint32_t brd = col::border;
        if (!enabled) {
            fgc = col::muted;
        } else if (style == 1) {
            bgc = col::accent;
            fgc = col::white;
            brd = col::accent;
        } else if (style == 2) {
            fgc = col::red;
            brd = col::red;
            bgc = col::card;
        }
        canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 8, bgc);
        canvas_.strokeRoundRect(r.x, r.y, r.w, r.h, 8, brd);
        textCenter(r, label, 13, false, fgc);
        actions_.push_back({r, std::move(fn), enabled});
    }

    void chip(const Rect& r, const std::string& label, bool selected,
              std::function<void()> fn) {
        canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 8,
                              selected ? col::accent : col::card2);
        canvas_.strokeRoundRect(r.x, r.y, r.w, r.h, 8,
                                selected ? col::accent : col::border);
        textCenter(r, label, 13, false, selected ? col::white : col::text);
        actions_.push_back({r, std::move(fn), true});
    }

    void toggleWidget(const Rect& r, bool on, std::function<void()> fn) {
        canvas_.fillRoundRect(r.x, r.y, r.w, r.h, r.h / 2,
                              on ? col::green : col::card2);
        canvas_.strokeRoundRect(r.x, r.y, r.w, r.h, r.h / 2,
                                on ? col::green : col::border);
        const int knob = r.h - 8;
        const int kx = on ? r.x + r.w - knob - 4 : r.x + 4;
        canvas_.fillCircle(kx + knob / 2, r.y + r.h / 2, knob / 2,
                           on ? col::white : col::muted);
        actions_.push_back({r, std::move(fn), true});
    }

    void card(const Rect& r) {
        canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 14, col::card);
        canvas_.strokeRoundRect(r.x, r.y, r.w, r.h, 14, col::border);
    }

    // ---------- chrome ----------

    void drawHeader() {
        // Shield logo.
        std::vector<std::pair<int, int>> hex;
        const int cx = 46, cy = 44, rad = 20;
        for (int i = 0; i < 6; ++i) {
            const double angle = (3.14159265358979 / 3.0) * i - 3.14159265358979 / 6.0;
            hex.emplace_back(cx + static_cast<int>(rad * std::cos(angle)),
                             cy + static_cast<int>(rad * std::sin(angle)));
        }
        canvas_.fillPolygon(hex, col::accent);
        canvas_.fillRoundRect(cx - 7, cy - 2, 14, 11, 2, col::white);
        canvas_.fillCircle(cx, cy + 2, 2, col::accent);
        canvas_.fillRect(cx - 1, cy + 2, 2, 4, col::accent);

        text(78, 42, "AegisGuard", 22, true, col::text);
        text(78, 64, "درع الحماية الشامل", 13, false, col::muted);

        // Connection pill.
        const Rect pill{kWinW - 36 - 176, 28, 176, 30};
        canvas_.fillRoundRect(pill.x, pill.y, pill.w, pill.h, 15, col::card);
        canvas_.strokeRoundRect(pill.x, pill.y, pill.w, pill.h, 15, col::border);
        canvas_.fillCircle(pill.x + 18, pill.y + pill.h / 2, 4,
                           connected_ ? col::green : col::red);
        text(pill.x + 30, pill.y + 20, connected_ ? "متصل بالخدمة" : "الخدمة متوقفة", 12, false,
             connected_ ? col::green : col::red);
    }

    void drawNav() {
        struct Def { const char* label; Tab tab; };
        const Def defs[3] = {{"حظر المواقع", Tab::Blocker},
                             {"الفلاتر الآمنة", Tab::Filters},
                             {"الحماية", Tab::Protection}};
        int x = 36;
        for (const auto& def : defs) {
            const int w = twidth(def.label, 14, false) + 44;
            const Rect r{x, 96, w, 34};
            const bool active = tab_ == def.tab;
            canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 17,
                                  active ? col::accent : col::card);
            if (!active) canvas_.strokeRoundRect(r.x, r.y, r.w, r.h, 17, col::border);
            textCenter(r, def.label, 14, false, active ? col::white : col::muted);
            const Tab t = def.tab;
            actions_.push_back({r, [this, t] { tab_ = t; dirty_ = true; }, true});
            x += w + 10;
        }
    }

    void drawFooter() {
        canvas_.hline(0, kWinW, 650, col::border);
        text(36, 672, "AegisGuard v1.0.0", 12, false, col::muted);
        const std::string brand = "Made by the L House";
        text((kWinW - twidth(brand, 13, false)) / 2, 672, brand, 13, false, col::text);
        textRight(kWinW - 36, 672, "aegisguard-suite", 12, false, col::muted);
    }

    void drawToast(int64_t now) {
        if (statusMsg_.empty() || now >= statusUntil_) return;
        const int w = twidth(statusMsg_, 12, false) + 40;
        const Rect r{kWinW - 36 - w, 604, w, 30};
        canvas_.fillRoundRect(r.x, r.y, r.w, r.h, 15, col::card2);
        canvas_.strokeRoundRect(r.x, r.y, r.w, r.h, 15,
                                statusIsError_ ? col::red : col::green);
        textCenter(r, statusMsg_, 12, false, statusIsError_ ? col::red : col::green);
    }

    // ---------- tabs ----------

    void drawBlocker(int64_t now) {
        card({36, 150, 908, 186});
        text(56, 184, "حظر موقع", 17, true, col::text);
        text(56, 204, "Block a website", 12, false, col::muted);

        const Rect input{56, 216, 560, 42};
        canvas_.fillRoundRect(input.x, input.y, input.w, input.h, 8, col::card2);
        canvas_.strokeRoundRect(input.x, input.y, input.w, input.h, 8, col::accent);
        if (input_.empty()) {
            text(input.x + 14, input.y + 27, "example.com أو رابط الموقع", 14, false,
                 col::muted);
        } else {
            text(input.x + 14, input.y + 27, input_, 14, false, col::text);
        }
        const int caret = input.x + 15 + twidth(input_, 14, false);
        canvas_.fillRect(caret, input.y + 11, 2, 20, col::accent);

        button({632, 216, 150, 42}, "احظر الآن", !input_.empty(), 1, [this] { doBlock(); });

        text(56, 282, "مدة الحظر", 13, false, col::muted);
        struct Chip { const char* label; int64_t seconds; };
        const Chip chips[5] = {{"دائم", 0}, {"ساعة", 3600}, {"4 ساعات", 14400},
                               {"24 ساعة", 86400}, {"7 أيام", 604800}};
        int cx = 56;
        for (const auto& c : chips) {
            const int cw = twidth(c.label, 13, false) + 28;
            const Rect r{cx, 292, cw, 30};
            const bool sel = selectedDuration_ == c.seconds;
            const int64_t secs = c.seconds;
            chip(r, c.label, sel, [this, secs] { selectedDuration_ = secs; dirty_ = true; });
            cx += cw + 8;
        }

        card({36, 348, 908, 292});
        text(56, 382, "المواقع المحظورة", 17, true, col::text);
        textRight(924, 382, std::to_string(blocks_.size()) + " محظور", 12, false, col::muted);

        if (blocks_.empty()) {
            textCenter({36, 420, 908, 80}, "لا يوجد حظر نشط حاليًا", 14, false, col::muted);
        } else {
            const int rowH = 40;
            for (size_t i = 0; i < blocks_.size() && i < 4; ++i) {
                const auto& b = blocks_[i];
                const Rect row{52, 396 + static_cast<int>(i) * rowH, 876, 34};
                canvas_.fillRoundRect(row.x, row.y, row.w, row.h, 8,
                                      i % 2 == 0 ? col::card2 : col::card);
                text(row.x + 12, row.y + 22, clip(b.domain, 420, 14, false), 14, false,
                     col::text);
                const bool locked = b.isLocked(now);
                const std::string remain =
                    b.mode == "permanent" ? "دائم" : "متبقي " + formatDuration(TimerEngine::remainingSeconds(b.expiresAt, now));
                textRight(row.x + row.w - 120, row.y + 21, remain, 12, false,
                          locked ? col::accent : col::muted);
                const Rect btn{row.x + row.w - 100, row.y + 5, 88, 24};
                if (locked) {
                    canvas_.fillRoundRect(btn.x, btn.y, btn.w, btn.h, 6, col::card);
                    canvas_.strokeRoundRect(btn.x, btn.y, btn.w, btn.h, 6, col::border);
                    textCenter(btn, "مقفل", 12, false, col::muted);
                } else {
                    canvas_.strokeRoundRect(btn.x, btn.y, btn.w, btn.h, 6, col::red);
                    textCenter(btn, "إزالة", 12, false, col::red);
                    const std::string domain = b.domain;
                    actions_.push_back({btn, [this, domain] { doUnblock(domain); }, true});
                }
            }
        }
        text(56, 624, "بعد تفعيل الحظر، أعد تشغيل المتصفح إن كان مفتوحًا.", 12, false,
             col::muted);
    }

    void drawFilters() {
        card({36, 150, 908, 490});

        text(56, 192, "درع المحتوى الإباحي", 16, true, col::text);
        text(56, 214, "حظر شامل لمواقع المحتوى الإباحي المعروفة على مستوى النظام", 13, false,
             col::muted);
        toggleWidget({862, 174, 58, 30}, adult_, [this] { setSetting("adult_filter", !adult_); });

        canvas_.hline(56, 924, 242, col::border);

        text(56, 276, "فرض البحث الآمن", 16, true, col::text);
        text(56, 298, "يجبر Google و Bing و YouTube على الوضع الآمن الصارم", 13, false,
             col::muted);
        toggleWidget({862, 258, 58, 30}, safe_, [this] { setSetting("safesearch", !safe_); });

        canvas_.hline(56, 924, 326, col::border);

        text(56, 362, "كيف يعمل؟", 16, true, col::text);
        const std::vector<std::string> lines = {
            "يكتب AegisGuard قسمًا محميًا داخل ملف /etc/hosts ثم يفرّغ ذاكرة DNS.",
            "يغطي الحظر جميع المتصفحات والتطبيقات، على Wi-Fi أو Ethernet أو VPN.",
            "يُحظر النطاق عبر IPv4 و IPv6 معًا حتى لا يمكن تجاوزه بسهولة.",
            "يُعطَّل DoH في Firefox تلقائيًا عبر نطاق canary عند تفعيل الفلاتر.",
            "بعد تفعيل الحظر، أعد تشغيل المتصفح إن كان مفتوحًا.",
        };
        int y = 394;
        for (const auto& l : lines) {
            canvas_.fillCircle(60, y - 4, 2, col::accent);
            text(72, y, l, 13, false, col::muted);
            y += 26;
        }
    }

    void drawProtection(int64_t now) {
        card({36, 150, 908, 260});
        text(56, 188, "حالة النظام", 17, true, col::text);

        canvas_.fillCircle(62, 220, 4, connected_ ? col::green : col::red);
        text(76, 225, "خدمة الخلفية", 14, false, col::text);
        textRight(924, 225, connected_ ? "نشطة" : "متوقفة", 13, false,
                  connected_ ? col::green : col::red);

        text(56, 254, "قاعدة البيانات", 14, false, col::text);
        textRight(924, 254, "/var/lib/aegisguard/aegisguard.db", 12, false, col::muted);

        text(56, 282, "ملف hosts", 14, false, col::text);
        textRight(924, 282,
                  hostsSection_ ? "القسم المحمي: نشط" : "القسم المحمي: فارغ", 12, false,
                  hostsSection_ ? col::green : col::muted);

        canvas_.hline(56, 924, 300, col::border);

        text(56, 330, "حظر خوادم DNS-over-HTTPS", 14, false, col::text);
        text(56, 350, "يمنع المتصفحات من تجاوز ملف hosts (يتطلب nftables)", 12, false,
             col::muted);
        toggleWidget({862, 318, 58, 30}, firewall_, [this] { setSetting("firewall", !firewall_); });

        button({56, 364, 170, 32}, "إعادة تطبيق الآن", connected_, 0, [this] {
            const auto r = send({"REAPPLY", {}});
            toast(r.ok ? "تم إعادة تطبيق ملف hosts" : translateErr(r.message), !r.ok);
        });

        card({36, 422, 908, 218});
        text(56, 458, "الاستمرارية", 16, true, col::text);
        text(56, 484, "الحظر يبقى فعّالًا حتى بعد حذف التطبيق من الجهاز - هذا بالتصميم.", 13,
             false, col::muted);
        text(56, 508, "للتنظيف الكامل بعد إزالة الحزمة:", 13, false, col::muted);
        text(56, 532, "sudo aegisctl cleanup --force --yes", 13, false, col::accent);

        if (cleanupArmed_ && now < cleanupArmedUntil_) {
            button({56, 566, 240, 36}, "اضغط مرة أخرى للتأكيد", true, 2, [this] {
                const auto r = send({"CLEANUP", {"force"}});
                toast(r.ok ? "تمت إزالة كل الحظر" : translateErr(r.message), !r.ok);
                cleanupArmed_ = false;
                refresh();
            });
        } else {
            cleanupArmed_ = false;
            button({56, 566, 240, 36}, "إزالة كل الحظر...", connected_, 2, [this, now] {
                cleanupArmed_ = true;
                cleanupArmedUntil_ = now + 4;
                dirty_ = true;
            });
        }
    }

    // ---------- interaction ----------

    void handleClick(int x, int y) {
        for (auto it = actions_.rbegin(); it != actions_.rend(); ++it) {
            if (it->rect.contains(x, y)) {
                if (it->enabled && it->fn) it->fn();
                dirty_ = true;
                return;
            }
        }
    }

    void handleKey(XKeyEvent& ev) {
        char buf[16];
        KeySym ks = NoSymbol;
        const int n = XLookupString(&ev, buf, sizeof buf, &ks, nullptr);
        if (ks == XK_Escape) {
            input_.clear();
            dirty_ = true;
            return;
        }
        if (tab_ != Tab::Blocker) return;
        if (ks == XK_BackSpace) {
            if (!input_.empty()) input_.pop_back();
            dirty_ = true;
            return;
        }
        if (ks == XK_Return || ks == XK_KP_Enter) {
            doBlock();
            return;
        }
        for (int i = 0; i < n; ++i) {
            const unsigned char ch = static_cast<unsigned char>(buf[i]);
            if (ch >= 32 && ch < 127 && input_.size() < 120) input_.push_back(static_cast<char>(ch));
        }
        dirty_ = true;
    }

    std::string translateErr(const std::string& msg) const {
        if (msg.find("locked by active timer") != std::string::npos)
            return "محظور بمؤقت نشط - لا يمكن الإزالة قبل انتهائه";
        if (msg.find("domain is not blocked") != std::string::npos) return "الموقع غير محظور";
        if (msg.find("invalid domain") != std::string::npos) return "اسم النطاق غير صالح";
        if (msg.find("Permission denied") != std::string::npos)
            return "صلاحية مرفوضة - أعد تسجيل الدخول أو أضف المستخدم لمجموعة aegisguard";
        if (msg.find("cannot connect") != std::string::npos) return "تعذر الاتصال بخدمة AegisGuard";
        if (msg.find("nft is not installed") != std::string::npos)
            return "nftables غير مثبت على النظام";
        if (msg.find("nft failed") != std::string::npos) return "فشل تطبيق قواعد جدار الحماية";
        return msg;
    }

    Response send(const Request& req) {
        std::string err;
        const Response r = sendRequest(socketPath_, req, err);
        if (!err.empty()) {
            connected_ = false;
            permDenied_ = err.find("Permission denied") != std::string::npos;
            Response bad;
            bad.ok = false;
            bad.message = err;
            return bad;
        }
        connected_ = true;
        return r;
    }

    void refresh() {
        lastRefresh_ = static_cast<int64_t>(std::time(nullptr));
        std::string err;
        const Response st = sendRequest(socketPath_, {"STATUS", {}}, err);
        if (!err.empty()) {
            connected_ = false;
            permDenied_ = err.find("Permission denied") != std::string::npos;
        } else {
            connected_ = true;
            adult_ = st.get("adult_filter") == "on";
            safe_ = st.get("safesearch") == "on";
            firewall_ = st.get("firewall") == "on";
            hostsSection_ = st.get("hosts_section") == "yes";
        }
        if (connected_) {
            const Response ls = sendRequest(socketPath_, {"LIST", {}}, err);
            blocks_.clear();
            if (err.empty()) {
                for (const auto& [k, v] : ls.fields) {
                    if (k != "block") continue;
                    const auto parts = split(v, '|');
                    if (parts.size() < 4) continue;
                    BlockInfo b;
                    b.domain = parts[0];
                    b.mode = parts[1];
                    try {
                        b.expiresAt = std::stoll(parts[2]);
                        b.createdAt = std::stoll(parts[3]);
                    } catch (...) {
                        continue;
                    }
                    blocks_.push_back(b);
                }
            }
        } else {
            blocks_.clear();
        }
        dirty_ = true;
    }

    void doBlock() {
        if (input_.empty()) return;
        const std::string domain = input_;
        const auto r = send({"BLOCK", {domain, std::to_string(selectedDuration_)}});
        if (r.ok) {
            input_.clear();
            toast("تم حظر " + domain, false);
            refresh();
        } else {
            toast(translateErr(r.message), true);
        }
        dirty_ = true;
    }

    void doUnblock(const std::string& domain) {
        const auto r = send({"UNBLOCK", {domain}});
        toast(r.ok ? "تمت إزالة حظر " + domain : translateErr(r.message), !r.ok);
        refresh();
        dirty_ = true;
    }

    void setSetting(const std::string& key, bool on) {
        const auto r = send({"SET", {key, on ? "on" : "off"}});
        toast(r.ok ? (on ? "تم التفعيل" : "تم الإيقاف") : translateErr(r.message), !r.ok);
        refresh();
        dirty_ = true;
    }

    void toast(const std::string& msg, bool error) {
        statusMsg_ = msg;
        statusIsError_ = error;
        statusUntil_ = static_cast<int64_t>(std::time(nullptr)) + 5;
    }

    std::string socketPath_ = kDefaultSocketPath;
    Display* d_;
    Window w_;
    GC gc_;
    int screen_;
    XImage* img_;
    Canvas canvas_;
    Tab tab_ = Tab::Blocker;
    std::vector<Action> actions_;

    std::string input_;
    int64_t selectedDuration_ = 0;
    std::vector<BlockInfo> blocks_;
    bool connected_ = false;
    bool permDenied_ = false;
    bool adult_ = false;
    bool safe_ = false;
    bool firewall_ = false;
    bool hostsSection_ = false;

    std::string statusMsg_;
    bool statusIsError_ = false;
    int64_t statusUntil_ = 0;
    int64_t lastRefresh_ = 0;
    bool running_ = true;
    bool dirty_ = true;
    bool cleanupArmed_ = false;
    int64_t cleanupArmedUntil_ = 0;
};

}  // namespace

int main() {
    Display* d = XOpenDisplay(nullptr);
    if (!d) {
        std::fprintf(stderr, "aegisguard: cannot open X display\n");
        return 1;
    }
    const int screen = DefaultScreen(d);
    if (DefaultDepth(d, screen) != 24 && DefaultDepth(d, screen) != 32) {
        std::fprintf(stderr, "aegisguard: unsupported X screen depth %d\n", DefaultDepth(d, screen));
        XCloseDisplay(d);
        return 1;
    }
    const Window root = RootWindow(d, screen);
    const int x = std::max(0, (DisplayWidth(d, screen) - kWinW) / 2);
    const int y = std::max(0, (DisplayHeight(d, screen) - kWinH) / 2);
    const Window w = XCreateSimpleWindow(d, root, x, y, kWinW, kWinH, 0,
                                        BlackPixel(d, screen), BlackPixel(d, screen));
    XStoreName(d, w, "AegisGuard");
    XClassHint hint{const_cast<char*>("aegisguard"), const_cast<char*>("AegisGuard")};
    XSetClassHint(d, w, &hint);
    XSizeHints sizeHints{};
    sizeHints.flags = PMinSize | PMaxSize;
    sizeHints.min_width = sizeHints.max_width = kWinW;
    sizeHints.min_height = sizeHints.max_height = kWinH;
    XSetWMNormalHints(d, w, &sizeHints);
    const Atom wmDelete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, w, const_cast<Atom*>(&wmDelete), 1);
    XSelectInput(d, w, ExposureMask | KeyPressMask | ButtonPressMask | StructureNotifyMask);
    const GC gc = XCreateGC(d, w, 0, nullptr);

    char* imgData = static_cast<char*>(std::calloc(static_cast<size_t>(kWinW) * kWinH, 4));
    XImage* img = XCreateImage(d, DefaultVisual(d, screen), static_cast<unsigned>(DefaultDepth(d, screen)),
                              ZPixmap, 0, imgData, kWinW, kWinH, 32, 0);
    if (!img) {
        std::fprintf(stderr, "aegisguard: cannot create XImage\n");
        return 1;
    }

    XMapWindow(d, w);

    App app(d, w, gc, screen, img);
    int64_t lastDraw = 0;
    while (app.running()) {
        while (XPending(d)) {
            XEvent ev;
            XNextEvent(d, &ev);
            app.handleEvent(ev);
        }
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        app.tick(now);
        if (app.dirty() || now != lastDraw) {
            app.draw(now);
            app.clearDirty();
            lastDraw = now;
        }
        pollfd pfd{ConnectionNumber(d), POLLIN, 0};
        poll(&pfd, 1, 250);
    }

    XDestroyImage(img);  // frees imgData too
    XFreeGC(d, gc);
    XDestroyWindow(d, w);
    XCloseDisplay(d);
    return 0;
}
