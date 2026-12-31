## زریکس ۰٫۲۳ برای Windows 11 x64

[دانلود برنامهٔ ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.23.0-win64.23/Zerix-windows-x64.zip) · [دانلود تمرین سه‌بعدی فارسی با سه طرح قابل‌ویرایش](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.23.0-win64.23/Zerix-design-study.zip)

### با دو میکرومتر تغییر، چه چیزی بهتر می‌شود؟

در **Fit study** می‌توانید تا ۱۶ مقدار برای یک پارامتر بدهید. زریکس هر بار مونتاژ را از مدل اولیه بازسازی می‌کند، قطرها را از هندسه می‌خواند، تداخل بین قطعات را بررسی می‌کند و اثر دما و تلرانس ساخت را روی لقی شفت و سوراخ می‌سنجد.

![مقطع سه‌بعدی و نتیجهٔ مقایسهٔ شش طرح](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.23.0-alpha.23/docs/fit-study.png)

۱. بستهٔ ویندوز را کامل استخراج کنید. در پوشهٔ **Zerix** روی **Zerix.exe** بزنید. راهنمای فارسی آفلاین در **START.html** است.

۲. از **File → Shaft and housing** مونتاژ نمونه را باز کنید. **Ctrl+Alt+B** را بزنید و به‌ترتیب **Use example** و **Compare** را انتخاب کنید.

۳. با **Nearest** طرح ۳ و با **Balanced** طرح ۴ را ببینید. مقطع یا کل مونتاژ را بررسی کنید. **Apply design** طرح را دوباره می‌سنجد و در صورت قبول، تغییر را در یک گام اعمال می‌کند. با **Ctrl+Z** می‌توانید برگردید.

در نمونهٔ شش‌تایی، سه طرح لقی را در محدودهٔ ۱۳۰ تا ۱۸۰ میکرومتر نگه داشتند و در مونتاژ اسمی تداخل حجمی نداشتند. با افزایش قطر از ۲۴٫۳۱۴ به ۲۴٫۳۱۶ میلی‌متر، فاصله از نزدیک‌ترین حد مجاز تقریباً سه برابر شد. افزایش بعدی این حاشیه را کم کرد.

| طرح | قطر سوراخ به میلی‌متر | فاصله از نزدیک‌ترین حد به میکرومتر |
|---|---:|---:|
| ۳ · کمترین تغییر | ۲۴٫۳۱۴ | ۰٫۴۷۵۲ |
| ۴ · بیشترین حاشیه | ۲۴٫۳۱۶ | ۱٫۴۰۲۷۲ |
| ۵ | ۲۴٫۳۱۸ | ۰٫۴۰۲۲۶ |

[راهنمای محاسبه و محدودیت‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/docs/fit-study.md) · [گزارش تصویری](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.23.0-alpha.23/docs/fit-study-sheet.png) · [جدول اعداد](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/labs/fit-study/example/study.csv) · [ورودی شش طرح](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/examples/fit-study.json)

### بررسی سه‌بعدی آفلاین

بستهٔ تمرین را استخراج و **index.html** را باز کنید. مدل‌ها را بچرخانید، با لغزنده قطعات را از هم جدا کنید و بین سه گزینهٔ پذیرفته‌شده جابه‌جا شوید. برای هر گزینه فایل ZASM و GLB دارید و برای طرح چهارم فایل STEP هم آماده است. این تمرین در بستهٔ اصلی هم از طریق **START.html** در دسترس است. نمایشگر محلی از Three.js استفاده می‌کند و در صورت غیرفعال بودن WebGL، مش‌ها را با پردازنده رسم می‌کند.

[![نمای بازشدهٔ مدل و مقایسهٔ شش گزینه](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.23.0-alpha.23/showcase/fit-study/expanded.png)](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/showcase/fit-study/README.md)

[راهنمای تمرین](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/labs/fit-study/README.md) · [ساخت مدل‌ها با عامل زریکس](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/labs/fit-study/build.py) · [کد نمایشگر](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/labs/fit-study/viewer/scene.js)

### اتصال هوش مصنوعی

سه ابزار برای مقایسه، خروجی گزارش و ذخیرهٔ یک طرح مجاز در فایل تازه اضافه شده‌اند. ابزار چهارم روی مونتاژ باز کار می‌کند و می‌تواند گزارش تصویری برگرداند. حالا ۷۵ ابزار در حالت فایل و مجموعاً ۹۰ ابزار در حالت زنده در دسترس‌اند. از این مجموعه به‌ترتیب ۳۶ و ۴۷ ابزار فقط‌خواندنی هستند.

[ابزارهای فایل](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/docs/ai.md) · [اتصال زندهٔ MCP](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/docs/live.md) · [خط فرمان](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/docs/cli.md) · [پایتون](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/services/ai/README.md)

### دامنهٔ بررسی

در لینوکس ۶۹ آزمون CTest و ۲۰ آزمون اتصال زنده موفق بودند. سه فایل GLB در Blender 4.3.2 بازخوانی شدند و قطر سوراخ محفظه و واشر با هر سه طرح مطابقت داشت. بستهٔ قابل حمل و بدون امضای دیجیتال ویندوز با Wine 10 آزمایش شد و ۱۱ آزمون زنده را گذراند. اجرای مستقیم روی Windows 11 هنوز بررسی نشده است.

نتیجهٔ محاسبه برای مقادیر آزمایش‌شده، محورهای ثابت و انبساط خطی آزاد است. بررسی تداخل برای مونتاژ اسمی انجام می‌شود. برای تصمیم ساخت باید بار، خطای شکل و شرایط واقعی کارکرد هم بررسی شوند.

[روش اعتبارسنجی](https://github.com/amincugem3-tech/zirex/blob/v0.23.0-alpha.23/docs/validation.md) · [بررسی هش برنامه](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.23.0-win64.23/Zerix-windows-x64.zip.sha256) · [بررسی هش تمرین](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.23.0-win64.23/Zerix-design-study.zip.sha256)

### SHA-256

```text
fd7fb3cb9a170f4068269888e5a3013094a41e40b4998a32b3c902d86bdfdfc6  Zerix-design-study.zip
c4ad9082af7a44d710d7dd01c87f73e74953b6f613424ae77a0ecfbaf9a02330  Zerix-windows-x64.zip
```
