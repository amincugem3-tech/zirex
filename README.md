## زریکس ۰٫۲۷ برای ویندوز ۶۴ بیتی

[دانلود برنامه](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.27.0-win64.27/Zerix-windows-x64.zip) · [هش بسته](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.27.0-win64.27/Zerix-windows-x64.zip.sha256) · [فیلم ۱۲ ثانیه‌ای ابزار Align](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.27.0-alpha.27/showcase/align/align.mp4)

فایل ZIP را کامل در پوشه‌ای تازه استخراج کنید و در پوشهٔ **Zerix** روی **Zerix.exe** دوبار کلیک کنید. برنامه با مونتاژ خالی آغاز می‌شود. راهنمای فارسی **START.html** همراه برنامه است.

### تراز مستقیم در نمای سه‌بعدی

قطعه را انتخاب کنید، **A** بزنید و روی قطعهٔ مرجع کلیک کنید. برای هر محور، ابتدا، وسط یا انتهای جعبهٔ محاطی دو قطعه را انتخاب کنید و فاصلهٔ علامت‌دار را به میلی‌متر بدهید. کادر خط‌چین موقعیت اولیه است. کادر نارنجی موقعیت پیشنهادی و کادر فیروزه‌ای مرجع را نشان می‌دهند.

![نمای تراز روی نسخهٔ ویندوز اجراشده در Wine](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.27.0-alpha.27/showcase/align/windows.png)

- برای تنظیم فاصله روی نمودار پنل بکشید. از شروع کشیدن با **Ctrl** گام یک میلی‌متر و با **Shift** حساسیت کمتر دارید.
- **Facing** صفحات روبه‌رو، **Centers** مرکز جعبه‌ها و **Stack Z** کف قطعه و بالای مرجع را تراز می‌کنند. با کلیدهای **X**، **Y** و **Z** در نما، هر محور را جداگانه فعال یا غیرفعال کنید.
- **Enter** تغییر قطعه و وابسته‌های آن را با هم ثبت می‌کند. **Ctrl+Z** و **Ctrl+Y** برای بازگشت و اجرای دوباره هستند. **Esc** حین کشیدن همان حرکت و پس از رها کردن، کل پیش‌نمایش را لغو می‌کند.

تراز یک تغییر در محل نصب است. برای حفظ رابطهٔ دائمی بین قطعات از اتصال‌های مونتاژ استفاده کنید. فاصلهٔ صفحات جعبهٔ محاطی ممکن است با نزدیک‌ترین فاصلهٔ سطوح تفاوت داشته باشد.

### تمرین کالسکه و توقف‌گاه

از **File → Examples → Linear stage** میز خطی را باز کنید. قطعهٔ ۰۶ را انتخاب کنید و پس از **A**، قطعهٔ ۰۵ را مرجع بگذارید. در محور X و حالت **Max → Min** برای **Gap** مقدار `-12` را وارد کنید. کالسکه و پنج قطعهٔ متصل ۶۰ میلی‌متر حرکت می‌کنند. فاصلهٔ واقعی کالسکه و توقف‌گاه ۱۲ میلی‌متر می‌شود و حجم تداخل آن‌ها صفر است.

[راهنمای فارسی](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/docs/align.md) · [فایل‌های ZASM، STEP و GLB و مقایسهٔ سه وضعیت](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/showcase/align/README.md) · [آزمون تماس و تداخل](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/showcase/align/clearance-study.json)

### کنترل با هوش مصنوعی

ورودی **alignment** در **zerix_definition** و **zerix_edit** از همان محاسبات پنل استفاده می‌کند. عامل می‌تواند جای‌گیری، فاصلهٔ نهایی و قطعات وابسته را پیش از ثبت بررسی کند. انتخاب مرجع از زیرمجموعه‌ای که قرار است حرکت کند مجاز نیست. اگر قطعه از قبل در جای مورد نظر است، پیش‌نمایش وضعیت **alreadyAligned** را برمی‌گرداند.

[فرمان‌های ساخت مدل نمونه](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/examples/align-job.json) · [کنترل با عامل](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/docs/ai.md) · [جلسهٔ زندهٔ MCP](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/docs/live.md)

### آزمون و سازگاری

۷۷ آزمون اصلی و ۲۳ آزمون اتصال زندهٔ MCP در لینوکس موفق بودند. در Wine 10 با بستهٔ ویندوز، اجرای معرفی، ابزارهای طراحی، خروجی‌های STEP و GLB، ۱۴ آزمون اتصال زنده و شش تمرین آفلاین بررسی شدند. آزمون تراز در مقیاس‌های نمایش ۱۲۵، ۱۵۰ و ۲۰۰ درصد نیز اجرا شد.

حجم بسته حدود ۱۰۴٫۵ مگابایت است و پس از استخراج حدود ۲۰۳ MiB فضا می‌گیرد. این نسخهٔ آزمایشی امضای دیجیتال ندارد. برای Windows 10 22H2 x64 و Windows 11 x64 ساخته شده است. اجرای مستقیم این نسخه روی ویندوز هنوز بررسی نشده است.

[آزمون تراز](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/tests/agent_alignment.py) · [کنترل خروجی هندسی](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/tests/stage_export.py) · [روش ساخت](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/docs/build.md) · [گزارش آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.27.0-alpha.27/docs/validation.md)

### SHA-256

```text
5d0efe45fc966b7bcd056609da3f2d3bcfebc0c00775e645b5f0f4de9e9d3aa4  Zerix-windows-x64.zip
```
