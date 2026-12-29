## زریکس ۰٫۱۶ برای Windows 11 x64

[دانلود زریکس برای ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.16.0-win64.16/Zerix-windows-x64.zip) · [دریافت ویدیوی پنج‌ثانیه‌ای](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.16.0-win64.16/Zerix-intro.mp4) · [صحنهٔ Blender](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.16.0-win64.16/Zerix-intro.blend)

[![پویانمایی جدید چرخ‌دنده‌های زریکس](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.16.0-alpha.16/docs/intro.jpg)](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.16.0-win64.16/Zerix-intro.mp4)

### از نقشه تا مونتاژ

بستهٔ ZIP را کامل استخراج کنید و در پوشهٔ `Zerix` روی `Zerix.exe` دوبار کلیک کنید. در پنج ثانیهٔ اول، خطوط نقشه به چرخ‌دنده‌های ۳۰ و ۱۸ دندانه‌ای تبدیل می‌شوند. محورها در فاصلهٔ ۵۴ میلی‌متری قرار می‌گیرند و نشان زریکس روی صفحهٔ مدرج شکل می‌گیرد. نسبت چرخش و اندازه‌ها از نمونهٔ `examples/drive.zasm` گرفته شده‌اند.

هم‌زمان، زریکس هندسهٔ ۱۵ قطعه را می‌سازد، چیدمان ویرایشگر را آماده می‌کند و اولین نمای سه‌بعدی را با سایه، عمق و داده‌های انتخاب قطعات رسم می‌کند. گوشهٔ تصویر وضعیت واقعی کار را نشان می‌دهد. اگر ساخت مدل بیش از پنج ثانیه طول بکشد، نشانگر آماده‌سازی تا پایان کار می‌ماند.

- برای رد کردن فیلم روی آن کلیک کنید یا **Esc** یا **Space** را بزنید.
- از **Help → Replay intro** برای تماشای دوباره و از **Help → Show intro at startup** برای خاموش کردن پخش خودکار استفاده کنید.
- باز کردن مستقیم فایل پروژه، اجرای `.\Zerix.exe --no-intro` و غیرفعال بودن جلوه‌های حرکتی ویندوز، پخش خودکار را کنار می‌گذارند.
- ویدیوی بی‌صدای داخل برنامه با وضوح ۷۲۰p و ۳۰ فریم بر ثانیه کار می‌کند. ویدیوی مستقل MP4 با وضوح ۱۰۸۰p و ۶۰ فریم بر ثانیه آماده شده است. صحنهٔ قابل‌ویرایش و [کد رندر اختصاصی](https://github.com/amincugem3-tech/zirex/tree/v0.16.0-alpha.16/motion/intro) هم در دسترس هستند.

### برگهٔ بازبینی طراحی

با **Ctrl+B** به نمای فعلی نام بدهید. زاویهٔ دیگری انتخاب کنید و آن را هم ثبت کنید. با **Alt+1** تا **Alt+9** به نماهای ثبت‌شده برگردید و با **Export → Camera sheet…** تمام نماها را در یک فایل PNG بگیرید. نماها در حافظهٔ مونتاژ باز نگهداری می‌شوند و با بستن آن پاک می‌شوند.

![برگهٔ سه نما از مونتاژ چرخ‌دنده](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.16.0-alpha.16/docs/camera-sheet.png)

در [جلسهٔ زندهٔ MCP](https://github.com/amincugem3-tech/zirex/blob/v0.16.0-alpha.16/docs/live.md#cameras) ابزار `zerix_live_view` امکان ثبت، فراخوانی و حذف نماها را دارد. با `zerix_live_image` و ورودی `{"bookmarks":true}` حتی در حالت فقط‌خواندنی می‌توانید برگه را بدون تغییر دوربین یا طرح دریافت کنید.

### وضعیت انتشار

این نسخهٔ آزمایشی امضای دیجیتال ندارد. آزمون‌های لینوکس و بررسی بستهٔ ویندوز در Wine 10 انجام شده‌اند. اجرای مستقیم روی Windows 11 هنوز بررسی نشده است.

برای بررسی فایل، حاصل دستور `Get-FileHash .\Zerix-windows-x64.zip -Algorithm SHA256` را در PowerShell با مقدار متناظر زیر مقایسه کنید.

```text
3f5527500d3e218dc0f87f53cd014c22630e198e68db63ca9ce929c8efcc4775  Zerix-windows-x64.zip
586354cf947de0dc6fe12dc84cc6bb5fccf00b5fa4223d722153dfc90c07fd7c  Zerix-intro.mp4
490c17b74ba384b8c67ad64cbfea1f8d27cb40b7ad301564b66e432025ff36fe  Zerix-intro.blend
```
