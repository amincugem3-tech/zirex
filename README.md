## زریکس ۰٫۱۵ برای ویندوز ۶۴ بیتی

[دانلود زریکس برای Windows 11 x64](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.15.0-win64.15/Zerix-windows-x64.zip) · [دانلود ویدیوی MP4](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.15.0-win64.15/Zerix-intro.mp4) · [دریافت صحنهٔ Blender](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.15.0-win64.15/Zerix-intro.blend)

[![نمایی از ویدیوی آغاز زریکس](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.15.0-alpha.15/docs/intro.jpg)](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.15.0-win64.15/Zerix-intro.mp4)

### آغاز به کار

بستهٔ ZIP را کامل استخراج کنید و در پوشهٔ `Zerix` روی `Zerix.exe` دوبار کلیک کنید. در ۲٫۸ ثانیه، قطعات نارنجی و فیروزه‌ای نشان زریکس روی صفحه‌ای مدرج کنار هم می‌نشینند. هم‌زمان مدل اولیه در پس‌زمینه آماده می‌شود و تصویر پایانی به‌آرامی روی محیط طراحی محو می‌شود.

- با کلیک روی تصویر یا فشردن **Esc** یا **Space** ویدیو را رد کنید.
- برای تماشای دوباره **Help → Replay intro** را بزنید. برای خاموش کردن پخش خودکار تیک **Help → Show intro at startup** را بردارید.
- برای یک بار اجرای بدون ویدیو، `.\Zerix.exe --no-intro` را اجرا کنید. باز کردن مستقیم پروژه، اجرای خودکار ابزارها و خاموش بودن جلوه‌های حرکتی ویندوز هم پخش خودکار را کنار می‌گذارند.
- **Shift+F1** راهنمای فارسی آفلاین را باز می‌کند.

### ویدیو و صحنهٔ سه‌بعدی

نسخهٔ مستقل MP4 بی‌صدا و با وضوح ۱۰۸۰p و ۶۰ فریم در ثانیه است. نسخهٔ داخل برنامه با وضوح ۷۲۰p و ۳۰ فریم در ثانیه به‌صورت آفلاین و بدون نصب پخش‌کننده یا Blender کار می‌کند.

در فایل Blender می‌توانید اجزای سه‌بعدی نشان، حروف، دوربین و حرکت‌ها را تغییر دهید. برای بازسازی ظاهر نهایی ویدیو از [راهنمای رندر و کد منبع](https://github.com/amincugem3-tech/zirex/tree/v0.15.0-alpha.15/motion/intro) استفاده کنید.

### وضعیت نسخه و بررسی فایل‌ها

نسخهٔ آلفا امضای دیجیتال ندارد. آزمون‌های لینوکس و بررسی بستهٔ ویندوز با Wine 10 انجام شده‌اند. اجرای مستقیم روی Windows 11 هنوز بررسی نشده است.

برای بررسی فایل‌ها، خروجی دستور `Get-FileHash .\Zerix-windows-x64.zip -Algorithm SHA256` را در PowerShell با مقدار متناظر زیر مقایسه کنید.

```text
c90562d3396ba56070a39a8e646fdc05724db68ac76ae7cdac9836509c678c16  Zerix-windows-x64.zip
82a2e4ef5761e5d1c5e1414909012783c1ee885039c83560e305b27082c03ec6  Zerix-intro.mp4
ba3388b9ed3b672b780b4c001766ebad63480d5b842b1846576dcca4f5654f53  Zerix-intro.blend
```
