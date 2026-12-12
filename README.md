<p align="center">
  <img src="assets/icon.svg" width="110" alt="AegisGuard logo"/>
</p>

<h1 align="center">AegisGuard</h1>

<p align="center">
  <strong>درع الحماية الشامل</strong> · System-wide content shield
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platform-Linux%20%7C%20Windows-3B82F6" alt="Platform"/>
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C" alt="C++20"/>
  <img src="https://img.shields.io/badge/UI-Arabic%20%7C%20English-10B981" alt="UI languages"/>
  <img src="https://img.shields.io/badge/license-Apache--2.0-green" alt="License"/>
</p>

---

<div dir="rtl">

## الدافع والرسالة

> قال النبي ﷺ: «كُتِبَ عَلَى ابْنِ آدَمَ نَصِيبُهُ مِنَ الزِّنَا، مُدْرِكٌ ذَلِكَ لاَ مَحَالَةَ: فَالْعَيْنَانِ زِنَاهُمَا النَّظَرُ...»
>
> — رواه البخاري ومسلم

صُمِّم **AegisGuard** ليكون درعاً صارماً على مستوى النظام كله: يحظر المواقع والمحتوى غير المرغوب، ويفرض البحث الآمن، ويطبِّق مؤقتات لا يمكن التراجع عنها في لحظة الضعف، ويبقى الحظر فعّالاً حتى لو حُذف التطبيق نفسه.

## المميزات

- **حظر شامل على مستوى النظام** عبر ملف `hosts` — يشمل كل المتصفحات والتطبيقات، على Wi-Fi أو Ethernet أو VPN.
- **حظر مزدوج IPv4 و IPv6** حتى لا يُتجاوَز الحظر بطلب سجلات `AAAA`.
- **فرض البحث الآمن الصارم** على Google و Bing و YouTube.
- **درع المحتوى الإباحي** بقائمة نطاقات مدمجة قابلة للتوسعة.
- **مؤقتات حظر مقفلة**: لا يمكن إزالة الموقع قبل انتهاء المدة المحددة.
- **حماية من العبث**: تُعيد الخدمة القسم المحمي في `hosts` تلقائياً إن عُدِّل يدوياً.
- **تعطيل DoH في فايرفوكس** عبر سياسة مؤسسات رسمية من موزيلا.
- **حظر خوادم DNS-over-HTTPS/DoT** عبر `nftables` (اختياري).
- **استمرارية الحظر** حتى بعد إزالة الحزمة من الجهاز (بالتصميم).
- **خدمة systemd** + قاعدة بيانات SQLite + واجهة رسومية عربية (X11) + أداة سطر أوامر.

## لقطة الشاشة

![واجهة AegisGuard](assets/screenshot.png)

## البنية

```
┌──────────────────────────────────────────┐
│  GUI  (X11 · FreeType · HarfBuzz)         │  aegisguard
│  CLI                                     │  aegisctl
└────────────────────┬─────────────────────┘
                     │ Unix socket
                     │ /run/aegisguard/aegisguard.sock
┌────────────────────▼─────────────────────┐
│  Daemon (systemd · root)                 │  aegisguardd
│  timers · SQLite state · hosts watcher    │
└────────────────────┬─────────────────────┘
                     │
┌────────────────────▼─────────────────────┐
│  OS layer                               │
│  /etc/hosts · DNS cache · nftables        │
└──────────────────────────────────────────┘
```

## البناء

