## زریکس ۰٫۲۵ برای ویندوز ۶۴ بیتی

[دانلود برنامهٔ ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.25.0-win64.25/Zerix-windows-x64.zip) · [هش بسته](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.25.0-win64.25/Zerix-windows-x64.zip.sha256) · [ویدیوی ۱۲ ثانیه‌ای ابزار Move](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.25.0-alpha.25/showcase/move/move.mp4)

فایل ZIP را در پوشه‌ای تازه استخراج کنید. از پوشهٔ **Zerix** برنامهٔ **Zerix.exe** را باز کنید. شروع عادی همچنان با یک مونتاژ خالی است. راهنمای فارسی **START.html** همراه برنامه است.

### حرکت با ماوس یا عدد دقیق

یک قطعه را انتخاب کنید و **G** را بزنید. فلش‌های قرمز، سبز و آبی حرکت را به ترتیب در محورهای X و Y و Z محدود می‌کنند. می‌توانید از **Drag snap** گام حرکت را انتخاب کنید یا در پنل سمت راست، مقدار جابه‌جایی را با عدد وارد کنید.

![ابزار جابه‌جایی در نسخهٔ ویندوز اجراشده در Wine](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.25.0-alpha.25/showcase/move/windows.png)

- **World** برای حرکت در محورهای جهانی و **Parent** برای حرکت در راستای محورهای قطعهٔ مرجع است. با تغییر دستگاه مختصات، مؤلفه‌های حرکت دوباره محاسبه می‌شوند.
- رها کردن دکمهٔ ماوس، پیش‌نمایش را نگه می‌دارد. هنگام کشیدن، راست‌کلیک یا **Esc** فقط همان کشیدن را لغو می‌کند. پس از رها کردن ماوس، **Esc** یا **Cancel** کل جابه‌جایی را کنار می‌گذارد.
- **Enter** یا **Apply move** تمام تغییرات این مرحله را ثبت می‌کند. برای برگشت از **Ctrl+Z** و برای اجرای دوباره از **Ctrl+Y** استفاده کنید.
- این ابزار محل اتصال را تغییر می‌دهد. برای حرکت مفصل در محدودهٔ از پیش تعیین‌شده، **Position → Travel** را انتخاب کنید. از **Analysis → Scan all…** برای بررسی تداخل استفاده کنید.

### یک تمرین دو محوره

از **File → Examples → Linear stage** یک میز خطی باز کنید. قطعهٔ ۰۶ را انتخاب کنید و **G** را بزنید. در **World** مقدار ۱۲ را در X و ۹ را در Z وارد کنید. فاصلهٔ کل ۱۵ میلی‌متر می‌شود. قطعهٔ ۰۶ به همراه پنج قطعهٔ وابسته حرکت می‌کند. موقعیت ۹ قطعهٔ دیگر و مقدار کورس مفصل ثابت می‌ماند. این تمرین فقط برای نمایش جابه‌جایی است.

[تمرین همراه مدل قبل و بعد](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/showcase/move/README.md) · [راهنمای حرکت](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/docs/move.md) · [گالری نمونه‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/showcase/studio/examples.md)

### جابه‌جایی با هوش مصنوعی

دو ابزار **zerix_definition** و **zerix_edit** ورودی اختیاری `translation` دارند. اولی بدون تغییر فایل، موقعیت قبل و بعد و شناسه‌های قطعات جابه‌جا شده را گزارش می‌کند. دومی یک نسخهٔ تازه از مونتاژ می‌سازد. تا زمانی که کاربر مشغول پیش‌نمایش جابه‌جایی در محیط طراحی است، عامل نمی‌تواند سند جاری را هم‌زمان تغییر دهد.

[تمرین خودکار ساخت فایل و خروجی STEP و GLB](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/examples/move-job.json) · [راهنمای هوش مصنوعی](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/docs/ai.md) · [اتصال زندهٔ MCP](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/docs/live.md)

### آزمون و سازگاری

۷۳ آزمون اصلی و ۲۱ آزمون اتصال زندهٔ MCP در لینوکس موفق بودند. در Wine 10 با بستهٔ ویندوز، جابه‌جایی با ماوس، پخش معرفی، کنترل‌های استودیو، ۱۲ آزمون اتصال زنده و شش تمرین آفلاین آزمایش شدند.

بسته حدود ۱۰۴٫۲ مگابایت حجم دارد و پس از استخراج حدود ۲۰۲ MiB فضا می‌گیرد. این نسخهٔ آزمایشی امضای دیجیتال ندارد. هدف آن Windows 10 22H2 x64 و Windows 11 x64 است. اجرای مستقیم این نسخه روی ویندوز هنوز بررسی نشده است.

[آزمون‌های فنی](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/docs/validation.md) · [روش ساخت و آزمون مجدد](https://github.com/amincugem3-tech/zirex/blob/v0.25.0-alpha.25/docs/build.md)

### SHA-256

```text
db594f1a184c7445a8327ce175bab3fc899a50184c152689324c1d1b81664d66  Zerix-windows-x64.zip
```
