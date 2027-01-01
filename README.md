## زریکس ۰٫۲۶ برای ویندوز ۶۴ بیتی

[دانلود نسخهٔ ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.26.0-win64.26/Zerix-windows-x64.zip) · [هش بسته](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.26.0-win64.26/Zerix-windows-x64.zip.sha256) · [فیلم ۱۲ ثانیه‌ای چرخش](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.26.0-alpha.26/showcase/rotate/rotate.mp4)

بسته را در پوشه‌ای تازه استخراج کنید و از پوشهٔ **Zerix** برنامهٔ **Zerix.exe** را باز کنید. مونتاژ اولیه خالی است. فایل **START.html** راهنمای فارسی آفلاین است.

### چرخش دقیق با ماوس و صفحه‌کلید

قطعه را انتخاب کنید و **R** را بزنید. حلقه‌های رنگی روی مدل یا صفحهٔ مدرج سمت راست را بکشید. زاویه را می‌توانید با عدد هم وارد کنید. **Enter** چرخش را در یک مرحله ثبت می‌کند و **Ctrl+Z** آن را برمی‌گرداند.

![چرخش بازوی میز خطی در نسخهٔ ویندوز اجراشده در Wine](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.26.0-alpha.26/showcase/rotate/windows.png)

- در **Axes**، محورهای صحنه، قطعهٔ مرجع یا خود قطعه را انتخاب کنید. **Pivot** مرکز دوران را روی نقطهٔ اتصال، مرکز جعبهٔ محاطی یا مبدأ قطعه می‌گذارد.
- با **Drag snap** زاویه را در هفت گام از ۱ تا ۹۰ درجه تنظیم کنید. هنگام کشیدن، **Esc** فقط همان حرکت را لغو می‌کند. پس از رها کردن ماوس، **Esc** تمام پیش‌نمایش را می‌بندد. چرخش در هر بار تأیید روی یک محور اعمال می‌شود.
- با **T** نوار ابزار کنار نما را پنهان یا ظاهر کنید. انتخاب، جابه‌جایی، چرخش، اندازه‌گیری، جداسازی و تنظیم کادر از همین نوار در دسترس‌اند.

برای تمرین، **File → Examples → Linear stage** را باز کنید. قطعهٔ **08 · Pivot arm** را انتخاب کنید. با **R** و گزینه‌های **World** و **Attachment** زاویهٔ Z را روی `-45` بگذارید. بازو و سه قطعهٔ متصل می‌چرخند. مرکز لولا و مقدار **Travel** ثابت می‌مانند.

[راهنمای چرخش](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/docs/rotate.md) · [فایل‌های قابل ویرایش و STEP و GLB](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/showcase/rotate/README.md) · [محیط طراحی](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/docs/studio.md)

### کنترل از طریق MCP

ورودی **rotation** به دو ابزار **zerix_definition** و **zerix_edit** اضافه شده است. عامل می‌تواند ابتدا مرکز دوران، جهت محور و قطعاتی را که جابه‌جا می‌شوند بررسی کند و سپس یک نسخهٔ جدید از مونتاژ بسازد. در جلسهٔ زنده می‌توان نتیجه را روی پروژهٔ باز اعمال کرد و با تاریخچه به وضعیت قبلی برگشت.

[تمرین ساخت و صدور با عامل](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/examples/rotate-job.json) · [راهنمای عامل](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/docs/ai.md) · [جلسهٔ زنده](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/docs/live.md)

### وضعیت آزمون و سازگاری

۷۵ آزمون اصلی و ۲۲ آزمون جداگانهٔ اتصال زندهٔ MCP در لینوکس موفق بودند. در Wine 10 با بستهٔ ویندوز، اجرای معرفی، ابزارهای محیط طراحی، چرخش، صدور STEP و GLB، ۱۳ آزمون اتصال زنده و شش تمرین آفلاین بررسی شدند.

حجم فایل حدود ۱۰۴٫۶ مگابایت و حجم پس از استخراج حدود ۲۰۲ MiB است. این نسخهٔ آزمایشی امضای دیجیتال ندارد. برای Windows 10 22H2 x64 و Windows 11 x64 ساخته شده است. اجرای مستقیم این نسخه روی ویندوز هنوز بررسی نشده است.

[آزمون خروجی](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/tests/agent_rotation.py) · [گزارش آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/docs/validation.md) · [روش ساخت](https://github.com/amincugem3-tech/zirex/blob/v0.26.0-alpha.26/docs/build.md)

### SHA-256

```text
d856563d5cb4b2b7345667bfdcaa6c6f7aff5d39a153a2a9bab3ea4ddea3984f  Zerix-windows-x64.zip
```
