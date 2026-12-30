## زریکس ۰٫۱۹ برای Windows 11 x64

[دانلود زریکس برای ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.19.0-win64.19/Zerix-windows-x64.zip) · [تمرین فارسی با مدل‌های STEP و GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.19.0-win64.19/Zerix-caliper-study.zip) · [راهنمای کولیس](https://github.com/amincugem3-tech/zirex/blob/v0.19.0-alpha.19/docs/caliper.md)

![کولیس سه‌بعدی روی محفظهٔ حسگر](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.19.0-alpha.19/docs/caliper.png)

### اندازه‌گیری فاصله و کنترل تلرانس

فایل ZIP را کامل استخراج کنید و در پوشهٔ Zerix برنامهٔ **Zerix.exe** را اجرا کنید. فایل `labs/caliper/example/housing-3.zasm` را باز کنید و **Ctrl+Alt+M** بزنید. وجه‌های ۱۲ و ۲۴ از قطعهٔ ۱ را انتخاب کنید. قطر استوانه‌ها ۵۴ و ۴۸ میلی‌متر و کمترین فاصلهٔ دو وجه ۳ میلی‌متر است.

با **Check tolerance** مقدار اسمی را روی ۳ و تلرانس را روی ۰٫۰۵ میلی‌متر بگذارید. برای آزمودن حالت خارج از محدوده، مقدار اسمی را به ۳٫۲ تغییر دهید. با **Export…** یک [برگهٔ تصویری](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.19.0-alpha.19/docs/caliper-sheet.png) یا گزارش JSON و CSV بگیرید.

دو وجه می‌توانند از قطعه‌های مختلف باشند. فاصله بر اساس مرزهای واقعی دو وجه محاسبه می‌شود. در صورت امکان، فاصلهٔ محورها، زاویه و قطر هم گزارش می‌شوند. فاصلهٔ صفر ممکن است نشانهٔ تماس یا تقاطع باشد.

### کنترل لقی پیچ در مونتاژ

از **File → Flange coupling** مونتاژ فلنج را باز کنید و **Ctrl+Alt+M** بزنید. برای A وجه ۷ از قطعهٔ ۱ و برای B وجه ۹ از قطعهٔ ۴ را انتخاب کنید. پیچ ۸ میلی‌متری و سوراخ ۹ میلی‌متری هم‌محورند. فاصلهٔ شعاعی بین سطوح ۰٫۵۰۰ میلی‌متر است. ابزار بررسی فاصلهٔ کل این جفت قطعه نیز همین مقدار را گزارش کرد.

![اندازه‌گیری لقی پیچ در فلنج](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.19.0-win64.19/flange-caliper.png)

### تفاوت مش نمایش و سطح اصلی CAD

با **Ctrl+Alt+W** وارد تحلیل ضخامت شوید و **CAD surfaces** را انتخاب کنید. در همین نمونه، با حدهای ۳ و ۷ میلی‌متر، کمترین ضخامت روی مش ۲٫۹۹۸ و روی سطوح CAD برابر با ۳٫۰۰۰ میلی‌متر است. در این اندازه‌گیری، تغییر روش باعث می‌شود سهم سطح زیر حد پایین از ۲۴٫۱۰٪ به صفر برسد. شکل قطعه در هر دو اندازه‌گیری یکسان است.

![مقایسهٔ ضخامت نمونه‌برداری‌شده در دو روش](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.19.0-alpha.19/docs/surface-wall.png)

**Compare sizes…** از روش انتخابی شما استفاده می‌کند. در [مقایسهٔ چهار اندازه](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.19.0-alpha.19/docs/surface-sizes.png) روی سطوح CAD، طرح ۳ میلی‌متری سبک‌ترین گزینهٔ بدون نمونهٔ زیر حد پایین بود. هر دو روش نمونه‌برداری می‌کنند و مساحت‌ها تقریبی‌اند. نتیجهٔ تلرانس یک جفت وجه و نقشهٔ ضخامت به‌تنهایی برای تأیید ساخت کافی نیستند. [روش و محدودیت‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.19.0-alpha.19/docs/wall.md)

در آزمون نسخهٔ لینوکس و بستهٔ ویندوز زیر Wine، کمترین ضخامت روی سطح CAD و نتیجهٔ تلرانس برای هر چهار طرح یکسان بود. میانگین وزنی مسیرها در طرح ۳ میلی‌متری، به‌ترتیب ۱۱٫۹۴۶ و ۱۲٫۷۱۶ میلی‌متر شد. اختلاف به نمونه‌های وجه ۱ در کف محفظه محدود بود. محل نمونه‌ها به مثلث‌بندی وابسته است. برای کنترل یک اندازهٔ مشخص، دو وجه مرتبط را در کولیس انتخاب کنید.

### تمرین آفلاین و دستیارها

فایل `labs/caliper/example/index.html` را در مرورگر باز کنید. در نسخهٔ مستقل تمرین، پس از استخراج `index.html` را باز کنید. اندازه و تلرانس را تغییر دهید تا اثر آن‌ها را روی مقطع و نتیجهٔ اندازه‌گیری ببینید.

سه ابزار فایل `zerix_faces`، `zerix_caliper` و `zerix_caliper_export` به همراه دو ابزار زندهٔ `zerix_live_faces` و `zerix_live_caliper` اضافه شده‌اند. برای چهار ابزار موجود ضخامت، گزینهٔ `"mode":"surface"` محاسبه روی سطوح CAD را فعال می‌کند. [تمرین نه‌مرحله‌ای](https://github.com/amincugem3-tech/zirex/blob/v0.19.0-alpha.19/examples/caliper-job.json) · [اتصال زنده](https://github.com/amincugem3-tech/zirex/blob/v0.19.0-alpha.19/docs/live.md)

### وضعیت انتشار

این نسخه آزمایشی است و امضای دیجیتال ندارد. آزمون‌های بومی روی لینوکس و بررسی فایل‌های ویندوز زیر Wine 10 انجام شد. اجرای مستقیم روی Windows 11 هنوز بررسی نشده است. [جزئیات آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.19.0-alpha.19/docs/validation.md)

برای کنترل فایل ویندوز، در PowerShell خروجی `Get-FileHash .\Zerix-windows-x64.zip -Algorithm SHA256` را با مقدار زیر مقایسه کنید.

```text
22cd1feed4e6e3420d057ec2fd6787b9cebcbdfca15b101f881d28daea3de30e  Zerix-windows-x64.zip
8d83760969fe840369ee23650d4c51436c98332af096ce6b56661447dc98813c  Zerix-caliper-study.zip
```
