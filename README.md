## زریکس ۰٫۲۲ برای Windows 11 x64

[دانلود نسخهٔ ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.22.0-win64.22/Zerix-windows-x64.zip) · [دریافت تمرین تعاملی فارسی با دو طرح قابل‌ویرایش](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.22.0-win64.22/Zerix-window-study.zip)

### انتخاب قطر با دو حد لقی

در این نسخه می‌توانید دمای شفت و محفظه را جداگانه تغییر دهید و ببینید در چه شرایطی لقی از حداقل یا حداکثر مجاز عبور می‌کند. زریکس بازهٔ مجاز تغییر قطر را محاسبه می‌کند و نزدیک‌ترین اندازهٔ سازگار با گام ساخت را پیشنهاد می‌دهد. اگر با تغییر قطر جوابی پیدا نشود، نقشه نشان می‌دهد که محدودیت از کجاست.

![نقشهٔ دما و کنترل لقی شفت و محفظه](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.22.0-alpha.22/docs/fit-window.png)

۱. فایل ویندوز را کامل استخراج کنید و در پوشهٔ Zerix فایل **Zerix.exe** را باز کنید. راهنمای فارسی آفلاین در **START.html** است.

۲. از **File → Shaft and housing** مونتاژ نمونه را باز کنید. **Ctrl+Alt+F** را بزنید و جفت **Bearing housing + Output shaft** را انتخاب کنید. روی **Use example** و سپس **Thermal map…** کلیک کنید.

۳. نشانگر را روی نقشه حرکت دهید یا با کلیدهای جهت‌نما یک نقطه را انتخاب کنید. چهار سطر پایین نقشه ترکیب‌های حدی دما را نشان می‌دهند. برای ذخیرهٔ تصویر PNG، جدول CSV یا گزارش JSON از **Export…** استفاده کنید.

### نتیجهٔ نمونه

در این تمرین بازهٔ مجاز لقی شعاعی ۰٫۱۳ تا ۰٫۱۸ میلی‌متر است. اگر گام تغییر قطر ۲ میکرومتر باشد، افزایش ۱۴، ۱۶ یا ۱۸ میکرومتر هر دو حد را رعایت می‌کند. با گام ۱۰ میکرومتر هیچ تغییر مجازی وجود ندارد.

| مدل | قطر سوراخ | کمترین لقی | بیشترین لقی |
|---|---:|---:|---:|
| اولیه | ۲۴٫۳۰۰ | ۰٫۱۲۳۴۷۵۲ | ۰٫۱۷۰۵۹۳۶ |
| اصلاح‌شده | ۲۴٫۳۱۴ | ۰٫۱۳۰۴۷۵۲ | ۰٫۱۷۷۵۹۶۸۲ |

اندازه‌های جدول به میلی‌متر هستند. پنجرهٔ نقشه مدل باز را تغییر نمی‌دهد. [نمونهٔ عامل](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/labs/window/build.py) در کپی مستقلی پارامتر شعاعی را ۷ میکرومتر بیشتر می‌کند و پس از بازسازی مونتاژ هر دو حد و تداخل اسمی را دوباره می‌سنجد.

برای امتحان کردن این مثال بدون نصب برنامه، بستهٔ تمرین را استخراج و **index.html** را باز کنید. مدل‌های قبل و بعد، STEP، GLB و گزارش عددی همراه تمرین هستند.

[راهنمای محاسبه](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/docs/fit-window.md) · [تنظیمات نمونه](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/examples/window-settings.json) · [جدول چهار حالت](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/labs/window/example/after.csv) · [تصویر گزارش](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.22.0-alpha.22/docs/fit-window-sheet.png)

پوشهٔ **variants** در دانلود تمرین شامل شش مونتاژ با شش قطر و یک جدول مقایسه است. کوچک‌ترین تغییر مجاز، افزایش ۱۴ میکرومتری است. در بین این نمونه‌ها، افزایش ۱۶ میکرومتری با حاشیهٔ ۱٫۴۰۲۷۲ میکرومتر تا نزدیک‌ترین حد، بیشترین حاشیه را دارد.

[جدول شش طرح](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/showcase/window/margins.csv) · [بازسازی هر شش طرح با عامل](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/showcase/window/compare.py)

### نمایش سه‌بعدی مونتاژ

[دانلود انیمیشن پنج‌ثانیه‌ای GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.22.0-win64.22/Zerix-fit-motion.glb) · [دانلود صحنهٔ قابل‌ویرایش بلندر به همراه رندر و اسکریپت‌ها](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.22.0-win64.22/Zerix-fit-studio.zip) · [روش بازسازی](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/showcase/window/README.md)

در این نمای انفجاری، شفت، واشر و شش پیچ از محفظه جدا می‌شوند و دوباره سر جای خود قرار می‌گیرند. حرکت از هندسهٔ مدل اصلاح‌شده ساخته شده است. جابه‌جایی‌ها نمایشی‌اند و انبساط واقعی قطعات را نشان نمی‌دهند.

[![نمای انفجاری مدل اصلاح‌شده](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.22.0-alpha.22/showcase/window/preview.png)](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/showcase/window/studio.py)

### اتصال هوش مصنوعی

با سه فرمان تازهٔ `zerix_fit_window`، `zerix_fit_window_export` و `zerix_live_fit_window` می‌توان تحلیل را روی فایل یا مونتاژ باز انجام داد. مجموع ابزارها به ۷۲ ابزار فایل و ۱۴ ابزار مخصوص جلسهٔ زنده رسیده است. فرمان زنده با شمارهٔ نسخهٔ طرح کار می‌کند و می‌تواند تصویر نقشه را هم برگرداند.

[راهنمای ابزارها](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/docs/ai.md) · [اتصال به جلسهٔ باز](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/docs/live.md) · [دستور خط فرمان](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/docs/cli.md)

### آزمون و محدودیت‌ها

هر ۶۵ آزمون CTest و ۱۹ آزمون اتصال زنده در لینوکس قبول شدند. روی بستهٔ استخراج‌شدهٔ ویندوز در Wine 10، راه‌اندازی، رد کردن مقدمه، پنجرهٔ نقشه، محاسبات و خروجی‌ها، ۱۰ آزمون اتصال زنده و بازسازی تمرین آزمایش شدند. نسخهٔ آلفا امضای دیجیتال ندارد و هنوز روی ویندوز واقعی آزمایش نشده است.

مدل محاسباتی انبساط خطی آزاد با محورهای ثابت را در نظر می‌گیرد. حاشیهٔ حد پایین در مثال اصلاح‌شده فقط ۰٫۴۷۵۲ میکرومتر است. برای تأیید ساخت باید بار، تغییر شکل، خطای اندازه‌گیری، روانکاری و قابلیت فرایند ساخت جداگانه بررسی شوند.

[روش اعتبارسنجی](https://github.com/amincugem3-tech/zirex/blob/v0.22.0-alpha.22/docs/validation.md)

### SHA-256

```text
b385671bec31c5cd3bc392b53f42baedffff460b9887ea7299913abfa75aaeb3  Zerix-fit-motion.glb
d3a025a183bcacfec3d6fd5a572a181a3d9cb24a172c2f881e0d72bf60ae035b  Zerix-fit-studio.zip
7f4f4c54af0f3236aae5892021f73668f675ad5aa51da365b943b64caf573b56  Zerix-window-study.zip
88ba87f2a8d769fdfc1df7afbc48c6b883afd2be6f7683e9d022dad7bf28a224  Zerix-windows-x64.zip
```
