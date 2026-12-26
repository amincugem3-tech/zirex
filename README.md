# زریکس ۰٫۸ · Windows 11 x64

[دانلود مستقیم زریکس](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.8.0-win64.8/Zerix-windows-x64.zip) · [هش SHA256](Zerix-windows-x64.zip.sha256) · [کد برنامه](https://github.com/amincugem3-tech/zirex/tree/v0.8.0-alpha.8) · [سورس کتابخانه‌های همراه](https://github.com/amincugem3-tech/zirex/tree/v0.1.0-winlibs.1)

فایل ZIP را کامل استخراج کنید و در پوشهٔ **Zerix** برنامهٔ **Zerix.exe** را باز کنید. راهنمای فارسی داخل **START.html** است. هنگام اجرای برنامه پنجرهٔ مونتاژ با یک محرک ۱۵ قطعه‌ای باز می‌شود. برای بررسی تداخل، **Scan all** را بزنید. از منوی **File** نمونه‌های **Linear stage** و **Transition duct** را باز کنید.

این نسخهٔ آزمایشی بدون امضای دیجیتال است. بستهٔ ویندوز در Wine 10 آزموده شده، اجرای آن روی ویندوز واقعی هنوز بررسی نشده است. [گزارش آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.8.0-alpha.8/docs/validation.md)

برای اتصال به دستیار هوش مصنوعی در پنجرهٔ مونتاژ **Ctrl+Shift+L** را بزنید. [راهنمای فارسی اتصال MCP و ۴۳ ابزار](https://github.com/amincugem3-tech/zirex/blob/v0.8.0-alpha.8/docs/live.md)

برای بررسی اندازه‌های وابسته، از منوی **File** نمونهٔ **Shaft and housing** را انتخاب کنید. با **Ctrl+Shift+D** فرمول‌ها را ویرایش و با **Ctrl+Shift+V** حالت‌های مختلف طراحی را بررسی کنید. [راهنما](https://github.com/amincugem3-tech/zirex/blob/v0.8.0-alpha.8/docs/parameters.md)

از **File → Machined plate** نمونهٔ جدید صفحهٔ چهارپیچ را باز کنید. با **Ctrl+Shift+H** تاریخچهٔ عملیات را ببینید و با **Ctrl+Shift+D** مقدار span را از ۱۲۰ به ۱۴۴ برسانید. [راهنمای اسکچ، تاریخچهٔ برش و DXF](https://github.com/amincugem3-tech/zirex/blob/v0.8.0-alpha.8/docs/machining.md)

## رندر همان مدل در بلندر

[صحنهٔ بلندر با نور و دوربین](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.8.0-win64.8/Zerix-plate.blend) · [تصویر ۱۴۴۰ × ۹۶۰](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.8.0-win64.8/Zerix-plate.png)

![رندر صفحه و چهار پیچ در بلندر](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.8.0-win64.8/Zerix-plate.png)

فایل `.blend` از مدل نهایی `machined-wide.zasm` با ابزار `zerix_render` تولید شده است. در این صحنه، صفحه و چهار پیچ مش‌های مجزا هستند. صحنه با Blender 4.3.2 آزمایش شده است. مسیر رندر در کنار فایل تنظیم شده است. پس از باز کردن صحنه، **F12** را بزنید و نتیجه را با **Image → Save As…** نگه دارید. برای ویرایش فرمول‌ها از فایل اصلی `.zasm` در زریکس استفاده کنید.