```sh
sudo apt install build-essential cmake libx11-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

المتطلبات وقت التشغيل: `libsqlite3-0`، `libfreetype6`، `libharfbuzz0b`، `libx11-6`، وخطوط `fonts-dejavu-core` و`fonts-noto-core`. الهيدرات المطلوبة للبناء مضمَّنة في `third_party/`.

## حزمة Debian

```sh
scripts/build_deb.sh
sudo dpkg -i dist/aegisguard_1.0.0_amd64.deb
```

## الاستخدام

```sh
aegisguard                            # الواجهة الرسومية
aegisctl status                       # حالة الحماية
aegisctl block youtube.com --for 4h    # حظر مقفل لمدة 4 ساعات
aegisctl block facebook.com           # حظر دائم
aegisctl unblock facebook.com        # إزالة (المؤقتات النشطة مقفلة)
aegisctl adult on                     # درع المحتوى الإباحي + البحث الآمن
aegisctl list                         # المواقع المحظورة
```

## أندرويد

تطبيق أندرويد بنفس المفهوم موجود في مجلد `android/`. على أندرويد لا يمكن تعديل ملف `hosts` دون root، لذلك يستخدم التطبيق **`VpnService` محلياً** يعترض استعلامات DNS فقط (دون تمرير بقية الترافيك):

- حظر المواقع المحددة مع **مؤقتات مقفلة** لا تُزال قبل انتهائها.
- **درع المحتوى الإباحي** بقائمة النطاقات المدمجة نفسها.
- **فرض البحث الآمن** على Google و Bing و YouTube.
- واجهة عربية أصلية (RTL) مع دعم الإنجليزية.
- استمرار الحماية بعد إعادة تشغيل الجهاز عند بقاء إذن VPN ساريًا.

البناء (بدون Gradle، عبر أدوات SDK):

```sh
cd android
./build.sh
```

الناتج `android/dist/aegisguard-android.apk`، ويُثبَّت عبر `adb install` أو بنقل الملف إلى الهاتف.

> **حدود معروفة:** يحتاج التطبيق إذن VPN (تظهر شاشته عند أول تشغيل)، ولا يستطيع منع التطبيقات التي تتجاوز DNS بخوادمها الخاصة (DoH مدمج) أو الاتصال بعناوين IP مباشرة - وهي نفس حدود نهج ملف hosts على سطح المكتب. كما يمكن للمستخدم دائماً إيقاف VPN من إعدادات أندرويد.

## الاستمرارية وإزالة التثبيت

إزالة الحزمة **لا** تزيل الحظر — هذا مقصود. للتنظيف الكامل:

```sh
sudo aegisctl cleanup --force --yes
sudo apt purge aegisguard
```

نسخة احتياطية من ملف hosts الأصلي محفوظة في `/etc/hosts.aegisguard.bak`.

</div>

---

## English

### Why AegisGuard

> The Prophet ﷺ said: “Allah has written for the son of Adam his share of zina (adultery), which he will inevitably commit: the zina of the eyes is the gaze…” (Al-Bukhari & Muslim)

AegisGuard is a system-wide content shield: it blocks unwanted websites and content, enforces SafeSearch, applies timers that cannot be undone at a moment of weakness, and keeps blocking even if the application itself is deleted.

### Features

- **System-wide blocking** through the hosts file — covers every browser and app, on Wi-Fi, Ethernet or VPN.
- **IPv4 + IPv6 blocking**, so the block cannot be bypassed by querying `AAAA` records.
- **Strict SafeSearch enforcement** for Google, Bing and YouTube.
- **Adult content shield** backed by a bundled, extensible domain list.
- **Locked timed blocks** — a blocked site cannot be removed before its timer expires.
- **Tamper protection** — the daemon restores its managed hosts section if it is edited.
- **Firefox DoH disabled** through an official Mozilla enterprise policy.
- **Optional DNS-over-HTTPS/DoT blocking** via `nftables`.
- **Persistence after uninstall** (by design).
- **systemd service** + SQLite state + Arabic X11 GUI + CLI.

### Build

Requires a C++20 compiler (GCC 13+), CMake ≥ 3.16 and the X11 development headers. SQLite/FreeType/HarfBuzz headers are vendored under `third_party/`; only the runtime libraries are linked.

```sh
sudo apt install build-essential cmake libx11-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
sudo cmake --install build --prefix /usr
```

### Debian package

```sh
scripts/build_deb.sh
sudo dpkg -i dist/aegisguard_1.0.0_amd64.deb
```

### Usage

```sh
aegisguard                          # GUI
aegisctl status
aegisctl block youtube.com --for 4h  # locked for four hours
aegisctl block facebook.com           # حظر دائم
aegisctl adult on                   # adult shield + SafeSearch
aegisctl firewall on               # block DoH/DoT resolvers (nftables)
```

### How it works

- A managed section inside `/etc/hosts` is the single source of truth, delimited by `# >>> AEGISGUARD_BLOCK_START <<<` / `# >>> AEGISGUARD_BLOCK_END <<<`.
- Blocked domains are pointed at `0.0.0.0` (IPv4) and `::1` (IPv6).
- SafeSearch is enforced by pointing Google/Bing/YouTube at their official safe-search VIPs, with the IPv6 records null-routed.
- Timed blocks are stored with an expiry timestamp; the daemon refuses to remove them early.
- The daemon watches the hosts file and restores the section if it is modified.

## Android

An Android app with the same concept lives in `android/`. Android does not allow editing `/etc/hosts` without root, so the app uses a **local `VpnService`** that intercepts DNS queries only (all other traffic is untouched):

- Blocks user-defined domains with **locked timers** that cannot be removed before expiry.
- **Adult content shield** using the same bundled domain list.
- **SafeSearch enforcement** for Google, Bing and YouTube.
- Native Arabic (RTL) UI with English support.
- Protection resumes after reboot while VPN consent remains valid.

Build (no Gradle needed - plain SDK tools):

```sh
cd android
./build.sh
```

Output: `android/dist/aegisguard-android.apk`; install with `adb install` or by copying it to the phone.

> **Known limits:** the app needs VPN consent (prompted on first run). It cannot stop apps that bypass DNS with their own DoH resolvers or hardcoded IPs - the same limits as the hosts approach on desktop. The user can always disable the VPN from Android settings.

### Uninstall and persistence

Removing the package does **not** remove the blocks (intentional). Full cleanup:

```sh
sudo aegisctl cleanup --force --yes
sudo apt purge aegisguard
```

The original hosts file is backed up at `/etc/hosts.aegisguard.bak`.

### License

[Apache-2.0](LICENSE)

---

<p align="center">Made by the L House</p>
