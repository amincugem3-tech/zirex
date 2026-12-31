## زریکس ۰٫۲۱ برای Windows 11 x64

[دانلود برنامهٔ ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.21.0-win64.21/Zerix-windows-x64.zip) · [تمرین فارسی و مدل مونتاژ](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.21.0-win64.21/Zerix-fit-study.zip) · [نقشهٔ تعاملی دما و سه طرح قابل‌ویرایش](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.21.0-win64.21/Zerix-thermal-map.zip)

### وقتی شفت گرم می‌شود چقدر لقی باقی می‌ماند؟

زریکس جفت‌های احتمالی شفت و سوراخ را در مونتاژ پیدا می‌کند. در مقطع سه‌بعدی، محل درگیری دو قطعه را ببینید و روی نمودار، لقی شعاعی را از دمای مبنا تا دمای کار دنبال کنید. برای هر قطعه می‌توانید انحراف‌های مجاز قطر، ضریب انبساط و تغییر دما را جداگانه وارد کنید. گزارش به صورت PNG و داده‌ها به صورت CSV یا JSON ذخیره می‌شوند.

![مقطع شفت و محفظه همراه با نمودار لقی](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.21.0-alpha.21/docs/fit.png)

۱. فایل ZIP ویندوز را کامل استخراج کنید و در پوشهٔ Zerix فایل **Zerix.exe** را باز کنید. راهنمای فارسی آفلاین در **START.html** است.

۲. از **File → Shaft and housing** مونتاژ نمونه را باز کنید و **Ctrl+Alt+F** بزنید. از بین ۸ جفت پیشنهادی، **Bearing housing + Output shaft** را انتخاب کنید و **Use example** را بزنید.

۳. حداقل لقی شعاعی لازم در این مثال ۰٫۱۳ میلی‌متر است. با افزایش دمای شفت به اندازهٔ ۸۰ درجه و محفظه به اندازهٔ ۲۰ درجه، در بدترین ترکیب قطرها حدود ۰٫۹۴ میکرومتر لقی کم می‌آید. افزایش دمای شفت را به ۴۰ درجه تغییر دهید و حاشیهٔ جدید را روی نمودار بخوانید.

[روش محاسبه و محدودیت‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/docs/fit.md) · [برگهٔ گزارش](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.21.0-alpha.21/docs/fit-sheet.png) · [تنظیمات نمونه](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/examples/fit-settings.json)

### اگر شفت زودتر از محفظه گرم شود

برای آزمایش بدون نصب برنامه، هر یک از دو بستهٔ تمرین را جداگانه استخراج کنید و **index.html** را باز کنید. تمرین اول مسیر گرم‌شدن هم‌زمان را نشان می‌دهد. در نقشهٔ جداگانه، دمای دو قطعه را مستقل تغییر دهید و نتیجه را بین سه مدل مقایسه کنید.

| قطر اسمی سوراخ به میلی‌متر | کمترین لقی شعاعی در مسیر هم‌زمان | کمترین لقی شعاعی با دماهای مستقل |
|---|---:|---:|
| ۲۴٫۳۰۰ | ۰٫۱۲۹۰۵۹۶ | ۰٫۱۲۳۴۷۵۲ |
| ۲۴٫۳۰۲ | ۰٫۱۳۰۰۶۰۰۶ | ۰٫۱۲۴۴۷۵۲ |
| ۲۴٫۳۱۴ | ۰٫۱۳۶۰۶۲۸۲ | ۰٫۱۳۰۴۷۵۲ |

همهٔ لقی‌ها بر حسب میلی‌مترند. در این مثال تنها طرح سوم در سراسر بازهٔ دمایی به حداقل خواسته‌شده می‌رسد و حاشیهٔ آن فقط ۰٫۴۷۵۲ میکرومتر است. مدل انبساط خطی است و بار، تغییر شکل، روانکاری و حداکثر لقی مجاز را بررسی نمی‌کند. این نتیجه برای تأیید ساخت کافی نیست.

[شرح مطالعه](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/showcase/fit/README.md) · [جدول ۱۲ حالت](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/showcase/fit/example/study.csv) · [بازسازی با پایتون](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/showcase/fit/study.py)

### اتصال هوش مصنوعی

شش ابزار MCP تازه برای یافتن جفت‌ها، تحلیل و ذخیرهٔ نتایج اضافه شده است. عامل به ۷۰ ابزار در حالت فایل و ۱۳ ابزار در جلسهٔ زنده دسترسی دارد. نمونهٔ خودکار با تغییر پارامتر لقی، یک نسخهٔ جدید می‌سازد و آن را دوباره می‌سنجد. مدل اولیه حفظ می‌شود.

[نمونهٔ اجرای خودکار](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/examples/fit-job.json) · [اتصال به جلسهٔ باز](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/docs/live.md) · [رابط پایتون](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/services/ai/README.md)

### وضعیت آزمون

هر ۶۱ آزمون CTest و ۱۸ آزمون MCP در لینوکس قبول شدند. روی بستهٔ استخراج‌شدهٔ ویندوز در Wine 10، اجرای عادی، رد کردن مقدمهٔ پنج‌ثانیه‌ای، نمایش پنجرهٔ تحلیل، خروجی‌های CAD و ۹ آزمون اتصال زنده موفق بودند. نسخهٔ آلفا امضای دیجیتال ندارد و اجرای آن روی ویندوز واقعی در این مرحله بررسی نشده است.

[گزارش اعتبارسنجی](https://github.com/amincugem3-tech/zirex/blob/v0.21.0-alpha.21/docs/validation.md)

### SHA-256

```text
76c37fca220131180ccb661ae943cb276b01d7285fe8a77db262d316aa43e614  Zerix-windows-x64.zip
de762eedd45f90812e13caa824c9b11dfee30a5039678b7bafd0193b3ecfc0dc  Zerix-fit-study.zip
685409b82612a374542f73864edbc3196e2958b5c92dbe55d2b3c81f4d5b1551  Zerix-thermal-map.zip
```
